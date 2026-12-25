# PMSET: the power timers

Checks the kernel's power timers and PMSET (D406) on LEMU's QEMU, in one run of about five minutes without KVM:

```sh
tests/lemu/pmset/run.sh
```

`run.sh` makes `build/uefi-debug/lemu/pmset.img` with `tests/lemu/vms/make-disk.sh`, with this `CONFIG.SYS`:

    FILES=40
    POWERSAVE=DISK:1,MONITOR:1

and an `AUTOEXEC.BAT` of `@ECHO OFF`, and a 16 MB FAT disk, `pmset-usb.img`, for a USB disk. It starts LEMU's QEMU,
named `m33-pmset`, with the system disk on AHCI and the USB disk on an xHCI controller, QEMU's monitor on
`build/uefi-debug/lemu/pmset-monitor.sock`, the kernel's log in `pmset-serial.log`, and QEMU's traces of the IDE
commands (`ide_bus_exec_cmd`) and the SCSI ones (`scsi_req_parsed`) in `pmset-trace.log`.

`drive.py` then checks, through the monitor, printing PASS or FAIL for each:

1. A minute after the last key, the log says the monitor is blank, and a screendump is all black.
2. The trace shows STANDBY IMMEDIATE (command E0h) sent to the SATA disk and START STOP UNIT (27) to the USB disk, and
   the log says both are on standby.
3. A key, x, shows the screen again: the screendump is no longer black.
4. It types, through the monitor's `sendkey`:

        ECHO WOKE>C:\WOKE.TXT
        PMSET>C:\SHOW.TXT
        PMSET /SLEEP:5>C:\SLEEP.TXT
        PMSET /DISK:2 /MONITOR:3 /OFF:1>C:\SET.TXT

`run.sh` then waits up to three minutes for the computer to switch itself off, which it does a minute after the last
use, and checks from the disk, with mtools:

- the log says it switched off after 60 seconds without use, and QEMU ended by itself;
- `WOKE.TXT` holds WOKE: the x that showed the screen was not typed before ECHO;
- `SHOW.TXT` shows a minute for the disks and the monitor, and that the computer cannot sleep;
- `SLEEP.TXT` says "This computer cannot sleep.";
- `SET.TXT` shows the new times, and `CONFIG.SYS` has one POWERSAVE line, `POWERSAVE=DISK:2,MONITOR:3,OFF:1`.

The last line is `pmset: passed` or `pmset: FAILED`, and the exit status 0 or 1. The disks are made again at each run,
and deleted after a pass with `tests/lemu/vms/clean.sh`; the logs and the trace stay.

Sleep (ACPI's S3) is not done yet: once it is, this scenario also suspends the computer with
`-global ICH9-LPC.disable_s3=0`, wakes it with the monitor's `system_wakeup`, and checks the keyboard, the disk and the
network after it.