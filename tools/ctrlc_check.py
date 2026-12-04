"""
File: tools/ctrlc_check.py
Purpose: Presses Ctrl-C for a translated program in a console of its own and checks what the program did
Author: Akilesh
Date: 2026-12-04

Usage: python tools/ctrlc_check.py BUNDLE_EXE [MODE ...]
Runs the corpus case ctrl_c in each of its modes (handler, ignore, default, read). A console control event needs a console, which the
corpus runner does not have, so this check starts the program with its own console, attaches to it, and sends CTRL_C_EVENT.
Windows only; exits 0 when every mode behaved as it does on Linux.
"""

import ctypes
import subprocess
import sys
import tempfile
import time
from pathlib import Path

CREATE_NEW_CONSOLE = 0x00000010
CTRL_C_EVENT = 0
READY_TIMEOUT = 20
EXIT_TIMEOUT = 15
KILLED_BY_SIGINT = 130
POLL_SECONDS = 0.05
SETTLE_SECONDS = 0.3
BLOCKED_SECONDS = 0.7  # after "ready" the program needs a moment to reach its blocking call; a signal before that is not an interrupt
EXPECTED = {
    "handler": (0, "handler ran and sleep was interrupted"),
    "ignore": (None, None),
    "default": (KILLED_BY_SIGINT, None),
    "read": (0, "read interrupted by SIGINT"),
}


def send_ctrl_c(pid: int) -> None:
    """Attaches to the program's console, sends Ctrl-C to everything on it (this process ignores it) and detaches."""
    kernel = ctypes.windll.kernel32
    kernel.FreeConsole()
    if not kernel.AttachConsole(pid):
        raise OSError(f"AttachConsole failed: {ctypes.GetLastError()}")
    kernel.SetConsoleCtrlHandler(None, True)
    sent = kernel.GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0)
    time.sleep(SETTLE_SECONDS)
    kernel.FreeConsole()
    kernel.SetConsoleCtrlHandler(None, False)
    if not sent:
        raise OSError(f"GenerateConsoleCtrlEvent failed: {ctypes.GetLastError()}")


def wait_for(path: Path, text: str, timeout: float) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if text in path.read_text(errors="replace"):
            return True
        time.sleep(POLL_SECONDS)
    return False


def run_mode(exe: str, mode: str) -> tuple[int | None, str]:
    """Returns the exit code (None when the program had to be killed) and everything it printed."""
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as directory:
        out = Path(directory) / "out.txt"
        with open(out, "w") as sink:
            process = subprocess.Popen([exe, mode], stdin=subprocess.PIPE, stdout=sink, stderr=subprocess.STDOUT,
                                       creationflags=CREATE_NEW_CONSOLE)
            try:
                if not wait_for(out, "ready", READY_TIMEOUT):
                    return None, "never printed ready"
                time.sleep(BLOCKED_SECONDS)
                send_ctrl_c(process.pid)
                code = process.wait(timeout=EXIT_TIMEOUT)
            except subprocess.TimeoutExpired:
                process.kill()
                code = None
        subprocess.run(["taskkill", "/F", "/IM", "crossport-bus.exe"], capture_output=True)  # the session bus the program started holds the output file
        return code, out.read_text(errors="replace")


def check(mode: str, code: int | None, text: str) -> bool:
    want_code, want_text = EXPECTED[mode]
    if mode == "ignore":
        return code == 0 and "ignored it" in text
    return code == want_code and (want_text is None or want_text in text)


def main() -> int:
    # A caller may have turned Ctrl-C off for itself, and that setting is inherited by every child: turn it back on before starting any.
    ctypes.windll.kernel32.SetConsoleCtrlHandler(None, False)
    exe = sys.argv[1]
    failures = 0
    for mode in sys.argv[2:] or EXPECTED:
        code, text = run_mode(exe, mode)
        ok = check(mode, code, text)
        failures += not ok
        print(f"{mode}: {'ok' if ok else 'FAILED'} (exit {code}, output {text.strip()!r})")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
