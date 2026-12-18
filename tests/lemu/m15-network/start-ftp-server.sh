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
# Starts an FTP server for FTP's test: ProFTPD as the user running it, on the host's 127.0.0.1, which the VM reaches
# as 10.0.2.2. Port 2121 (or $FTP_PORT) takes plain FTP and explicit FTPS (AUTH TLS), or only FTPS with
# FTP_TLS_REQUIRED=on; port 2990 (or $FTPS_PORT) speaks implicit FTPS. FTP_TLS_PROTOCOL=TLSv1.2 limits TLS to
# that version. Passive ports are 30000 to 30009. One user,
# dos64 with password Dos64Test!, sees $FTP_DIR/root, which starts with a test file. Its certificate is self-signed,
# for dos64test.local, so FTP shows it and asks whether to accept it. ProFTPD requires data connections to resume the
# control connection's TLS session. Everything goes in $FTP_DIR, build/<preset>/lemu/ftp by default. Stop it with:
# kill "$(cat "$FTP_DIR/proftpd.pid")".

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
dir="${FTP_DIR:-$root/build/${PRESET:-uefi-debug}/lemu/ftp}"
port="${FTP_PORT:-2121}"
implicit="${FTPS_PORT:-2990}"
user="$(id -un)"
group="$(id -gn)"

mkdir -p "$dir/root"

if [ ! -f "$dir/server.pem" ]; then
    openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -days 3650 -subj "/CN=dos64test.local" \
        -addext "subjectAltName=DNS:dos64test.local" -keyout "$dir/server.key" -out "$dir/server.pem" 2> /dev/null
fi

if [ ! -f "$dir/root/HELLO.TXT" ]; then
    printf 'Hello from the FTP server.\r\n' > "$dir/root/HELLO.TXT"
    head -c 3000000 /dev/urandom > "$dir/root/BIG.BIN"
fi

printf 'dos64:%s:%s:%s::%s:/bin/false\n' "$(openssl passwd -6 'Dos64Test!')" "$(id -u)" "$(id -g)" "$dir/root" \
    > "$dir/ftpd.passwd"
printf '%s:x:%s:\n' "$group" "$(id -g)" > "$dir/ftpd.group"
chmod 600 "$dir/ftpd.passwd" "$dir/ftpd.group" "$dir/server.key"

common() {
    cat << CONFIG
AuthOrder mod_auth_file.c
AuthUserFile $dir/ftpd.passwd
AuthGroupFile $dir/ftpd.group
RequireValidShell off
AllowOverwrite on
Umask 022
PassivePorts 30000 30009
<IfModule mod_tls.c>
    TLSEngine on
    TLSLog $dir/tls.log
    TLSProtocol ${FTP_TLS_PROTOCOL:-TLSv1.2 TLSv1.3}
    TLSECCertificateFile $dir/server.pem
    TLSECCertificateKeyFile $dir/server.key
    TLSVerifyClient off
CONFIG
}

{
    cat << CONFIG
ServerName "DOS64 test"
ServerType standalone
DefaultServer on
DefaultAddress 127.0.0.1
SocketBindTight on
UseIPv6 off
Port $port
User $user
Group $group
PidFile $dir/proftpd.pid
ScoreboardFile $dir/proftpd.scoreboard
DelayTable none
WtmpLog off
TransferLog none
SystemLog $dir/proftpd.log
<IfModule mod_ctrls.c>
    ControlsEngine off
</IfModule>
UseReverseDNS off
CONFIG
    common
    echo "    TLSRequired ${FTP_TLS_REQUIRED:-off}"
    echo "</IfModule>"
    echo "<VirtualHost 127.0.0.1>"
    echo "Port $implicit"
    common
    echo "    TLSOptions UseImplicitSSL"
    echo "    TLSRequired on"
    echo "</IfModule>"
    echo "</VirtualHost>"
} > "$dir/proftpd.conf"

proftpd -t -c "$dir/proftpd.conf" > "$dir/proftpd.check" 2>&1 || { cat "$dir/proftpd.check"; exit 1; }
nohup proftpd -n -c "$dir/proftpd.conf" > "$dir/proftpd.out" 2>&1 &
sleep 1
echo "FTP server on 127.0.0.1 port $port (FTPS implicit on $implicit), user dos64, files in $dir/root"