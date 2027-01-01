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
# Makes the DOS64 batch file of libjpeg-turbo's own tests of cjpeg, djpeg and jpegtran, and the list of the MD5 sums
# their outputs must have, from the CTestTestfile.cmake that the build of its tools writes.
#
# Usage: jpeg-tests.py <build directory> <batch file> <sums file>
#
# The batch runs in a directory with the test images in IMAGES, and copies each output to check to R\<number>.

import re
import sys

build, batch_path, sums_path = sys.argv[1:4]
argument = re.compile(r'"((?:[^"\\]|\\.)*)"')
tool = re.compile(r'^(cjpeg|djpeg|jpegtran)(12|16)?-static-')
batch = ['@ECHO OFF', 'MD R']
sums = []

with open(build + '/CTestTestfile.cmake') as tests:
    for line in tests:
        if not line.startswith('add_test('):
            continue

        words = argument.findall(line)

        if not words:
            words = re.findall(r'add_test\(\[=\[(.*?)\]=\]', line)

        name = words[0]

        if not tool.match(name):
            continue

        program = words[1].replace('\\', '/').rsplit('/', 1)[1]

        if program.startswith('md5cmp'):
            expected, output = words[2], words[3]
            number = len(sums) + 1
            batch.append(f'COPY /B {output} R\\{number} >NUL')
            sums.append(f'{expected} {number} {name}')
        else:
            command = [program.split('-static')[0].upper()]

            for word in words[2:]:
                if '/testimages/' in word:
                    word = 'IMAGES\\' + word.rsplit('/', 1)[1]

                command.append(word)

            batch.append('C:\\TESTS\\JPEG\\' + ' '.join(command) + f' >& LOG.TXT || ECHO jpeg failed {name} > AUX')

with open(batch_path, 'w', newline='\r\n') as out:
    out.write('\n'.join(batch) + '\n')

with open(sums_path, 'w') as out:
    out.write('\n'.join(sums))