# M30: ext2, ext3 and ext4 through EXT4.IFS

Checks that `EXT4.IFS` reads Linux's disks, read-only (D392, D394): three disks that mke2fs and debugfs make,
partitioned as Linux partitions them, get drive letters only once the driver is loaded, by DEVLOAD or by `IFS=` in
CONFIG.SYS; DIR shows their long names, TYPE their files, a symbolic link as its target and a dirty journal's last
contents; COPY and XCOPY /S copy them to C:, and FC finds the copies the same; nothing is written to them.

[mkdisks.sh](mkdisks.sh) makes the disks, each holding the same tree:

- `m30-ext2.img`: MBR, one partition of type 83h; ext2, label `LINUX2`.
- `m30-ext3.img`: GPT, one Linux file system data partition; ext3, label `LINUX3`, with a committed transaction never
  written back: `journal.txt` is `before ` ten times on the disk and `after! ` ten times in its journal.
- `m30-ext4.img`: MBR, one partition of type 83h; ext4 with metadata_csum_seed, orphan_file and inline data, 4 KiB
  blocks, label `LINUX4`.

The tree: `Linux Notes\A long file name from Linux.txt`, `Linux Notes\README` (`upper case`) and `Linux Notes\readme`
(`lower case`), `.bashrc`, `src\main.c` (dated 2024-06-07 08:09:10 UTC), `src\lib\util.c`, `src\docs\Read Me
First.txt`, `src\lib\deep\data.bin` (200,000 bytes), `big.bin` (1 MiB), `journal.txt` and `notes-link.txt`, a
symbolic link to the long-named file.

## Setup

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-ext4ifs.img
tests/lemu/m30-ext4/mkdisks.sh build/uefi-debug/lemu
```

Start the VM with the three disks on AHCI ports 1 to 3:

```sh
L=build/uefi-debug/lemu
DISK_IMAGE=$L/m30-ext4ifs.img tests/lemu/vms/run-vm.sh disk -name m30-ext4ifs \
    -drive if=none,id=e2,format=raw,file=$L/m30-ext2.img -device ide-hd,drive=e2,bus=ahci.1 \
    -drive if=none,id=e3,format=raw,file=$L/m30-ext3.img -device ide-hd,drive=e3,bus=ahci.2 \
    -drive if=none,id=e4,format=raw,file=$L/m30-ext4.img -device ide-hd,drive=e4,bus=ahci.3 &
```

`vm-wait` `m30-ext4ifs`, then `serial-expect` `kernel ready` from cursor 0. Type commands with `type-text` and read
the console with the debug monitor's `screen` command (`serial-write` `screen\r`).

## Steps

1. **No driver, no letters.** COM1 lists `hd1p1: type 83`, `hd2p1: type ee` (the GPT's) and `hd3p1: type 83`, and
   only `[drives] C: hd0p1`: Linux's partitions get no letter without a driver that reads them.
2. **DEVLOAD gives them letters.** `DEVLOAD C:\DOS64\EXT4.IFS`: COM1 `file system driver EXT4`, then
   `EXT4.IFS: mounts ext2 volume "LINUX2"` and `D: hd1p1, fixed, 31 MiB, another system's partition`,
   `mounts ext3 volume "LINUX3", its journal replayed in memory` and `E: hd2p1`, `mounts ext4 volume "LINUX4"` and
   `F: hd3p1`.
3. **Long names.** `DIR D:\` shows `Linux Notes`, `lost+found`, `src`, `big.bin` (1,048,576), `journal.txt` (70) and
   `notes-link.txt` (76, its target's size), volume `LINUX2`; `.bashrc` is hidden. `DIR "F:\Linux Notes"` shows `.`,
   `..`, `A long file name from Linux.txt` (76), `README` and `readme` (11 each). `DIR /A:H /B F:\` gives `.bashrc`.
4. **TYPE.** `TYPE E:\JOURNAL.TXT` answers `after! ` ten times, the journal's contents, not the disk's;
   `TYPE "E:\Linux Notes\A long file name from Linux.txt"` its two lines; `TYPE F:\LINUXN~1\README~1` (aliases)
   `lower case`; `TYPE F:\notes-link.txt` the long-named file's lines.
5. **COPY and XCOPY.** `COPY F:\big.bin C:\`, then `FC /B F:\big.bin C:\BIG.BIN`: `no differences encountered`.
   `XCOPY D:\SRC C:\E2SRC\ /S`, `XCOPY E:\SRC C:\E3SRC\ /S` and `XCOPY F:\SRC C:\E4SRC\ /S` each copy 4 files, long
   names kept; `FC /B` of each `data.bin` against its copy, `FC` of `Read Me First.txt` and `main.c`: no differences;
   `DIR C:\E4SRC\MAIN.C` shows `6-07-2024 8:09` (UTC, as no time zone is set).
6. **Read-only.** `MD D:\NEW` answers `Unable to create directory "D:\NEW"`.
7. **IFS= in CONFIG.SYS.** `vm-power quit`, put `IFS=C:\DOS64\EXT4.IFS` in CONFIG.SYS and start the VM again as in
   Setup:

   ```sh
   printf 'IFS=C:\\DOS64\\EXT4.IFS\r\n' > CONFIG.SYS
   mcopy -o -i build/uefi-debug/lemu/m30-ext4ifs.img@@1M CONFIG.SYS ::/CONFIG.SYS
   ```

   Before `kernel ready`, COM1 has the three mounts and D:, E: and F: as in step 2. `DIR /B /S E:\SRC` lists the
   tree, and `TYPE E:\JOURNAL.TXT` answers `after! ` ten times.
8. `vm-power quit`. The ext3 disk is as mkdisks.sh left it: `dumpe2fs -h` of its partition still says
   `needs_recovery`, and debugfs's `cat journal.txt` gives `before ` ten times.

Run on 2026-12-24 with the uefi-debug build: every step as written.

## Cleaning up

Once the scenario has passed, delete the disks. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-ext4ifs.img m30-ext2.img m30-ext3.img m30-ext4.img
```