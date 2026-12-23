# M4: storage

Checks PCI, AHCI disks and CD-ROM, MBR and GPT partition tables, drive letters in DOS order and reading every
drive, including a disc being changed.

## Setup

Build the extra disks once (needs sfdisk, sgdisk and mkfs.fat): `tests/lemu/m4-storage/make-disks.sh`. They are made
in `build/uefi-debug/lemu`; each formatted partition has its own volume label. The boot disk is a FAT16 one, made with
`tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m4-boot.img --fs fat16` and given to the VM with `DISK_IMAGE`.

| Disk         | Partitions
|--------------|------------
| `m4-boot.img` | MBR: FAT16, the boot volume; EFI System partition, with no letter
| `m4-mbr.img` | MBR: primary FAT16 (MBR-PRIMARY); logical FAT16 (MBR-LOGIC1) and FAT32 (MBR-LOGIC2); Linux
| `m4-gpt.img` | GPT: EFI System (GPT-ESP, FAT12), basic data (GPT-DATA, FAT16), Linux
| `dos64-dvd.iso` | DVD-ROM

## Steps

1. Start the VM: `DISK_IMAGE=build/uefi-debug/lemu/m4-boot.img tests/lemu/vms/run-vm.sh storage &`, `vm-wait` until
   `dos64-storage` is up, and `serial-expect` `DOS64: kernel ready`.
2. The start-up log must show, in this order:

   ```
   [drives] C: hd0p1, fixed, 829 MiB, boot drive
   [drives] D: hd1p1, fixed, 20 MiB
   [drives] E: hd2p2, fixed, 20 MiB
   [drives] F: hd1p5, fixed, 10 MiB
   [drives] G: hd1p6, fixed, 8 MiB
   [drives] H: cd0, CD-ROM, 688 MiB
   ```

   The first DOS partition of each disk comes first, then the logical partitions, then the remaining ones, then the
   CD-ROM; the Linux partitions and the EFI System partitions get no letter (D039).
3. `serial-write` `read C 0 50\r`, then the same for D to G, and `read H 10 30\r`. Each hard disk drive shows a FAT
   boot sector with its volume label (DOS64, MBR-PRIMARY, GPT-DATA, MBR-LOGIC1, MBR-LOGIC2); the CD shows `CD001` in
   sector 16 (0x10).
4. `media` `eject` `cd0`. Wait over a second (for example `serial-write` `uptime\r` twice with `char-delay-ms` 100),
   then `read H 10 30\r` answers `cd0 sector 10: no media`.
5. `media` `insert` `cd0` with `build/uefi-debug/images/dos64-dvd.iso`. QEMU reports no media for a few seconds while it
   loads the disc; then `read H 10 30\r` shows `CD001` again.
6. `vm-power quit`.

## Expected result

Every check passes.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh m4-boot.img m4-mbr.img m4-gpt.img
```