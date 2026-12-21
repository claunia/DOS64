#!/usr/bin/env python3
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
# Makes dos64/syscalls.inc, NASM's view of <dos64/syscalls.h> and <ioctl.h> for programs written in assembly (D265,
# D302): their constants, function-like macros and enumerations, and their structures as NASM's struc names them, a
# name_size and a name.member for each member, nested members as name.member.member. All are %define, not equ, which
# would put each in every program's symbol table. The structures' offsets and sizes are those clang lays out for
# DOS64's target, from its record layout dump, so that they are the C programs' own.

import argparse
import re
import subprocess
import sys

HEADER_NOTE = """; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
;
; This file is part of DOS64.
; Copyright (c) 2026 Natalia Portillo.
;
; Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
; <https://llvm.org/LICENSE.txt> for the license and its exceptions.
;
; DOS64's system calls for NASM, made from <dos64/syscalls.h> and <ioctl.h> by tools/sdk/mkinc.py when the SDK is
; built (D265, D302): do not change it. Include it through dos64.inc, which adds the macros that make the calls.
"""

CAST = re.compile(r"\(\s*(?:const\s+)?(?:u?int(?:8|16|32|64)_t|unsigned|int|long|char|size_t)\s*\)")
SUFFIX = re.compile(r"\b(0[xX][0-9A-Fa-f]+|\d+)(?:[uU]?[lL]{0,2}|[lL]{1,2}[uU])\b")
LIMITS = {"UINT8_MAX": "0xFF", "UINT16_MAX": "0xFFFF", "UINT32_MAX": "0xFFFFFFFF", "UINT64_MAX": "0xFFFFFFFFFFFFFFFF",
          "INT32_MAX": "0x7FFFFFFF", "INT64_MAX": "0x7FFFFFFFFFFFFFFF"}
EXPRESSION = re.compile(r"^[A-Za-z0-9_\s()<>|&~^+\-*/%,]*$")

def logical_lines(text):
    """The header's lines with comments removed and continued lines joined."""
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text.replace("\\\n", " ").split("\n")

def translate(value):
    """A C constant expression as NASM's, or None when it is not one NASM can take."""
    value = CAST.sub("", value)
    value = SUFFIX.sub(lambda m: m.group(1), value)

    for name, number in LIMITS.items():
        value = re.sub(r"\b" + name + r"\b", number, value)

    value = value.strip()
    return value if value and EXPRESSION.match(value) else None

def value_of(nasm):
    """A value as %define gives it: in parentheses unless it is one number or name, as it is put in as text."""
    return nasm if re.fullmatch(r"\w+", nasm) else f"({nasm})"

def defines(lines):
    out = []

    for line in lines:
        m = re.match(r"\s*#\s*define\s+([A-Za-z_]\w*)(\([^)]*\))?\s*(.*)$", line)

        if not m or m.group(1).endswith("_H"):
            continue

        name, parameters, value = m.group(1), m.group(2), m.group(3).strip()

        if not value:
            continue

        if re.fullmatch(r'"[^"]*"', value):
            out.append(f"%define {name} {value}")
            continue

        nasm = translate(value)

        if nasm is None:
            out.append(f"; {name} is not given: {value}")
        elif parameters:
            out.append(f"%define {name}{parameters.replace(' ', '')} ({nasm})")
        else:
            out.append(f"%define {name} {value_of(nasm)}")

    return out

def enumerations(text):
    out = []
    body_text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)

    for body, name in re.findall(r"typedef\s+enum\s*\{([^}]*)\}\s*(\w+)\s*;", body_text):
        out.append(f"; enum {name}")
        value = -1

        for item in body.split(","):
            item = item.strip()

            if not item:
                continue

            m = re.fullmatch(r"(\w+)\s*(?:=\s*(.+))?", item)

            if not m:
                continue

            if m.group(2):
                value = int(translate(m.group(2)), 0)
            else:
                value += 1

            out.append(f"%define {m.group(1)} {value}")

    return out

def typedef_names(text):
    """The typedef name of each structure that starts at a line of the header."""
    names = {}
    lines = text.split("\n")

    for number, line in enumerate(lines, 1):
        if not re.search(r"\btypedef\s+(struct|union)\b", line):
            continue

        depth, seen = 0, False

        for later in lines[number - 1:]:
            code = re.sub(r"//.*", "", later)
            depth += code.count("{") - code.count("}")
            seen = seen or "{" in code

            if seen and depth == 0:
                m = re.search(r"\}\s*(\w+)\s*;", code)

                if m:
                    names[number] = m.group(1)

                break

    return names

def layouts(clang, header_dir, header):
    """Clang's record layouts of the header's structures, for DOS64's target."""
    source = f'#include "{header}"\n'
    command = [clang, "--target=x86_64-pc-dos64", "-x", "c++", "-std=c++17", "-ffreestanding", "-nostdlibinc",
               "-I", header_dir, "-fsyntax-only", "-Xclang", "-fdump-record-layouts-complete", "-"]
    result = subprocess.run(command, input=source, capture_output=True, text=True)

    if result.returncode != 0:
        sys.exit(f"mkinc: clang failed:\n{result.stderr}")

    return result.stdout.split("*** Dumping AST Record Layout")

ROW = re.compile(r"^\s*(\d+)(?::\d+-\d+)?\s*\|( *)(.*)$")
SIZE = re.compile(r"\[sizeof=(\d+)")

def structures(dump_parts, names, header):
    out = []
    done = set()

    for part in dump_parts:
        rows = part.strip("\n").split("\n")

        if not rows or not rows[0].strip():
            continue

        first = ROW.match(rows[0])

        if not first:
            continue

        m = re.search(re.escape(header) + r":(\d+):\d+\)$", first.group(3))
        name = names.get(int(m.group(1))) if m and "::" not in first.group(3) else None

        if not name or name in done:
            continue

        done.add(name)
        size = SIZE.search(part)
        out.append("")
        out.append(f"; struct {name}")
        out.append(f"%define {name}_size {size.group(1)}")

        path = []

        for row in rows[1:]:
            r = ROW.match(row)

            if not r:
                continue

            depth = (len(r.group(2)) - 1) // 2
            member = r.group(3).split()[-1]
            path = path[:depth - 1] + [member]
            out.append(f"%define {name}.{'.'.join(path)} {r.group(1)}")

    return out

def main():
    parser = argparse.ArgumentParser(description="Makes dos64/syscalls.inc from dos64/syscalls.h and <ioctl.h>.")
    parser.add_argument("--header", required=True, action="append",
                        help="kernel/include/dos64/syscalls.h, then kernel/include/ioctl.h (D302); each in an include "
                             "directory, which its name is relative to")
    parser.add_argument("--clang", required=True, help="the SDK's clang, which knows DOS64's target")
    parser.add_argument("--output", required=True)
    arguments = parser.parse_args()
    out = [HEADER_NOTE.rstrip("\n"), "", "%ifndef DOS64_SYSCALLS_INC", "%define DOS64_SYSCALLS_INC"]

    for header in arguments.header:
        with open(header, encoding="utf-8") as f:
            text = f.read()

        header_dir, name = header.rsplit("/include/", 1)
        header_dir += "/include"
        out += ["", f"; <{name}>", ""]
        out += defines(logical_lines(text))
        out += [""] + enumerations(text)
        out += structures(layouts(arguments.clang, header_dir, name), typedef_names(text), name)

    out += ["", "%endif"]

    with open(arguments.output, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))

if __name__ == "__main__":
    main()