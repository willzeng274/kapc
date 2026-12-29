#!/usr/bin/env python3
"""Finds the lines of code for a crash on Windows, from the file that someone saved.

    tools/where.py "kapc log 2026-12-28 18.20.txt" build/publish-windows/bin/kapc.exe

The program has to be from the same commit, and with its symbols, as it is in the build folder.
"""

import pathlib
import re
import subprocess
import sys


def main() -> None:
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    log, program = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    dump = subprocess.run(["llvm-objdump", "-p", program], capture_output=True, text=True, check=True)
    base = int(re.search(r"ImageBase\s+([0-9a-f]+)", dump.stdout)[1], 16)
    for line in log.read_text(errors="replace").splitlines():
        if found := re.fullmatch(r"(\S+)\+0x([0-9a-f]+)", line.strip()):
            place = ""
            if found[1].lower() == program.name.lower():
                address = hex(base + int(found[2], 16))
                place = subprocess.run(
                    ["llvm-symbolizer", "--obj", str(program), "--pretty-print", address],
                    capture_output=True, text=True, check=True,
                ).stdout.strip()
            print(line.strip(), place)


if __name__ == "__main__":
    main()
