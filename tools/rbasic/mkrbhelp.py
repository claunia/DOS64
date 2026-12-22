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
# Makes RBASIC's language reference from its one source, apps/rbasic/ref/*.txt (D333), in the format
# apps/rbasic/ref/FORMAT.md describes: RBASIC.HLP, the help file apps/rbasic/help/help.h reads; the AsciiDoc of the
# manual's reference chapters; and, for the unit tests, every example as a program with its input and its output. It
# fails when a keyword of the front end has no topic, a link names no topic, an error is not QBasic's, or a line is
# too wide.

import argparse
import os
import re
import struct
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
SHOWN = 76  # the widest line the help shows as it is, in a window of 78 columns less a margin
KINDS = ("statement", "function", "operator", "metacommand", "keyword", "page")
MANUAL_ANCHOR = re.compile(r"^[a-z][a-z0-9-]*$")
KIND_WORDS = {"statement": "Statement", "function": "Function", "operator": "Operator",
              "metacommand": "Metacommand", "keyword": "Keyword"}
MAGIC = b"RBHLP1\x1a\x00"

# Topic flags in the help file (help/help.h's RBH_TOPIC_*).
FLAG_KEYWORD = 1
FLAG_NONAV = 2

errors = []

def fail_later(where, text):
    errors.append("%s: %s" % (where, text))

class Example:
    def __init__(self, where):
        self.where = where
        self.code = []
        self.input = None
        self.output = None
        self.pending = None  # the error it stops with until RBASIC runs it, and why

class Topic:
    def __init__(self, names, where):
        self.names = names
        self.id = names[0]
        self.where = where
        self.title = None
        self.kind = None
        self.groups = []
        self.sections = {}  # summary, syntax, args, description, returns, errors, text: lists of lines
        self.examples = []
        self.see = []
        self.part = None
        self.order = 1000
        self.nonav = False
        self.appendix = None  # a page that is also an appendix of the manual: the file it is written to
        self.generated = None  # a body of help lines made here, not from text

def read_keywords(path):
    """The reserved words of the front end's keyword table."""
    return re.findall(r'X\(\w+,\s*"([^"]+)"', open(path, encoding="ascii").read())

def read_errors(path):
    """QBasic's error numbers and messages, from common/errors.h's names and common/errors.c's table."""
    header = open(os.path.join(path, "errors.h"), encoding="ascii").read()
    numbers = dict(re.findall(r"(RB_ERR_\w+)\s*=\s*(\d+)", header))
    source = open(os.path.join(path, "errors.c"), encoding="ascii").read()
    out = {}
    for name, message in re.findall(r'\[(RB_ERR_\w+)\]\s*=\s*"([^"]*)"', source):
        out[int(numbers[name])] = message
    return out

# ----------------------------------------------------------------------------------------------------------- parsing

SECTIONS = ("summary", "syntax", "args", "description", "returns", "errors", "text")

def parse_file(path, topics):
    where = os.path.relpath(path, ROOT)
    topic = None
    section = None
    lines = open(path, encoding="ascii").read().split("\n")
    for number, line in enumerate(lines, 1):
        at = "%s:%d" % (where, number)
        if "\t" in line:
            fail_later(at, "a tab")
        if len(line) > 120:
            fail_later(at, "longer than 120 characters")
        if line.startswith(".") and not line.startswith(".."):
            word, _, rest = line[1:].partition(" ")
            rest = rest.strip()
            if word == "topic":
                names = [n.strip() for n in rest.split(",") if n.strip()]
                if not names:
                    fail_later(at, ".topic without a name")
                    continue
                topic = Topic(names, at)
                topics.append(topic)
                section = None
                continue
            if topic is None:
                if line.strip():
                    fail_later(at, "text before the first .topic")
                continue
            if word in SECTIONS:
                if rest:
                    fail_later(at, "." + word + " takes no words")
                section = topic.sections.setdefault(word, [])
                if section:
                    section.append("")
            elif word == "title":
                topic.title = rest
                section = None
            elif word == "kind":
                if rest not in KINDS:
                    fail_later(at, "unknown kind " + rest)
                topic.kind = rest
                section = None
            elif word == "group":
                topic.groups.append(rest)
                section = None
            elif word == "see":
                topic.see += [n.strip() for n in rest.split(",") if n.strip()]
                section = None
            elif word == "manual":
                if not MANUAL_ANCHOR.match(rest):
                    fail_later(at, ".manual takes the anchor of a chapter of RBASIC's manual, or none")
                topic.part = rest
                section = None
            elif word == "order":
                topic.order = int(rest)
                section = None
            elif word == "nonav":
                topic.nonav = True
                section = None
            elif word == "appendix":
                if not re.match(r"^[a-z][a-z0-9-]*$", rest):
                    fail_later(at, ".appendix takes the name of the manual's file the page is written to")
                topic.appendix = rest
                section = None
            elif word == "example":
                topic.examples.append(Example(at))
                section = topic.examples[-1].code
            elif word == "pending":
                n, _, why = rest.partition(" ")
                if not topic.examples or not n.isdigit() or not why.strip():
                    fail_later(at, ".pending needs an .example before it, an error number and a reason")
                else:
                    topic.examples[-1].pending = (int(n), why.strip())
                section = None
            elif word in ("input", "output"):
                if not topic.examples:
                    fail_later(at, "." + word + " before an .example")
                    section = []
                    continue
                section = []
                setattr(topic.examples[-1], word, section)
            elif section is not None and word in ("heading", "table", "end", "errorlist", "terms", "ascii"):
                section.append(line)
            else:
                fail_later(at, "unknown directive ." + word)
            continue
        if topic is None:
            if line.strip():
                fail_later(at, "text before the first .topic")
            continue
        if section is None:
            if line.strip():
                fail_later(at, "text outside a section")
            continue
        section.append(line[1:] if line.startswith("..") else line)
    for t in topics:
        for key, value in t.sections.items():
            while value and not value[-1].strip():
                value.pop()
        for e in t.examples:
            for part in (e.code, e.input, e.output):
                while part and not part[-1].strip():
                    part.pop()

