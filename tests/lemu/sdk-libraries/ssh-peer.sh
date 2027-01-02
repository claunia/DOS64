#!/usr/bin/env bash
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
# libssh2's peer: an OpenSSH server of this computer, run as the user on 127.0.0.1 alone, with keys made for the run,
# which only the run's own client keys log into. It writes its port, its host key's SHA-256 in hexadecimal, the user's
# name and the directory the test copies files to into the file $1, and keeps everything in the directory $2.
set -eu

ready=$1
rm -rf "$2"
mkdir -p "$2/files"
dir=$(cd "$2" && pwd)

ssh-keygen -q -t ecdsa -b 256 -N '' -f "$dir/host"
ssh-keygen -q -t ecdsa -b 256 -m PEM -N '' -f "$dir/plain"
ssh-keygen -q -t ecdsa -b 521 -m PEM -N '' -f "$dir/wide"
ssh-keygen -q -t rsa -b 2048 -m PEM -N 'dos64 passphrase' -f "$dir/locked"
cat "$dir/plain.pub" "$dir/wide.pub" "$dir/locked.pub" >"$dir/authorized"

port=$(python3 -I -c 'import socket; s = socket.socket(); s.bind(("127.0.0.1", 0)); print(s.getsockname()[1])')
cat >"$dir/sshd_config" <<CONFIG
Port $port
ListenAddress 127.0.0.1
HostKey $dir/host
AuthorizedKeysFile $dir/authorized
PidFile $dir/sshd.pid
StrictModes no
UsePAM no
PasswordAuthentication no
KbdInteractiveAuthentication no
Subsystem sftp internal-sftp
CONFIG

fingerprint=$(awk '{ print $2 }' "$dir/host.pub" | base64 -d | sha256sum | cut -d ' ' -f 1)
printf '%s %s %s %s\n' "$port" "$fingerprint" "$(id -un)" "$dir/files" >"$ready"
exec /usr/bin/sshd -D -f "$dir/sshd_config" -E "$dir/sshd.log"