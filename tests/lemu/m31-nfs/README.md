# M31: NFS exports of the host

Checks NFS.IFS against exports of the host, mapped to drives: the servers and what they export, then NFSv3's steps on
DOS64 (below, "DOS64's steps"), and NFSv4.0's and 4.1's.

## The servers

Every server runs as the user, without root and without changing the system: it listens on 127.0.0.1, on ports above
1024, and a user-space portmapper (`nfstool.py portmap`) answers for it, since rpcbind wants port 111. None is part of
DOS64; they are built from their sources and run on the host only.

| Server                | Version | License           | Protocols                                        | Export      |
|-----------------------|---------|-------------------|--------------------------------------------------|-------------|
| nfs-ganesha, FSAL_MEM | V6.5    | LGPL-3.0-or-later | NFSv3, MOUNT 1 and 3, NLM 4, NFSv4.0, 4.1, 4.2   | in memory   |
| unfs3                 | 0.11.0  | BSD-3-Clause      | NFSv3, MOUNT 1 and 3                             | the folder  |
| nfs4j's basic server  | 0.28.5  | LGPL-2.0-or-later | NFSv3, MOUNT 1 and 3, NFSv4.0, 4.1, 4.2          | the folder  |

ganesha's own libntirpc is BSD-3-Clause; nfs4j's dependencies, which Maven fetches, are under their own licenses.

Each exports `/export`, AUTH_SYS only, `no_root_squash`:

- **ganesha** is the complete server: both versions, NLM's locks, and owners other than the user. Its FSAL_VFS, which
  serves a folder, opens files by handle (`open_by_handle_at`), which needs `CAP_DAC_READ_SEARCH`; a user namespace
  does not give it, as the kernel takes only directories from an unprivileged caller. So its export is FSAL_MEM's,
  in its memory: `serve.sh start` fills it from the folder over NFSv3, and `serve.sh pull` copies it back. FSAL_MEM
  keeps 2 MiB of each file at most (it reads the rest as `a`s): keep larger files off this export. NLM needs no
  rpc.statd for the non-monitored locks (`NLM4_NM_LOCK`), as PC-NFS took them; monitored ones (`NLM4_LOCK`) get
  `NLM4_DENIED_NOLOCKS`, as ganesha cannot reach a statd.
- **unfs3** serves the folder itself, so the host sees at once what DOS64 writes; it runs in a chroot that shows the
  folder as `/export`. It has no NLM and no READDIRPLUS: it answers `NFS3ERR_NOTSUPP` (10004), and the client must
  then list with READDIR. As it cannot change users, every file is the user's.
- **nfs4j**'s basic server serves the folder too, NFSv4 included, on one port. It is an example server: COMMIT fails,
  which a client avoids as every WRITE comes back `FILE_SYNC`; it has no NLM. It reads the folder's tree when it starts.

Linux's NFS client mounts only as root, so the servers are checked with `nfstool.py`, a user-space client written from
the RFCs, and with libnfs's `nfs-ls`, `nfs-cp` and `nfs-cat` where installed.

## Ports and addresses

`serve.sh` takes eight ports from `NFS_BASE_PORT` (20490). Through run-vm.sh's `NET_GUESTFWD`, which
`serve.sh guestfwd` prints, the guest sees each server at an address of its own with the usual ports, and its
portmapper answers with them:

| Server  | Guest address | Portmapper | NFS  | MOUNT | NLM  | Host ports (NFS, MOUNT, NLM, portmapper) |
|---------|---------------|------------|------|-------|------|------------------------------------------|
| ganesha | 10.0.2.100    | 111        | 2049 | 20048 | 4045 | 20490, 20491, 20492, 20493               |
| unfs3   | 10.0.2.101    | 111        | 2049 | 2049  |      | 20494 (NFS and MOUNT), 20495             |
| nfs4j   | 10.0.2.102    | 111        | 2049 | 2049  |      | 20496 (NFS and MOUNT), 20497             |

The guest also reaches the host's ports at 10.0.2.2, QEMU's address of the host, but the portmappers' answers are the
guest's ports above, so a client going there must be given the ports itself.

