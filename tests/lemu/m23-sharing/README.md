# M23: file sharing and record locking

Checks DOS64's sharing modes and record locks (D264) between every kind of program that opens a file: two native
programs, a DOS program in the VDM, and a Windows client of DOS64's SMB server, each meeting the others' opens and
locks.

## Setup

Build the uefi-debug preset, which stages `HOLDTEST.EXE` and `SHAREDOS.COM` in `C:\TESTS`. Make a SERVER.INI with
`tests/lemu/m15-network/make-server-ini.py SERVER.INI` (share `SHARE` of `C:\SHARE`, user `dos64`, password
`Dos64Test!`) and copy it to `C:\DOS64` of a disk made by `tests/lemu/vms/make-disk.sh` with
`mcopy -o -i disk.img@@1M SERVER.INI ::/DOS64/`. Start the `net` variant from it with the server's port forwarded:
`DISK_IMAGE=disk.img NET_HOSTFWD=tcp:127.0.0.1:4450-:445 tests/lemu/vms/run-vm.sh net -accel kvm -cpu host &`. The
Windows client is a Windows 11 24H2 or later machine reached by SSH:
`ssh -N -R 127.0.0.1:4450:127.0.0.1:4450 user@windows &` lets it reach the forward, and
`scp tests/lemu/m23-sharing/client.ps1 user@windows:` gives it the client, which each step runs as
`ssh user@windows "powershell -NoProfile -ExecutionPolicy Bypass -File client.ps1 -Mode mode"`.

Type each command after the last has finished: keys typed while a program runs are lost when the keyboard buffer
fills. `HOLDTEST file mode start length command` opens the file with the mode in hexadecimal (12 reading and writing,
deny all; 40 reading, deny none; 42 reading and writing, deny none), reads ten bytes, locks `length` bytes from `start`,
and runs the command while it holds them; `SHAREDOS mode` is a DOS program that opens `SHARE.TXT` with the mode, reads
and shows it, and locks bytes 0 to 4.

## Steps

1. `MD C:\SHARE`, `ECHO hello world from a shared file> C:\SHARE\SHARE.TXT`, `CD \SHARE`.
2. Two native programs: `C:\TESTS\HOLDTEST SHARE.TXT 12 0 0 C:\TESTS\HOLDTEST SHARE.TXT 40 0 0`: the first says
   `open 5` and `read 10`, the second `open -32`, a sharing violation. `C:\TESTS\HOLDTEST SHARE.TXT 42 2 3
   C:\TESTS\HOLDTEST SHARE.TXT 42 3 1`: the first `lock 0`, the second `open 6`, `read -33` and `lock -33`, lock
   violations.
3. A DOS program: `C:\TESTS\SHAREDOS 42` alone shows the file and `lock 0-4: ok`. `C:\TESTS\HOLDTEST SHARE.TXT 42 2 3
   C:\TESTS\SHAREDOS 42` gives `error 21`; `C:\TESTS\HOLDTEST SHARE.TXT 12 0 0 C:\TESTS\SHAREDOS 40` `error 20`;
   `C:\TESTS\HOLDTEST SHARE.TXT 40 0 0 C:\TESTS\SHAREDOS 00`, compatibility mode meeting deny none, the VDM's
   "Sharing violation reading drive C" and "Abort, Retry, Fail?", and `F` gives `error 53`.
4. `DEVLOAD C:\DOS64\VIRTIO.SYS` and `SERVER`. Windows' `-Mode try` with nothing held: every step `ok`, the read
   `10` bytes and the attributes `32`.
5. `C:\TESTS\HOLDTEST SHARE.TXT 12 0 0 PAUSE`, and `-Mode try` meanwhile: the open fails with `IOException: The process
   cannot access the file ... because it is being used by another process`, and the attributes are still `ok 32`.
   A key ends HOLDTEST.
6. `C:\TESTS\HOLDTEST SHARE.TXT 42 2 3 PAUSE`, and `-Mode try`: the open is `ok`; the read of bytes 0 to 9 and the
   lock of byte 3 fail with `IOException: The process cannot access the file because another process has locked a
   portion of the file`; the lock of byte 8 is `ok`. A key ends HOLDTEST.
7. Windows' `-Mode hold-none -Seconds 60`, run in the background on the host; once it says it holds the file,
   `C:\TESTS\HOLDTEST SHARE.TXT 40 0 0` says `open -32`, and `C:\TESTS\SHAREDOS 40` `error 20`.
8. Once it has ended, `-Mode hold-lock -Seconds 60` the same way: `C:\TESTS\HOLDTEST SHARE.TXT 42 0 0` says `open 5`
   and `read -33`, and `C:\TESTS\SHAREDOS 42` `error 21`.
9. `vm-power quit`; stop the tunnel, and on Windows remove `client.ps1`. The client removes its mapping itself.

## Expected result

Each kind of program meets the others' sharing modes and locks: native programs and SMB clients get sharing and lock
violations, DOS programs DOS's errors 20h and 21h, and compatibility mode the critical error DOS gave.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh disk.img
```