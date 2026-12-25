# M30: loading installable file systems

Checks that DOS64 loads a file system driver, an `.IFS` file, by `IFS=` in CONFIG.SYS and by DEVLOAD (D392): its
exports checked, `FS_INIT` given the rest of the line, several lines of one driver each an instance of it, a volume
one instance takes offered to the later ones, which give it drives of their own, a line the same as an earlier one
loading nothing, and the refusals: an `FS_INIT` that fails, a driver on the wrong line.

`C:\TESTS\TESTFS.IFS` (`tests/sdk/testfs`) reads a small volume format of its own, which no other file system driver
reads. Its parameters: `/ONLY:pattern` shows only the files whose names match; `/LABEL:label` takes only volumes of
that label; `/FAIL` and any unknown parameter make `FS_INIT` fail. It says on the console what each `FS_INIT` is
given: `TESTFS.IFS: instance N, parameters "..."`.

## Setup

Build the uefi-debug preset's images, which stage `TESTFS.IFS` in `C:\TESTS`, then make a FAT disk of DOS64, which
mtools can write CONFIG.SYS to, and the TESTFS disk, one partition of type 06h holding `README.TXT`, `ALPHA.TXT`,
`BETA.TXT` and `BRAVO.TXT` (1,344 bytes, three sectors), label `TESTFS VOL`, serial `1234:ABCD`:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-ifs.img
python3 -I tests/lemu/m30-ifs/mktestfs.py build/uefi-debug/lemu/m30-testfs.img
```

Start the VM with the TESTFS disk as a second AHCI disk:

```sh
DISK_IMAGE=build/uefi-debug/lemu/m30-ifs.img tests/lemu/vms/run-vm.sh disk -name m30-ifsload \
    -drive if=none,id=tfs,format=raw,file=build/uefi-debug/lemu/m30-testfs.img \
    -device ide-hd,drive=tfs,bus=ahci.1 &
```

`vm-wait` `m30-ifsload`, then `serial-expect` `kernel ready` from cursor 0. Type commands with `type-text` (a real
line end after each) and read the console with the debug monitor's `screen` command (`serial-write` `screen\r`).

## Steps

1. **No driver, no volume.** The log gives the TESTFS partition a letter: `[drives] D: hd1p1, fixed, 1 MiB`. `DIR D:`
   answers `General failure "D:"`: DOS64 loads no file system driver by itself.
2. **An FS_INIT that fails unloads the driver.** `DEVLOAD C:\TESTS\TESTFS.IFS /FAIL`: the console shows
   `TESTFS.IFS: instance 0, parameters "/FAIL"`, `TESTFS.IFS: /FAIL: FS_INIT fails` and `Bad or missing
   C:\TESTS\TESTFS.IFS: the driver did not start`; COM1 `[driver] C:\TESTS\TESTFS.IFS at 0xffffffffa0039000: file
   system driver TESTFS`, after the boot drive's FAT.IFS, and `FS_INIT failed (31)`.
3. **DEVLOAD loads it.** `DEVLOAD C:\TESTS\TESTFS.IFS`, `DIR D:` and `TYPE D:\BRAVO.TXT`: `C:\TESTS\TESTFS.IFS
   loaded.`, the volume `TESTFS VOL`, serial `1234:abcd`, its four files dated 12-24-2026 12:00, 1,395 bytes in 4
   files; BRAVO.TXT's 24 lines. COM1: `TESTFS.IFS: instance 0 mounts volume TESTFS VOL, 4 files`.
4. **A further instance gets its own drive at once.** `DEVLOAD C:\TESTS\TESTFS.IFS /ONLY:B*.TXT` then `DIR E: /B`:
   `TESTFS.IFS: instance 1, parameters "/ONLY:B*.TXT"`, and E: lists `BETA.TXT` and `BRAVO.TXT` alone. COM1:
   `[vfs] E: instance 1 of TESTFS, on the volume of D:`.
5. **The same line again, an instance that refuses the volume, one that fails.**
   `DEVLOAD C:\TESTS\TESTFS.IFS /ONLY:B*.TXT` says only `loaded.` (COM1: `an instance of TESTFS made already`);
   `DEVLOAD C:\TESTS\TESTFS.IFS /LABEL:OTHER` makes instance 2, which refuses the volume (COM1: `instance 2 refuses
   volume TESTFS VOL`), so `DIR F:` answers `Invalid drive specification "F:"`;
   `DEVLOAD C:\TESTS\TESTFS.IFS /BOGUS` answers `TESTFS.IFS: unknown parameter /BOGUS` and `the driver did not
   start`. `TYPE E:\ALPHA.TXT` answers `File not found "E:\ALPHA.TXT"`, as instance 1 does not show it, and
   `MEM /DEBUG | FIND "TESTFS"` lists the image once.
6. **IFS= in CONFIG.SYS.** `vm-power quit`, then put this CONFIG.SYS on the disk and start the VM again as in Setup:

   ```
   IFS=C:\TESTS\TESTFS.IFS
   IFS=C:\TESTS\TESTFS.IFS /ONLY:B*.TXT
   IFS=C:\TESTS\TESTFS.IFS /ONLY:B*.TXT
   IFS=C:\TESTS\TESTFS.IFS /LABEL:OTHER
   DEVICE=C:\TESTS\TESTFS.IFS
   IFS=C:\TESTS\DRVFAIL.SYS
   IFS=C:\TESTS\TESTFS.IFS /BOGUS
   ```

   ```sh
   mcopy -o -i build/uefi-debug/lemu/m30-ifs.img@@1M CONFIG.SYS ::/CONFIG.SYS
   ```

   Before `kernel ready`, COM1 has instances 0, 1 and 2 made, line 3 `an instance of TESTFS made already`, line 5
   `TESTFS.IFS: a file system driver, which IFS= loads, not DEVICE=.`, line 6 `DRVFAIL.SYS: not a file system driver,
   which IFS= loads.`, each followed by `Bad or missing` and `Error in CONFIG.SYS line N`, and line 7 `FS_INIT of
   instance 3 failed (87)` and `CONFIG.SYS line 7: unknown or incorrect parameter in command line`, the console
   showing only `Unknown or incorrect parameter in command line` for it; then, after the lines, `instance 0 mounts`,
   `instance 1 mounts`, `[vfs] E: instance 1 of TESTFS, on the volume of D:` and `instance 2 refuses volume TESTFS
   VOL`: E: has its letter before the shell.
7. `DIR D: /B` lists the four files, `DIR E:` `BETA.TXT` and `BRAVO.TXT`, 1,350 bytes in 2 files, and
   `TYPE E:\BETA.TXT` answers `beta`.
8. `vm-power quit`.

Run on 2026-12-24 with the uefi-debug build: every step as written.

## Cleaning up

Once the scenario has passed, delete the two disks. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-ifs.img m30-testfs.img
```