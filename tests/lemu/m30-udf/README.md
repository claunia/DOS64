# M30: UDF discs and disks through UDF.IFS

Checks that `UDF.IFS` reads UDF volumes made by `mkudffs` and filled by Linux's UDF driver: a CD-ROM in an AHCI CD-ROM
drive and the same disc in a USB CD drive, and a hard disk formatted over the whole disk, without a partition table;
and a bridge disc of ISO 9660 and UDF 1.02 made by `mkisofs`, read by `CDFS.IFS` without the driver and by `UDF.IFS`
with it, loaded before `CDFS.IFS`. `DIR` lists long names, `TYPE` and `COPY` read files, and `XCOPY /S` copies whole
trees that `MD5DEEP` checks against the hashes the host wrote on each disc.

## Setup

Build the uefi-debug preset's images, which stage `UDF.IFS` in `C:\DOS64`, make a FAT disk of DOS64, and make the UDF
media, which needs `mkudffs`, `mkisofs` and udisks, through which Linux's UDF driver fills them:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-udf.img
tests/lemu/m30-udf/mkudf.sh build/uefi-debug/lemu
```

| Image                | What it is
|----------------------|------------
| `m30-udf-cd.iso`     | A CD-ROM of UDF 2.01, blocks of 2048 bytes, label `DOS64UDFCD`, serial `8888-8888`
| `m30-udf-hd.img`     | A 32 MiB hard disk of UDF 2.01 over the whole disk, blocks of 512 bytes, label `DOS64UDFHD`,
|                      | serial `4444-4444`
| `m30-udf-bridge.iso` | ISO 9660 with Joliet and Rock Ridge, and UDF 1.02, label `DOS64BRIDGE`

Each holds `content.py`'s files: `HASHES.MD5`, and `DATA` with `README.TXT`, `A long file name with spaces, as UDF keeps
it.txt`, `Ñandú en español.txt`, `EMPTY.TXT`, `BIG.BIN` (3,158,073 bytes), `Dir One\Dir Two\Deep file.txt`, three files
in `Photos from the summer` and 200 in `MANY`, 209 files, all dated 2026-12-24 12:00 UTC.

The VM, with the three media on the AHCI controller and the CD again in a USB CD drive:

```sh
L=build/uefi-debug/lemu
DISK_IMAGE=$L/m30-udf.img tests/lemu/vms/run-vm.sh disk -name m30-udfifs \
    -drive if=none,id=ucd,format=raw,media=cdrom,readonly=on,file=$L/m30-udf-cd.iso \
    -device ide-cd,drive=ucd,bus=ahci.1 \
    -drive if=none,id=uhd,format=raw,snapshot=on,file=$L/m30-udf-hd.img -device ide-hd,drive=uhd,bus=ahci.2 \
    -drive if=none,id=ubr,format=raw,media=cdrom,readonly=on,file=$L/m30-udf-bridge.iso \
    -device ide-cd,drive=ubr,bus=ahci.3 \
    -device qemu-xhci,id=uxhci -device usb-bot,bus=uxhci.0,id=bot \
    -drive if=none,id=usbcd,format=raw,media=cdrom,readonly=on,file=$L/m30-udf-cd.iso \
    -device scsi-cd,bus=bot.0,drive=usbcd &
