# M10: essential utilities

Checks the utilities of M10 and the kernel functions they use. Each utility adds its steps here.

## Setup

Build the uefi-debug preset and start the `disk` variant: `tests/lemu/vms/run-vm.sh disk &`. Test programs report on
AUX, which is COM1.

## Steps

1. **Drive IOCTLs.** At the prompt, with no files open on C:, run `C:\TESTS\DISKIO.EXE`. AUX reports
   `DISKIO.EXE: all passed`: the information of the first disk and of C:, sector reads from both, a volume written
   only once locked, its files out of reach while it is, and a disk written without a lock. Every write puts back
   what was read.
2. **FDISK on a blank disk.** Delete `build/uefi-debug/lemu/blank.img` and start the `blank` variant: fixed disk 2
   is blank. Run `C:\DOS64\FDISK 2 /PRI:300`, `FDISK 2 /EXT`, `FDISK 2 /LOG:200`, `FDISK 2 /LOG:50%` and
   `FDISK 2 /ACTIVATE:1`; each says what it did and lists the disk. After `vm-power quit`, `fdisk -l blank.img` on the
   host shows a 300 MiB active FAT16 partition, an extended partition, and in it logical drives of 200 MiB (FAT16)
   and 512 MiB (FAT32).
3. **The menus.** Start the `blank` variant again: the kernel log gives D: to F: to the new partitions. `FDISK`, then
   `5` and `2` choose disk 2; `4` shows the partitions with their letters and, answering `Y`, the logical drives.
   `3`, `3`, `F` and `Y` delete the second logical drive. Leaving FDISK after a change asks to restart DOS64.
4. **GPT.** `FDISK 2 /CLEAR /GPT`, then in the menus `1`, `2` and `100` create a 100 Mbyte EFI System partition and
   `1`, `1` and Enter a data partition in the rest. On the host, `sgdisk -v blank.img` finds no problems and
   `fdisk -l blank.img` lists `EFI System` and `Microsoft basic data`.
5. **FORMAT.** With the MBR partitions of step 2 and a restart, so that they are D:, E: and F:, run
   `C:\DOS64\FORMAT D: /Q /V:QUICK /AUTOTEST`, `FORMAT E: /V:FULL /AUTOTEST` (it reads every sector, counting up to
   100 percent) and `FORMAT F: /FS:EXFAT /Q /V:EX /AUTOTEST`. Each says FAT16, FAT16 and exFAT, `Format complete.`,
   and the space, allocation units and serial number. Files written to each read back, `VOL` shows the labels, and
   on the host `fsck.fat -n` and `fsck.exfat -n` find the volumes clean. Without `/AUTOTEST`, FORMAT asks
   `Proceed with Format (Y/N)?` first and the volume label after.
6. **FORMAT /S and SYS on FAT.** With a fresh `blank.img`, run `FDISK 2 /PRI` and `FDISK 2 /ACTIVATE:1`, restart,
   then `FORMAT D: /S /Q /V:NEWSYS /AUTOTEST`: it formats FAT32 and says `System transferred`. `D:\` holds
   `DOS64.SYS`, `COMMAND.COM` and `EFI\BOOT\BOOTX64.EFI`. After `vm-power quit`, a VM with `blank.img` as its only
   disk starts DOS64 from it: the log shows `C: hd0p1 ... boot drive` and `C: FAT32, label "NEWSYS"`, and the prompt
   appears.
7. **SYS on exFAT.** With a fresh `blank.img`, run `FDISK 2 /ESP:64` and `FDISK 2 /PRI /SPEC:07`, restart, then
   `FORMAT E: /FS:EXFAT /Q /AUTOTEST` and `SYS E:`. SYS formats the empty EFI System partition (D:) and puts the
   loader there, and the system files on E:. Started alone, that disk runs the loader from the EFI System partition
   and DOS64 from the exFAT volume: the log shows `D: hd0p2 ... boot drive` and `shell: D:\COMMAND.COM`.
8. `vm-power quit`.

## Expected result

Each step reports as described.