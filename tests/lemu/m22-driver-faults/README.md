# M22: what the kernel does with a driver that fails

Checks what the DDK Reference says the kernel does with a loadable driver in the cases DOS64's own drivers never reach:
a `DriverEntry()` that fails after registering something, a removable block device, a block device whose sectors
fail, and a character device added twice. `C:\TESTS\DRVFAIL.SYS` does each of them by a switch:

| Switch       | What DRVFAIL.SYS does
|--------------|-----------------------
| `/TIMER`     | Adds a timer, then fails `DriverEntry()`
| `/REMOVABLE` | Adds `drvfail-a`, a removable 1.44 MB FAT12 diskette in memory
| `/NOTREADY`  | Adds `drvfail-nr`, a fixed disk whose reads and writes fail with `DOS64_E_NOT_READY`
| `/PROTECT`   | Adds `drvfail-wp`, a removable FAT12 diskette whose writes fail with `DOS64_E_WRITE_PROTECT`
| `/TWICE`     | Adds the character device `drvfail`, in lower case, twice

## Setup

Build the uefi-debug preset, which stages `DRVFAIL.SYS` in `C:\TESTS`, and start the `disk` variant, whose only drive
is `C:`, so that `A:` and `B:` are free: `tests/lemu/vms/run-vm.sh disk -S &`, then `vm-wait dos64-disk` and `vm-power
resume`. Type the commands on the console with `type-text`, read it with `screen-text`, and read the kernel log on
COM1 with `serial-read` or `serial-expect`. Each step is a new boot: `vm-power reset` between them.

## Steps

1. **A failed DriverEntry() that leaves a timer stays.** `DEVLOAD C:\TESTS\DRVFAIL.SYS /TIMER`: the console shows
   `DRVFAIL.SYS: timer N added; DriverEntry fails now` and `Bad or missing C:\TESTS\DRVFAIL.SYS: the driver did not
   start`. COM1 has `[driver] C:\TESTS\DRVFAIL.SYS did not load`, then `[driver] C:\TESTS\DRVFAIL.SYS left 1
   registration behind, and stays in memory`, and a second later `DRVFAIL.SYS: the timer still runs, after
   DriverEntry failed`: the timer calls into an image that is still mapped, and the kernel does not fault. `MEM /DEBUG`
   lists `DRVFAIL.SYS` among the modules in memory.
2. **A removable block device takes A:.** `DEVLOAD C:\TESTS\DRVFAIL.SYS /REMOVABLE`: `DRVFAIL.SYS: drvfail-a is A:`,
   and COM1 `[driver] block device drvfail-a is A:`. `DIR A:` shows the volume label `DRVFAIL A`, no files, and some
   1,457,664 bytes free; `ECHO hello > A:\HELLO.TXT` then `TYPE A:\HELLO.TXT` shows `hello`. With
   `DEVLOAD C:\TESTS\DRVFAIL.SYS /REMOVABLE /PROTECT`, the second diskette is `B:`.
3. **A drive that is not ready says so.** `DEVLOAD C:\TESTS\DRVFAIL.SYS /NOTREADY`: `DRVFAIL.SYS: drvfail-nr is D:`
   (the next free letter after C:). `DIR D:` asks `Not ready reading drive D` and `Abort, Retry, Ignore,
   Fail?`; `R` asks again, and `F` ends the command with an error, not `General failure`. `TYPE D:\X.TXT` asks the
   same question. A program with a critical error handler of its own gets error 21 (`DOS64_E_NOT_READY`) in its
   handler's structure; after `F`, the call returns error 83.
4. **A write-protected diskette says so.** `DEVLOAD C:\TESTS\DRVFAIL.SYS /PROTECT`: `DRVFAIL.SYS: drvfail-wp is A:`.
   `DIR A:` lists the empty volume `DRVFAIL WP`. `ECHO hello > A:\HELLO.TXT` asks `Write protect error writing drive
   A` and `Abort, Retry, Ignore, Fail?`; `F` fails the command. `DIR A:` still lists no file.
5. **A character device's name is one, in any case.** `DEVLOAD C:\TESTS\DRVFAIL.SYS /TWICE`: `DRVFAIL.SYS: drvfail
   added (0), then again (-80)`, the second refused with `DOS64_E_FILE_EXISTS`. COM1 has `[driver] character device
   DRVFAIL` once. `MEM /I` lists `DRVFAIL`, in upper case; `ECHO x > drvfail` and `TYPE DRVFAIL` work, the latter
   showing nothing. Loading `/TWICE` a second time adds none: `drvfail added (-80), then again (-80)`, and DEVLOAD
   says the driver loaded, as it returned 0, though it holds nothing.

Run on 2026-12-21 with the uefi-debug build: every step as written. After step 4's `F`, `DIR C:\ | FIND "DOS64"` and
`ECHO x | FIND "x"` work, as the refused sector does not stay in the disk cache. In step 3, `A` at the question ends
`DIR D:` and goes back to the prompt, and `F` at both questions ends with `Fail on INT 24 "D:"`.