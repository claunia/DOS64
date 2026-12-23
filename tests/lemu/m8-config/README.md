# M8: CONFIG.SYS and the start-up sequence

Checks what `CONFIG.SYS` can do: its settings, drivers and programs, the MS-DOS 6 menu and its `%CONFIG%`, F5 and F8,
and DR-DOS's commands. The `CONFIG.SYS` files are in this directory; CFGINFO, CFGMENU and DRVTEST are in `C:\TESTS`.

## Setup

Build the uefi-debug preset. Each step boots a disk made by `tests/lemu/vms/make-disk.sh copy.img` with one of the files
below as `C:\CONFIG.SYS`: `mcopy -o -i copy.img@@1M <file> ::/CONFIG.SYS`, then `DISK_IMAGE=copy.img` starts it in the
`disk` variant. The
kernel logs what it does with `CONFIG.SYS` on COM1, as `[config]` and `[driver]` lines, and the test programs report
on AUX, which is COM1 too.

## Steps

1. **Settings.** Boot with `CONFIG.SYS`, then `serial-write` `exec C:\TESTS\CFGINFO.EXE\r`: AUX reports
   `CFGINFO.EXE: all passed`, for FILES, BUFFERS, LASTDRIVE, BREAK, COUNTRY, NUMLOCK, SWITCHES and three SET lines.
2. **The menu, the exit criterion.** Boot with `MENU.SYS`. `screenshot` shows "DOS64 Startup Menu" in white on blue
   with three items, the second highlighted, and "Time remaining" counting down from 3.
   - Press `1` and Enter: AUX reports `CFGMENU.EXE: CONFIG=First ITEM=one COMMON=yes`.
   - Boot again and press nothing: after 3 seconds, `CONFIG=Second ITEM=two`.
   - Boot again, press `3` and Enter, then Enter in the submenu: `CONFIG=Third ITEM=three`.
3. **F5 and F8.** Boot with `MENU.SYS` and press F5 while "Starting DOS64..." shows: the log says
   `DOS64 is bypassing your CONFIG.SYS and AUTOEXEC.BAT files.` and no menu appears. With F8 instead, after choosing
   an item, each line is shown with `[Y,N]?` before it is carried out.
4. **DR-DOS's commands.** Boot with `DRDOS.SYS`. The screen clears, shows its two ECHO lines and waits for 1 or 2;
   `2` makes AUX report `ITEM=two`, and waiting 3 seconds `ITEM=one`. "This is row 10, column 5" appears there.
5. **Drivers.** Boot with any of the files, then `serial-write` `exec C:\TESTS\DRVTEST.EXE\r`: AUX reports `DRVTEST.EXE:
   all passed`, after DEVLOAD loaded `C:\DEV\SAMPLES\DRIVER\SAMPLE.SYS` and the test used its `SAMPLE$` device. A
   `DEVICE=C:\DEV\SAMPLES\DRIVER\SAMPLE.SYS` line in `CONFIG.SYS` loads it at start-up instead, and a missing driver
   gives `Bad or missing` and `Error in CONFIG.SYS line n` on the screen.
6. `vm-power quit`.

## Expected result

Each step behaves as described; with the menu, each item reaches the shell as `%CONFIG%`.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh copy.img
```