# --------------------------------------------------------------------------------------------------- text and links

INLINE = re.compile(r"\{\{|``|`([^`]*)`|\{([^{}|]+)(?:\|([^{}]+))?\}")

def inline(text, where):
    """Text's pieces: ('text', s), ('code', s), ('link', shown, target)."""
    out = []
    pos = 0
    for m in INLINE.finditer(text):
        if m.start() > pos:
            out.append(("text", text[pos:m.start()]))
        token = m.group(0)
        if token == "{{":
            out.append(("text", "{"))
        elif token == "``":
            out.append(("text", "`"))
        elif token.startswith("`"):
            out.append(("code", m.group(1)))
        else:
            shown, target = m.group(2), m.group(3) or m.group(2)
            out.append(("link", shown, target.strip()))
        pos = m.end()
    if pos < len(text):
        out.append(("text", text[pos:]))
    for before, after in zip(out, out[1:]):
        if before[0] == "code" and after[0] == "text" and after[1].startswith("'"):
            # In the manual, a backtick before an apostrophe makes a curved quote of it.
            fail_later(where, "code before an apostrophe, which the manual cannot print: " + text)
    for piece in out:
        if piece[0] == "text" and ("{" in piece[1] or "}" in piece[1] or "`" in piece[1]):
            fail_later(where, "a lone brace or backtick in: " + text)
    return out

def shown_len(text, where):
    """How many columns text takes in the help: a link's markers counted, the markup not."""
    n = 0
    for piece in inline(text, where):
        n += len(piece[1]) + (2 if piece[0] == "link" else 0)
    return n

def blocks(lines, where):
    """Text's blocks: ('para', s), ('item', s), ('literal', [lines]), ('heading', s), ('table', rows),
    ('errorlist', [(n, text)]), ('terms', [(term, text)]), ('ascii',)."""
    out = []
    i = 0
    while i < len(lines):
        line = lines[i]
        if not line.strip():
            i += 1
            continue
        if line.startswith(".heading"):
            out.append(("heading", line[len(".heading"):].strip()))
            i += 1
        elif line.startswith(".ascii"):
            out.append(("ascii",))
            i += 1
        elif line.startswith(".table") or line.startswith(".errorlist") or line.startswith(".terms"):
            kind = line[1:].split()[0]
            rows = []
            i += 1
            while i < len(lines) and not lines[i].startswith(".end"):
                if lines[i].strip():
                    if kind == "table":
                        rows.append([c.strip() for c in re.split(r" \|(?= |$)", lines[i])])
                    elif lines[i].startswith("  ") and rows:
                        rows[-1] = (rows[-1][0], rows[-1][1] + " " + lines[i].strip())
                    elif kind == "terms":
                        term, sep, text = lines[i].partition("::")
                        if not sep:
                            fail_later(where, "a term without '::': " + lines[i])
                        rows.append((term.strip(), text.strip()))
                    else:
                        n, _, text = lines[i].strip().partition(" ")
                        rows.append((int(n), text.strip()))
                i += 1
            if i == len(lines):
                fail_later(where, kind + " without .end")
            if kind == "table" and rows:
                width = max(len(r) for r in rows)
                rows = [r + [""] * (width - len(r)) for r in rows]
            i += 1
            out.append((kind, rows))
        elif line.startswith("- "):
            text = line[2:].strip()
            i += 1
            while i < len(lines) and lines[i].startswith("  ") and lines[i].strip():
                text += " " + lines[i].strip()
                i += 1
            out.append(("item", text))
        elif line.startswith("  "):
            lit = []
            while i < len(lines) and (lines[i].startswith("  ") or not lines[i].strip()):
                lit.append(lines[i])
                i += 1
            while lit and not lit[-1].strip():
                lit.pop()
            out.append(("literal", lit))
        else:
            text = line.strip()
            i += 1
            while (i < len(lines) and lines[i].strip() and not lines[i].startswith(".") and
                   not lines[i].startswith("- ") and not lines[i].startswith("  ")):
                text += " " + lines[i].strip()
                i += 1
            out.append(("para", text))
    return out

