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