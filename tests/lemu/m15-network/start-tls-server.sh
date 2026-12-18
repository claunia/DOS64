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
# Starts a TLS server for TLSTEST on the host's port 4443 (or $TLS_PORT), which the VM reaches as 10.0.2.2: OpenSSL's
# s_server answering HTTP with its status page (-www). Its certificate, for dos64test.local, is signed by a test CA
# made here too; both go in $TLS_DIR, build/<preset>/lemu/tls by default, and the CA's certificate, testca.pem, is the
# one TLSTEST's /CA: takes. OpenSSL's options pick the versions: TLS_VERSION=-tls1_2 or -tls1_3 for one alone. Stop it
# with: pkill -f "s_server.*$TLS_DIR".

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
dir="${TLS_DIR:-$root/build/${PRESET:-uefi-debug}/lemu/tls}"
port="${TLS_PORT:-4443}"

mkdir -p "$dir"
cd "$dir"

if [ ! -f server.pem ]; then
    openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -subj "/CN=DOS64 test CA" -keyout testca.key \
        -out testca.pem 2> /dev/null
    openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -subj "/CN=dos64test.local" -keyout server.key \
        -out server.csr 2> /dev/null
    printf 'subjectAltName=DNS:dos64test.local\nextendedKeyUsage=serverAuth\n' > server.ext
    openssl x509 -req -in server.csr -CA testca.pem -CAkey testca.key -CAcreateserial -days 3650 \
        -extfile server.ext -out server.pem 2> /dev/null
fi

nohup openssl s_server -quiet -accept "$port" -www -cert server.pem -key server.key -cert_chain testca.pem \
    ${TLS_VERSION:-} > "$dir/s_server.log" 2>&1 &
echo "TLS server for dos64test.local on port $port; its CA is $dir/testca.pem"