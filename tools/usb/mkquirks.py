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
# Builds the USB mass storage driver's quirks table from Linux's lists of unusual devices, unusual_devs.h and the
# unusual_uas.h it includes (third_party/linux-usb-storage), as C for drivers/usb/quirks.c.
#
# Each UNUSUAL_DEV or COMPLIANT_DEV entry gives a vendor and product, a range of bcdDevice, two names, the subclass and
# transport to use instead of the interface's (or the device's own), a vendor-specific initialisation (or NULL), and
# quirk names ORed together. The quirk names are read as plain names and mapped to DOS64's own quirks, USB_QUIRK_* of
# lib/usb's <usb/storage_quirks.h>: a name DOS64 does not know is counted and reported, and its entry kept with the
# quirks it does know. An entry with a vendor-specific initialisation, subclass or transport, which needs a driver of
# its own, is left out and counted. USUAL_DEV's entries, which match the mass storage class's subclasses and
# transports by themselves, are counted and left out: the driver takes those by class.
#
# The files' preprocessor lines are followed: #if, #ifdef, #ifndef, #else, #endif and #define, with defined(),
# IS_ENABLED(), !, && and ||, and #include of a file beside them. Linux's configuration is taken to have none of the
# vendor-specific drivers and to have UAS. A line the generator does not understand stops it, so that a new form in an
# update is looked at, not ignored.

import argparse
import os
import re
import sys

# Linux's quirk names and the DOS64 quirk each becomes. The meanings are DOS64's, in <usb/storage_quirks.h>.
QUIRKS = {
    "IGNORE_UAS": "USB_QUIRK_NO_UAS",
    "IGNORE_DEVICE": "USB_QUIRK_IGNORE",
    "SINGLE_LUN": "USB_QUIRK_SINGLE_LUN",
    "NO_REPORT_LUNS": "USB_QUIRK_NO_REPORT_LUNS",
    "FIX_CAPACITY": "USB_QUIRK_CAPACITY_COUNT",
    "CAPACITY_HEURISTICS": "USB_QUIRK_CAPACITY_ODD",
    "CAPACITY_OK": "USB_QUIRK_CAPACITY_OK",
    "NO_READ_CAPACITY_16": "USB_QUIRK_NO_CAPACITY_16",
    "NEEDS_CAP16": "USB_QUIRK_CAPACITY_16",
    "NO_WP_DETECT": "USB_QUIRK_NO_MODE_SENSE",
    "MAX_SECTORS_64": "USB_QUIRK_MAX_64",
    "MAX_SECTORS_240": "USB_QUIRK_MAX_240",
    "MAX_SECTORS_MIN": "USB_QUIRK_MAX_PAGE",
    "GO_SLOW": "USB_QUIRK_SLOW",
    "INITIAL_READ10": "USB_QUIRK_FIRST_READ",
    "FIX_INQUIRY": "USB_QUIRK_NO_INQUIRY",
    "NOT_LOCKABLE": "USB_QUIRK_NO_LOCK",
    "BULK32": "USB_QUIRK_CBW_32",
    "BULK_IGNORE_TAG": "USB_QUIRK_ANY_TAG",
    "IGNORE_RESIDUE": "USB_QUIRK_NO_RESIDUE",
    "BROKEN_FUA": "USB_QUIRK_NO_FUA",
    "ALWAYS_SYNC": "USB_QUIRK_SYNC_WRITES",
    "WRITE_CACHE": "USB_QUIRK_WRITE_CACHE",
    "SENSE_AFTER_SYNC": "USB_QUIRK_SENSE_AFTER_SYNC",
    "NO_ATA_1X": "USB_QUIRK_NO_ATA_PASS",
    "NO_REPORT_OPCODES": "USB_QUIRK_NO_REPORT_OPCODES",
    "NO_SAME": "USB_QUIRK_NO_WRITE_SAME",
    "NO_READ_DISC_INFO": "USB_QUIRK_NO_DISC_INFO",
    "SANE_SENSE": "USB_QUIRK_SENSE_ANY",
    "BAD_SENSE": "USB_QUIRK_SENSE_18",
    "NEED_OVERRIDE": "USB_QUIRK_OVERRIDE",
}

