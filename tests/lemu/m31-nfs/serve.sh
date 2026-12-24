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
# Serves a folder of the host over NFS for the m31-nfs scenario, without root: every server listens on 127.0.0.1 on
# ports above 1024, and a user-space portmapper beside each answers for it. Three servers, each exporting /export:
#
#   ganesha  nfs-ganesha: NFSv3 with MOUNT and NLM, and NFSv4.0, 4.1 and 4.2. Its export lives in its memory (FSAL_MEM:
#            FSAL_VFS needs CAP_DAC_READ_SEARCH), filled from the folder when it starts; files keep 2 MiB at most.
#            "serve.sh pull" copies it back to the host.
#   unfs3    unfs3: NFSv3 and MOUNT on one port, serving the folder itself, from a chroot that shows it as /export.
#            No NLM, and no READDIRPLUS (it answers NFS3ERR_NOTSUPP). It also exports /export/Case, an export whose
#            path holds two names, within the first, for UNC names that must reach the longest export.
#   nfs4j    nfs4j's basic server: NFSv3, MOUNT and NFSv4.0, 4.1 and 4.2 on one port, serving the folder itself as
#            /export. No NLM; COMMIT is refused (its writes are all FILE_SYNC).
#
# Usage: tests/lemu/m31-nfs/serve.sh build              clone and build the servers into $NFS_TOOLS
#        tests/lemu/m31-nfs/serve.sh start [server...]  fill the export folder if it is missing, start the servers
#                                                       (all three by default) and their portmappers
#        tests/lemu/m31-nfs/serve.sh stop               stop every server and portmapper started
#        tests/lemu/m31-nfs/serve.sh status             say what runs, on which ports
#        tests/lemu/m31-nfs/serve.sh pull <directory>   copy ganesha's export into a host folder
#        tests/lemu/m31-nfs/serve.sh guestfwd           print the NET_GUESTFWD of run-vm.sh's net variant that gives
#                                                       the guest each server at an address of its own
#
# The guest reaches them as 10.0.2.100 (ganesha), 10.0.2.101 (unfs3) and 10.0.2.102 (nfs4j), with the portmapper on
# port 111 and NFS on 2049 (ganesha's MOUNT on 20048 and NLM on 4045), through run-vm.sh's NET_GUESTFWD; or at
# 10.0.2.2, QEMU's address of the host, on the host's ports themselves, which the client must then be given.
#
# Environment:
#   NFS_DIR        the servers' files: configurations, logs, pid files (default: build/<preset>/lemu/nfs)
#   NFS_EXPORT     the folder exported (default: $NFS_DIR/export, written by content.py when missing)
#   NFS_TOOLS      where "build" puts the servers (default: build/nfs-servers)
#   NFS_BASE_PORT  the first of the eight host ports used (default: 20490): ganesha's NFS, MOUNT, NLM and portmapper,
#                  unfs3's NFS and portmapper, nfs4j's NFS and portmapper
#   PRESET         build preset whose lemu folder holds NFS_DIR (default: uefi-debug)

set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(git -C "$here" rev-parse --show-toplevel)"
dir="${NFS_DIR:-$root/build/${PRESET:-uefi-debug}/lemu/nfs}"
export_dir="${NFS_EXPORT:-$dir/export}"
tools="${NFS_TOOLS:-$root/build/nfs-servers}"
base="${NFS_BASE_PORT:-20490}"
nfstool=(python3 -I "$here/nfstool.py")

ganesha_nfs=$base ganesha_mnt=$((base + 1)) ganesha_nlm=$((base + 2)) ganesha_pm=$((base + 3))
unfs3_nfs=$((base + 4)) unfs3_pm=$((base + 5)) nfs4j_nfs=$((base + 6)) nfs4j_pm=$((base + 7))

UNFS3_TAG=unfs3-0.11.0
GANESHA_TAG=V6.5
NFS4J_TAG=nfs4j-0.28.5

