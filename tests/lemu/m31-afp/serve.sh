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
# Serves a folder of the host over AFP with Netatalk for the m31-afp scenario, without root: afpd listens on
# 127.0.0.1 on a port above 1024, in a user namespace whose only user, root, is the host's user, with its own
# /etc/passwd, /etc/group and /etc/shadow bound over the system's in a mount namespace of its own, and fakeid.so
# preloaded so that afpd's changes of user only pretend. Every logon method Netatalk has without PAM is offered:
# DHX2, DHCAST128, 2-Way Randnum exchange, Randnum exchange, Cleartxt Passwrd and No User Authent.
#
# Usage: tests/lemu/m31-afp/serve.sh build     clone and build Netatalk and fakeid.so into $AFP_TOOLS
#        tests/lemu/m31-afp/serve.sh start     write the users, the configuration and the volume's files when
#                                              missing, and start afpd
#        tests/lemu/m31-afp/serve.sh stop      stop afpd
#        tests/lemu/m31-afp/serve.sh status    say whether afpd runs, and on which port
#        tests/lemu/m31-afp/serve.sh check     log on with every method and list the volume, with afptool.py
#        tests/lemu/m31-afp/serve.sh nad VOLUME COMMAND [PATH...]
#                                              run Netatalk's nad in a volume, such as "nad Mac 'ls -l'"
#        tests/lemu/m31-afp/serve.sh guestfwd  print the NET_GUESTFWD of run-vm.sh's net variant that gives the
#                                              guest afpd at 10.0.2.110:548
#
# Users (the passwords Randnum takes are 8 characters at most):
#   alice  Alice123   owns the volume's files
#   bob    Bob4567    another user, of the same group
#   guest             No User Authent, as nobody
#
# The volume "Netatalk" holds the files content.py writes, "Mac" a file whose resource fork and Finder information
# afptool.py sets when afpd starts, and "Locked" one file behind the volume password Vol12345. Files are stored as
# Netatalk does on Linux: Finder information in the extended attribute user.org.netatalk.Metadata, resource forks in
# "._" AppleDouble files beside them.
#
# Environment:
#   AFP_DIR     afpd's files: configuration, users, CNID databases, logs, pid file (default: build/<preset>/lemu/afp)
#   AFP_VOLUME  the folder served (default: $AFP_DIR/volume, written by content.py when missing)
#   AFP_TOOLS   where "build" puts Netatalk (default: build/afp-servers)
#   AFP_PORT    afpd's port on the host (default: 10548)
#   PRESET      build preset whose lemu folder holds AFP_DIR (default: uefi-debug)

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
dir="${AFP_DIR:-$root/build/${PRESET:-uefi-debug}/lemu/afp}"
volume="${AFP_VOLUME:-$dir/volume}"
tools="${AFP_TOOLS:-$root/build/afp-servers}"
port="${AFP_PORT:-10548}"
netatalk="$tools/netatalk"
# PyCryptodome (DES and CAST-128) is in the system's Python.
afptool=(/usr/bin/python3 -I "$here/afptool.py")

NETATALK_TAG=netatalk-4-6-2

