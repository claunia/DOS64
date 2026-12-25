# M31: NET USE's names of network drives

Checks that NET takes the six forms of names of M31's task, and no others, and sends each to its client: SMB's
`\\SERVER\SHARE` and `smb://server/share` to SMB.IFS, NFS's `server:/export` and `nfs://server/export` to NFS.IFS,
AFP's `server:volume` and `afp://server/volume` to AFP.IFS. AFP.IFS is not written yet, so its forms end with NET's
message that the AFP client is not loaded; the names' parser itself is unit tested in `tests/unit/netcmd`.

## Setup

Build the uefi-debug preset's images and the NFS servers of `tests/lemu/m31-nfs` (`serve.sh build`). Start a private
Samba and ganesha and unfs3, on ports of their own, and the VM with both forwards:

```sh
cmake --build --preset uefi-debug --target images
SAMBA_DIR=$PWD/build/uefi-debug/lemu/netnames-samba SMB_PORT=4645 tests/lemu/m15-network/start-samba.sh
export NFS_BASE_PORT=22490 NFS_DIR=$PWD/build/uefi-debug/lemu/netnames-nfs
tests/lemu/m31-nfs/serve.sh start ganesha unfs3
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m31-netnames.img
printf '[Default]\r\nUID=1000\r\nGID=10\r\n\r\n[10.0.2.100]\r\nVersion=3\r\n\r\n[10.0.2.101]\r\nVersion=3\r\n' > NFS.INI
mcopy -o -i build/uefi-debug/lemu/m31-netnames.img@@1M NFS.INI ::/DOS64/NFS.INI
DISK_IMAGE=build/uefi-debug/lemu/m31-netnames.img SMB_PORT=4645 NET_GUESTFWD="$(tests/lemu/m31-nfs/serve.sh guestfwd)" \
    tests/lemu/vms/run-vm.sh net -name m31-netnames &
```

UID and GID are the host user's (`id -u`, `id -g`). `vm-wait` `m31-netnames`, then `serial-expect` `shell ready` from
cursor 0. Type each group of commands with `type-text`, after `CLS`, and read the console with the debug monitor's
`screen` command (`serial-write` `screen\r`). `name` below is the host's user name, whose Samba password is
`Dos64Test!`.

## Steps

1. **No client, each form telling its own.** `NET USE X: smb://10.0.2.100/share`: `Error 280: The network client is
   not loaded: load SMB.IFS ...`; `NET USE N: nfs://10.0.2.100/export`: `Error 280: The NFS client is not loaded ...`;
   `NET USE M: macsrv:Projects`, `NET USE M: afp://alice;AUTH=DHX2@10.0.2.2:10548/Projects`, `NET VIEW afp://10.0.2.2`
   and `NET TIME afp://10.0.2.2` each: `Error 280: The AFP client is not loaded: load AFP.IFS with IFS= in CONFIG.SYS,
   or DEVLOAD.`
2. **Forms refused**, each with its reason:
   - `NET USE X: C:share`: `C:share is a path on a drive: a server's name has more than one letter.`
   - `NET USE X: //10.0.2.100/share` and `NET USE X: ftp://10.0.2.100/share`: `... is not a network name. NET USE takes
     \\server\share or smb://server/share for SMB, server:/export or nfs://server/export for NFS, and server:volume or
     afp://server/volume for AFP.`; `NET VIEW //10.0.2.100` the same with the servers' forms.
   - `NET USE X: smb://10.0.2.100:445/share`: `SMB.IFS connects to port 445 alone: an SMB name takes no port.`
   - `NET USE X: smb://anna@10.0.2.100/share`: `an smb:// name takes no user: give it with /USER:[domain\]name.`
   - `NET USE X: nfs://10.0.2.100:2049/export`: `an nfs:// name takes no port: NFS.INI's Port= gives it.`
   - `NET USE X: afp://alice:secret@10.0.2.2/Projects`: `an afp:// name never holds a password ...`
   - `NET USE X: afp://10.0.2.2/Vol%%zz` (COMMAND.COM makes `%%` one `%`): `a % is not followed by two hexadecimal
     digits ...`
   - `NET USE X: \\10.0.2.100`: `names no share, export or volume after the server.`
   - `NET USE LPT1: macsrv:Printer`: `an AFP name cannot be a printer: only SMB's printer shares are.`
3. **AFP's full URL, escaped.** `NET USE M: afp://alice;AUTH=2-Way%%20Randnum%%20exchange@10.0.2.2/Vol%%C3%%BAmen ?`
   asks `Type the password for the share:` (Enter), then says the AFP client is not loaded: the name was taken.
4. **The clients.** `DEVLOAD C:\DOS64\VIRTIO.SYS`, `DEVLOAD C:\DOS64\SMB.IFS`, `DEVLOAD C:\DOS64\NFS.IFS`.
5. **SMB's two forms.** `NET USE X: smb://10.0.2.100/share Dos64Test! /USER:name` completes; `NET USE` lists `X:
   \\10.0.2.100\share`; `DIR /B X:\` lists `Sub Dir` and `Long file name.txt`; COM1 `smb: X: is \\10.0.2.100\share,
   dialect 0311`. `NET USE * SMB://10.0.2.100/share/ Dos64Test! /USER:name` says `Drive Z: is now connected to
   \\10.0.2.100\share.` `NET VIEW smb://10.0.2.100` lists `share` (Disk) and `printer` (Print), and `NET VIEW
   \\10.0.2.100` the same; `NET TIME smb://10.0.2.100` the host's clock.
6. **NFS's two forms.** `NET USE N: 10.0.2.100:/export` and `NET USE U: nfs://10.0.2.101/export` complete; `NET USE`
   lists `N: 10.0.2.100:/export`, `U: 10.0.2.101:/export` and X:; `DIR /B N:\Case` lists `Name.txt` and `NAME.TXT`;
   `TYPE "U:\Long file name.txt"` shows `Hello from NFS`. `NET VIEW nfs://10.0.2.100` and `NET VIEW 10.0.2.100:` list
   `/export` (Disk); `NET TIME 10.0.2.100:`: `is an NFS server's name, and NFS has no clock NET can read.`; `NET VIEW
   mac:Vol`: `names more than a server`.
7. **Disconnecting.** `NET USE U: /DELETE`, `NET USE N: /DELETE`, `NET USE X: /DELETE` and `NET USE Z: /DELETE`: each
   `was deleted successfully.`
8. `vm-power quit`; `serve.sh stop`; stop the Samba (`kill` the smbd whose command line names `netnames-samba`).

## Expected result

Every form reaches the client it names, SMB's URL as the UNC name SMB.IFS takes; AFP's forms, the full URL with its
escapes included, get as far as the AFP client; every other form is refused with its reason, before any client is
asked.

## Cleaning up

```sh
tests/lemu/vms/clean.sh m31-netnames.img netnames-samba netnames-nfs
```