```

`vm-wait` `m30-udfifs`, then `serial-expect` `kernel ready` from cursor 0. Type commands with `type-text` and read the
console with the debug monitor's `screen` command (`serial-write` `screen\r`); wait for each command to finish (the
screen stable) before typing the next, as keys typed meanwhile may be lost.

## Steps

1. **Without the driver.** Put a CONFIG.SYS of `TZ=Europe/Madrid` and `IFS=C:\DOS64\CDFS.IFS` on the disk
   (`mcopy -o -i $L/m30-udf.img@@1M CONFIG.SYS ::/CONFIG.SYS`) and start the VM. COM1: `[block] hd1: no partition
   table, one volume`, then `D: hd1, fixed, 32 MiB`, `E: cd0, CD-ROM`, `F: cd1, CD-ROM` and `G: usb0, CD-ROM`. The
   monitor's `vol D`, `vol E` and `vol G` answer `vol: unknown filesystem`; `vol F` answers `F: ISO9660, label
   "DOS64BRIDGE"`: CDFS reads the bridge disc.
2. **DEVLOAD.** `DEVLOAD C:\DOS64\UDF.IFS` answers `C:\DOS64\UDF.IFS loaded.` (COM1: `file system driver UDF`,
   `UDF.IFS: instance 0`). `vol D`, `vol E` and `vol G` now answer `D: UDF, label "DOS64UDFHD", serial 4444-4444, 0 of
   65536 clusters of 512 bytes free`, `E: UDF, label "DOS64UDFCD", serial 8888-8888, 0 of 8192 clusters of 2048 bytes
   free` and the same for G:, each after `UDF.IFS: UDF 2.01 volume ...`; F: stays ISO9660, mounted before.
3. **DIR.** `DIR E:\DATA`: `.`, `..`, the three directories by their long names, `A long file name with spaces, as UDF
   keeps it.txt` (3,780 bytes), `BIG.BIN` (3,158,073), `EMPTY.TXT`, `README.TXT` and `Ñandú en español.txt`, all dated
   12-24-2026 13:00, Madrid's time of 12:00 UTC; 3,161,890 bytes in 5 files and 3 dirs, 0 bytes free.
4. **TYPE, COPY, FC.** `TYPE "D:\DATA\Dir One\Dir Two\Deep file.txt"` answers `Three levels down.`;
   `COPY "E:\DATA\A long file name with spaces, as UDF keeps it.txt" C:\LONG.TXT` and `COPY D:\DATA\BIG.BIN C:\BIG.BIN`
   copy one file each; `FC /B D:\DATA\BIG.BIN C:\BIG.BIN` answers `FC: no differences encountered`.
5. **XCOPY from the USB CD.** `XCOPY /S /E G:\DATA C:\UDFCOPY\` lists the files and answers `209 File(s) copied`.
   `MD5DEEP -k E:\HASHES.MD5 -x -r C:\UDFCOPY` writes nothing and `ECHO %?` answers `0`: every copy's hash is known;
   `MD5DEEP -k E:\HASHES.MD5 -m -r C:\UDFCOPY | FIND /C "UDFCOPY"` answers `209`.
6. **Refusals and MS-DOS names.** `TYPE E:\BOGUS\X.TXT` answers `File not found "E:\BOGUS\X.TXT"`;
   `COPY C:\LONG.TXT E:\DATA` answers `Can't create "E:\DATA\LONG.TXT"` and `0 files copied`.
   `DIR /X /B D:\DATA\*.txt` lists `ALON#ME8.TXT`, `EMPTY.TXT`, `README.TXT` and `_AND#8I-.TXT`;
   `CD /D D:\DATA\PHOT#1F-` changes D:'s directory by its MS-DOS name, and `TRUENAME D:holid*1.jpe*` answers
   `D:\DATA\Photos from the summer\holid*1.jpe*`, the directory by its recorded name.
7. **IFS= and the bridge disc.** `vm-power quit`, put `TZ=Europe/Madrid`, `IFS=C:\DOS64\UDF.IFS` and
   `IFS=C:\DOS64\CDFS.IFS`, in that order, in CONFIG.SYS and start the VM again. Before `kernel ready`, COM1 has
   `file system driver UDF` and `UDF.IFS: instance 0`. `vol F` answers `UDF.IFS: UDF 1.02 volume DOS64BRIDGE` and
   `F: UDF, label "DOS64BRIDGE"`: UDF.IFS, loaded before CDFS.IFS, takes the bridge disc. The monitor's `dir F:\DATA`
   lists each entry's MS-DOS name, size, time (13:00) and long name, `_AND#8I-.TXT` for `Ñandú en español.txt`.
8. `XCOPY /S /E /Q F:\DATA C:\BRCOPY\` and `XCOPY /S /E /Q D:\DATA C:\HDCOPY\` answer `209 File(s) copied` each;
   `MD5DEEP -k F:\HASHES.MD5 -m -r C:\BRCOPY | FIND /C "BRCOPY"` and the same for `C:\HDCOPY` with `D:\HASHES.MD5`
   answer `209`, `MD5DEEP -k F:\HASHES.MD5 -x -r C:\BRCOPY` writes nothing and `ECHO %?` answers `0`.
   `DIR /S D:\DATA | FIND "files"` ends with `3,228,802 bytes in 209 files and 4 dirs`.
9. `vm-power quit`.

Run on 2026-12-24 with the uefi-debug build: every step as written.

## Cleaning up

Once the scenario has passed, delete the disk and the media. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-udf.img m30-udf-cd.iso m30-udf-hd.img m30-udf-bridge.iso
```