# The mass storage class's subclass and transport codes (the USB Mass Storage Class Specification Overview), 0xFF for
# the interface's own. Others are vendor-specific.
SUBCLASSES = {
    "USB_SC_DEVICE": 0xFF,
    "USB_SC_RBC": 0x01,
    "USB_SC_8020": 0x02,
    "USB_SC_QIC": 0x03,
    "USB_SC_UFI": 0x04,
    "USB_SC_8070": 0x05,
    "USB_SC_SCSI": 0x06,
}
TRANSPORTS = {"USB_PR_DEVICE": 0xFF, "USB_PR_CBI": 0x00, "USB_PR_CB": 0x01, "USB_PR_BULK": 0x50, "USB_PR_UAS": 0x62}

# What the configuration of Linux is taken to have.
ENABLED = {"CONFIG_USB_UAS"}

class Failure(Exception):
    pass

def strip_comments(text, path):
    """The text without its comments, each replaced by a space or its newlines, strings and characters kept."""
    out, i, n = [], 0, len(text)

    while i < n:
        c = text[i]

        if text.startswith("/*", i):
            end = text.find("*/", i + 2)

            if end < 0:
                raise Failure(f"{path}: a comment does not end")

            out.append(" " + "\n" * text.count("\n", i, end))
            i = end + 2
        elif text.startswith("//", i):
            end = text.find("\n", i)
            i = n if end < 0 else end
        elif c in "\"'":
            j = i + 1

            while j < n and text[j] != c:
                if text[j] == "\n":
                    raise Failure(f"{path}: a string does not end")

                j += 2 if text[j] == "\\" else 1

            out.append(text[i : j + 1])
            i = j + 1
        else:
            out.append(c)
            i += 1

    return "".join(out)

TOKEN = re.compile(r"\s*(defined|IS_ENABLED|[A-Za-z_][A-Za-z0-9_]*|[0-9]+|&&|\|\||[!()])")

def evaluate(expression, defined, where):
    """The value of a #if expression: defined(), IS_ENABLED(), names, numbers, !, && and ||."""
    tokens, at = [], 0

    while at < len(expression.rstrip()):
        m = TOKEN.match(expression, at)

        if not m:
            raise Failure(f"{where}: cannot evaluate #if {expression.strip()}")

        tokens.append(m.group(1))
        at = m.end()

    position = 0

    def peek():
        return tokens[position] if position < len(tokens) else None

    def take(expected=None):
        nonlocal position

        token = peek()

        if token is None or (expected and token != expected):
            raise Failure(f"{where}: cannot evaluate #if {expression.strip()}")

        position += 1
        return token

    def primary():
        token = take()

        if token == "!":
            return not primary()
        if token == "(":
            value = either()
            take(")")
            return value
        if token in ("defined", "IS_ENABLED"):
            parenthesis = peek() == "("

            if parenthesis:
                take("(")

            name = take()

            if parenthesis:
                take(")")

            return name in defined if token == "defined" else name in ENABLED
        if token.isdigit():
            return int(token) != 0
        if re.match(r"[A-Za-z_]", token):
            return name_value(token)

        raise Failure(f"{where}: cannot evaluate #if {expression.strip()}")

    def name_value(name):
        return name in defined and defined[name] not in ("", "0")

    def both():
        value = primary()

        while peek() == "&&":
            take()
            value = primary() and value

        return value

    def either():
        value = both()

        while peek() == "||":
            take()
            value = both() or value

        return value

    value = either()

    if peek() is not None:
        raise Failure(f"{where}: cannot evaluate #if {expression.strip()}")

    return value

