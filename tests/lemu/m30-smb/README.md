# M30: the SMB client as an installable file system

Checks SMB.IFS, the SMB client as a remote file system driver (D392): loaded by `IFS=` and DEVLOAD, drives that
`NET USE` attaches with `FS_ATTACH`, shares named by UNC names without a letter, NET VIEW, NET TIME and NET PASSWORD
through `FS_FSCTL`, which NET sends with `dos64_fs_ctl()`, printers attached as `\DEV\LPTn`, and sharing modes and
locks that the server checks for DOS64's own programs too. M15's network steps 5 to 8 and 12, and M23's printers, cover
the rest.

## Setup

Build the uefi-debug preset's images. Start a private Samba on a port of its own, and for the SMB1 steps a second one
that speaks only NT LM 0.12:

```sh
cmake --build --preset uefi-debug --target images
SMB_PORT=4545 tests/lemu/m15-network/start-samba.sh
SAMBA_DIR=$PWD/build/uefi-debug/lemu/samba1 SMB_PORT=4546 SMB_MIN_PROTOCOL=NT1 SMB_MAX_PROTOCOL=NT1 \
    tests/lemu/m15-network/start-samba.sh
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-smb.img
DISK_IMAGE=build/uefi-debug/lemu/m30-smb.img SMB_PORT=4545 tests/lemu/vms/run-vm.sh net -name m30-smb &
```

`vm-wait` `m30-smb`, then `serial-expect` `shell ready` from cursor 0. Type each command with `type-text` after the
last has finished, and read the console with the debug monitor's `screen` command (`serial-write` `screen\r`). `name`
below is the host's user name, whose Samba password is `Dos64Test!`.

## Steps

1. **No client.** `NET USE X: \\10.0.2.100\share`: `Error 280: The network client is not loaded: load SMB.IFS with
   IFS= in CONFIG.SYS, or DEVLOAD.`
2. **DEVLOAD.** `DEVLOAD C:\DOS64\VIRTIO.SYS`, then `DEVLOAD C:\DOS64\SMB.IFS`: `SMB.IFS: drives and printers of SMB
   servers, SMB1 to SMB 3.1.1, for NET USE`; COM1 `[driver] C:\DOS64\SMB.IFS at ...: file system driver SMB`.
3. **A drive.** `NET USE X: \\10.0.2.100\share Dos64Test! /USER:name`, `DIR X:`: `Sub Dir` and `Long file name.txt`;
   COM1 `smb: X: is \\10.0.2.100\share, dialect 0311, name`.
4. **A UNC name without a logon** is anonymous, which this Samba refuses: `DIR \\10.0.2.100\share` says `Access
   denied` or `File not found`, and COM1 `refused, status c0000022`. After `NET LOGON name Dos64Test!`,
   `DIR \\10.0.2.100\share\SUBDIR~1` lists `.`, `..` and `inner.txt`, with no volume line nor free space;
   `TYPE "\\10.0.2.100\share\Long file name.txt"` shows `Hello from Samba`. COM1: `smb: \\10.0.2.100\share is
   \\10.0.2.100\share`.
5. **Copies both ways.** `COPY C:\COMMAND.COM "X:\A long copied name.com"`, `MD "X:\New dir"`, `COPY "X:\A long copied
   name.com" "\\10.0.2.100\share\New dir\back.com"`, `COPY "\\10.0.2.100\share\New dir\back.com" C:\BACK.COM`, then
   `FC /B C:\COMMAND.COM C:\BACK.COM`: no differences. On the host, `cmp` finds both copies in the share the same as
   `build/uefi-debug/stage/COMMAND.COM`.