def dlist(lines, where, numbered=False):
    """An .args or .errors section: [(term, text)]."""
    out = []
    for line in lines:
        if not line.strip():
            continue
        if line.startswith("  ") and out:
            out[-1] = (out[-1][0], out[-1][1] + " " + line.strip())
        elif numbered:
            n, _, text = line.strip().partition(" ")
            if not n.isdigit():
                fail_later(where, "an error without its number: " + line)
                continue
            out.append((int(n), text.strip()))
        else:
            term, sep, text = line.partition("::")
            if not sep:
                fail_later(where, "an argument without '::': " + line)
                continue
            out.append((term.strip(), text.strip()))
    return out

# ---------------------------------------------------------------------------------------------------- the reference

class Reference:
    def __init__(self, topics, keywords, error_messages):
        self.topics = topics
        self.keywords = keywords
        self.error_messages = error_messages
        self.by_name = {}
        for t in topics:
            for n in t.names:
                key = n.upper()
                if key in self.by_name and self.by_name[key] is not t:
                    fail_later(t.where, "the name %s is also %s's" % (n, self.by_name[key].where))
                self.by_name[key] = t

    def find(self, name):
        return self.by_name.get(name.strip().upper())

    def check(self):
        for t in self.topics:
            if not t.title:
                fail_later(t.where, "no .title")
            if not t.kind:
                fail_later(t.where, "no .kind")
            if t.kind == "page":
                if t.groups:
                    fail_later(t.where, "a page has no .group")
                if not t.part:
                    fail_later(t.where, "a page needs .manual")
            elif t.kind:
                if not t.groups:
                    fail_later(t.where, "no .group")
                full = t.kind != "keyword"  # a keyword of other statements is shown in theirs
                for need in ("summary", "syntax", "description") if full else ("summary", "description"):
                    if need not in t.sections:
                        fail_later(t.where, "no ." + need)
                if full and not t.examples:
                    fail_later(t.where, "no .example")
                if not t.see:
                    fail_later(t.where, "no .see")
                if t.kind == "function" and "returns" not in t.sections:
                    fail_later(t.where, "a function needs .returns")
            for name in t.see:
                if not self.find(name):
                    fail_later(t.where, "see also names no topic: " + name)
            for key in ("syntax",):
                for line in t.sections.get(key, []):
                    if len(line) > SHOWN:
                        fail_later(t.where, "a syntax line wider than %d columns" % SHOWN)
            for e in t.examples:
                for part in (e.code, e.input or [], e.output or []):
                    for line in part:
                        if len(line) > SHOWN:
                            fail_later(e.where, "an example's line wider than %d columns: %s" % (SHOWN, line))
                if not e.code:
                    fail_later(e.where, "an empty example")
            for key in ("summary", "description", "returns", "text"):
                self.check_text(t, t.sections.get(key, []))
            for _, text in dlist(t.sections.get("args", []), t.where):
                self.check_links(t, text)
            for n, text in dlist(t.sections.get("errors", []), t.where, True):
                if n not in self.error_messages:
                    fail_later(t.where, "error %d is not one of QBasic's" % n)
                self.check_links(t, text)
        for word in self.keywords:
            if not self.find(word):
                fail_later("keywords.h", "the keyword %s has no topic" % word)

    def check_text(self, t, lines):
        for b in blocks(lines, t.where):
            if b[0] in ("para", "item", "heading"):
                self.check_links(t, b[1])
            elif b[0] == "literal":
                for line in b[1]:
                    if shown_len(line, t.where) > SHOWN:
                        fail_later(t.where, "a literal line wider than %d columns: %s" % (SHOWN, line))
            elif b[0] == "table":
                for row in b[1]:
                    for cell in row:
                        self.check_links(t, cell)
            elif b[0] == "errorlist":
                given = {n for n, _ in b[1]}
                for n in self.error_messages:
                    if n not in given:
                        fail_later(t.where, "the error list has no %d" % n)
                for n in given:
                    if n not in self.error_messages:
                        fail_later(t.where, "the error list's %d is not one of QBasic's" % n)
                for _, text in b[1]:
                    self.check_links(t, text)
            elif b[0] == "terms":
                for term, text in b[1]:
                    self.check_links(t, term)
                    self.check_links(t, text)

    def check_links(self, t, text):
        for piece in inline(text, t.where):
            if piece[0] == "link" and not self.find(piece[2]):
                fail_later(t.where, "a link to no topic: " + piece[2])

    def keyword_topics(self):
        # $STATIC and $DYNAMIC among the S and the D.
        return sorted([t for t in self.topics if t.kind != "page"], key=lambda t: (t.title.upper().lstrip("$"), t.id))

    def pages(self):
        return sorted([t for t in self.topics if t.kind == "page"], key=lambda t: (t.order, t.title))

    def ordered(self):
        """The topics in the help file's order, which Ctrl+F1 follows: the pages, then the keywords."""
        return self.pages() + self.keyword_topics()

