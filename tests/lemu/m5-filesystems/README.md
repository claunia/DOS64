# M5: filesystems and long file names

Checks that DOS64 starts from each filesystem it can boot from, and that the kernel reads the boot volume with its
long names: a FAT12 floppy, FAT16 and FAT32 disks, an exFAT disk whose loader is on a small EFI System Partition, and
an ISO9660 CD.

## Setup

Build the images once the uefi-debug preset is built: `tests/lemu/m5-filesystems/make-images.sh`. They hold the
staged files plus `Long File Name.txt`, `naïve café.txt`, `LongNameWithoutSpaces.txt` and
`Directory With A Long Name\inside.txt`, and each has its own volume label.

| Variant     | Image           | Boot volume
|-------------|-----------------|-------------
| `m5-floppy` | `m5-floppy.img` | FAT12 (M5FLOPPY), on a USB drive
| `m5-fat16`  | `m5-fat16.img`  | FAT16 partition (M5FAT16), then an 8 MiB EFI System partition
| `m5-fat32`  | `m5-fat32.img`  | FAT32 partition (M5FAT32), then an 8 MiB EFI System partition
| `m5-exfat`  | `m5-exfat.img`  | exFAT partition (M5EXFAT); the loader starts from an 8 MiB FAT ESP before it
| `m5-cdrom`  | `m5.iso`        | ISO9660 with Joliet and Rock Ridge (M5CD); the loader starts from the El Torito image

## Steps

For each variant:

1. Start the VM: `tests/lemu/vms/run-vm.sh <variant> &`, `vm-wait` until `dos64-<variant>` is up, and
   `serial-expect` `DOS64: kernel ready` from cursor 0.
2. The log must show the boot drive with its filesystem and label, then its root directory with the long names, for
   example on exFAT:

   ```
   [boot] found \DOS64.SYS on the exFAT volume of another device
   [drives] C: hd0p2, fixed, 55 MiB, boot drive
   [vfs] C: exFAT, label "M5EXFAT"
   [vfs] C:\DOS64.SYS
   [vfs] C:\Directory With A Long Name\
   [vfs] C:\EFI\
   [vfs] C:\Long File Name.txt
   [vfs] C:\LongNameWithoutSpaces.txt
   [vfs] C:\naïve café.txt
   ```

   The CD and the exFAT disk show the `found \DOS64.SYS` line: the loader reads the kernel through lib/fs. On the CD
   the boot drive is `C: cd0, CD-ROM`; on FAT16 and FAT32 it is `C: hd0p1`.
3. `serial-write` `type <drive>:\LongNameWithoutSpaces.txt\r` answers `A long name the debug monitor can type.`
4. `vm-power quit`.

The kernel has no USB driver yet (M11), so on `m5-floppy` it logs `the boot drive was not found`. The variant also
attaches a copy of the floppy as an AHCI disk, `C:`: `vol C:\r` answers `C: FAT12, label "M5FLOPPY"` and `dir C:\\\r`
lists the long names next to their aliases (`LONGFI~1.TXT  Long File Name.txt`).

## Expected result

Every variant boots and every check passes.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`, the floppy's copy too. After a
failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh 'm5-*.img' m5.iso
```