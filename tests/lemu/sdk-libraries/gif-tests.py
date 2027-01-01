# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# giflib's own tests, from its tests/makefile, which is for a POSIX shell, as DOS64 runs them and the host checks them.
# gifinto's are left out, as its program needs mkstemp(). GIFLIB's utilities run as the package installs them.
#
# gif-tests.py batch <giflib> <directory>: writes into <directory> the inputs of the tests and GT.BAT, which runs them
# in it, each one's output in R\<number>.
# gif-tests.py check <giflib> <results>: compares the outputs copied from R with upstream's check files.

import pathlib
import sys

PICTURES = ["fire", "gifgrid", "porsche", "solid2", "treescap", "treescap-interlaced", "welcome2", "x-trans"]
TOOLS = "C:\\TESTS\\GIF\\"
INSTALLED = "C:\\DEV\\BIN\\"
UTILITIES = ("gifbuild", "gifclrmp", "giffix", "giftext", "giftool")


def tests():
    """The command lines, and the checks: (what, output, expected file or output, whether it is text)."""
    commands = []
    checks = []

    def run(line):
        number = len(commands)
        for utility in UTILITIES:
            line = line.replace(f"@{utility} ", f"{INSTALLED}{utility} ")

        commands.append(line.replace("@", TOOLS) + f" > R\\{number}")
        return number

    def check(what, output, expected, text=False):
        checks.append((what, output, expected, text))

    for name in PICTURES:
        check(f"gif2rgb {name}", run(f"@gif2rgb -1 < {name}.gif"), f"{name}.rgb")
        check(f"giffilter {name}", run(f"@giffilter < {name}.gif | @gif2rgb"), f"{name}.rgb")
        check(f"gifsponge {name}", run(f"@gifsponge < {name}.gif | @gif2rgb"), f"{name}.rgb")
        check(f"giftext {name}", run(f"@giftext < {name}.gif"), f"{name}.dmp", True)
        check(f"gifclrmp {name}", run(f"@gifclrmp < {name}.gif"), f"{name}.map", True)

    check("giftool copies", run("@giftool < gifgrid.gif | @gif2rgb"), "gifgrid.rgb")
    check("giftool deinterlaces", run("@giftool -i on < treescap-interlaced.gif | @gif2rgb"), "treescap.rgb")
    check("giftool interlaces", run("@giftool -ioff < treescap.gif | @gif2rgb"), "treescap-interlaced.rgb")
    check("gif2rgb idempotency", run("@gif2rgb -c 3 -s 100 100 < gifgrid.rgb | @gifbuild -d"), "gifgrid.ico", True)
    check("gifbuild", run("@gifbuild -d < treescap.gif"), "treescap.ico", True)
    first = run("@gifbuild < sample.ico | @gifbuild -d")
    check("gifbuild icon idempotency", run(f"@gifbuild < R\\{first} | @gifbuild -d"), first, True)
    first = run("@gifbuild -d < fire.gif")
    again = run(f"@gifbuild < R\\{first}")
    check("gifbuild animation idempotency", run(f"@gifbuild -d < R\\{again}"), first, True)
    check("gifecho", run("@gifecho -t foobar | @gifbuild -d"), "foobar.ico", True)
    check("giffix", run("@giffix < cut.gif | @gifbuild -d"), "giffixed.ico", True)
    check("gifwedge", run("@gifwedge"), "wedge.gif")

    return commands, checks


def main():
    what, giflib, directory = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
    commands, checks = tests()

    if what == "batch":
        for name in PICTURES:
            (directory / f"{name}.gif").write_bytes((giflib / "pic" / f"{name}.gif").read_bytes())

        (directory / "sample.ico").write_bytes((giflib / "pic" / "sample.ico").read_bytes())
        (directory / "gifgrid.rgb").write_bytes((giflib / "tests" / "gifgrid.rgb").read_bytes())
        # giffix's input, cut short.
        (directory / "cut.gif").write_bytes((giflib / "pic" / "treescap.gif").read_bytes()[:-20])
        lines = ["@ECHO OFF", "MD R", *commands]
        (directory / "GT.BAT").write_bytes("".join(line + "\r\n" for line in lines).encode("ascii"))
        return 0

    def read(path, text):
        data = path.read_bytes() if path.is_file() else None
        return data.replace(b"\r", b"") if text and data is not None else data

    wrong = 0

    for name, output, expected, text in checks:
        result = read(directory / str(output), text)

        if isinstance(expected, int):
            good = read(directory / str(expected), text)
        else:
            good = read(giflib / "tests" / expected, text)

        # As the makefile's sed does.
        if name == "gif2rgb idempotency" and result is not None:
            result = b"\n".join(line.replace(b"off", b"on") if b"sort flag" in line else line
                                for line in result.split(b"\n"))

        if not result or result != good:
            print(f"     wrong output: {name}")
            wrong += 1

    return 1 if wrong else 0


sys.exit(main())