NFS.IFS therefore needs: the portmapper over TCP (version 2's GETPORT; versions 3 and 4's GETADDR also work), MOUNT on
another port than NFS (ganesha), READDIR when READDIRPLUS is refused (unfs3), NFSv4 on 2049 without a portmapper, no
COMMIT after `FILE_SYNC` writes (nfs4j), non-monitored NLM locks (`NLM4_NM_LOCK`, with UNLOCK and TEST), and a way to be
given the ports for the 10.0.2.2 path. Nothing needs a privileged source port: the exports are `insecure`, and the
connections come from QEMU's netcat on 127.0.0.1 anyway.

## Building

The tools: git, autoconf, automake, flex, bison and libtirpc for unfs3; CMake, Ninja, liburcu and libtirpc for
ganesha; Java 17 and Maven for nfs4j, which fetches its dependencies from Maven Central into the build folder.

```sh
tests/lemu/m31-nfs/serve.sh build
```

It clones the pinned versions into `build/nfs-servers` (`NFS_TOOLS`) and builds them there: ganesha without rpcbind,
D-Bus, Kerberos, 9P, RDMA and the FSALs of other file systems.

## The export

`serve.sh start` writes the folder with `content.py` when it is missing (`NFS_EXPORT`, by default
`build/uefi-debug/lemu/nfs/export`). Every file is dated 2026-12-24 12:00:00 UTC:

- `Long file name.txt` (`Hello from NFS`), `Sub Dir\inner.txt`, `Café crème.txt`, `empty.txt`, `Empty dir`;
- `Deep\Level 1\...\Level 8\deep.txt`, eight folders down;
- `large.bin`, 2,000,000 bytes, under ganesha's 2 MiB;
- `Many\Entry number 001.txt` to `300.txt`, which take several READDIR replies and give 8.3 aliases with long tails;
- `Case\Name.txt` and `Case\NAME.TXT`, which differ only in case;
- `Modes\`: `read-only.txt` (0444), `private.txt` (0600), `script.sh` (0755), `group-write.txt` (0664) and `.hidden`;
- `Owners\`: `root.txt`, `other.txt` (1001:100) and `nobody.txt`, owned so on ganesha only (an unprivileged user cannot
  give files away, so `nfstool.py push` sets them from the `owners` file), and `group.txt` in another of the user's
  groups when the user has one;
- `link to Long file name.txt`, a symbolic link.

## Running

```sh
tests/lemu/m31-nfs/serve.sh start        # or: start ganesha unfs3
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-nfs.img
DISK_IMAGE=build/uefi-debug/lemu/m31-nfs.img NET_GUESTFWD="$(tests/lemu/m31-nfs/serve.sh guestfwd)" \
    tests/lemu/vms/run-vm.sh net -name m31-nfs &
```

The servers' files go in `build/uefi-debug/lemu/nfs` (`NFS_DIR`): configurations, logs and pid files. After a run,
`serve.sh pull <folder>` copies ganesha's export to the host, for `cmp` against what DOS64 copied, and the folder
itself holds what DOS64 wrote through unfs3 and nfs4j. `serve.sh stop` ends every server and portmapper.

To check the servers without DOS64:

```sh
n=tests/lemu/m31-nfs/nfstool.py
$n check3 127.0.0.1:20490,20491 /export "Long file name.txt"   # ganesha: MOUNT, READDIRPLUS, READ
$n check4 127.0.0.1:20490 1 /export large.bin                   # ganesha: NFSv4.1 session, READDIR, READ
$n checklock 127.0.0.1:20490,20491 20492 /export empty.txt      # ganesha: NLM between two owners
$n check3 127.0.0.1:20494 /export "Long file name.txt"          # unfs3 (READDIR)
$n check4 127.0.0.1:20496 0 /export "Sub Dir/inner.txt"         # nfs4j: NFSv4.0
$n getport 127.0.0.1:20493 100005 3                             # ganesha's portmapper: 20048
$n lock 127.0.0.1:20490,20491 20492 /export FILE 20 10          # an NLM lock of the host's, as another computer's
$n unlock 127.0.0.1:20490,20491 20492 /export FILE 20 10
```

## DOS64's steps: NFSv3 through NFS.IFS

The servers built with `serve.sh build`, ganesha (through its portmapper, as a server on the network) and unfs3
(through 10.0.2.2, the host itself, its ports given by NFS.INI) serve the folder; a disk of DOS64 holds NFS.INI with the
host user's numbers (`id -u` and `id -g`, 1000 and 10 here), and `Version=3` for ganesha, which speaks NFSv4 too
(unfs3 has no NFSv4: `Version=Auto` would fall back to NFSv3 by itself):

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/m31-nfs/serve.sh start ganesha unfs3
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-nfsifs.img
printf '[Default]\r\nUID=1000\r\nGID=10\r\n\r\n[10.0.2.100]\r\nVersion=3\r\n' > NFS.INI
printf '\r\n[10.0.2.2]\r\nPort=20494\r\nMountPort=20494\r\n' >> NFS.INI
mcopy -o -i build/uefi-debug/lemu/m31-nfsifs.img@@1M NFS.INI ::/DOS64/NFS.INI
DISK_IMAGE=build/uefi-debug/lemu/m31-nfsifs.img NET_GUESTFWD="$(tests/lemu/m31-nfs/serve.sh guestfwd)" \
    tests/lemu/vms/run-vm.sh net -name m31-nfsifs &
```