build() {
    mkdir -p "$tools/src"
    local src="$tools/src"
    [ -d "$src/unfs3" ] || git clone -q --depth 1 --branch "$UNFS3_TAG" https://github.com/unfs3/unfs3.git "$src/unfs3"
    (cd "$src/unfs3" && ./bootstrap && ./configure --prefix="$tools/unfs3" && make && make install)

    if [ ! -d "$src/nfs-ganesha" ]; then
        git clone -q --depth 1 --branch "$GANESHA_TAG" https://github.com/nfs-ganesha/nfs-ganesha.git "$src/nfs-ganesha"
        git -C "$src/nfs-ganesha" submodule update -q --init --depth 1 src/libntirpc
    fi
    # Only what an unprivileged NFSv3 and NFSv4 server of FSAL_MEM needs: no rpcbind registration, no D-Bus, no
    # Kerberos, no 9P nor RDMA, and the FSALs of other file systems left out.
    cmake -S "$src/nfs-ganesha/src" -B "$tools/ganesha-build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_INSTALL_PREFIX="$tools/ganesha" -DSTRICT_PACKAGE=OFF \
        -DUSE_FSAL_PROXY_V4=OFF -DUSE_FSAL_PROXY_V3=OFF -DUSE_FSAL_LUSTRE=OFF -DUSE_FSAL_LIZARDFS=OFF \
        -DUSE_FSAL_KVSFS=OFF -DUSE_FSAL_CEPH=OFF -DUSE_FSAL_GPFS=OFF -DUSE_FSAL_XFS=OFF -DUSE_FSAL_GLUSTER=OFF \
        -DUSE_FSAL_NULL=OFF -DUSE_FSAL_RGW=OFF -DUSE_FSAL_SAUNAFS=OFF -DUSE_GSS=OFF -DUSE_DBUS=OFF \
        -DUSE_NFS_RDMA=OFF -DUSE_9P=OFF -DRPCBIND=OFF -DUSE_CAPS=OFF -DUSE_GUI_ADMIN_TOOLS=OFF \
        -DUSE_RADOS_RECOV=OFF -DRADOS_URLS=OFF -D_MSPAC_SUPPORT=OFF -DUSE_UNWIND=OFF -DUSE_RQUOTA=OFF \
        -DUSE_LEGACY_PYTHON_INSTALL=OFF -DUSE_NFSIDMAP=OFF
    cmake --build "$tools/ganesha-build"
    cmake --install "$tools/ganesha-build" > /dev/null

    [ -d "$src/nfs4j" ] || git clone -q --depth 1 --branch "$NFS4J_TAG" https://github.com/dCache/nfs4j.git "$src/nfs4j"
    (cd "$src/nfs4j" && mvn -q -B -Dmaven.repo.local="$tools/m2" -DskipTests -Dspotbugs.skip -Djacoco.skip \
        -pl basic-server -am package)
    mkdir -p "$tools/nfs4j"
    cp "$src/nfs4j/basic-server/target/basic-server.jar" "$tools/nfs4j/"
}

# Waits until a program answers its NULL procedure.
wait_rpc() {
    local i
    for i in $(seq 50); do
        "${nfstool[@]}" ping "127.0.0.1:$1" "$2" "$3" 2> /dev/null && return 0
        sleep 0.2
    done
    echo "serve.sh: program $2 version $3 does not answer on port $1; see the logs in $dir" >&2
    return 1
}

# Starts a portmapper: its name, the address it answers at, and prog:vers:port mappings.
start_portmap() {
    local name=$1 port=$2 address=$3
    shift 3
    setsid "${nfstool[@]}" portmap "127.0.0.1:$port" "$address" "$@" > "$dir/$name-portmap.log" 2>&1 &
    echo $! > "$dir/$name-portmap.pid"
    wait_rpc "$port" 100000 2
}

