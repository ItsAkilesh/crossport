"""
File: tools/appsweep/run_windows.py
Purpose: The Windows half of the application sweep: translate each staged program, run every case on Windows and compare with what Linux did
Author: Akilesh
Date: 2026-12-04

Usage: python run_windows.py CASES_JSON OUT_DIR REPORT_JSON   (after run_linux.py has filled OUT_DIR)
Needs translator/target/release/crossport.exe and build/shim/crossport_libc.dll in the repository.
"""

import base64
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from modules import RUN_TIME_MODULES

REPO = Path(__file__).resolve().parent.parent.parent
TRANSLATOR = REPO / "translator" / "target" / "release" / "crossport.exe"
SHIM = REPO / "build" / "shim" / "crossport_libc.dll"
TRANSLATE_TIMEOUT = 180
RUN_TIMEOUT = 30
CRASH_CODE = 0xC0000000
FIXED_MTIME = 1700000000


def stop_bus() -> None:
    """A running session-bus daemon locks crossport-bus.exe inside its bundle, so end it before the bundle is replaced."""
    subprocess.run(["taskkill", "/F", "/IM", "crossport-bus.exe"], capture_output=True)


def gather_modules(binary: str, out_dir: Path) -> list[str]:
    """Copies the program's run-time modules (see modules.py) into one scratch directory and returns the --plugin-dir flags."""
    found = RUN_TIME_MODULES.get(Path(binary).name)
    if found is None:
        return []
    relative, names = found
    target = out_dir / "modules" / Path(binary).name
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    for name in names:
        source = out_dir / "appdir" / relative / name
        if not source.exists():  # the staged copy drops symlinks (libx.so.6 -> libx.so.6.0.0): use the versioned file under the name the program opens
            source = next((out_dir / "appdir" / relative).glob(name + ".*"))
        shutil.copy(source, target / name)
    return ["--plugin-dir", str(target)]


# Programs that derive their data directory from the directory they were started from, which must be named bin: <prefix>/bin/<program> and
# <prefix>/share/... (cmake). Their bundle is built as <bundle>/bin and the prefix data run_linux.py staged is copied to <bundle>/share.
PREFIX_LAYOUT_PROGRAMS = {"cmake": ["share/cmake-3.28"]}


def place_in_prefix(name: str, bundle: Path, out_dir: Path) -> Path:
    """Returns the directory the program's bundle is written to, after copying its prefix data beside it."""
    for relative in PREFIX_LAYOUT_PROGRAMS.get(name, []):
        shutil.copytree(out_dir / "bundles" / relative, bundle / relative)
    return bundle / "bin" if name in PREFIX_LAYOUT_PROGRAMS else bundle


def translate(binary: str, out_dir: Path) -> tuple[Path | None, str]:
    """Translates one staged program. Returns the executable, or None and the translator's last message."""
    stop_bus()
    name = Path(binary).name
    bundle = out_dir / "bundles" / name
    shutil.rmtree(bundle, ignore_errors=True)
    destination = place_in_prefix(name, bundle, out_dir)
    command = [str(TRANSLATOR), "translate", str(out_dir / "stage" / "bin" / name), "--lib-dir", str(out_dir / "stage" / "libs"),
               "--shim", str(SHIM), "--out", str(destination)] + gather_modules(binary, out_dir)
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=TRANSLATE_TIMEOUT)
    except subprocess.TimeoutExpired:
        return None, "translation timeout"
    if result.returncode != 0:
        return None, (result.stderr.strip().splitlines() or ["(no message)"])[-1]
    return [p for p in destination.glob("*.exe") if p.name != "crossport-bus.exe"][0], ""


def write_files(directory: str, files: dict[str, str], binary: dict[str, str] | None = None) -> None:
    """Creates the files with a fixed modification time (and the directories above them), as the Linux side does."""
    for name, text in files.items():
        target = os.path.join(directory, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "w", encoding="utf-8", newline="") as handle:
            handle.write(text)
        os.utime(target, (FIXED_MTIME, FIXED_MTIME))
    for name, encoded in (binary or {}).items():
        target = os.path.join(directory, name)
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as handle:
            handle.write(base64.b64decode(encoded))
        os.utime(target, (FIXED_MTIME, FIXED_MTIME))
    for folder, _, _ in os.walk(directory):
        os.utime(folder, (FIXED_MTIME, FIXED_MTIME))


