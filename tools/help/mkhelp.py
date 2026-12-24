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
# Builds \DOS64\HELP.HLP, the help that HELP shows (D193), from the topics in apps/help/topics: one file a topic, in
# the format apps/help/topics/FORMAT.md describes. It checks every topic and every link, puts each internal command's
# /? text from apps/command/usage.c where a topic says .usage, adds the pages that .extend files give a topic, makes
# the INDEX topic, and fails when a program, driver, internal command or CONFIG.SYS directive has no topic, so that
# the help keeps up with every program added.

import argparse
import os
import re
import sys

NAME = re.compile(r"^[A-Z0-9_.$?-]+$")
LINK = re.compile(r"(?<!<)<([A-Z0-9_.$?-]+)>")
WIDTH = 79

class Topic:
    def __init__(self, names, title, where):
        self.names = names
        self.title = title
        self.where = where
        self.pages = [("", [])]  # (name, lines); the first is the main page

def fail(errors):
    for e in errors:
        print("mkhelp: " + e, file=sys.stderr)
    sys.exit(1)

def c_strings(text):
    """The C string literals of text, decoded and joined."""
    out = []
    for literal in re.findall(r'"((?:[^"\\]|\\.)*)"', text):
        out.append(re.sub(r"\\(.)", lambda m: {"n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), literal))
    return "".join(out)

def read_usage(path):
    """COMMAND.COM's /? texts: name -> text, from usage.c's USAGE and USAGE_SAME entries."""
    source = open(path, encoding="ascii").read()
    texts, same = {}, {}
    for m in re.finditer(r'USAGE\(\s*"([^"]+)",((?:\s*"(?:[^"\\]|\\.)*")+)\s*\)', source):
        texts[m.group(1)] = c_strings(m.group(2))
    for m in re.finditer(r'USAGE_SAME\(\s*"([^"]+)",\s*"([^"]+)"\s*\)', source):
        same[m.group(1)] = m.group(2)
    for alias, name in same.items():
        texts[alias] = texts[name]
    return texts

def read_directives(path):
    """The CONFIG.SYS directives the kernel knows, from config.c's table."""
    return set(re.findall(r'\{\s*"([A-Z]+)",\s*CONFIG_[A-Z]+\s*\}', open(path, encoding="ascii").read()))

def shown(line):
    """A line as HELP shows it: << is <."""
    return line.replace("<<", "<")

def parse(path, usage, errors):
    lines = open(path, encoding="ascii", errors="replace").read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    where = os.path.basename(path)
    if not lines:
        errors.append(where + ": empty")
        return None
    extend = lines[0].startswith(".extend ")
    if not lines[0].startswith(".topic ") and not extend:
        errors.append(where + ": the first line is not .topic or .extend")
        return None
    names = lines[0].split()[1:]
    for n in names:
        if not NAME.match(n):
            errors.append("%s: bad topic name %r" % (where, n))
    body = lines[1:]
    title = names[0] if names else ""
    if not extend:
        if not body or not body[0].startswith(".title "):
            errors.append(where + ": the second line is not .title")
        else:
            title = body[0][7:].strip()
            body = body[1:]
    topic = Topic(names, title, where)
    topic.extend = extend
    if extend:
        topic.pages = []
    for number, line in enumerate(body, 3 - extend):
        if any(ord(c) < 32 or ord(c) > 126 for c in line):
            errors.append("%s:%d: not plain ASCII" % (where, number))
        if line.startswith(".page "):
            topic.pages.append((line[6:].strip(), []))
            continue
        if line.startswith(".usage "):
            name = line[7:].strip()
            if name not in usage:
                errors.append("%s:%d: no /? text for %s" % (where, number, name))
                continue
            if not topic.pages:
                errors.append("%s:%d: .usage before a .page" % (where, number))
                continue
            topic.pages[-1][1].extend(usage[name].rstrip("\n").split("\n"))
            continue
        if line.startswith(".list "):
            if not topic.pages:
                errors.append("%s:%d: .list before a .page" % (where, number))
                continue
            topic.pages[-1][1].append(line)
            continue
        if line.startswith(".") and not line.startswith(".."):
            errors.append("%s:%d: unknown directive %r" % (where, number, line.split()[0]))
            continue
        if not topic.pages:
            errors.append("%s:%d: text before a .page" % (where, number))
            continue
        if len(shown(line[1:] if line.startswith("..") else line)) > WIDTH:
            errors.append("%s:%d: longer than %d columns" % (where, number, WIDTH))
        topic.pages[-1][1].append(line)
    return topic

def columns(names):
    """Links to the topics named, as many to a line as fit."""
    if not names:
        return []
    cells = ["<%s>" % n for n in names]
    width = max(len(c) for c in cells) + 2
    per = max(1, WIDTH // width)
    return ["".join(c.ljust(width) for c in cells[i : i + per]).rstrip() for i in range(0, len(cells), per)]

def expand_lists(topics, usage, directives, errors):
    """.list commands, programs, drivers or directives: links to every topic of the kind, by first name. Programs
    are the topics of no other kind that the page links to nowhere else."""
    commands = {t.names[0] for t in topics if any(n in usage for n in t.names)}
    configs = {t.names[0] for t in topics if any(n in directives for n in t.names)} - commands
    drivers = {t.names[0] for t in topics if any(n.endswith((".SYS", ".IFS")) for n in t.names)}
    for t in topics:
        for page, lines in t.pages:
            if not any(l.startswith(".list ") for l in lines):
                continue
            linked = {m for l in lines if not l.startswith(".list ") for m in LINK.findall(l)}
            programs = {x.names[0] for x in topics} - commands - configs - drivers - linked - {t.names[0], "INDEX"}
            kinds = {"commands": commands, "programs": programs, "drivers": drivers - linked, "directives": configs}
            done = []
            for l in lines:
                if l.startswith(".list "):
                    kind = l[6:].strip()
                    if kind not in kinds:
                        errors.append("%s: no list of %s" % (t.where, kind))
                        continue
                    done.extend(columns(sorted(kinds[kind])))
                else:
                    done.append(l)
            lines[:] = done

def write_lines(out, lines):
    # Trailing blank lines are dropped; the rest go as they are.
    while lines and not lines[-1].strip():
        lines = lines[:-1]
    for line in lines:
        out.append(line)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--topics", required=True)
    parser.add_argument("--usage", required=True)
    parser.add_argument("--config", required=True)
    parser.add_argument("--required", help="a file of names that must have a topic, one a line")
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    errors = []
    usage = read_usage(args.usage)
    topics, extensions = [], []
    for name in sorted(os.listdir(args.topics)):
        if name.lower().endswith(".txt"):
            t = parse(os.path.join(args.topics, name), usage, errors)
            if t:
                (extensions if t.extend else topics).append(t)

    by_name = {}
    for t in topics:
        for n in t.names:
            if n in by_name:
                errors.append("%s: %s is also a name of %s" % (t.where, n, by_name[n].where))
            by_name[n] = t
    for e in extensions:
        target = by_name.get(e.names[0]) if e.names else None
        if not target:
            errors.append("%s: no topic %s to extend" % (e.where, e.names[0] if e.names else "?"))
        else:
            target.pages.extend(e.pages)

    directives = read_directives(args.config)
    expand_lists(topics, usage, directives, errors)

    # INDEX: every topic name, four to a line.
    if "INDEX" not in by_name:
        index = Topic(["INDEX"], "Index of topics", "INDEX")
        everything = sorted(by_name)
        lines = ["Every topic of the help, by name. Choose one with Tab and Enter, or the mouse.", ""]
        lines.extend(columns(everything))
        index.pages = [("", lines)]
        topics.append(index)
        by_name["INDEX"] = index

    for t in topics:
        for _, lines in t.pages:
            for line in lines:
                for target in LINK.findall(line):
                    if target not in by_name:
                        errors.append("%s: a link to %s, which is no topic" % (t.where, target))

    required = set(usage) | directives | {"CONFIG.SYS", "AUTOEXEC.BAT", "LOADER.INI", "CONTENTS"}
    if args.required:
        required |= {l.strip().upper() for l in open(args.required) if l.strip()}
    missing = sorted(n for n in required if n not in by_name)
    if missing:
        errors.append("no help topic for: " + ", ".join(missing) + " (add them to apps/help/topics)")

    if errors:
        fail(errors)

    out = ["DOS64 HELP 1"]
    for t in sorted(topics, key=lambda t: t.names[0]):
        out.append(".topic " + " ".join(t.names))
        out.append(".title " + t.title)
        for number, (page, lines) in enumerate(t.pages):
            if number:
                out.append(".page " + page)
            write_lines(out, lines)
    with open(args.output, "w", encoding="ascii", newline="\r\n") as f:
        f.write("\n".join(out) + "\n")

if __name__ == "__main__":
    main()