def preprocess(path, defined, depth=0):
    """The lines of @p path that the preprocessor keeps, as (file, line, text), with its #include files in place."""
    if depth > 4:
        raise Failure(f"{path}: #include nested too deeply")

    with open(path, encoding="utf-8", errors="replace") as f:
        text = strip_comments(f.read(), path)

    lines = text.split("\n")
    kept = []
    stack = []  # (active, taken) of each open #if
    number = 0

    while number < len(lines):
        start = number
        line = lines[number]
        number += 1

        while line.endswith("\\") and number < len(lines):
            line = line[:-1] + " " + lines[number]
            number += 1

        where = f"{os.path.basename(path)}:{start + 1}"
        active = all(a for a, _ in stack)
        directive = re.match(r"\s*#\s*(\w+)\s*(.*)$", line)

        if not directive:
            if active:
                kept.append((path, start + 1, line))
            continue

        name, rest = directive.group(1), directive.group(2).strip()

        if name in ("if", "ifdef", "ifndef"):
            if name == "if":
                value = evaluate(rest, defined, where) if active else False
            else:
                value = (rest in defined) == (name == "ifdef")

            stack.append((value, value))
        elif name == "else":
            if not stack:
                raise Failure(f"{where}: #else without #if")

            _, taken = stack.pop()
            stack.append((not taken, True))
        elif name == "endif":
            if not stack:
                raise Failure(f"{where}: #endif without #if")

            stack.pop()
        elif not active:
            continue
        elif name == "define":
            m = re.match(r"([A-Za-z_]\w*)\s*(.*)$", rest)

            if not m or "(" in m.group(1):
                raise Failure(f"{where}: cannot follow #define {rest}")

            defined[m.group(1)] = m.group(2).strip()
        elif name == "undef":
            defined.pop(rest, None)
        elif name == "include":
            m = re.match(r'"([^"/\\]+)"$', rest)

            if not m:
                raise Failure(f"{where}: cannot follow #include {rest}")

            kept.extend(preprocess(os.path.join(os.path.dirname(path), m.group(1)), defined, depth + 1))
        else:
            raise Failure(f"{where}: cannot follow #{name}")

    if stack:
        raise Failure(f"{path}: #if without #endif")

    return kept

ITEM = re.compile(r'\s*("(?:[^"\\]|\\.)*"|[A-Za-z_]\w*|0[xX][0-9a-fA-F]+|[0-9]+|[(),|])')

def invocations(lines):
    """The macro invocations of the kept lines: (macro, arguments as lists of items, file, line)."""
    items = []

    for path, number, text in lines:
        at = 0

        while at < len(text.rstrip()):
            m = ITEM.match(text, at)

            if not m:
                raise Failure(f"{os.path.basename(path)}:{number}: cannot read {text[at:].strip()}")

            items.append((m.group(1), path, number))
            at = m.end()

    found, i = [], 0

    while i < len(items):
        name, path, number = items[i]

        if name not in ("UNUSUAL_DEV", "COMPLIANT_DEV", "USUAL_DEV"):
            if name != ",":
                raise Failure(f"{os.path.basename(path)}:{number}: unexpected {name}")

            i += 1
            continue

        if i + 1 >= len(items) or items[i + 1][0] != "(":
            raise Failure(f"{os.path.basename(path)}:{number}: {name} without its arguments")

        arguments, current, depth, i = [], [], 0, i + 2

        while True:
            if i >= len(items):
                raise Failure(f"{os.path.basename(path)}:{number}: {name}'s arguments do not end")

            item = items[i][0]
            i += 1

            if item == "(":
                depth += 1
            elif item == ")" and depth:
                depth -= 1
            elif item == ")":
                arguments.append(current)
                break
            elif item == "," and not depth:
                arguments.append(current)
                current = []
                continue

            current.append(item)

        found.append((name, arguments, path, number))

    return found

def number_of(argument, where):
    if len(argument) != 1:
        raise Failure(f"{where}: expected a number, found {' '.join(argument)}")

    try:
        value = int(argument[0], 0)
    except ValueError:
        raise Failure(f"{where}: expected a number, found {argument[0]}")

    if not 0 <= value <= 0xFFFF:
        raise Failure(f"{where}: {argument[0]} is not 16 bits")

    return value

