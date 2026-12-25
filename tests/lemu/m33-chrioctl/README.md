# M33: character devices' IOCTL, open and close functions

Checks driver ABI 20's functions of a character device: its control channel, which programs read and write with
`DOS64_IOCTL_READ_CONTROL` and `DOS64_IOCTL_WRITE_CONTROL` (INT 21h AX=4402h and AX=4403h), `DOS64_DEVICE_IOCTL` in its
device information, and its open and close functions; and that a driver built before them still loads and works.

`ioctl.sh` boots a FAT disk of DOS64 made by `tests/lemu/vms/make-disk.sh` on q35, with TCG by default (KVM fails while
VMware's `vmmon` module is loaded; `ACCEL='-accel kvm -cpu host'` otherwise). `CONFIG.SYS` loads `C:\TESTS\CHRIOCTL.SYS`
and the SDK's `SAMPLE.SYS`; `AUTOEXEC.BAT` runs `C:\TESTS\CHRTEST.EXE` and `TYPE SAMPLE$`, their output on COM1, and
`REBOOT /P`.

CHRIOCTL.SYS adds:

- `IOCTL$`, with `dos64k_add_char_device_size()`: its control channel is a structure of counters, of the opens it let,
  the closes it was told of and the opens it refused, a value a write sets, and whether to refuse opens.
- `OLDABI$`, with `dos64k_add_char_device()`, from a structure laid out as before ABI 20 and followed by pointers that
  are not functions, which the kernel must not take for its IOCTL, open and close functions.

It also checks that `dos64k_add_char_device_size()` refuses a size smaller than ABI 19's structure. CHRTEST.EXE checks
the device information of both, a write and a read of `IOCTL$`'s control channel, the device's and the kernel's errors
(a short buffer, more than 64 KB, a bad pointer), that a second open is counted and a duplicated handle is not, that
only the last close of an open is told, that a refused open fails with the device's code and is not closed after, that
`OLDABI$`, `NUL` and a file have no control channel, and that both devices still read their data. The script checks
the log for `CHRTEST.EXE: all passed`, CHRIOCTL.SYS's line, SAMPLE.SYS's greeting and the batch's end, and prints PASS
or FAIL.