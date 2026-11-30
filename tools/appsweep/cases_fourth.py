"""
File: tools/appsweep/cases_fourth.py
Purpose: The fourth set of sweep cases: interpreters (ruby, php, tcl, lua 5.3), more shells, cmake, gnuplot, bsdtar, uuid and sharutils tools,
         moreutils, terminal-capability queries, and network utilities that do not need a network
Author: Akilesh
Date: 2026-11-29
"""

import base64
import io
import tarfile

from cases import SAMPLE_TEXT, case

FIXED_MTIME = 1700000000
CMAKE_SCRIPT = "set(X 6)\nmath(EXPR Y \"${X}*7\")\nmessage(\"answer ${Y}\")\nstring(TOUPPER \"abc\" U)\nmessage(\"${U}\")\nlist(APPEND L a b c)\nlist(LENGTH L N)\nmessage(\"${N}\")\n"
GNUPLOT = "set terminal dumb size 50,12\nset samples 25\nset xrange [0:6.28]\nplot sin(x) notitle\n"
RUBY = "puts (1..5).map { |i| i * i }.sum\nputs 'Hello'.upcase.reverse\nputs [3, 1, 2].sort.inspect\nputs format('%05.1f|%-4s|', 3.14159, 'ab')\n"
TCL = "puts [expr {6*7}]\nset l {c a b}\nputs [lsort $l]\nputs [string toupper hello]\n"


def archive_b64() -> str:
    """A small tar archive with fixed owners and times, so both systems read the same bytes."""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w", format=tarfile.USTAR_FORMAT) as archive:
        for name, text in (("d/a.txt", "alpha\n"), ("d/b.txt", "beta beta\n")):
            data = text.encode()
            info = tarfile.TarInfo(name)
            info.size, info.mtime, info.uid, info.gid, info.mode = len(data), FIXED_MTIME, 0, 0, 0o644
            archive.addfile(info, io.BytesIO(data))
    return base64.b64encode(buffer.getvalue()).decode()


def interpreters() -> list[dict]:
    return [
        case("ruby", "arithmetic", ["s.rb"], files={"s.rb": RUBY}),
        case("ruby", "version", ["--version"]),
        case("php", "arithmetic", ["-n", "-r", "echo array_sum(range(1, 10)), PHP_EOL, md5('abc'), PHP_EOL, strrev('crossport'), PHP_EOL;"]),
        case("tclsh", "script", [], TCL),
        case("lua5.3", "arithmetic", ["-e", "print(10 // 3, 2^10, math.max(3, 9), ('x'):rep(3))"]),
        case("ksh", "arithmetic", ["-c", "echo $((6*7)); x=3; print $((x**2))"], binary="ksh"),
        case("tcsh", "echo", ["-f", "-c", "echo hello; @ n = 6 * 7; echo $n"]),
        case("fish", "math", ["-c", "echo (math 6 x 7); set -l l c a b; echo (printf '%s\\n' $l | sort | string join ,)"]),
    ]


def build_and_numeric() -> list[dict]:
    return [
        case("cmake", "version", ["--version"]),
        case("cmake", "script", ["-P", "s.cmake"], files={"s.cmake": CMAKE_SCRIPT}),
        case("gnuplot", "ascii-plot", ["plot.gp"], files={"plot.gp": GNUPLOT}),
        case("gnuplot", "arithmetic", ["-e", "print sqrt(2), exp(1), 7 % 3, sin(pi/6)"]),
    ]


def archives_and_ids() -> list[dict]:
    files = {"in.tar": archive_b64()}
    return [
        case("bsdtar", "list", ["-tf", "in.tar"], files_b64=files),
        case("bsdtar", "extract-to-stdout", ["-xOf", "in.tar", "d/b.txt"], files_b64=files),
        case("bsdtar", "extract", ["-xf", "in.tar"], files_b64=files),
        case("uuidgen", "name-based-sha1", ["-s", "-n", "@dns", "-N", "crossport.example"]),
        case("uuidgen", "name-based-md5", ["-m", "-n", "@url", "-N", "http://example.com/a"]),
        case("uuencode", "encode", ["out.txt"], SAMPLE_TEXT),
        case("rdfind", "duplicates", ["-dryrun", "true", "d"], files={"d/a.txt": "same\n", "d/b.txt": "same\n", "d/c.txt": "different\n"},
             ignore_files=["results.txt"]),
    ]


def moreutils_and_terminal() -> list[dict]:
    files = {"a.txt": "a\nb\nc\n", "b.txt": "b\nc\nd\n", "data.txt": SAMPLE_TEXT}
    return [
        case("sponge", "write", ["out.txt"], SAMPLE_TEXT),
        case("combine", "and", ["a.txt", "and", "b.txt"], files=files),
        case("combine", "not", ["a.txt", "not", "b.txt"], files=files),
        case("isutf8", "check", ["data.txt"], files=files),
        case("ifne", "pipe", ["cat"], SAMPLE_TEXT),
        case("tput", "colors", ["-T", "xterm-256color", "colors"]),
        case("tput", "cursor-escape", ["-T", "xterm", "setaf", "2"]),
        case("tput", "columns", ["-T", "vt100", "cols"]),
        case("infocmp", "names", ["-n", "vt100"]),
    ]


def network_utilities() -> list[dict]:
    return [
        case("nmap", "version", ["--version"]),
        case("dig", "version", ["-v"]),
        case("whois", "version", ["--version"]),
    ]


def fourth_cases() -> list[dict]:
    return interpreters() + build_and_numeric() + archives_and_ids() + moreutils_and_terminal() + network_utilities()
