# M27: more USB devices

## USB Attached SCSI
 `uas.sh` runs by itself, without the LEMU MCP tools, as `tests/lemu/m19-speed/bench.sh` does: it boots a FAT disk made
by `tests/lemu/vms/make-disk.sh` with an `AUTOEXEC.BAT` that writes what it does to COM1, drives QEMU's monitor to
unplug and plug a disk,
prints the log and a PASS or FAIL line for each check, and exits with the number that failed.

    tests/lemu/m27-usb/uas.sh

QEMU's `usb-uas` is a UAS disk with a SCSI bus behind it; each disk here has two units (`scsi-hd` at LUN 0 and 1),
made by `make-disks.sh`: FAT32 and exFAT on the one on `qemu-xhci`, a USB 3 port, where it uses streams; FAT16 and
exFAT on the one on `usb-ehci`, USB 2, where it has none and says with read ready and write ready IUs when the data
moves. A Bulk-Only `usb-storage` disk on a second xHCI controller is beside them for the times.

1. **UAS starts.** The log shows `xhci0:1: USB Attached SCSI, streams` and `ehci0:1: USB Attached SCSI`, and each
   disk's two units from REPORT LUNS: D: (FAT32) and E: (exFAT) on USB 3, F: the Bulk-Only disk, G: (FAT16) and H:
   (exFAT) on USB 2.
2. **Reading and writing.** On each drive `TYPE HELLO.TXT` (the FAT ones), `COPY` of a 32 MB file of random bytes
   there and back to `NUL`, timed, `FC /B` against the original (`no differences encountered`), `DIR` and `CHKDSK`
   with no errors.
3. **Unplugged and plugged in.** `device_del` takes the USB 3 disk away: the log shows `xhci0:1 disconnected` and
   `usb0: removed`, `usb1: removed`. A new `usb-uas` with the same files is added and attached (`qom-set ...
   attached true`, as a `usb-uas` added later waits for its units); it comes up with streams again, and `TYPE` and
   `FC /B` on D: and E: and `CHKDSK E:` find everything as it was.
4. **No timeouts.** No command times out, so no ABORT TASK is sent.

For a manual run with the LEMU MCP tools, `tests/lemu/vms/run-vm.sh uas` starts the same two UAS disks.

What QEMU cannot show: a disk with Bulk-Only in setting 0 and UAS in setting 1, and the fallback to Bulk-Only when
UAS does not start (QEMU's `usb-uas` has UAS alone: on `qemu-xhci,streams=off` the log says `no streams for UAS`
and `USB Attached SCSI does not start`, and the interface is left without a driver), the task management functions
of a command that does not end, and the list of devices whose UAS does not work, empty for now. They wait for a real
UAS enclosure.

Last run on 2026-12-21, in LEMU's QEMU with KVM: all four as written. Copying the 32 MB file took 0.46 s to the USB 3
UAS disk's FAT32 drive and 0.20 s to its exFAT one, 0.52 s to the Bulk-Only disk's FAT32 drive, 1.81 s and 1.48 s
to the USB 2 UAS drives.

## Joysticks and gamepads

`joystick.sh` runs by itself as `uas.sh` does. Without a gamepad, it checks what has no device: JOYSTICK's list, its
`/?` and its errors, the joystick system calls through `JOYSTICK /LOAD`, which sets 16 calibrations from a
`JOYSTICK.INI` of 17 devices and is refused the 17th, and the VDM's game port, read by `\TESTS\JOYPORT.COM`: port 201h
reads FFh and its axes never drop (`COUNTS=2000 2000 2000 2000`), and INT 15h AH=84h sets the carry, with AL=F0h for
the buttons.

    tests/lemu/m27-usb/joystick.sh

QEMU emulates no gamepad, so a real one is passed through from the host with `JOY_USB`, its vendor and product as
`lsusb` shows them. The user running QEMU must be able to write the device's node (as root, `setfacl -m
u:<user>:rw /dev/bus/usb/<bus>/<device>`), and QEMU needs libusb (see `tests/lemu/vms/run-vm.sh`'s `USB_HOST`):

    JOY_USB=045e:028e QEMU=$HOME/Development/lemu/build-x86_64/qemu-system-x86_64 tests/lemu/m27-usb/joystick.sh

Then the kernel log shows `[joystick] 0: <name> (<vendor>:<product>), ...`, JOYSTICK lists it, port 201h's first two
axes drop after a count that follows the stick, and INT 15h AH=84h clears the carry.

Moving a DOS game's player is checked by hand, with the LEMU MCP tools, as nothing moves the stick for the script:

1. Start the VM with the gamepad: `USB_HOST=045e:028e LEMU_QEMU=... tests/lemu/vms/run-vm.sh disk -S &`, and press
   Enter at the start-up menu.
2. `JOYSTICK`: the gamepad is listed. `JOYSTICK 1`: each axis's bar follows its stick or trigger, the hat names the
   directional pad's direction, and the buttons held are shown by number; a key ends it.
3. `JOYSTICK 1 /C`: let go, press a key, move every stick and trigger to its ends, press a key. The axes are
   calibrated and kept in `\DOS64\JOYSTICK.INI`; `JOYSTICK 1` shows each stick at 0 at rest and at -32767 and 32767
   at its ends.
4. `\TESTS\JOYPORT L`: the counts of axes 1 and 2 follow the left stick, and axes 3 and 4 the right one; AL's bits 4
   and 5 clear while A and B are held. A key ends it.
5. A DOS game that takes a joystick, such as Wolfenstein 3D in `C:\DEMOS`: choose the joystick in its control
   menu, calibrate it as it asks, and the player moves and fires with the gamepad.

Gamepads to try: an Xbox 360 controller or one of its many copies (`045e:028e`), for the Xbox 360 protocol; an Xbox
One or Xbox Series controller (`045e:02ea`, `045e:0b12`), for GIP; and a HID gamepad, such as a DualShock 4
(`054c:05c4` or `054c:09cc`), a DualSense (`054c:0ce6`), a Logitech F310 in its DirectInput mode (`046d:c216`) or any
cheap PC gamepad.