With another `NFS_BASE_PORT`, NFS.INI's two ports are its value plus 4. `vm-wait` `m31-nfsifs`, `serial-expect` `shell
ready` from cursor 0; type each group of commands with `type-text`, after `CLS`, and read the console with the debug
monitor's `screen` command (`serial-write` `screen\r`).

1. **No client.** `NET USE N: 10.0.2.100:/export`: `Error 280: The NFS client is not loaded: load NFS.IFS with IFS= in
   CONFIG.SYS, or DEVLOAD.`
2. **DEVLOAD.** `DEVLOAD C:\DOS64\VIRTIO.SYS`, `DEVLOAD C:\DOS64\NFS.IFS`: `NFS.IFS: drives of NFS servers' exports,
   NFSv3 and NFSv4, for NET USE X: server:/export`; COM1 `file system driver NFS`.
3. **ganesha, through rpcbind.** `NET USE N: 10.0.2.100:/export`, `NET USE` (`OK  N:  10.0.2.100:/export`), `DIR N:\`:
   the seven directories, `Long file name.txt` and `link to Long file name.txt` of 15 bytes, `Café crème.txt`,
   `large.bin` of 2,000,000 bytes, dated 12-24-2026 12:00 (TZ unset: UTC); volume `export`. COM1 `nfs: N: is
   10.0.2.100:/export, NFSv3, user 1000, group 10`.
4. **Names, links, attributes.** `DIR N:\Case` lists `Name.txt` and `NAME.TXT`; `TYPE N:\Case\NAME~1.TXT` shows `Mixed
   case`, the alias of the one in mixed case; `TYPE "N:\link to Long file name.txt"` `Hello from NFS`; `ATTRIB
   N:\Modes\*.*` gives `read-only.txt` R, `.hidden` H, the others A alone (private.txt is the user's own).
   `DIR N:\Many | FIND "bytes"`: 300 files.
5. **Copies both ways.** `COPY C:\COMMAND.COM "N:\A long copied name.com"`, `COPY "N:\A long copied name.com"
   C:\BACK.COM`, `FC /B C:\COMMAND.COM C:\BACK.COM`: no differences. `XCOPY N:\Deep C:\DEEP /S /E /I` copies `deep.txt`
   eight levels down, which `FC /B` of the long path against the 8.3 one finds the same; `XCOPY C:\EFI N:\EFI /S /E /I`
   copies BOOTX64.EFI. On the host, `serve.sh pull <folder>`, then `cmp` of `A long copied name.com` and
   `EFI/BOOT/BOOTX64.EFI` against `build/uefi-debug/stage-live`: the same.
6. **unfs3, through NFS.INI's ports.** `NET USE U: 10.0.2.2:/export`; COM1 `10.0.2.2 has no READDIRPLUS: listing with
   READDIR`; `DIR U:\Many | FIND "bytes"`: 300 files. `MD "U:\New folder"`, `COPY C:\COMMAND.COM "U:\New folder\Copied
   command.com"`, `REN "U:\New folder\Copied command.com" Renamed.com`, `DIR /B "U:\New folder"` (`Renamed.com`),
   `ATTRIB +R "U:\New folder\Renamed.com"` (R): on the host the file is `-r--r--r--` and the same as COMMAND.COM. Then
   `ATTRIB -R`, `DEL` and `RD "U:\New folder"`: it is gone from the host's folder.
