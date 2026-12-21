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
# Makes apps/configure/vdmtable.c, CONFIGURE's table of the VDM's settings, from what VDM /SETTINGS lists (D263):
# each setting with its help, and each of its choices with its own, cut from the setting's "Possible values:" list.
# Run it again, with a new listing from DOS64, when DOSBox Staging is updated:
#
#   VDM /SETTINGS C:\VDMSET.TXT                       (in DOS64)
#   cp VDMSET.TXT tools/vdm/settings.txt
#   tools/vdm/gen_settings.py tools/vdm/settings.txt apps/configure/vdmtable.c
#
# The listing is kept in tools/vdm/settings.txt: with --check, which the unit tests run, the script writes nothing and
# fails when the table is not what it makes of the listing, as when one of the two was changed without the other.

import difflib
import io
import re
import sys

HEADER = """// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file vdmtable.c
 * @brief The VDM's settings, for CONFIGURE: made by tools/vdm/gen_settings.py from VDM /SETTINGS (D263); do not edit.
 *
 * The help texts are DOSBox Staging's (GPL-2.0-or-later), as its settings register them.
 */

#include "vdmtable.h"

// clang-format off: the tables are laid out by the generator.

"""

def c_string(text, indent=8):
    """@p text as C string literals, adjacent, each of a line of @p text or of at most 90 characters."""
    escaped = text.replace("\\", "\\\\").replace('"', '\\"')
    pieces = []

    for line in escaped.split("\n"):
        while len(line) > 90:
            cut = line.rfind(" ", 0, 90)
            cut = cut if cut > 0 else 90
            pieces.append(line[: cut + 1])
            line = line[cut + 1 :]

        pieces.append(line + "\\n")

    pieces[-1] = pieces[-1][:-2]
    pieces = [p for p in pieces if p] or [""]
    return ("\n" + " " * indent).join('"' + p + '"' for p in pieces)

OPTION = re.compile(r"^(\s{1,8})([^\s:]+(?:,\s*[^\s:]+)*):\s+(\S.*)$")

def split_help(help_text, values):
    """The setting's own help, and each choice's, from its "Possible values:" list."""
    lines = help_text.split("\n")
    choices = {}
    own = []
    known = {v.lower() for v in values}
    i = 0

    while i < len(lines):
        m = OPTION.match(lines[i])

        # A line may name several values, as none/off or "none, off": each gets its text.
        names = [n for n in re.split(r"[/,]\s*", m.group(2)) if n] if m else []

        if m and (any(n.lower() in known for n in names) or (m.group(2).startswith("<") and m.group(2).endswith(">"))):
            indent = len(m.group(1))
            text = [m.group(3).strip()]
            i += 1

            # Its continuation: lines indented past the option's own, up to a blank line or the next option.
            while i < len(lines) and lines[i].strip() and len(lines[i]) - len(lines[i].lstrip()) > indent:
                if OPTION.match(lines[i]) and len(lines[i]) - len(lines[i].lstrip()) == indent:
                    break

                text.append(lines[i].strip())
                i += 1

            for n in names:
                choices[n.lower()] = re.sub(r" {2,}", " ", " ".join(text))

            continue

        if lines[i].strip() != "Possible values:":
            own.append(lines[i])

        i += 1

    # "Possible values:" ending a sentence goes too, once its list has gone.
    if choices:
        own = [re.sub(r"\s*Possible values:\s*$", "", line) for line in own]

    # Blank lines the list leaves behind, more than one in a row or at the end, go.
    text = "\n".join(own)
    text = re.sub(r"\n{3,}", "\n\n", text).strip("\n")
    return text, choices

def read_overrides(path):
    """The explanations written by hand, tools/vdm/choices.txt: (section, setting) to {value or *: text}."""
    overrides = {}

    with open(path, encoding="utf-8") as lines:
        for line in lines:
            line = line.rstrip("\n")

            if not line or line.startswith("#") or "\t" not in line:
                continue

            key, text = line.split("\t", 1)
            section, name, value = key.split()
            overrides.setdefault((section, name), {})[value.lower()] = text

    return overrides

def main():
    arguments = sys.argv[1:]
    check = arguments[:1] == ["--check"]

    if check:
        arguments = arguments[1:]

    if len(arguments) != 2:
        sys.exit("usage: gen_settings.py [--check] listing output.c")

    overrides = read_overrides(__file__.rsplit("/", 1)[0] + "/choices.txt")

    section = ""
    settings = []

    with open(arguments[0], encoding="ascii", errors="replace") as listing:
        for line in listing:
            line = line.rstrip("\r\n")

            if line.startswith("["):
                section = line.strip("[]")
                continue

            fields = line.split("\t")

            if len(fields) != 5:
                continue

            name, kind, default, values, help_text = fields
            help_text = help_text.replace("\\\\", "\0").replace("\\n", "\n").replace("\0", "\\")
            values = [v for v in values.split("|") if v] if values else []
            own, choices = split_help(help_text, values)

            # "See 'serial1'": the choices of the setting it names.
            seen = re.match(r"See '(\w+)'", own)

            if seen:
                for other in settings:
                    if other[1] == seen.group(1):
                        own = other[4]

                        for value, text in other[6].items():
                            choices.setdefault(value, text)

            for value in values:
                written = overrides.get((section, name), {})
                text = written.get(value.lower()) or ("" if choices.get(value.lower()) else written.get("*", ""))

                if text:
                    choices[value.lower()] = text.replace("%s", value)

            # A <placeholder>, as <version>, explains the values nothing else does.
            for placeholder in [k for k in choices if k.startswith("<")]:
                for value in values:
                    choices.setdefault(value.lower(), choices[placeholder])

            settings.append((section, name, kind, default, own, values, choices))

    out = io.StringIO()

    out.write(HEADER)

    for index, (section, name, kind, default, own, values, choices) in enumerate(settings):
        if not values:
            continue

        out.write(f"static const vdm_choice choices{index}[] = {{\n")

        for value in values:
            out.write(f"    {{{c_string(value)},\n     {c_string(choices.get(value.lower(), ''), 5)}}},\n")

        out.write("};\n\n")

    out.write("const vdm_setting vdm_settings[] = {\n")

    for index, (section, name, kind, default, own, values, choices) in enumerate(settings):
        listed = f"choices{index}, {len(values)}" if values else "NULL, 0"
        out.write(f"    {{{c_string(section)}, {c_string(name)}, {c_string(kind)}, {c_string(default)},\n")
        out.write(f"     {c_string(own, 5)},\n     {listed}}},\n")

    out.write("};\n\n")
    out.write("const unsigned vdm_setting_count = sizeof(vdm_settings) / sizeof(vdm_settings[0]);")
    out.write("\n\n// clang-format on")

    table = out.getvalue()

    if not check:
        with open(arguments[1], "w", encoding="ascii", newline="\n") as output:
            output.write(table)

        return

    with open(arguments[1], encoding="ascii", newline="") as output:
        current = output.read()

    if current != table:
        difference = difflib.unified_diff(current.splitlines(True), table.splitlines(True), arguments[1], "generated")
        sys.stdout.writelines(list(difference)[:200])
        sys.exit(f"{arguments[1]} is not what gen_settings.py makes of {arguments[0]}: run it again")

main()