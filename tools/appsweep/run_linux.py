"""
File: tools/appsweep/run_linux.py
Purpose: The Linux half of the application sweep: stage each program with its shared libraries, run every case and record what Linux does
Author: Akilesh
Date: 2026-12-01

Usage (inside the Ubuntu distribution): python3 run_linux.py CASES_JSON OUT_DIR
Writes OUT_DIR/stage/bin, OUT_DIR/stage/libs and OUT_DIR/linux_results.json.
"""

import base64
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile

SHIM_PROVIDED = {"libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0", "librt.so.1"}
TIMEOUT_SECONDS = 30
FIXED_MTIME = 1700000000
DATA_DIRECTORIES = ["share/gnuplot", "lib/gnuplot", "share/tcltk", "share/fish", "share/cmake-3.28", "lib/ruby", "lib/x86_64-linux-gnu/ruby",
                    "share/rubygems-integration", "share/terminfo", "share/xml", "share/sgml", "share/ghostscript", "share/poppler", "share/units", "share/figlet", "share/misc", "share/file", "share/perl", "share/perl5", "share/git-core", "lib/x86_64-linux-gnu/perl",
                    "lib/x86_64-linux-gnu/perl-base", "lib/x86_64-linux-gnu/graphviz", "share/graphviz", "share/ImageMagick-6", "lib/git-core", "share/zoneinfo"]
# under /usr: data the staged programs read at run time
ROOT_DIRECTORIES = ["lib/terminfo", "etc/terminfo", "etc/fish", "etc/gnuplot"]  # under /: the overlay also covers /lib and /etc
DATA_FILES = [("/usr/lib/file/magic.mgc", "usr/share/misc/magic.mgc"), ("/usr/lib/file/magic.mgc", "usr/lib/file/magic.mgc")]
# Programs that dlopen plugins: staged under OUT_DIR/stage/plugins/<program>, named as the program opens them, with the libraries they need.
# Graphviz: the core renderers, the dot and neato layouts and the pango text renderer (the config file lists it, so Linux loads it too).
PLUGINS = {"dot": ("/usr/lib/x86_64-linux-gnu/graphviz", ["libgvplugin_core.so.6", "libgvplugin_dot_layout.so.6", "libgvplugin_neato_layout.so.6", "libgvplugin_pango.so.6"])}
ENVIRONMENT = {"PATH": "/usr/bin:/bin", "LC_ALL": "C.UTF-8", "TERM": "dumb", "TZ": "UTC"}


def libraries(path: str) -> list[str]:
    result = subprocess.run(["ldd", path], capture_output=True, text=True)
    return [parts[-2] for parts in (line.split() for line in result.stdout.splitlines()) if "=>" in parts and parts[-2].startswith("/")]


def stage(binary: str, out_dir: str) -> str | None:
    path = binary if os.path.isabs(binary) and os.access(binary, os.X_OK) else shutil.which(binary, path="/usr/bin")
    if path is None:
        return None
    shutil.copy(path, f"{out_dir}/stage/bin/{os.path.basename(binary)}")
    for library in libraries(path):
        base = os.path.basename(library)
        destination = f"{out_dir}/stage/libs/{base}"
        if base not in SHIM_PROVIDED and not base.startswith("ld-linux") and not os.path.exists(destination):
            shutil.copy(os.path.realpath(library), destination)
    return path


def stage_plugins(binary: str, out_dir: str) -> None:
    """Copies the program's plugins (see PLUGINS) and the libraries they need next to the other staged libraries."""
    if binary not in PLUGINS:
        return
    source, names = PLUGINS[binary]
    destination = f"{out_dir}/stage/plugins/{binary}"
    os.makedirs(destination, exist_ok=True)
    for name in names:
        real = os.path.realpath(f"{source}/{name}")
        shutil.copy(real, f"{destination}/{name}")
        for library in libraries(real):
            base = os.path.basename(library)
            target = f"{out_dir}/stage/libs/{base}"
            if base not in SHIM_PROVIDED and not base.startswith("ld-linux") and not os.path.exists(target):
                shutil.copy(os.path.realpath(library), target)


def stage_data(out_dir: str) -> None:
    """Copies the programs' data directories into OUT_DIR/appdir/usr, which the shim uses as the system root (APPDIR)."""
    for name in DATA_DIRECTORIES:
        source = f"/usr/{name}"
        if os.path.isdir(source):
            shutil.copytree(source, f"{out_dir}/appdir/usr/{name}", symlinks=False, dirs_exist_ok=True, ignore_dangling_symlinks=True)
    for name in ROOT_DIRECTORIES:
        if os.path.isdir(f"/{name}"):
            shutil.copytree(f"/{name}", f"{out_dir}/appdir/{name}", symlinks=False, dirs_exist_ok=True, ignore_dangling_symlinks=True)
    for source, relative in DATA_FILES:
        if os.path.exists(source):
            os.makedirs(os.path.dirname(f"{out_dir}/appdir/{relative}"), exist_ok=True)
            shutil.copy(source, f"{out_dir}/appdir/{relative}")


def write_files(directory: str, files: dict[str, str], binary: dict[str, str] | None = None) -> None:
    """Creates the files with a fixed modification time (and the directories above them) so archives are the same on both systems."""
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
    """Relative path to the SHA-256 of every file below the directory."""
    found = {}
    for folder, _, names in os.walk(directory):
        for name in names:
            full = os.path.join(folder, name)
            found[os.path.relpath(full, directory).replace(os.sep, "/")] = hashlib.sha256(open(full, "rb").read()).hexdigest()
    return found


def run_case(case: dict, path: str) -> dict:
    with tempfile.TemporaryDirectory(prefix="sweep-") as directory:
        write_files(directory, case["files"], case.get("files_b64"))
        args = [path] + [a.replace("{file_url}", "file://" + directory).replace("{cwd}", directory) for a in case["args"]]
        try:
            result = subprocess.run(args, input=case["stdin"].encode(), capture_output=True, timeout=TIMEOUT_SECONDS, cwd=directory,
                                    env={**ENVIRONMENT, "HOME": directory})
        except subprocess.TimeoutExpired:
            return {"rc": "timeout", "stdout": "", "stderr": "", "files": {}}
        return {"rc": result.returncode, "stdout": result.stdout.decode("utf-8", "replace"), "stderr": result.stderr.decode("utf-8", "replace"),
                "files": snapshot(directory)}


def main() -> None:
    cases = json.load(open(sys.argv[1], encoding="utf-8"))
    out_dir = sys.argv[2]
    os.makedirs(f"{out_dir}/stage/bin", exist_ok=True)
    os.makedirs(f"{out_dir}/stage/libs", exist_ok=True)
    stage_data(out_dir)
    paths = {binary: stage(binary, out_dir) for binary in sorted({c["binary"] for c in cases})}
    for binary, path in paths.items():
        if path:
            stage_plugins(binary, out_dir)
    results = {}
    for case in cases:
        path = paths[case["binary"]]
        results[f"{case['app']}/{case['id']}"] = run_case(case, path) if path else {"rc": "missing", "stdout": "", "stderr": "", "files": {}}
    json.dump(results, open(f"{out_dir}/linux_results.json", "w"))
    print(f"staged {sum(1 for p in paths.values() if p)} programs, recorded {len(results)} Linux results")


if __name__ == "__main__":
    main()
