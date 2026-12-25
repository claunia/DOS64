# M33: the display's refresh rate, and WAIT_RETRACE timed against it

`refresh.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m33-refresh/refresh.sh
```

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT` runs `\TESTS\REFRESH.EXE`
(`tests/programs/refresh.c`) and switches off, once on each of QEMU's display adapters that OVMF gives a GOP: the
standard VGA (`-vga std`), `bochs-display` and `virtio-vga`; `ADAPTERS` picks fewer. REFRESH, in text mode, mode
13h, mode 12h and the native mode, asks `DOS64_SYS_VIDEO_REFRESH` for the rate and how it is known, then waits for
the retrace for five seconds, changing the mapped screen after each frame, and writes a line on COM1:

```
REFRESH 13h: rate 60000 mHz assumed, 300 frames in 5000999 us = 59988 mHz, frames 16000 to 17000 us
```

OVMF's video drivers give no EDID, so on QEMU the rate is 60 Hz, assumed, in every mode: each mode is drawn on the
display in the mode the firmware set, whose rate is the display's. The checks: the kernel's log says
`refresh rate 60.000 Hz, assumed`; in each mode the rate is 60000 mHz, assumed, and the frames came at 59400 to
60600 mHz; and REFRESH passed, its own check being the frames within 1% of the rate.

The rates derived from an EDID, and the VGA's retrace believed only at the EDID's rate, cannot be reached on QEMU:
the host's tests (`tests/unit/display`) give them EDIDs and retraces' times, and a real machine whose firmware gives
the EDID shows `refresh rate <rate> Hz, from the EDID` or `from the VGA's retrace` in the kernel's log.

Once every check has passed, the disk and the UEFI variables are deleted, and only the serial logs,
`serial-<adapter>.log`, stay in `build/<preset>/lemu/m33-refresh`.