start_ganesha() {
    [ -x "$tools/ganesha/bin/ganesha.nfsd" ] || { echo "serve.sh: run serve.sh build first" >&2; return 1; }
    mkdir -p "$dir/ganesha/recovery"
    cat > "$dir/ganesha/ganesha.conf" << CONF
NFS_CORE_PARAM {
    Bind_addr = 127.0.0.1;
    NFS_Port = $ganesha_nfs;
    MNT_Port = $ganesha_mnt;
    NLM_Port = $ganesha_nlm;
    Enable_UDP = false;
    Protocols = 3, 4;
    Plugins_Dir = "$tools/ganesha/lib/ganesha";
    Allow_Set_Io_Flusher_Fail = true;
}
NFSV4 {
    Graceless = true;
    RecoveryRoot = "$dir/ganesha/recovery";
    Minor_Versions = 0, 1, 2;
}
MEM {
    Inode_Size = 2097152;
}
EXPORT {
    Export_Id = 1;
    Path = "/export";
    Pseudo = "/export";
    Access_Type = RW;
    Squash = No_Root_Squash;
    SecType = sys;
    Protocols = 3, 4;
    Transports = TCP;
    FSAL { Name = MEM; }
}
LOG {
    Default_Log_Level = EVENT;
}
CONF
    rm -f "$dir/ganesha.pid"
    LD_LIBRARY_PATH="$tools/ganesha/lib" "$tools/ganesha/bin/ganesha.nfsd" -L "$dir/ganesha/ganesha.log" \
        -f "$dir/ganesha/ganesha.conf" -p "$dir/ganesha.pid"
    wait_rpc "$ganesha_nfs" 100003 4
    wait_rpc "$ganesha_mnt" 100005 3
    "${nfstool[@]}" push "127.0.0.1:$ganesha_nfs,$ganesha_mnt" /export "$export_dir" "$dir/owners"
    start_portmap ganesha "$ganesha_pm" 10.0.2.100 100003:3:2049 100003:4:2049 100005:1:20048 100005:3:20048 \
        100021:4:4045
}

start_unfs3() {
    [ -x "$tools/unfs3/sbin/unfsd" ] || { echo "serve.sh: run serve.sh build first" >&2; return 1; }
    # unfs3 exports host paths: a chroot of /usr, /etc and the folder shows the folder as /export.
    local chroot="$dir/unfs3/root"
    mkdir -p "$chroot"/{usr,etc,export,run,opt}
    for link in lib lib64 bin sbin; do ln -sfn "usr/$link" "$chroot/$link"; done
    printf '%s\n' "/export 127.0.0.1(rw,no_root_squash,insecure)" "/export/Case 127.0.0.1(rw,no_root_squash,insecure)" \
        > "$dir/unfs3/exports"
    rm -f "$dir/unfs3/unfsd.pid"
    unshare -U --map-current-user -m --keep-caps --propagation private sh -c '
        mount --rbind /usr "$1/usr" && mount --bind /etc "$1/etc" && mount --bind "$2" "$1/export" &&
        mount --bind "$3" "$1/run" && mount --bind "$4" "$1/opt" &&
        exec chroot "$1" /opt/sbin/unfsd -u -t -p -n "$5" -m "$5" -l 127.0.0.1 -e /run/exports -i /run/unfsd.pid' \
        sh "$chroot" "$export_dir" "$dir/unfs3" "$tools/unfs3" "$unfs3_nfs" > "$dir/unfs3/unfsd.log" 2>&1
    wait_rpc "$unfs3_nfs" 100003 3
    cp "$dir/unfs3/unfsd.pid" "$dir/unfs3.pid"
    start_portmap unfs3 "$unfs3_pm" 10.0.2.101 100003:3:2049 100005:1:2049 100005:3:2049
}

