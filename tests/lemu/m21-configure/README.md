# M21: CONFIGURE

Checks that CONFIGURE goes through every category, that what it writes is what was chosen, and that DOS64 starts with
it (D259, D262, D263). Every page CONFIGURE has is named in its HELP topic, which `ConfigureTopic.NamesEveryPage`
checks on the host.

## Setup

Build the uefi-debug preset. Put in a disk made by `tests/lemu/vms/make-disk.sh`, `disk.img`, a `CONFIG.SYS` of
`REM before CONFIGURE` and `FILES=40`, and an `AUTOEXEC.BAT` of `@ECHO OFF`, `PATH C:\DOS64` and `PROMPT $P$G`
(`mcopy -o -i disk.img@@1M`). Start the `disk` variant from it, with `DISK_IMAGE=disk.img`, HD Audio and a floppy
controller's drive, for the Sound volumes and XDF pages:

    truncate -s 1474560 fd.img
    AUDIO=hda LEMU_QEMU=... tests/lemu/vms/run-vm.sh disk -accel tcg -drive if=none,id=fd0,format=raw,file=fd.img \
        -device isa-fdc -device floppy,unit=0,drive=fd0

Note the size of `build/uefi-debug/lemu/disk-serial.log` before the restart in step 6.

## Steps

1. `CONFIGURE` shows the Index: Regional settings, Time, Screen, System, Loader, Hardware, Serial ports, Disks, VDM,
   COMMAND.COM, Start-up and Sapphire; Network is not there, as no network driver is chosen yet. Esc leaves it with
   `CONFIGURE: nothing was changed`, and `TYPE CONFIG.SYS` shows its two lines.
2. `CONFIGURE` again, Enter on Regional settings, then each page with Enter unless said:
   - Country `049 Germany`; Code page `850 (the country's own)`; Keyboard `GR`, chosen for Germany.
   - Time zone area `E` for Europe; Time zone `M` for Madrid; Hardware clock: UTC.
   - Screen: `50 lines` (Alt+5); ANSI.SYS: Load it (Alt+L).
   - Ctrl+C checking: On. Disk cache: empty. Open files: `40` read from CONFIG.SYS, shown selected, replaced by
     `200`. Last drive.
     Num Lock: On. Command interpreter: empty. Start-up switches.
   - Start-up log: the screen (Alt+C), COM1 left to programs. Graphics mode, runtime services and EDID as they are.
   - Drivers: `E1000E.SYS` checked for `PCI 00:02.0 8086:10D3, network`, and HDA.SYS for the HD Audio controller; USB
     devices' drivers say their device is not plugged in.
   - Network, there now: Network card DHCP; File server No.
   - Serial ports: COM1 is offered, as the log is not to go there: speed `9600`. COM2: `19200`, parity `e`, data `7`;
     Tab selects each field's text, which what is typed replaces.
   - Delete protection: Delete Sentry; Protected drives `C:`; days 7 and space 20 as they are; MIRROR at start-up:
     Yes; Drives MIRROR saves `C:`; XDF diskettes: Yes; Disk security: leave it off.
   - VDM settings: `S` to `[sblaster] sbtype`, Change: the list's highlighted choice is explained under it (sbpro1:
     `Sound Blaster Pro - Dual OPL2`); sbpro2, OK.
   - Prompt: `$P$G` read from AUTOEXEC.BAT, replaced by `$E[1;33m$P$G$E[0m`: the preview shows `C:\>` in yellow, as
     ANSI.SYS is chosen.
   - COMMAND.INI: `N` to NoClobber, Change: Yes and No each explained; Yes.
   - Sound volumes: Yes; MAXVIEW at start-up: No.
   - Sapphire: Scale left as it is.
3. The Changes page, its list focused for the arrows and Page Down, lists:
   - CONFIG.SYS: `- FILES=40`, `+ FILES=200`, `+ COUNTRY=049,850`, `+ TZ=Europe/Madrid`, `+ RTC=UTC`,
     `+ DEVICE=C:\DOS64\ANSI.SYS`, `+ BREAK=ON`, `+ NUMLOCK=ON`, `+ DEVICE=C:\DOS64\E1000E.SYS`,
     `+ DEVICE=C:\DOS64\HDA.SYS`.
   - AUTOEXEC.BAT: `- PROMPT $P$G`, `+ PROMPT $E[1;33m$P$G$E[0m`, `+ KEYB GR,850`, `+ MODE CON LINES=50`, `+ MODE COM1
     BAUD=9600 ...`, `+ MODE COM2 BAUD=19200 PARITY=E DATA=7 ...`, `+ UNDELETE /LOAD`, `+ MIRROR C:`, `+ XDF`,
     `+ MIXER /LOAD`.
   - UNDELETE.INI (a new file): `[sentry.drives]`, `C=`. VDM.INI: `[sblaster]`, `sbtype=sbpro2`. COMMAND.INI (a new
     file): `[COMMAND]`, `NoClobber=Yes`. `\EFI\DOS64\LOADER.INI, where the loader is` (a new file): `log=screen`.
4. Write says each of the six files was written.
5. `REBOOT`. DOS64 starts with 50 lines, its log on the screen ending with `[shell] DOS64: shell ready`, and the
   prompt `C:\>` in yellow; the start shows `COM1: 9600,n,8,1,-`, `COM2: 19200,e,7,1,-`, the Delete Sentry on C:, MIRROR
   saving drive C:, and `XDF support loaded`.
6. `disk-serial.log` has grown only by the loader's lines that the firmware copies from the screen, without `[boot]`:
   no line of the kernel's.
7. The keyboard is German: Y and Z are swapped (LEMU has no German keymap; send `z` for y). `TYPE AUTOEXEC.BAT` starts
   with `@ECHO OFF` and keeps `PATH C:\DOS64`; `COUNTRY` says `Country code: 49`; `KEYB` says GR and code page 850;
   `SET TZ` is `CET-1CEST,M3.5.0,M10.5.0/3`; `BREAK` says `BREAK is ON`; `SETDOS` shows `NOCLOBBER=1` and `ROWS=50`;
   `\DOS64\VDM\VDM.INI` ends with `[sblaster]` and `sbtype=sbpro2`; `IPCONFIG` shows eth0 with DHCP's address.
8. `CONFIGURE`, End: `Nothing changes: the configuration is as chosen already.`

Disk security is checked apart, as it changes the disk's partition types: turning it on adds
`INSTALL=C:\DOS64\LOGIN.EXE C:\DOS64` and retypes the FAT16 partition from 06 to C6; the next start asks for a key and
takes the User Key; CONFIGURE refuses the User Key as the Master Key, and with the Master Key turns security off.

Last run on 2026-12-20, in LEMU's QEMU: as written.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh disk.img fd.img
```