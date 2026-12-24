# M30: booting through mini file system drivers

Checks that DOS64 starts from FAT16, FAT32, exFAT and an ISO 9660 CD through their mini drivers (D392): the loader
reads `<FS_NAME>.MFS` beside DOS64.SYS and gives it to the kernel in BootInfo 6, the kernel mounts the boot drive with
it, reads through it only the full driver, the file of CONFIG.SYS's `IFS=` line naming it or `\DOS64\<FS_NAME>.IFS`
without one, and hands the drive over to the full driver before CONFIG.SYS is carried out; the `IFS=` line of the boot
drive's driver then loads nothing again. The kernel has no file system of its own: a volume is read only when an
`IFS=` line, or the boot, loaded its driver. And that a missing mini driver stops the loader, and a missing full
driver the kernel, each with a message naming it.

## Setup

Build the uefi-debug preset's images, then make the disks: a FAT16 disk and a FAT32 one, which mtools writes, and an
exFAT one, from the build's packages, each without a CONFIG.SYS:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-boot16.img --fs fat16 --size 1024
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-boot32.img --fs fat32
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-bootex.img --fs exfat
```

Start each VM below with `-S` and a name of its own, `vm-wait` it, `vm-power resume`, and `serial-expect` from cursor
0. Type commands with `type-text` and read the console with the debug monitor's `screen` command (`serial-write`
`screen\r`). `vm-power quit` after each.

## Steps

1. **FAT16, with the driver's line after another's.** Put this CONFIG.SYS on the FAT16 disk and start it:

   ```
   FILES=40
   IFS=C:\DOS64\CDFS.IFS
   IFS=C:\DOS64\FAT.IFS
   ```

   ```sh
   mcopy -o -i build/uefi-debug/lemu/m30-boot16.img@@1M CONFIG.SYS ::/CONFIG.SYS
   DISK_IMAGE=build/uefi-debug/lemu/m30-boot16.img tests/lemu/vms/run-vm.sh disk -S -name m30-boot16 &
   ```

   COM1, in order: `[boot] read \FAT.MFS, ... bytes`; `[driver] mini file system driver FAT at 0xffffffffa0000000`;
   `[ifs] C: mounted by C:\FAT.MFS, the mini driver`; `[ifs] CONFIG.SYS line 3 names the boot drive's file system
   driver`; `[driver] C:\DOS64\FAT.IFS at ...: file system driver FAT`; `[ifs] C: handed over to C:\DOS64\FAT.IFS`;
   `[vfs] C: FAT16, label "DOS64"`; then, as CONFIG.SYS is carried out, `[driver] C:\DOS64\CDFS.IFS at ...` and
   `[driver] C:\DOS64\FAT.IFS : an instance of FAT made already`, and `kernel ready`.
2. The drive is written through FAT.IFS: `MD C:\NEWDIR`, `COPY C:\COMMAND.COM C:\NEWDIR\A_LONG_NAME.BIN`, `FC /B
   C:\COMMAND.COM C:\NEWDIR\A_LONG_NAME.BIN` (`FC: no differences encountered`), and `DIR /X C:\NEWDIR` lists
   `A_LONG~1.BIN  A_LONG_NAME.BIN`, 1,052,672 bytes.
3. **FAT32, without CONFIG.SYS.** Start the FAT32 disk (`DISK_IMAGE=build/uefi-debug/lemu/m30-boot32.img
   tests/lemu/vms/run-vm.sh disk -S -name m30-boot32`). COM1: `read \FAT.MFS`, `C: mounted by C:\FAT.MFS`, no line
   naming the driver, `C:\DOS64\FAT.IFS at ...`, `handed over to C:\DOS64\FAT.IFS`, `C: FAT32`, `no C:\CONFIG.SYS`,
   `kernel ready`: the fallback.
4. **exFAT, without CONFIG.SYS.** Start the exFAT disk the same way (`-name m30-bootex`): the loader starts from its
   EFI System partition and finds DOS64.SYS on the exFAT partition: `found \DOS64.SYS on the exFAT volume of another
   device`, `read \EXFAT.MFS`; then `mini file system driver EXFAT`, `C:\DOS64\EXFAT.IFS at ...`, `handed over to
   C:\DOS64\EXFAT.IFS`, `C: exFAT`, `kernel ready`.
5. **exFAT, the USB image.** `tests/lemu/vms/run-vm.sh disk -S -name m30-bootusb`: `read \EXFAT.MFS`, `CONFIG.SYS line
   N names the boot drive's file system driver`, `handed over to C:\DOS64\EXFAT.IFS`, the start-up menu (Enter), then
   `C:\DOS64\EXFAT.IFS : an instance of EXFAT made already`, `C:\DOS64\FAT.IFS at`, `C:\DOS64\UDF.IFS at`,
   `C:\DOS64\CDFS.IFS at` and `shell: C:\COMMAND.COM /P`. `DIR C:\*.MFS /A` lists `CDFS.MFS`, `EXFAT.MFS` and
   `FAT.MFS`.
6. **An ISO 9660 CD, the DVD image.** `tests/lemu/vms/run-vm.sh cdrom -S -name m30-bootcd`: `found \DOS64.SYS on the
   ISO9660 volume of another device`, `read \CDFS.MFS`, `C: cd0, CD-ROM, ... boot drive`, `mini file system driver
   CDFS`, `handed over to C:\DOS64\CDFS.IFS`, `C: ISO9660, label "DOS64"`; after the menu (Enter), FAT.IFS, EXFAT.IFS
   and UDF.IFS loaded, `C:\DOS64\CDFS.IFS : an instance of CDFS made already`, and the RAM drive D:, which FAT.IFS
   reads: `ECHO HELLO > D:\T.TXT` then `TYPE D:\T.TXT` answers `HELLO`.
7. **A full driver that is not there.** Put `IFS=C:\NOPE\FAT.IFS` alone in the FAT16 disk's CONFIG.SYS and start it:
   the kernel stops with `C:\NOPE\FAT.IFS cannot be read: DOS64 cannot read drive C: without it` (COM1 `[panic]`).
8. **A mini driver that is not there.** Take FAT.MFS off the FAT32 disk and start it:

   ```sh
   mattrib -i build/uefi-debug/lemu/m30-boot32.img@@1M -r -s -h ::/FAT.MFS
   mdel -i build/uefi-debug/lemu/m30-boot32.img@@1M ::/FAT.MFS
   ```

   The loader says `DOS64 loader error: cannot read \FAT.MFS` and gives the computer back to the firmware.
9. Delete the disks: `tests/lemu/vms/clean.sh m30-boot16.img m30-boot32.img m30-bootex.img`.