start_nfs4j() {
    [ -f "$tools/nfs4j/basic-server.jar" ] || { echo "serve.sh: run serve.sh build first" >&2; return 1; }
    # nfs4j exports paths below its root: a root holding only the folder, bound in a mount namespace, as /export.
    mkdir -p "$dir/nfs4j/root/export"
    echo "/export 127.0.0.1(rw,no_root_squash)" > "$dir/nfs4j/exports"
    setsid unshare -U --map-current-user -m --keep-caps --propagation private sh -c '
        mount --bind "$1" "$2/root/export" &&
        exec java -jar "$3" -root "$2/root" -exports "$2/exports" -port "$4"' \
        sh "$export_dir" "$dir/nfs4j" "$tools/nfs4j/basic-server.jar" "$nfs4j_nfs" > "$dir/nfs4j/nfs4j.log" 2>&1 &
    echo $! > "$dir/nfs4j.pid"
    # nfs4j tries for eight seconds to register with a portmapper on port 111 before it serves.
    local i
    for i in $(seq 30); do
        "${nfstool[@]}" ping "127.0.0.1:$nfs4j_nfs" 100003 4 2> /dev/null && break
        sleep 1
    done
    wait_rpc "$nfs4j_nfs" 100003 4
    start_portmap nfs4j "$nfs4j_pm" 10.0.2.102 100003:3:2049 100003:4:2049 100005:1:2049 100005:3:2049
}

start() {
    local servers=("$@")
    [ ${#servers[@]} -gt 0 ] || servers=(ganesha unfs3 nfs4j)
    mkdir -p "$dir"
    if [ ! -d "$export_dir" ]; then
        python3 -I "$here/content.py" "$export_dir" "$dir/owners"
    fi
    touch "$dir/owners"
    local server
    for server in "${servers[@]}"; do
        case "$server" in
            ganesha | unfs3 | nfs4j)
                if [ -f "$dir/$server.pid" ] && kill -0 "$(cat "$dir/$server.pid")" 2> /dev/null; then
                    echo "serve.sh: $server already runs" >&2
                    continue
                fi
                "start_$server"
                ;;
            *)
                echo "serve.sh: unknown server $server (ganesha, unfs3 or nfs4j)" >&2
                return 2
                ;;
        esac
    done
    status
}

stop_pid() {
    local file=$1 pid i
    [ -f "$file" ] || return 0
    pid="$(cat "$file")"
    if kill "$pid" 2> /dev/null; then
        for i in $(seq 50); do
            kill -0 "$pid" 2> /dev/null || break
            sleep 0.2
        done
        kill -0 "$pid" 2> /dev/null && kill -KILL "$pid" 2> /dev/null
    fi
    rm -f "$file"
}

stop() {
    local name
    for name in ganesha unfs3 nfs4j; do
        stop_pid "$dir/$name-portmap.pid"
        stop_pid "$dir/$name.pid"
    done
    rm -f "$dir/unfs3/unfsd.pid"
}

status() {
    local name state
    for name in ganesha unfs3 nfs4j; do
        state=stopped
        if [ -f "$dir/$name.pid" ] && kill -0 "$(cat "$dir/$name.pid")" 2> /dev/null; then
            state="runs, pid $(cat "$dir/$name.pid")"
        fi
        case "$name" in
            ganesha)
                echo "ganesha: $state; NFS $ganesha_nfs, MOUNT $ganesha_mnt, NLM $ganesha_nlm, portmapper $ganesha_pm"
                ;;
            unfs3) echo "unfs3: $state; NFS and MOUNT $unfs3_nfs, portmapper $unfs3_pm" ;;
            nfs4j) echo "nfs4j: $state; NFS and MOUNT $nfs4j_nfs, portmapper $nfs4j_pm" ;;
        esac
    done
}

guestfwd() {
    echo "10.0.2.100:111-$ganesha_pm 10.0.2.100:2049-$ganesha_nfs 10.0.2.100:20048-$ganesha_mnt" \
        "10.0.2.100:4045-$ganesha_nlm 10.0.2.101:111-$unfs3_pm 10.0.2.101:2049-$unfs3_nfs" \
        "10.0.2.102:111-$nfs4j_pm 10.0.2.102:2049-$nfs4j_nfs"
}

case "${1:-}" in
    build) build ;;
    start) shift && start "$@" ;;
    stop) stop ;;
    status) status ;;
    pull) [ $# -eq 2 ] && "${nfstool[@]}" pull "127.0.0.1:$ganesha_nfs,$ganesha_mnt" /export "$2" ;;
    guestfwd) guestfwd ;;
    *)
        sed -n '/^# Usage:/,/^# The guest/p' "$0" | sed '$d; s/^# \{0,1\}//' >&2
        exit 2
        ;;
esac