7. **Locks and sharing.** `ECHO hello world from a shared file> N:\SHARE.TXT`; `C:\TESTS\HOLDTEST N:\SHARE.TXT 42 0 10
   C:\TESTS\HOLDTEST N:\SHARE.TXT 42 0 10`: `open 5`, `read 10`, `lock 0`, then `open 6`, `read -33`, `lock -33`;
   `C:\TESTS\HOLDTEST N:\SHARE.TXT 12 0 0 C:\TESTS\HOLDTEST N:\SHARE.TXT 40 0 0`: the second `open -32`. On the host,
   `nfstool.py lock 127.0.0.1:20490,20491 20492 /export SHARE.TXT 20 10`, another computer's lock: `C:\TESTS\HOLDTEST
   N:\SHARE.TXT 42 25 2` gives `lock -33`, the server's refusal, and `HOLDTEST N:\SHARE.TXT 42 0 10` `lock 0`; then
   `nfstool.py unlock` with the same arguments.
8. **NFS's URL and NET VIEW.** `NET USE V: nfs://10.0.2.100/export`, `DIR V:\Case` lists `Name.txt` and `NAME.TXT`,
   `NET USE V: /DELETE`; `NET VIEW 10.0.2.100:` lists `/export` (Disk). `DIR \\10.0.2.100\export` is refused (`Error
   53`): UNC names are SMB's alone.
9. **Disconnecting.** `DEL N:\SHARE.TXT`, `NET USE U: /DELETE`, `NET USE N: /DELETE` (each `was deleted successfully`),
   `NET USE`: no entries. COM1 `nfs: 10.0.2.2:/export detached` and `10.0.2.100:/export detached`.
10. `vm-power quit`, `serve.sh stop`.

Expected result: NFS.IFS loads by DEVLOAD; NET USE attaches both servers' exports, through rpcbind and through
NFS.INI's ports; long names, aliases, links and attributes show; copies come back the same both ways and the host sees
what DOS64 wrote; DOS64's programs meet each other's sharing modes and locks, and another computer's NLM lock.

## DOS64's steps: NFSv4.0 and 4.1

ganesha and nfs4j serve NFSv4 straight on port 2049, which the guest reaches at 10.0.2.100 and 10.0.2.102; nfs4j
serves the folder itself. NFS.INI asks 4.1 of ganesha and 4.0 of nfs4j, then the other way round, and names the host's
user and group as ganesha gives owners, `claunia@localdomain` and `wheel@localdomain` (nfs4j gives numbers):

```sh
tests/lemu/m31-nfs/serve.sh start ganesha nfs4j
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-nfsv4.img
printf '[Default]\r\nUID=1000\r\nGID=10\r\nDomain=localdomain\r\nUser=claunia\r\nGroup=wheel\r\n' > NFS.INI
printf '\r\n[10.0.2.100]\r\nVersion=4.1\r\n' >> NFS.INI
printf '\r\n[10.0.2.102]\r\nVersion=4.0\r\n' >> NFS.INI
mcopy -o -i build/uefi-debug/lemu/m31-nfsv4.img@@1M NFS.INI ::/DOS64/NFS.INI
DISK_IMAGE=build/uefi-debug/lemu/m31-nfsv4.img NET_GUESTFWD="$(tests/lemu/m31-nfs/serve.sh guestfwd)" \
    tests/lemu/vms/run-vm.sh net -name m31-nfsv4 &
```

`vm-wait` `m31-nfsv4`, `serial-expect` `shell ready`, and type and read as above.

1. **Attaching.** `DEVLOAD C:\DOS64\VIRTIO.SYS`, `DEVLOAD C:\DOS64\NFS.IFS`, `NET USE N: 10.0.2.100:/export`, `NET USE
   M: 10.0.2.102:/export`: COM1 `nfs: N: is 10.0.2.100:/export, NFSv4.1, user 1000, group 10` and `nfs: M: is
   10.0.2.102:/export, NFSv4.0, user 1000, group 10`. `NET CONFIG` gives `NFS.IFS: NFSv3, NFSv4.0 and 4.1`.