build() {
    mkdir -p "$tools/src"
    local src="$tools/src/netatalk"
    [ -d "$src" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch "$NETATALK_TAG" \
        https://github.com/Netatalk/netatalk.git "$src"
    # No PAM (it cannot check other users' passwords without root), no Spotlight, Zeroconf, ACLs, quotas, Kerberos,
    # LDAP or printing; the CNID databases in SQLite, in afpd itself, without cnid_metad. The state and lock folders
    # are fixed when Netatalk is built: they go below $AFP_TOOLS. The AFP test suite comes too.
    meson setup "$tools/netatalk-build" "$src" --prefix="$netatalk" -Dwith-cnid-backends=sqlite \
        -Dwith-pam=false -Dwith-spotlight=false -Dwith-zeroconf=false -Dwith-acls=false -Dwith-quota=false \
        -Dwith-kerberos=false -Dwith-gssapi=false -Dwith-ldap=false -Dwith-cups=false -Dwith-init-style=none \
        -Dwith-docs= -Dwith-fce=false -Dwith-tcp-wrappers=false -Dwith-cracklib=false -Dwith-install-hooks=false \
        -Dwith-statedir-creation=true -Dwith-statedir-path="$netatalk/var/lib/netatalk" \
        -Dwith-lockfile-path="$netatalk/var/lock" -Dwith-dbus-daemon-path=/nonexistent -Dwith-testsuite=true \
        --reconfigure > /dev/null
    ninja -C "$tools/netatalk-build" > /dev/null
    ninja -C "$tools/netatalk-build" install > /dev/null
    mkdir -p "$netatalk/var/lock"
    clang -shared -fPIC -O2 -o "$tools/fakeid.so" "$here/fakeid.c"
}

# Runs a command as afpd runs: in the user namespace, with the scenario's users.
in_namespace() {
    unshare -r -m --propagation private sh -c '
        mount --bind "$1/etc/passwd" /etc/passwd && mount --bind "$1/etc/group" /etc/group &&
        mount --bind "$1/etc/shadow" /etc/shadow && shift && exec env LD_PRELOAD="$FAKEID" "$@"' \
        sh "$dir" "$@"
}

write_config() {
    mkdir -p "$dir/etc" "$dir/cnid" "$dir/home/alice" "$dir/home/bob"
    local hash_a hash_b
    hash_a="$(openssl passwd -6 -salt dos64m31 Alice123)"
    hash_b="$(openssl passwd -6 -salt dos64m31 Bob4567)"
    cat > "$dir/etc/passwd" << USERS
root:x:0:0:root:/root:/bin/sh
alice:x:1001:1001:Alice:$dir/home/alice:/bin/sh
bob:x:1002:1001:Bob:$dir/home/bob:/bin/sh
nobody:x:65534:65534:Nobody:/:/bin/sh
USERS
    cat > "$dir/etc/group" << GROUPS
root:x:0:
users:x:1001:alice,bob
nobody:x:65534:
GROUPS
    cat > "$dir/etc/shadow" << SHADOW
root:!:20000::::::
alice:$hash_a:20000::::::
bob:$hash_b:20000::::::
nobody:!:20000::::::
SHADOW
    chmod 600 "$dir/etc/shadow"
    cat > "$dir/etc/afp.conf" << CONF
[Global]
afp listen = 127.0.0.1
afp port = $port
server name = DOS64 Netatalk
uam path = $netatalk/lib/netatalk
uam list = uams_dhx2.so uams_dhx.so uams_randnum.so uams_clrtxt.so uams_guest.so
passwd file = $dir/etc/afppasswd
guest account = nobody
vol dbpath = $dir/cnid/
log file = $dir/afpd.log
log level = default:note
afpstats = no
set password = yes

[Netatalk]
volume name = Netatalk
path = $volume
file perm = 0666
directory perm = 0777

[Mac]
volume name = Mac
path = $dir/mac
file perm = 0666
directory perm = 0777

[Locked]
volume name = Locked
path = $dir/locked
password = Vol12345
file perm = 0666
directory perm = 0777
CONF
    # Randnum's passwords, DES-encrypted with the key afppasswd makes beside them.
    rm -f "$dir/etc/afppasswd" "$dir/etc/afppasswd.key"
    FAKEID="$tools/fakeid.so" in_namespace "$netatalk/bin/afppasswd" -r -c -p "$dir/etc/afppasswd" > /dev/null
    FAKEID="$tools/fakeid.so" in_namespace "$netatalk/bin/afppasswd" -r -p "$dir/etc/afppasswd" -a alice \
        -w Alice123 > /dev/null
    FAKEID="$tools/fakeid.so" in_namespace "$netatalk/bin/afppasswd" -r -p "$dir/etc/afppasswd" -a bob \
        -w Bob4567 > /dev/null
}

running() {
    [ -f "$dir/afpd.pid" ] && kill -0 "$(cat "$dir/afpd.pid")" 2> /dev/null
}

start() {
    [ -x "$netatalk/sbin/afpd" ] && [ -f "$tools/fakeid.so" ] || {
        echo "serve.sh: run serve.sh build first" >&2
        return 1
    }
    if running; then
        echo "serve.sh: afpd already runs" >&2
        return 0
    fi
    write_config
    local fresh_mac=0
    [ -d "$volume" ] || python3 -I "$here/content.py" "$volume"
    if [ ! -d "$dir/mac" ]; then
        mkdir -p "$dir/mac"
        printf 'Data fork of a Macintosh file.\r' > "$dir/mac/Mac file.txt"
        fresh_mac=1
    fi
    if [ ! -d "$dir/locked" ]; then
        mkdir -p "$dir/locked"
        printf 'Behind the volume password.\r\n' > "$dir/locked/Secret.txt"
    fi
    # The users are other than the host's: the files must be theirs to write by their modes.
    chmod -R a+rwX "$volume" "$dir/mac" "$dir/locked"
    FAKEID="$tools/fakeid.so" setsid bash -c "$(declare -f in_namespace); dir='$dir'; in_namespace \
        '$netatalk/sbin/afpd' -d -F '$dir/etc/afp.conf'" > "$dir/afpd.out" 2>&1 &
    echo $! > "$dir/afpd.pid"
    local i
    for i in $(seq 50); do
        "${afptool[@]}" status "127.0.0.1:$port" > /dev/null 2>&1 && break
        sleep 0.2
    done
    if ! "${afptool[@]}" status "127.0.0.1:$port" > /dev/null; then
        echo "serve.sh: afpd does not answer on port $port; see $dir/afpd.log and $dir/afpd.out" >&2
        return 1
    fi
    if [ "$fresh_mac" = 1 ]; then
        # A file with a resource fork and Finder information, as a Macintosh leaves it: DOS64 must keep both when it
        # rewrites the data fork.
        python3 -I -c 'import sys; sys.stdout.buffer.write(bytes(range(256)) * 16)' > "$dir/resource.bin"
        "${afptool[@]}" setmeta "127.0.0.1:$port" dhx2 alice Alice123 Mac "Mac file.txt" TEXT ttxt \
            "$dir/resource.bin" 2> /dev/null
    fi
    status
}

stop() {
    local pid i
    [ -f "$dir/afpd.pid" ] || return 0
    pid="$(cat "$dir/afpd.pid")"
    # The pid is the shell's that runs unshare; afpd and its children are in its session.
    pkill -TERM -s "$pid" 2> /dev/null || true
    for i in $(seq 50); do
        pgrep -s "$pid" > /dev/null || break
        sleep 0.2
    done
    pkill -KILL -s "$pid" 2> /dev/null || true
    rm -f "$dir/afpd.pid"
}

status() {
    if running; then
        echo "afpd: runs, session $(cat "$dir/afpd.pid"); AFP on 127.0.0.1:$port; volumes Netatalk ($volume), Mac," \
            "Locked (password Vol12345)"
    else
        echo "afpd: stopped"
    fi
}

check() {
    "${afptool[@]}" status "127.0.0.1:$port"
    local uam
    for uam in dhx2 dhx 2wayrandnum randnum cleartxt; do
        "${afptool[@]}" volumes "127.0.0.1:$port" "$uam" alice Alice123
    done
    "${afptool[@]}" volumes "127.0.0.1:$port" guest
    "${afptool[@]}" ls "127.0.0.1:$port" dhx2 bob Bob4567 Netatalk
    "${afptool[@]}" getmeta "127.0.0.1:$port" dhx2 alice Alice123 Mac "Mac file.txt"
}

case "${1:-}" in
    build) build ;;
    start) start ;;
    stop) stop ;;
    status) status ;;
    check) check ;;
    nad)
        # nad finds the volume by its path: it runs in the volume's folder, on the paths given (default: the folder).
        [ $# -ge 3 ] || { echo "usage: serve.sh nad Netatalk|Mac COMMAND [PATH...]" >&2 && exit 2; }
        case "$2" in
            Netatalk) cd "$volume" ;;
            Mac) cd "$dir/mac" ;;
            *) echo "serve.sh: no volume $2 (Netatalk or Mac)" >&2 && exit 2 ;;
        esac
        shift 2
        cmd=$1
        shift
        [ $# -gt 0 ] || set -- .
        "$netatalk/bin/nad" -F "$dir/etc/afp.conf" $cmd "$@"
        ;;
    guestfwd) echo "10.0.2.110:548-$port" ;;
    *)
        sed -n '/^# Usage:/,/^# Users/p' "$0" | sed '$d; s/^# \{0,1\}//' >&2
        exit 2
        ;;
esac