# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Compares what RBASIC's suite showed on DOS64, compiled, with the output QBasic 1.1 gave. For each NAME.BAS of the
# suite, a variant's directory holds NAME.CMP, what RBASIC /EXE said; NAME.SCR, the screen the program left; NAME.ERR,
# its run-time error. They become the output the unit tests compare: the screen's rows without the blanks at their ends
# or the empty rows after them, then "ERROR: message" and "AT: statement" for an error, the statement found in the
# program from the line RBASIC or the program named.
#
# Usage: check.py <programs directory> <directory with EXE and EXED>

import re
import sys
from pathlib import Path

ONLY_WITH_D = ("Overflow", "Subscript out of range", "Out of stack space")
WHERE = re.compile(r"^(.*) in line (\d+) of (?:(\S+) in )?(\S+)$")
# Lines that tell of the machine rather than of RBASIC: the mouse driver's reset gives the mouse's buttons, 2 on the
# machine QBasic was measured on, 3 for a mouse of three or more, as the VM's PS/2 mouse is.
MACHINE = {("HWCALL", "RESET-1  2"): ("RESET-1  3",)}

def trim(text):
    lines = [line.rstrip(" \r") for line in text.replace("\r\n", "\n").split("\n")]
    while lines and not lines[-1]:
        lines.pop()
    return "\n".join(lines)

def read(path):
    return path.read_text(encoding="cp437", errors="replace") if path.exists() else ""

def proc_lines(source, proc):
    """The lines of the program's main module, or of its SUB or FUNCTION proc, as QBasic numbers them."""
    main, procs, current = [], {}, None
    for line in source.replace("\r\n", "\n").split("\n"):
        word = line.strip().split(" ", 2)
        if current is None and len(word) > 1 and word[0].upper() in ("SUB", "FUNCTION"):
            current = word[1].split("(")[0].upper()
            procs[current] = []
        (procs[current] if current else main).append(line)
        if current and re.match(r"^\s*END\s+(SUB|FUNCTION)\b", line, re.I):
            current = None
    return procs.get(proc.upper(), []) if proc else main

def where(source, text):
    """ERROR and AT lines for RBASIC's "message in line n of [proc in] file", or None when text is not one."""
    first = text.split("\n")[0]
    m = WHERE.match(first)
    if not m:
        return None
    lines = proc_lines(source, m.group(3))
    n = int(m.group(2))
    statement = lines[n - 1].strip() if 0 < n <= len(lines) else "?"
    return m.group(1), statement

def same_statement(a, b):
    # QBasic lists "CLEAR : PRINT" where the source has "CLEAR: PRINT": blanks do not count
    def norm(s):
        return re.sub(r"\s+", "", s).upper()

    return norm(a) == norm(b) or norm(a) in norm(b)

def compare(name, expected, got):
    """Expected and got as the unit tests see them; the AT line matches when the statement is in the line found."""
    e_lines, g_lines = expected.split("\n"), got.split("\n")
    if len(e_lines) != len(g_lines):
        return False
    for e, g in zip(e_lines, g_lines):
        if e == g or g in MACHINE.get((name, e), ()):
            continue
        if e.startswith("AT: ") and g.startswith("AT: ") and same_statement(e[4:], g[4:]):
            continue
        return False
    return True

def output(directory, name, source):
    cmp_text = trim(read(directory / f"{name}.CMP"))
    if cmp_text and not cmp_text.endswith("made."):
        found = where(source, cmp_text)
        if not found:
            return "COMPILE: " + cmp_text
        listed = cmp_text.split("\n")[1].strip() if "\n" in cmp_text else found[1]
        return f"ERROR: {found[0]}\nAT: {listed}"
    if not (directory / f"{name}.SCR").exists():
        return "(not run)"
    out = trim(read(directory / f"{name}.SCR"))
    # The runtime starts its message on a line of its own when the program's last PRINT left the cursor in a line
    err = trim(read(directory / f"{name}.ERR")).lstrip("\n")
    if err:
        found = where(source, err)
        tail = f"ERROR: {found[0]}\nAT: {found[1]}" if found else "RUN: " + err
        out = (out + "\n" if out else "") + tail
    return out

def main():
    programs, results = Path(sys.argv[1]), Path(sys.argv[2])
    failed = 0
    names = sorted(p.stem for p in programs.glob("*.BAS"))
    for variant, checks in (("EXE", False), ("EXED", True)):
        for name in names:
            expected = trim(read(programs / f"{name}.OUT"))
            if not checks and any(only in expected for only in ONLY_WITH_D):
                print(f"SKIP {variant} {name} (needs /D)")
                continue
            source = read(programs / f"{name}.BAS")
            if 'CHAIN "' in source or 'RUN "' in source:
                # Only the interpreter loads another program, as comp_programs.cpp skips them
                print(f"SKIP {variant} {name} (loads another program)")
                continue
            got = output(results / variant, name, source)
            if compare(name, expected, got):
                print(f"PASS {variant} {name}")
            else:
                failed += 1
                print(f"FAIL {variant} {name}")
                print("  expected:\n    " + expected.replace("\n", "\n    "))
                print("  got:\n    " + got.replace("\n", "\n    "))
    print(f"{failed} failed")
    return 1 if failed else 0

if __name__ == "__main__":
    sys.exit(main())