6. **Names changed and removed**, one command at a time: `REN "\\10.0.2.100\share\New dir\back.com" renamed.com`,
   `DIR /B "X:\New dir"` (`renamed.com`), `DEL "\\10.0.2.100\share\New dir\renamed.com"`, `RD "\\10.0.2.100\share\New
   dir"`, `REN "X:\A long copied name.com" short.com`, `DEL X:\SHORT.COM`; `DIR /B X:\` lists `Sub Dir` and `Long file
   name.txt` alone.
7. **Printers.** `NET USE LPT1: \\10.0.2.100\printer`, `NET USE` (X: and LPT1:, both OK), `COPY C:\TESTS\TABS.TXT LPT1`
   and `ECHO Hello > PRN`: the two jobs of M23's steps 2 and 3 in `build/uefi-debug/lemu/samba/printed`, COM1 `smb:
   LPT1: a job of 36 bytes` and `of 7 bytes`. The first job a Samba just started takes may be refused while it starts
   its print service, as M23 says: `R` prints it. `C:\TESTS\PRINTTEST 1 | FIND "PRINTTEST:"` ends with `PRINTTEST:
   passed`, and `C:\TESTS\NETPRINT` gives M23's step 6 output, its `5F03 Y:` and `5F04 Y:` through NET's own system
   calls (`5F03 Y: error 0055` when Y: is still connected from an earlier step).
8. **NET's other commands.** `NET VIEW \\10.0.2.100` lists `share` (Disk) and `printer` (Print); `NET TIME
   \\10.0.2.100` the host's clock: both through `dos64_fs_ctl()`. `C:\TESTS\IFSTEST C: \\10.0.2.100` ends with
   `IFSTEST: passed`, NET's own system calls and `dos64_fs_ctl()` giving the same clock and shares as NET LOGON's user,
   and the network functions refused by a path or to FAT. `NET USE Y: \\10.0.2.100\share wrong /USER:name` gives error
   65, `\\10.0.2.100\nothing` error 67, `NET USE Q: \\10.0.2.99\share` error 53; `NET USE * \\10.0.2.100\share`
   connects Z:. `NET PASSWORD wrong New64Pass!` gives error 65; `NET PASSWORD \\10.0.2.100 name Dos64Test! New64Pass!`,
   `NET USE Y: \\10.0.2.100\share New64Pass! /USER:name` and `NET PASSWORD \\10.0.2.100 name New64Pass! Dos64Test!`
   each complete successfully.
9. **Sharing and locks through the server.** `ECHO hello world from a shared file> X:\SHARE.TXT`, then
   `C:\TESTS\HOLDTEST X:\SHARE.TXT 12 0 0 C:\TESTS\HOLDTEST X:\SHARE.TXT 40 0 0`: `open 5`, `read 10`, `open -32`;
   `C:\TESTS\HOLDTEST X:\SHARE.TXT 42 2 3 C:\TESTS\HOLDTEST X:\SHARE.TXT 42 3 1`: `lock 0`, then `open 6`, `read -33`,
   `lock -33`. In X:, `C:\TESTS\HOLDTEST SHARE.TXT 42 2 3 C:\TESTS\SHAREDOS 42` gives `error 21` and `C:\TESTS\HOLDTEST
   SHARE.TXT 12 0 0 C:\TESTS\SHAREDOS 40` `error 20`. `C:\TESTS\SHARETEST X:\ST.TXT` and `C:\TESTS\SHARETEST
   \\10.0.2.100\share\ST2.TXT` each end with `SHARETEST: passed`.
10. **Disconnecting.** Back on C:, `NET USE LPT1: /DELETE`: `LPT1: was deleted successfully.`
    `C:\TESTS\HOLDTEST X:\SHARE.TXT 40 0 0 NET USE X: /DELETE`: `Error 32: There are open files on the connection.`;
    then `NET USE X: /DELETE`: `X: was deleted successfully.` `NET LOGOFF /YES` logs off, after which `NET USE` has no
    entries and COM1 says `X: is \\10.0.2.100\share no more` and `Z: ... no more`.
11. **IFS= and SMB1.** `vm-power quit`. Put this CONFIG.SYS on the disk with
    `mcopy -o -i build/uefi-debug/lemu/m30-smb.img@@1M CONFIG.SYS ::/CONFIG.SYS`, and start the VM as in Setup with
    `SMB_PORT=4546`:

    ```
    DEVICE=C:\DOS64\VIRTIO.SYS
    IFS=C:\DOS64\SMB.IFS
    ```

    COM1 shows SMB.IFS loaded from CONFIG.SYS. `NET LOGON name Dos64Test!`, `COPY C:\TESTS\SHARETEST.EXE
    \\10.0.2.100\share\ST.EXE`, then `\\10.0.2.100\share\ST.EXE \\10.0.2.100\share\X.TXT` runs it from the share:
    `SHARETEST: passed`; COM1 says `dialect 0100`. `DIR \\10.0.2.100\share` lists `ST.EXE`. `NET USE LPT3:
    \\10.0.2.100\printer` and `C:\TESTS\PRINTTEST 3 | FIND "passed"`: `PRINTTEST: passed` (after `R` for a first job
    refused), and the three jobs of M23's step 5 in `build/uefi-debug/lemu/samba1/printed`.
12. `vm-power quit`, and stop the Sambas with `pkill -f build/uefi-debug/lemu/samba`.

## Expected result

SMB.IFS loads by DEVLOAD and IFS=; NET USE attaches drives and printers to it; UNC names reach shares without a letter
in every command, programs run from them included; copies come back the same; NET VIEW, TIME and PASSWORD work; and
the server makes DOS64's own programs meet each other's sharing modes and locks.

## Cleaning up

Once the scenario has passed, delete the disk and the Sambas' folders it made, their logs aside. After a failure, keep
them to examine.

```sh
tests/lemu/vms/clean.sh m30-smb.img samba samba1
```