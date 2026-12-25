#!/usr/bin/env bash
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
# A Hayes modem on the host's side of a serial port, for console.sh's test of the TERMINAL sample: socat runs it with
# the port on its standard input and output. It echoes what it is sent, answers AT, ATZ and ATH with OK and ATDT with
# CONNECT and a greeting from the "host" it reached; online, it echoes the data back until +++ brings back its
# commands. Everything it receives is written to the file it is given, for the test to read.
#
# Usage: modem.sh <log>

log="$1"
online=0
plus=0
line=""

: >"$log"

while IFS= read -r -s -n1 -d '' c; do
    printf '%s' "$c" >>"$log"

    if [ "$online" = 1 ]; then
        # Online: three plus signs go back to the commands; anything else comes back as the remote end's echo.
        if [ "$c" = "+" ]; then
            plus=$((plus + 1))

            if [ "$plus" = 3 ]; then
                online=0
                plus=0
                printf '\r\nOK\r\n'
            fi

            continue
        fi

        plus=0
        printf '%s' "$c"
        continue
    fi

    # Commands: echoed as they are typed, and carried out at the carriage return from their AT on, as a modem looks
    # for the AT that starts one; other control characters are dropped.
    if [ "$c" != $'\r' ]; then
        if [[ "$c" == [[:print:]] ]]; then
            printf '%s' "$c"
            line+="$c"
        fi

        continue
    fi

    printf '\r'
    command="${line^^}"
    [[ "$command" == *AT* ]] && command="AT${command#*AT}"

    case "$command" in
        ATDT*)
            printf '\r\nCONNECT 19200\r\n'
            sleep 0.3
            printf 'Welcome to the M33 host, number %s.\r\n' "${command:4}"
            online=1
            ;;
        AT | ATZ* | ATH*) printf '\r\nOK\r\n' ;;
        "") ;;
        *) printf '\r\nERROR\r\n' ;;
    esac

    line=""
done