def generate(main, uas_list):
    """The entries, the counts, and the report of the lists that @p main includes."""
    entries = []
    stats = {
        "entries": 0,
        "kept": 0,
        "uas": 0,
        "class": 0,
        "skipped_init": 0,
        "skipped_subclass": 0,
        "skipped_transport": 0,
    }
    names = {}  # Linux name: [kept entries, skipped entries]
    reasons = {}  # The initialisations, subclasses and transports of the entries left out, with their counts.

    for macro, arguments, path, number in invocations(preprocess(main, {})):
        where = f"{os.path.basename(path)}:{number}"

        if macro == "USUAL_DEV":
            if len(arguments) != 2:
                raise Failure(f"{where}: USUAL_DEV takes 2 arguments")

            stats["class"] += 1
            continue

        if len(arguments) != 10:
            raise Failure(f"{where}: {macro} takes 10 arguments, has {len(arguments)}")

        stats["entries"] += 1

        vendor, product, low, high = (number_of(a, where) for a in arguments[:4])
        subclass, transport, init, flags = arguments[6], arguments[7], arguments[8], arguments[9]

        if len(subclass) != 1 or len(transport) != 1 or len(init) != 1:
            raise Failure(f"{where}: cannot read the subclass, transport or initialisation")

        quirks = []

        for item in flags:
            if item in ("|", "(", ")"):
                continue
            if item == "0":
                continue
            if not item.startswith("US_FL_"):
                raise Failure(f"{where}: cannot read the quirk {item}")

            quirks.append(item[len("US_FL_") :])

        skip = None

        if init[0] != "NULL":
            skip = ("skipped_init", init[0])
        elif subclass[0] not in SUBCLASSES:
            skip = ("skipped_subclass", subclass[0])
        elif transport[0] not in TRANSPORTS:
            skip = ("skipped_transport", transport[0])

        for name in quirks:
            names.setdefault(name, [0, 0])[1 if skip else 0] += 1

        if skip:
            stats[skip[0]] += 1
            reasons[skip[1]] = reasons.get(skip[1], 0) + 1
            continue

        uas = os.path.basename(path) == uas_list
        known = [QUIRKS[q] for q in quirks if q in QUIRKS]

        stats["kept"] += 1
        stats["uas"] += uas
        entries.append((vendor, product, low, high, SUBCLASSES[subclass[0]], TRANSPORTS[transport[0]], uas, known))

    return entries, stats, names, reasons

def report(stats, names, reasons):
    lines = [
        f"{stats['entries']} entries: {stats['kept']} kept, {stats['uas']} of them from the UAS list",
        f"{stats['skipped_init']} left out for a vendor-specific initialisation, {stats['skipped_subclass']} for a "
        f"vendor-specific subclass, {stats['skipped_transport']} for a vendor-specific transport",
        f"{stats['class']} USUAL_DEV entries of the class itself, left out",
    ]

    for reason in sorted(reasons):
        lines.append(f"  left out: {reason} x{reasons[reason]}")

    for name in sorted(names):
        kept, skipped = names[name]
        state = QUIRKS.get(name, "not known to DOS64")
        lines.append(f"  {name}: {kept} kept, {skipped} left out, {state}")

    return lines

def write(path, sources, entries, stats, names, reasons):
    out = [
        "// Generated by tools/usb/mkquirks.py from " + ", ".join(sources) + ": do not edit.",
        "//",
    ]
    out += ["// " + line for line in report(stats, names, reasons)]
    out += ["", "static const usb_quirk_entry quirk_table[] = {"]

    for vendor, product, low, high, subclass, transport, uas, known in entries:
        flags = " | ".join(known) if known else "0"
        out.append(
            f"    {{0x{vendor:04X}, 0x{product:04X}, 0x{low:04X}, 0x{high:04X}, 0x{subclass:02X}, 0x{transport:02X}, "
            f"{'true' if uas else 'false'}, {flags}}},"
        )

    out += ["};", ""]

    for key, value in stats.items():
        out.append(f"#define USB_QUIRK_COUNT_{key.upper()} {value}")

    out += ["", "#ifdef USB_QUIRK_STATISTICS", "static const usb_quirk_statistic quirk_statistics[] = {"]

    for name in sorted(names):
        kept, skipped = names[name]
        out.append(f'    {{"{name}", {kept}, {skipped}, {"true" if name in QUIRKS else "false"}}},')

    out += ["};", "#endif"]

    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")

def main():
    parser = argparse.ArgumentParser(description="Builds the USB mass storage quirks table")
    parser.add_argument("--output", required=True, help="the C file to write")
    parser.add_argument("--uas-list", default="unusual_uas.h", help="the file of the list of UAS devices")
    parser.add_argument("--report", action="store_true", help="print the counts")
    parser.add_argument("list", help="unusual_devs.h, which includes the UAS list")
    args = parser.parse_args()

    try:
        entries, stats, names, reasons = generate(args.list, args.uas_list)
    except (Failure, OSError) as e:
        print(f"mkquirks: {e}", file=sys.stderr)
        return 1

    write(args.output, [os.path.basename(args.list), args.uas_list], entries, stats, names, reasons)

    if args.report:
        print("\n".join(report(stats, names, reasons)))

    return 0

if __name__ == "__main__":
    sys.exit(main())