2. **Listings.** `DIR N:\` and `DIR M:\ /W`: the seven directories and five files of the export, 2,000,046 bytes in 5
   files and 7 dirs, ganesha's `0 bytes free` (FSAL_MEM has no space), nfs4j's the host's. `DIR M:\Many | FIND "bytes"`:
   300 files. `ATTRIB N:\Owners\*.*`: `root.txt` and `nobody.txt` R, `group.txt` not (owners named `root@localdomain`,
   `nobody@localdomain`, a group the user is in).
3. **Copies both ways.** `COPY C:\COMMAND.COM "N:\A long copied name.com"`, `COPY "N:\A long copied name.com"
   C:\BACKN.COM`, `FC /B C:\COMMAND.COM C:\BACKN.COM`: no differences; the same through M:. `XCOPY N:\Deep C:\DEEPN /S
   /E /I` and `XCOPY M:\Deep C:\DEEPM /S /E /I` copy `deep.txt` eight levels down; `XCOPY C:\EFI N:\EFI /S /E /I` and
   the same to M: copy BOOTX64.EFI. On the host, `cmp` of the folder's `A long copied name.com` and
   `EFI/BOOT/BOOTX64.EFI` (nfs4j's) and of `serve.sh pull`'s (ganesha's) against `build/uefi-debug/stage-live`: the
   same.
4. **Sharing modes, the server's.** `ECHO hello world from a shared file> M:\SHARE.TXT`; `C:\TESTS\HOLDTEST M:\SHARE.TXT
   20 0 0 C:\TESTS\HOLDTEST M:\SHARE.TXT 41 0 0` (deny write, then a writer): the second `open -32`. Another client of
   the same server, which DOS64's own checks do not know: `ECHO [10.0.2.2]>> C:\DOS64\NFS.INI`, `ECHO Port=20496>>
   C:\DOS64\NFS.INI` (nfs4j's host port, `NFS_BASE_PORT` plus 6), `ECHO Version=4.1>> C:\DOS64\NFS.INI`, `NET USE L:
   10.0.2.2:/export`; `C:\TESTS\HOLDTEST M:\SHARE.TXT 20 0 0 C:\TESTS\HOLDTEST L:\SHARE.TXT 41 0 0`: `open -32`, the
   server's share reservation; with `40` (a reader) for the second, `open 6`, `read 10`.
5. **Locks, the server's.** `C:\TESTS\HOLDTEST M:\SHARE.TXT 42 0 10 C:\TESTS\HOLDTEST M:\SHARE.TXT 42 0 10`: `lock 0`,
   then `open 6`, `read -33`, `lock -33`; through L:, the other client, `read 10` (servers refuse no read for a lock)
   and `lock -33`, the server's refusal; `42 20 5` through L:, elsewhere, `lock 0`. The same on N: (ganesha).
6. **The other minor versions.** `NET USE N: /DELETE`, `M:` and `L:` too; NFS.INI written again with `Version=4.0` for
   10.0.2.100 and `4.1` for 10.0.2.102 (by `ECHO` lines), `NET USE N:` and `M:` again: COM1 `NFSv4.0` and `NFSv4.1`. The
   copies back to C: with `FC /B`, the locks on N: and the sharing on M: give the same results.
7. **The lease.** `C:\TESTS\HOLDTEST M:\SHARE.TXT 42 0 10 PAUSE`, then three minutes without a key (nfs4j's lease is 90
   seconds; `ss -tin dst 127.0.0.1:20496` on the host shows the guest's bytes grow by a RENEW or SEQUENCE every 30
   seconds), then a key: the file closes without a fault in COM1, and `TYPE M:\SHARE.TXT` shows it.
8. **URLs and UNC names.** `NET USE V: nfs://10.0.2.100/export`: COM1 `[drives] V: is nfs://10.0.2.100/export`, `NET
   USE` lists `V:  10.0.2.100:/export`; `NET VIEW nfs://10.0.2.102` and `NET VIEW 10.0.2.100:` list `/export`; `DIR
   \\10.0.2.100\export`: `File not found`, UNC names being SMB's alone.
9. `NET USE` each drive `/DELETE`, `vm-power quit`, `serve.sh stop`.

Expected result: NFS.IFS speaks NFSv4.1 and 4.0 to both servers, as NFS.INI asks; listings, owners' names, copies both
ways and the host's copies agree; the server keeps DOS's sharing modes and locks against another client; the lease
lives through an idle file held open.

What the runs found: nfs4j answers a READ past the end of a file with all the bytes asked for and eof, which NFS.IFS
now cuts at the file's size (COPY from M: had filled the disk).

## Cleaning up

Once the scenario has passed, stop the servers and delete the disk and the servers' folder:

```sh
tests/lemu/m31-nfs/serve.sh stop
tests/lemu/vms/clean.sh m31-nfs.img m31-nfsifs.img m31-nfsv4.img nfs
```