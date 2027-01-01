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
# libwebp's tests of decoding, from libwebp-test-data, as its test_dwebp.sh runs them, which is for a POSIX shell: dwebp
# writes each image in each format, and its MD5 sum must be the one listed.
#
# webp-tests.py batch <data> <file>: writes into <file> the batch file that decodes, in the images' directory, each
# output in R\<number>.
# webp-tests.py check <data> <results>: compares the outputs copied from R with the MD5 sums.

import hashlib
import pathlib
import sys


def tests(data):
    """The MD5 sum, image and format of each output, as libwebp_tests.md5 lists them."""
    for line in (data / "libwebp_tests.md5").read_text(encoding="ascii").splitlines():
        expected, name = line.split()
        image, kind = name.rsplit(".", 1)
        yield expected, image, kind


def main():
    what, data, path = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])

    if what == "batch":
        lines = ["@ECHO OFF", "MD R"]
        # With threads, which the check program's decoding also does without.
        lines += [f"C:\\TESTS\\WEBP\\DWEBP -quiet -mt -{kind} -o R\\{number} {image}"
                  for number, (_, image, kind) in enumerate(tests(data))]
        path.write_bytes("".join(line + "\r\n" for line in lines).encode("ascii"))
        return 0

    wrong = 0
    count = 0

    for number, (expected, image, kind) in enumerate(tests(data)):
        output = path / str(number)
        count += 1

        if not output.is_file() or hashlib.md5(output.read_bytes()).hexdigest() != expected:
            print(f"     wrong output: {image} as {kind}")
            wrong += 1

    print(f"     {count - wrong} of {count} outputs right")
    return 1 if wrong or not count else 0


sys.exit(main())