# --------------------------------------------------------------------------------------------------- the help file

ESC = "\x1b"

def help_escape(s):
    """Bytes below 32 shown as themselves are ESC and the byte plus 64; so is ESC."""
    return "".join(ESC + chr(ord(c) + 64) if ord(c) < 32 else c for c in s)

class HelpWriter:
    def __init__(self, ref):
        self.ref = ref
        self.index = {t.id: i for i, t in enumerate(ref.ordered())}

    def target(self, name):
        return self.index[self.ref.find(name).id]

    def rich(self, text, where):
        out = []
        for piece in inline(text, where):
            if piece[0] == "link":
                out.append("\x01%d\x02%s\x03" % (self.target(piece[2]), help_escape(piece[1])))
            elif piece[0] == "code":
                out.append(help_escape(piece[1]).replace(" ", "\u00a0"))  # code is not broken at its blanks
            else:
                out.append(help_escape(piece[1]))
        return "".join(out)

    def text(self, lines, where):
        out = []
        for b in blocks(lines, where):
            if out:
                out.append("E")
            if b[0] == "para":
                out.append("P" + self.rich(b[1], where))
            elif b[0] == "item":
                if out and out[-1] == "E" and len(out) > 1 and out[-2].startswith("B"):
                    out.pop()
                out.append("B" + self.rich(b[1], where))
            elif b[0] == "heading":
                out.append("H" + self.rich(b[1], where))
            elif b[0] == "literal":
                out += ["L" + help_escape(line) for line in b[1]]
            elif b[0] == "table":
                out += self.table(b[1], where)
            elif b[0] == "errorlist":
                rows = [(str(n), self.ref.error_messages[n], text) for n, text in sorted(b[1])]
                width = max(len(r[1]) for r in rows) + 7
                for n, message, text in rows:
                    out.append("A%d\t%s\t%s" % (width, n.rjust(3) + "  " + message, self.rich(text, where)))
            elif b[0] == "terms":
                width = min(max(shown_len(term, where) for term, _ in b[1]) + 8, 30)
                for term, text in b[1]:
                    out.append("A%d\t%s\t%s" % (width, self.rich(term, where), self.rich(text, where)))
            elif b[0] == "ascii":
                out += self.ascii()
        return out

    def table(self, rows, where):
        """A table as columns of literal lines with links: each column as wide as its widest cell."""
        shown = [[shown_len(cell, where) for cell in row] for row in rows]
        widths = [max(s[c] for s in shown if c < len(s)) for c in range(max(len(r) for r in rows))]
        out = []
        for r, row in enumerate(rows):
            line = ""
            for c, cell in enumerate(row):
                pad = widths[c] - shown[r][c] + (2 if c + 1 < len(row) else 0)
                line += self.rich(cell, where) + " " * pad
            out.append(("H" if r == 0 else "L") + line.rstrip())
            if r == 0:
                out.append("L" + "\u2500" * (sum(widths) + 2 * (len(widths) - 1)))
        for r, s in enumerate(shown):
            if sum(widths) + 2 * (len(widths) - 1) > SHOWN:
                fail_later(where, "a table wider than %d columns" % SHOWN)
                break
        return out

    def ascii(self):
        """The 256 characters, eight columns of 32, each code in decimal and hexadecimal and its glyph."""
        out = ["H" + "  ".join(["Dec Hex Ch"] * 4)]
        for row in range(64):
            cells = []
            for col in range(4):
                code = col * 64 + row
                cells.append("%3d  %02X  %s" % (code, code, help_escape(bytes([code]).decode("cp437"))))
            out.append("L" + "    ".join(cells))
        return out

    def body(self, t):
        w = t.where
        out = []

        def gap():
            if out and out[-1] != "E":
                out.append("E")

        if t.kind == "page":
            return self.text(t.sections.get("text", []), w)
        out += self.text(t.sections.get("summary", []), w)
        gap()
        out += ["L" + help_escape(line) for line in t.sections.get("syntax", [])]
        args = dlist(t.sections.get("args", []), w)
        if args:
            gap()
            width = min(max(len(a) for a, _ in args) + 8, 30)
            for term, text in args:
                out.append("A%d\t%s\t%s" % (width, help_escape(term), self.rich(text, w)))
        if t.sections.get("description"):
            gap()
            out += self.text(t.sections["description"], w)
        if t.sections.get("returns"):
            gap()
            out.append("HReturns")
            out += self.text(t.sections["returns"], w)
        errs = dlist(t.sections.get("errors", []), w, True)
        if errs:
            gap()
            out.append("HErrors")
            width = max(len(self.ref.error_messages.get(n, "")) for n, _ in errs) + 13
            for n, text in errs:
                term = "%s (%d)" % (self.ref.error_messages.get(n, "?"), n)
                out.append("A%d\t%s\t%s" % (min(width, 40), term, self.rich(text, w)))
        for e in t.examples:
            gap()
            out.append("HExample")
            out += ["L    " + help_escape(line) for line in e.code]
            if e.output:
                out.append("E")
                out.append("PIt shows:")
                out += ["L    " + help_escape(line) for line in e.output]
        if t.see:
            gap()
            links = ["\x01%d\x02%s\x03" % (self.target(n), help_escape(self.ref.find(n).names[0])) for n in t.see]
            out.append("PSee Also  " + "  ".join(links))
        return out

    def generated_index(self):
        """INDEX: every keyword topic under its letter, as links."""
        out = ["PTo find a keyword, press its first letter, or Tab to its link, then Enter or F1.", "E"]
        letter = None
        for t in self.ref.keyword_topics():
            first = t.title.lstrip("$")[0].upper()
            if first != letter:
                letter = first
                out.append("E")
                out.append("I" + letter)
                out.append("E")
            out.append("L  \x01%d\x02%s\x03" % (self.index[t.id], help_escape(t.title)))
        return out

    def generated_tasks(self):
        """TASKS: the keywords by what they are for, each group's in two columns."""
        groups = {}
        for t in self.ref.keyword_topics():
            for g in t.groups:
                groups.setdefault(g, []).append(t)
        out = []
        for g in sorted(groups, key=lambda g: GROUP_ORDER.index(g) if g in GROUP_ORDER else 99):
            if out:
                out.append("E")
            out.append("H" + g)
            items = groups[g]
            half = (len(items) + 1) // 2
            for i in range(half):
                left = items[i]
                line = "  \x01%d\x02%s\x03" % (self.index[left.id], help_escape(left.names[0]))
                if i + half < len(items):
                    right = items[i + half]
                    line += " " * max(2, 36 - len(left.names[0]) - 2) + "\x01%d\x02%s\x03" % (
                        self.index[right.id], help_escape(right.names[0]))
                out.append("L" + line)
        return out

    def write(self, path):
        ordered = self.ref.ordered()
        bodies = []
        for t in ordered:
            if t.id == "INDEX":
                body = self.generated_index()
            elif t.id == "TASKS":
                body = self.generated_tasks()
            else:
                body = self.body(t)
            bodies.append("\n".join(body).encode("cp437"))
        names = sorted(((n.upper(), self.index[t.id]) for t in ordered for n in t.names), key=lambda x: x[0])
        text = bytearray()

        def put(b):
            off = len(text)
            text.extend(b + b"\0")
            return off

        table = []
        for t, body in zip(ordered, bodies):
            flags = (FLAG_KEYWORD if t.kind != "page" else 0) | (FLAG_NONAV if t.nonav else 0)
            title = put(t.title.encode("cp437"))
            off = put(body)
            table.append(struct.pack("<IIII", title, off, len(body), flags))
        name_table = [struct.pack("<II", put(n.encode("cp437")), i) for n, i in names]
        specials = [self.index[self.ref.find(n).id] for n in ("CONTENTS", "INDEX", "USING HELP")]
        header_size = 8 + 4 * 9
        topics_off = header_size
        names_off = topics_off + 16 * len(table)
        text_off = names_off + 8 * len(name_table)
        header = MAGIC + struct.pack("<9I", len(table), len(name_table), topics_off, names_off, text_off, len(text),
                                     *specials)
        data = header + b"".join(table) + b"".join(name_table) + bytes(text)
        write_if_changed(path, data)

