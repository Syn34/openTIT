#!/usr/bin/env python3
"""Turns the program offsets of a crash in opentit.log into function names and source lines.

    resolve_crash.py opentit.log [--symbols FOLDER_OR_EXE]

The symbols are those of the very build that wrote the log: the program before it was stripped
(sly4.exe) and, for machines without binutils, a sorted name list (sly4.map, made with
"nm -nC"). FOLDER may hold one folder per commit; the log's first line says which one it is.
"""
import argparse
import bisect
import os
import re
import shutil
import subprocess
import sys

IMAGE_BASE = 0x140000000
FRAME = re.compile(r"(at|from|called from offset|at program offset) (?:(?:opentit|sly4)(?:\.exe)?\+0x)?([0-9A-Fa-f]+)\s*$")


def find_symbols(folder, commit):
    if os.path.isfile(folder):
        return folder, os.path.splitext(folder)[0] + ".map"
    for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if commit and (name.startswith(commit) or commit.startswith(name)):
            folder = os.path.join(folder, name)
            break
    for program in ("sly4", "opentit"):   # builds before December 24, 2026 had the second name
        exe, names = (os.path.join(folder, program + end) for end in (".exe", ".map"))
        if os.path.exists(exe) or os.path.exists(names):
            return exe, names
    sys.exit(f"no sly4.exe or sly4.map for build {commit or '?'} in {folder}")


def read_map(path):
    symbols = []
    with open(path, errors="replace") as lines:
        for line in lines:
            parts = line.rstrip("\n").split(" ", 2)
            if len(parts) == 3 and parts[0] and parts[1] in "tTwW":
                symbols.append((int(parts[0], 16), parts[2]))
    return symbols


def by_name(names):
    symbols = read_map(names) if os.path.exists(names) else []
    starts = [s[0] for s in symbols]

    def find(address):
        i = bisect.bisect_right(starts, address) - 1
        return [f"{symbols[i][1]} + 0x{address - symbols[i][0]:x}"] if i >= 0 else ["??"]
    return find


def resolver(exe, names):
    from_map = by_name(names)
    tool = shutil.which("x86_64-w64-mingw32-addr2line") or shutil.which("addr2line")
    if tool and os.path.exists(exe):
        def with_tool(address):
            out = subprocess.run([tool, "-e", exe, "-f", "-C", "-i", hex(address)], capture_output=True, text=True)
            lines = out.stdout.split("\n")
            calls = [f"{lines[i]}  {lines[i + 1].replace('??:0', '').replace('??:?', '')}".rstrip()
                     for i in range(0, len(lines) - 1, 2)]
            # Builds without line information only have the names.
            return calls if calls and not calls[0].startswith("??") else from_map(address)
        return with_tool
    return from_map


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--symbols", default="/tmp/win/symbols")
    parser.add_argument("--commit", help="for logs that do not name their build")
    args = parser.parse_args()
    with open(args.log, errors="replace") as file:
        lines = file.read().splitlines()
    match = re.match(r"openTIT ([0-9a-f]{7,40})", lines[0]) if lines else None
    resolve = resolver(*find_symbols(args.symbols, args.commit or (match.group(1) if match else None)))
    inside = False
    for line in lines:
        if "CRASH" in line or "STANDSTILL" in line:
            inside = True
        if not inside:
            continue
        print(line)
        frame = FRAME.search(line)
        if frame and int(frame.group(2), 16) < 0x40000000:
            # A call returns to the instruction after it.
            innermost = frame.group(1) in ("at", "at program offset")
            for call in resolve(IMAGE_BASE + int(frame.group(2), 16) - (0 if innermost else 1)):
                print("            " + call)


if __name__ == "__main__":
    main()