def snapshot(directory: str) -> dict[str, str]:
    found = {}
    for folder, _, names in os.walk(directory):
        for name in names:
            full = os.path.join(folder, name)
            found[os.path.relpath(full, directory).replace(os.sep, "/")] = hashlib.sha256(open(full, "rb").read()).hexdigest()
    return found


def run_case(case: dict, exe: Path, appdir: Path) -> dict:
    with tempfile.TemporaryDirectory(prefix="sweep-") as directory:
        write_files(directory, case["files"], case.get("files_b64"))
        args = [str(exe)] + [a.replace("{file_url}", "file:///" + Path(directory).as_posix()).replace("{cwd}", Path(directory).as_posix()) for a in case["args"]]
        environment = {**os.environ, "HOME": directory, "LC_ALL": "C.UTF-8", "TERM": "dumb", "TZ": "UTC", "DBUS_SESSION_BUS_ADDRESS": "unix:path=/nonexistent", "APPDIR": str(appdir)}
        try:
            result = subprocess.run(args, input=case["stdin"].encode(), capture_output=True, timeout=RUN_TIMEOUT, cwd=directory, env=environment)
        except subprocess.TimeoutExpired:
            return {"rc": "timeout", "stdout": "", "stderr": "", "files": {}}
        return {"rc": result.returncode, "stdout": result.stdout.decode("utf-8", "replace"), "stderr": result.stderr.decode("utf-8", "replace"),
                "files": snapshot(directory)}


def normalize(text: str, binary: str, exe: Path | None) -> str:
    """Program names as printed by Linux (/usr/bin/x) and by the translation (its bundle path) both reduce to x; line ends are unified."""
    short = Path(binary).name
    text = text.replace("\r\n", "\n").replace(f"/usr/bin/{short}", short).replace(binary, short)
    if exe is not None:
        text = text.replace(f"{exe.parent.as_posix()}/{exe.stem}", short).replace(str(exe), short).replace(exe.name, short)
    return text


def compare(binary: str, exe: Path, linux: dict, windows: dict, ignore: list[str]) -> tuple[str, list[str]]:
    if windows["rc"] == "timeout":
        return "timeout", []
    if isinstance(windows["rc"], int) and (windows["rc"] < 0 or windows["rc"] >= CRASH_CODE):
        return "crash", [f"exit code {windows['rc']:#x}"]
    ignored = set(ignore)
    streams = [name for name in ("stdout", "stderr") if name not in ignored]
    differences = [name for name in streams if normalize(windows[name], binary, exe) != normalize(linux[name], binary, None)]
    differences += ["exit code"] if windows["rc"] != linux["rc"] else []
    kept = lambda files: {name: digest for name, digest in files.items() if name not in ignored}
    differences += ["files"] if kept(windows["files"]) != kept(linux["files"]) else []
    return ("matches Linux", []) if not differences else ("differs", differences)


def main() -> None:
    cases = json.loads(Path(sys.argv[1]).read_text(encoding="utf-8"))
    out_dir = Path(sys.argv[2])
    linux = json.loads((out_dir / "linux_results.json").read_text())
    executables = {}
    report = {}
    for binary in sorted({c["binary"] for c in cases}):
        executables[binary] = translate(binary, out_dir)
        print(f"{binary}: {'translated' if executables[binary][0] else executables[binary][1][:150]}", flush=True)
    for case in cases:
        key = f"{case['app']}/{case['id']}"
        exe, message = executables[case["binary"]]
        if exe is None:
            report[key] = {"outcome": "does not translate", "detail": [message]}
            continue
        windows = run_case(case, exe, out_dir / "appdir")
        outcome, detail = compare(case["binary"], exe, linux[key], windows, case.get("ignore_files", []))
        report[key] = {"outcome": outcome, "detail": detail, "windows": windows if outcome != "matches Linux" else {}}
    stop_bus()
    Path(sys.argv[3]).write_text(json.dumps(report, indent=1), encoding="utf-8")
    counts: dict[str, int] = {}
    for entry in report.values():
        counts[entry["outcome"]] = counts.get(entry["outcome"], 0) + 1
    print(json.dumps(counts))


if __name__ == "__main__":
    main()