GROUP_ORDER = [
    "Program flow", "Procedures", "Variables and types", "Arrays", "Numbers", "Strings", "Text screen",
    "Keyboard", "Graphics", "Sound", "Files", "Devices", "Errors", "Events", "Time", "Memory and ports",
    "System", "Metacommands", "Operators",
]

# ------------------------------------------------------------------------------------------------------ the manual

def anchor(t):
    return "rb-" + re.sub(r"[^a-z0-9]+", "-", t.id.lower().replace("$", " dollar ")).strip("-")

ADOC_ESCAPES = {"*": "{asterisk}", "^": "{caret}", "+": "{plus}", "~": "{tilde}", "[": "{startsb}",
                "]": "{endsb}", "#": "pass:[#]", "_": "pass:[_]",
                "|": "{vbar}"}

class AdocWriter:
    def __init__(self, ref):
        self.ref = ref

    def code(self, s):
        if not s:
            return ""
        if "+" in s or "`" in s:
            # A passthrough cannot hold a plus sign at its ends: the characters as attributes, in unconstrained code.
            text = "".join({"`": "{backtick}", "\\": "{backslash}"}.get(c, ADOC_ESCAPES.get(c, c)) for c in s)
            return "``" + text.replace(" ", KEEP) + "``"
        return "`+" + s.replace(" ", KEEP) + "+`"

    def rich(self, text, where, in_table=False):
        out = []
        for piece in inline(text, where):
            if piece[0] == "text":
                out.append("".join(ADOC_ESCAPES.get(c, c) for c in piece[1]))
            elif piece[0] == "code":
                code = piece[1]
                if in_table:
                    code = code.replace("|", "\\|")
                out.append(self.code(code))
            else:
                target = self.ref.find(piece[2])
                shown = "".join(ADOC_ESCAPES.get(c, c) for c in piece[1]).replace(" ", KEEP)
                where = manual_anchor(target)
                out.append("<<%s,%s>>" % (where, shown) if where else shown)  # the keys are the help's alone
        return "".join(out)

    def text(self, lines, where, continued=False, sections=False):
        """Text as AsciiDoc blocks; continued joins them to a list item with '+' lines, and sections makes headings
        the sections of a chapter."""
        parts = []
        for b in blocks(lines, where):
            if b[0] == "para":
                parts.append([self.rich(b[1], where)])
            elif b[0] == "item":
                parts.append(["* " + self.rich(b[1], where)])
            elif b[0] == "heading" and sections:
                parts.append(["=== " + self.rich(b[1], where)])
            elif b[0] == "heading":
                parts.append(["*" + self.rich(b[1], where) + "*"])
            elif b[0] == "terms":
                lines_ = []
                for n, (term, text) in enumerate(b[1]):
                    lines_ += ([""] if n else []) + [self.rich(term, where) + "::", self.rich(text, where)]
                parts.append(lines_)
            elif b[0] == "literal":
                lit = [line for line in b[1]]
                indent = min(len(l) - len(l.lstrip()) for l in lit if l.strip())
                parts.append(["...."] + [l[indent:] for l in lit] + ["...."])
            elif b[0] == "table":
                parts.append(self.table(b[1], where))
            elif b[0] == "errorlist":
                rows = [["Number", "Message", "When"]]
                for n, text in sorted(b[1]):
                    rows.append([str(n), self.ref.error_messages[n], text])
                parts.append(self.table(rows, where, raw_cols=(0, 1), cols="1,4,8"))
            elif b[0] == "ascii":
                parts.append(self.ascii())
        out = []
        for i, p in enumerate(parts):
            if i:
                if continued:
                    out.append("+")
                elif not (p[0].startswith("* ") and parts[i - 1][0].startswith("* ")):
                    out.append("")
            out += p
        return out

    def table(self, rows, where, raw_cols=(), cols=None):
        n = len(rows[0])
        out = ['[cols="%s",options="header"]' % (cols or ",".join(["1"] * n)), "|==="]
        for r, row in enumerate(rows):
            cells = []
            for c, cell in enumerate(row):
                if c in raw_cols:
                    cells.append("".join(ADOC_ESCAPES.get(ch, ch) for ch in cell))
                else:
                    cells.append(self.rich(cell, where, True))
            out.append("|" + " |".join(cells))
            if r == 0:
                out.append("")
        out.append("|===")
        return out

    def ascii(self):
        """The printable characters of ASCII, whose glyphs the manual's fonts have, and the control codes' names."""
        names = ["NUL", "SOH", "STX", "ETX", "EOT", "ENQ", "ACK", "BEL", "BS", "HT", "LF", "VT", "FF", "CR", "SO",
                 "SI", "DLE", "DC1", "DC2", "DC3", "DC4", "NAK", "SYN", "ETB", "CAN", "EM", "SUB", "ESC", "FS", "GS",
                 "RS", "US"]
        out = ['[cols="1,1,2,1,1,2,1,1,2,1,1,2",options="header"]', "|==="]
        out.append("|" + " |".join(["Dec", "Hex", "Char"] * 4))
        out.append("")
        for row in range(32):
            cells = []
            for col in range(4):
                code = col * 32 + row
                if code < 32:
                    ch = names[code]
                elif code == 32:
                    ch = "space"
                elif code == 127:
                    ch = "DEL"
                else:
                    ch = "`+" + chr(code) + "+`" if chr(code) not in "+`|" else "{" + {
                        "+": "plus", "`": "backtick", "|": "vbar"}[chr(code)] + "}"
                cells += [str(code), "%02X" % code, ch]
            out.append("|" + " |".join(cells))
        out.append("|===")
        return out

    def entry(self, t):
        w = t.where
        out = ["[[%s]]" % anchor(t), "[.function]", "=== " + self.heading(t), "", "[horizontal.entry,labelwidth=18]",
               "Synopsis::", "+", "...."] + t.sections.get("syntax", []) + ["....", ""]
        out.append("Description::")
        desc = self.text(t.sections.get("summary", []), w, True)
        args = dlist(t.sections.get("args", []), w)
        if args:
            desc.append("+")
            desc.append('[cols="2,5",frame=none,grid=none]')
            desc.append("|===")
            for term, text in args:
                desc.append("|" + self.code(term.replace("|", "\\|")) + " |" + self.rich(text, w, True))
            desc.append("|===")
        if t.sections.get("description"):
            desc.append("+")
            desc += self.text(t.sections["description"], w, True)
        out += desc + [""]
        if t.sections.get("returns"):
            out += ["Returns::"] + self.text(t.sections["returns"], w, True) + [""]
        errs = dlist(t.sections.get("errors", []), w, True)
        if errs:
            out.append("Errors::")
            first = True
            for n, text in errs:
                if not first:
                    out.append("+")
                first = False
                out.append("%s (%d): %s" % (self.ref.error_messages[n], n, self.rich(text, w)))
            out.append("")
        see = [self.ref.find(n) for n in t.see]
        see = [s for s in see if manual_anchor(s)]
        if see:
            out.append("See Also::")
            out.append(", ".join("<<%s,%s>>" % (manual_anchor(s), self.rich_name(s.names[0])) for s in see))
            out.append("")
        for i, e in enumerate(t.examples):
            out.append("Example::" if i == 0 else "")
            if i:
                out[-1:] = ["+"]
            out += ["+", "[source,basic]", "----"] + e.code + ["----"]
            if e.output:
                out += ["+", "produces the following:", "+", "...."] + e.output + ["...."]
        out += ["", "Systems::", "RBASIC and compiled programs, on DOS64", ""]
        return out

    def appendix(self, t, head):
        """A page that is also an appendix of the manual, its headings the appendix's sections."""
        return head + ["[appendix]", "[[%s]]" % t.part, "== " + self.heading(t), ""] + \
            self.text(t.sections.get("text", []), t.where, sections=True)

    def rich_name(self, s):
        return "".join(ADOC_ESCAPES.get(c, c) for c in s)

    def heading(self, t):
        return "".join(ADOC_ESCAPES.get(c, c) for c in t.title)

    def write(self, outdir):
        """reference.adoc, the manual's Language Reference chapter, and reference/keywords.adoc, its entries."""
        head = [
            "// SPDX-License-Identifier: GPL-3.0-or-later",
            "//",
            "// This file is part of DOS64.",
            "// Copyright (c) 2026 Natalia Portillo.",
            "//",
        ] + ["// " + line if line else "//" for line in GPL_NOTICE] + [
            "//",
            "// Made by tools/rbasic/mkrbhelp.py from the language reference's source, apps/rbasic/ref, which RBASIC's",
            "// help is made from too: change the topics there and run it with --adoc docs/rbasic, not this file.",
            "",
        ]
        files = {}
        files["reference.adoc"] = head + [
            "[[reference]]", "== Language Reference", "",
            "Each statement, function, operator, metacommand and keyword of RBASIC's language has an entry of its own "
            "here, in alphabetical order; words that work together, as `LBOUND` and `UBOUND`, share one. The same "
            "entries are RBASIC's help, where kbd:[F1] on a word shows its entry.", "",
            "include::reference/keywords.adoc[]",
        ]
        kw = head[:]
        for t in self.ref.keyword_topics():
            kw += self.entry(t)
        files["reference/keywords.adoc"] = kw
        for t in self.ref.pages():
            if t.appendix:
                files[t.appendix + ".adoc"] = self.appendix(t, head)
        return {os.path.join(outdir, k): "\n".join(strip_trailing(v)).rstrip("\n") for k, v in files.items()}

