# M23: network printers

Checks that DOS64 prints on a server's printer share (D266): NET USE LPTn:, the print jobs COPY, redirection, PRINT
and programs make, the job calls of `DOS64_SYS_NET_PRINTER`, and a DOS program in the VDM printing through INT 17h,
a file and AH=05h, and using DOS's redirector calls, AX=5D07h to 5F04h.

## Setup

Build the uefi-debug preset, which stages `TABS.TXT`, `PRINTTEST.EXE` and `NETPRINT.COM` in `C:\TESTS`. Empty
`build/uefi-debug/lemu/samba/printed`, and start the host's Samba with `tests/lemu/m15-network/start-samba.sh`: its
share `printer` prints nothing, but copies each job into that directory under its spool file's name. Start the `net`
variant: `tests/lemu/vms/run-vm.sh net -accel kvm -cpu host &`. After each step, list the jobs in the order they came
with `for f in $(ls -tr build/uefi-debug/lemu/samba/printed/*); do od -c "$f"; done` on the host; `<TAB>` below is
a tab, and `\r\n` a carriage return and line feed.

## Steps

1. `DEVLOAD C:\DOS64\VIRTIO.SYS`, `DEVLOAD C:\DOS64\SMB.IFS`, `NET LOGON name Dos64Test!` with the host's user name,
   and `NET USE LPT1: \\10.0.2.100\printer`: `The command completed successfully.` `NET USE` lists `LPT1:` with
   `\\10.0.2.100\printer`; a second `NET USE LPT1: \\10.0.2.100\printer` gives error 85, and `NET USE LPT2:
   \\10.0.2.100\share` and `NET USE Y: \\10.0.2.100\printer` error 67.
2. `COPY C:\TESTS\TABS.TXT LPT1`: one job of 36 bytes, `Name    Value\r\nalpha   1\r\nbeta    22`, its tabs
   expanded to the next column of eight. COM1 says `smb: LPT1: a job of 36 bytes`.
   A Samba just started may answer the first job of all with `STATUS_IO_TIMEOUT` while it starts its print service
   (COM1: `cannot print, status c00000b5`): COPY's `Not ready writing device LPT1`, which `R` (Retry) prints.
3. `ECHO Hello > PRN`: a job `Hello\r\n`.
4. `PRINT /D:LPT1 C:\TESTS\TABS.TXT`: the same job as in step 2. Wait until `PRINT` alone says the queue is empty.
5. `C:\TESTS\PRINTTEST 1`: each check gives what it should, and `PRINTTEST: passed`. Three jobs:
   `<SETUP>one<TAB>two\r\n` (binary mode, ended by the flush), `<SETUP>three\r\n` (ended by closing the handle) and
   `four    five\r\n` (text mode, no setup string, ended by the program's end with the handle still open).
6. `C:\TESTS\NETPRINT`, a DOS program in the VDM, shows:

   ```
   Redirection list:
   LPT1 = \\10.0.2.100\printer BX=0003
   5F03 LPT2: ok
   5F03 Y: ok
   LPT2 entry 0002 user data 1234
   5E02: ok
   5E03 length 0003
   5E05 mode 0001
   5D07 jobs 0001
   INT 17h status 0090
   Hello from Samba
   read Y: ok
   5F04 LPT2: ok
   5F04 Y: ok
   ```

   Two jobs: `<S>INT17\r\nfile<TAB>tab\r\n` on LPT2 (its setup string, INT 17h's bytes, and the file's in binary mode,
   ended as the file closed) and `P\r\n` on LPT1 (AH=05h, ended by the program's end). `NET USE` then lists `LPT1:`
   alone.
7. `NET USE LPT1: /DELETE`: `LPT1: was deleted successfully.`; `NET USE` says there are no entries, and `COPY
   C:\TESTS\TABS.TXT LPT1` goes to the parallel port: no job comes.
8. SMB1: `vm-power quit`; start a second Samba that speaks only NT1, `SAMBA_DIR=$PWD/build/uefi-debug/lemu/samba1
   SMB_PORT=4446 SMB_MIN_PROTOCOL=NT1 SMB_MAX_PROTOCOL=NT1 tests/lemu/m15-network/start-samba.sh`, and the `net` variant
   with that `SMB_PORT`. After step 1's DEVLOADs and NET LOGON, `NET USE LPT3: \\10.0.2.100\printer` (COM1 says
   `dialect 0100`) and `C:\TESTS\PRINTTEST 3`: `PRINTTEST: passed`, and the three jobs of step 5 in
   `build/uefi-debug/lemu/samba1/printed`.
9. `vm-power quit`, and stop the Sambas with `pkill -f build/uefi-debug/lemu/samba`.

## Expected result

Every job holds what is described, the tabs expanded in text mode and kept in binary mode, each setup string first;
PRINTTEST passes over SMB 3.1.1 and SMB1, and NETPRINT's calls give what is shown.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`: the Sambas' folders, their logs
aside. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh samba samba1
```