# M30: btrfs disks read through BTRFS.IFS

Checks that `C:\DOS64\BTRFS.IFS` reads btrfs volumes that Linux's mkfs.btrfs made (D395): partitions of Linux's GPT
type, which get letters only once the driver takes them, a volume over two whole disks without a partition table,
compressed files (Zstandard and LZO), subvolumes chosen by two `IFS=` lines, a symbolic link, long names with their
8.3 aliases, and nothing written.

## Setup

Build the uefi-debug preset's images, which stage `BTRFS.IFS` in `C:\DOS64`, and the host-tests preset's btrfs unit
test images, whose RAID 0 volume the scenario reads; then make a FAT disk of DOS64 and the btrfs disks:

```sh
cmake --build --preset uefi-debug --target images
cmake --build --preset host-tests --target btrfs_test_images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-btrfs.img
tests/lemu/m30-btrfs/mkbtrfs.sh build/uefi-debug/lemu build/host-tests/tests/unit/btrfs/images
printf 'IFS=C:\\DOS64\\BTRFS.IFS\r\nIFS=C:\\DOS64\\BTRFS.IFS /SUBVOL:@home\r\n' > CONFIG.SYS
mcopy -o -i build/uefi-debug/lemu/m30-btrfs.img@@1M CONFIG.SYS ::/CONFIG.SYS
mcopy -o -i build/uefi-debug/lemu/m30-btrfs.img@@1M build/uefi-debug/lemu/tree.md5 ::/TREE.MD5
```

`mkbtrfs.sh` says what the disks hold: `m30-btrfs-linux.img`, GPT with two Linux filesystem data partitions,
`LINUXROOT` (Zstandard; subvolumes `@`, the default, holding the tree, and `@home`) and `LZODATA` (LZO; the tree at its
top level), and `raid0-1.img` and `raid0-2.img`, the two devices of the RAID 0 volume `raid0`. `TREE.MD5` has the
MD5 of each of the tree's 210 files.

Start the VM with the three disks on AHCI:

```sh
L=build/uefi-debug/lemu
LEMU_QEMU=$HOME/Development/lemu/build-x86_64/qemu-system-x86_64 DISK_IMAGE=$L/m30-btrfs.img \
    tests/lemu/vms/run-vm.sh disk -name m30-btrfsifs \
    -drive if=none,id=b1,format=raw,file=$L/m30-btrfs-linux.img -device ide-hd,drive=b1,bus=ahci.1 \
    -drive if=none,id=b2,format=raw,file=$L/raid0-1.img -device ide-hd,drive=b2,bus=ahci.2 \
    -drive if=none,id=b3,format=raw,file=$L/raid0-2.img -device ide-hd,drive=b3,bus=ahci.3 &
```

`vm-wait` `m30-btrfsifs`, `serial-expect` `kernel ready` from cursor 0. Type commands with `type-text` (a real line
end after each) and read the console with the debug monitor's `screen` command (`serial-write` `screen\r`).

## Steps

1. **Letters.** COM1 before `kernel ready`: `[block] hd2: no partition table, one volume` and the same for hd3, which
   get D: and E: with the other drives; after the IFS= lines, `instance 0 mounts "LINUXROOT", subvolume 257`,
   `instance 1 mounts "LINUXROOT", subvolume 256`, `[vfs] G: instance 1 of BTRFS, on the volume of F:`, `[drives] F:
   hd1p1, fixed, 300 MiB, another system's partition`, `instance 0 mounts "LZODATA", subvolume 5`, `instance 1 does
   not mount the volume of drive H: (not found)`, `[drives] H: hd1p2`; then, the fixed drives mounted for the further
   instance, `instance 0 takes "raid0", device 1 of 2, mounted once its other devices are there` (D:), `instance 0
   mounts "raid0", subvolume 5, device 2 of 2` (E:), and instance 1 refusing both.
2. **The default subvolume.** `DIR F:`: volume `LINUXROOT`, `data`, `deep`, `many`, `text`, `hello.txt` dated
   2-03-2001 4:05 (UTC, DOS64's time zone here), `link` of 580,000 bytes (the symbolic link, as its target), `Long File
   Name.txt`, `README.TXT`, `readonly.txt`, `Ñandú café.txt`; `.profile` hidden; 580,099 bytes in 6 files and 4 dirs.
   `DIR /X F:\ | FIND "~"`: `LONGFI~1.TXT  Long File Name.txt` and `ÑANDúC~1.TXT  Ñandú café.txt`.
3. **The other subvolume, aliases, the RAID volume.** `TYPE G:\USER\DOCS\TODO.TXT` gives `Buy milk.`, `TYPE
   F:\LONGFI~1.TXT` `A long name.`, `TYPE D:\HELLO.TXT` `Hello from btrfs RAID!` (the volume put off on D: is mounted
   now that E: has the other device). `DIR /S G:\` lists `user\notes.txt` and `user\Docs\todo.txt`, 29 bytes in 2
   files.
4. **COPY, XCOPY /S, compared.** `COPY F:\data\RANDOM.BIN C:\RANDOM.BIN`, `COPY H:\LINK C:\LOREM.TXT`,
   `XCOPY F:\ C:\COPYF\ /S /H > NUL`, `XCOPY H:\ C:\COPYH\ /S /H > NUL`; then
   `MD5DEEP -r -x -k C:\TREE.MD5 C:\COPYF C:\COPYH F:\ H:\ C:\RANDOM.BIN C:\LOREM.TXT` prints nothing (no file whose
   MD5 is not known), and `MD5DEEP -r -m -k C:\TREE.MD5 X | FIND /C /V ""` gives 210 for each of `C:\COPYF`,
   `C:\COPYH`, `F:\` and `H:\`. `MD5DEEP D:\STRIPES.BIN E:\STRIPES.BIN` gives `567d2ca16ea474cb7248b7e6e7fc783c` for
   both, the MD5 of the file the unit tests know.
5. **Nothing written.** `DEL F:\HELLO.TXT` answers `Can't delete "F:\hello.txt"`, `COPY C:\CONFIG.SYS H:\` `Can't
   create "H:\CONFIG.SYS"`, `MD G:\NEW` `Unable to create directory "G:\NEW"`.
6. `vm-power quit`.

Run on 2026-12-24 with the uefi-debug build: every step as written.

## Cleaning up

Once the scenario has passed, delete the disks. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-btrfs.img m30-btrfs-linux.img raid0-1.img raid0-2.img tree.md5
```