GPL_NOTICE = [
    "This program is free software: you can redistribute it and/or modify",
    "it under the terms of the GNU General Public License as published by",
    "the Free Software Foundation, either version 3 of the License, or",
    "(at your option) any later version.",
    "",
    "This program is distributed in the hope that it will be useful, but",
    "WITHOUT ANY WARRANTY; without even the implied warranty of",
    "MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU",
    "General Public License for more details.",
    "",
    "You should have received a copy of the GNU General Public License",
    "along with this program. If not, see <https://www.gnu.org/licenses/>.",
]

def manual_anchor(t):
    """Where the manual covers a topic: its entry's anchor, a page's chapter, or None for a topic of the help alone."""
    if t.kind != "page":
        return anchor(t)
    return None if t.part in (None, "none") else t.part

KEEP = "\x00"  # a blank within code or a link, where a line of AsciiDoc is not broken

def wrap_adoc(lines, width=120):
    """Lines of AsciiDoc broken at blanks to the width, but within listings and literal blocks."""
    out = []
    block = None
    for line in lines:
        if line in ("....", "----"):
            block = None if block == line else (block or line)
            out.append(line)
            continue
        while block is None and len(line) > width:
            # A line of AsciiDoc that starts with one of these may mean a cell, an item, a title or a block.
            cuts = [i for i in range(1, width + 1) if line[i] == " " and line[i + 1:i + 2] not in "|*.=-+:/['#`{"]
            if not cuts:
                break
            out.append(line[:cuts[-1]])
            line = line[cuts[-1] + 1:]
        out.append(line)
    return [line.replace(KEEP, " ") for line in out]

