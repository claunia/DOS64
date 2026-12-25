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
# Starts a private Samba for the M15 scenario: a share of a scratch directory on the host's port 4445 (or $SMB_PORT),
# as the user running it, who logs on with the password Dos64Test!. Samba runs unprivileged, without root; its files
# go in $SAMBA_DIR, build/<preset>/lemu/samba by default. Stop it with: pkill -f "$SAMBA_DIR", which ends smbd and the
# spoolss workers its printing starts (samba-dcerpcd and its rpcd_ programs).
# SMB_MIN_PROTOCOL and SMB_MAX_PROTOCOL bound its dialects (SMB2_02 and Samba's newest by default): NT1 for both, on
# another port and directory, gives a server that speaks only SMB1, for the SMB1 client. SMB_SIGNING=mandatory gives
# one that requires every message signed, as current Windows does, and SMB_ENCRYPT=required one that encrypts all.
# Its printer share, printer, prints nothing: each job is copied to $SAMBA_DIR/printed, under its spool file's name.

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
dir="${SAMBA_DIR:-$root/build/${PRESET:-uefi-debug}/lemu/samba}"
port="${SMB_PORT:-4445}"
min_protocol="${SMB_MIN_PROTOCOL:-SMB2_02}"
max_protocol="${SMB_MAX_PROTOCOL:+  server max protocol = $SMB_MAX_PROTOCOL}"
signing="${SMB_SIGNING:+  server signing = $SMB_SIGNING}"
encrypt="${SMB_ENCRYPT:+  server smb encrypt = $SMB_ENCRYPT}"
user="$(id -un)"

mkdir -p "$dir"/{pid,lock,state,cache,private,ncalrpc,share/"Sub Dir",spool,printed}

cat > "$dir/smb.conf" <<CONF
[global]
  smb ports = $port
  pid directory = $dir/pid
  lock directory = $dir/lock
  state directory = $dir/state
  cache directory = $dir/cache
  private dir = $dir/private
  ncalrpc dir = $dir/ncalrpc
  log file = $dir/log.%m
  server role = standalone server
  map to guest = Bad User
  disable netbios = yes
  load printers = no
  printcap name = /dev/null
  server min protocol = $min_protocol
$max_protocol
$signing
$encrypt
[share]
  path = $dir/share
  read only = no
  force user = $user
[printer]
  path = $dir/spool
  printable = yes
  printing = bsd
  print command = cp %s $dir/printed/; rm %s
  lpq command = true
  lprm command = true
  force user = $user
CONF

printf 'Hello from Samba\r\n' > "$dir/share/Long file name.txt"
printf 'deep\r\n' > "$dir/share/Sub Dir/inner.txt"
printf 'Dos64Test!\nDos64Test!\n' | pdbedit -s "$dir/smb.conf" -a -u "$user" -t > /dev/null
# smbd runs in a session of its own: with --no-process-group, it would otherwise end, as it stops, the process group of
# the script or shell that started it, and so whatever stops it with pkill -f.
setsid -w smbd -D --no-process-group -l "$dir" -s "$dir/smb.conf"
echo "Samba serves $dir/share on port $port as $user, password Dos64Test!"