def strip_trailing(lines):
    out = []
    for line in wrap_adoc(lines):
        line = line.rstrip()
        if not line and out and not out[-1]:
            continue
        out.append(line)
    return out

def add_stubs(ref):
    """Empty topics for the names that links and keywords want and no topic has yet (--partial)."""
    wanted = list(ref.keywords)
    for t in list(ref.topics):
        wanted += t.see
        for key in ("summary", "description", "returns", "text", "args", "errors"):
            for line in t.sections.get(key, []):
                for m in re.finditer(r"\{([^{}|]+)(?:\|([^{}]+))?\}", line):
                    wanted.append((m.group(2) or m.group(1)).strip())
    for name in wanted:
        if not ref.find(name):
            stub = Topic([name], "(not written yet)")
            stub.title = name + " (not written yet)"
            stub.kind = "page"
            stub.part = "none"
            stub.order = 9999
            ref.topics.append(stub)
            ref.by_name[name.upper()] = stub

def write_if_changed(path, data):
    if isinstance(data, str):
        data = data.encode("utf-8")
    if os.path.exists(path) and open(path, "rb").read() == data:
        return
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path + ".new", "wb") as f:
        f.write(data)
    os.replace(path + ".new", path)

def write_examples(ref, outdir):
    """Each example as NAME-n.BAS, with NAME-n.IN (lines typed) and NAME-n.OUT (the screen) when it has them."""
    os.makedirs(outdir, exist_ok=True)
    listing = []
    for t in ref.keyword_topics() + ref.pages():
        for i, e in enumerate(t.examples, 1):
            name = "%s-%d" % (re.sub(r"[^A-Za-z0-9]+", "_", t.id).strip("_") or "X", i)
            write_if_changed(os.path.join(outdir, name + ".BAS"), "\r\n".join(e.code) + "\r\n")
            if e.input is not None:
                write_if_changed(os.path.join(outdir, name + ".IN"), "\n".join(e.input) + "\n")
            if e.output is not None:
                write_if_changed(os.path.join(outdir, name + ".OUT"), "\n".join(e.output))
            if e.pending is not None:
                write_if_changed(os.path.join(outdir, name + ".PEND"), "%d %s" % e.pending)
            listing.append("%s %s" % (name, e.where))
    write_if_changed(os.path.join(outdir, "EXAMPLES.LST"), "\n".join(listing) + "\n")

def main():
    parser = argparse.ArgumentParser(description="Makes RBASIC's help file and reference from apps/rbasic/ref.")
    parser.add_argument("--source", default=os.path.join(ROOT, "apps", "rbasic", "ref"))
    parser.add_argument("--keywords", default=os.path.join(ROOT, "apps", "rbasic", "front", "keywords.h"))
    parser.add_argument("--errors", default=os.path.join(ROOT, "apps", "rbasic", "common"))
    parser.add_argument("--help-file", help="write RBASIC.HLP here")
    parser.add_argument("--adoc", help="write reference.adoc and reference/*.adoc in this directory")
    parser.add_argument("--check-adoc", help="fail when the AsciiDoc in this directory is not what the topics make")
    parser.add_argument("--partial", action="store_true",
                        help="while topics are written: links to topics not written yet go to empty ones, and "
                             "keywords without a topic are not errors")
    parser.add_argument("--files", help="with --partial, read only these files of the source (and help.txt), "
                                        "separated by commas")
    parser.add_argument("--examples", help="write the examples, their input and their output in this directory")
    args = parser.parse_args()

    topics = []
    only = set(args.files.split(",")) | {"help.txt"} if args.files else None
    for name in sorted(os.listdir(args.source)):
        if name.endswith(".txt") and (only is None or name in only):
            parse_file(os.path.join(args.source, name), topics)
    ref = Reference(topics, read_keywords(args.keywords), read_errors(args.errors))
    if args.partial:
        add_stubs(ref)
    ref.check()
    for need in ("CONTENTS", "INDEX", "USING HELP", "TASKS"):
        if not ref.find(need):
            fail_later(args.source, "no topic " + need)
    if errors:
        for e in errors:
            print("mkrbhelp: " + e, file=sys.stderr)
        sys.exit(1)
    if args.help_file:
        HelpWriter(ref).write(args.help_file)
    if args.examples:
        write_examples(ref, args.examples)
    if args.adoc or args.check_adoc:
        outdir = args.adoc or args.check_adoc
        anchors = set()
        for name in os.listdir(outdir):
            if name.endswith(".adoc") and name != "reference.adoc":
                text = open(os.path.join(outdir, name), encoding="utf-8").read()
                anchors |= set(re.findall(r"\[\[([a-z0-9-]+)\]\]", text))
        anchors |= {p.part for p in ref.pages() if p.appendix}
        for p in ref.pages():
            if p.part not in (None, "none") and p.part not in anchors:
                fail_later(p.where, "the manual has no chapter [[%s]]" % p.part)
        if errors:
            for e in errors:
                print("mkrbhelp: " + e, file=sys.stderr)
            sys.exit(1)
        files = AdocWriter(ref).write(outdir)
        stale = []
        for path, text in files.items():
            if args.adoc:
                write_if_changed(path, text)
            elif not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
                stale.append(os.path.relpath(path, ROOT))
        if stale:
            print("mkrbhelp: not what the topics make (run mkrbhelp.py --adoc docs/rbasic): " + ", ".join(stale),
                  file=sys.stderr)
            sys.exit(1)
    if errors:
        for e in errors:
            print("mkrbhelp: " + e, file=sys.stderr)
        sys.exit(1)

if __name__ == "__main__":
    main()