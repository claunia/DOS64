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
6. **FORMAT /S and SYS on FAT.** With a fresh `blank.img`, run `FDISK 2 /PRI`, restart, then
   `FORMAT D: /S /Q /V:FATSYS /AUTOTEST`: it formats FAT32 and says `System transferred` and
   `UEFI boot entry Boot0009, "DOS64 (FATSYS)"` (the number may differ). The disk has no EFI System partition, so
   `D:\` holds `EFI\BOOT\BOOTX64.EFI` with `DOS64.SYS` and `COMMAND.COM`. `SYS /LIST` shows the entry last, as
   `MBR xxxxxxxx #1 BOOTX64.EFI`. After `vm-power quit`, a VM with `blank.img` as its only disk starts DOS64 from it:
   the log shows `C: hd0p1 ... boot drive` and `C: FAT32, label "FATSYS"`, and the prompt appears.
7. **SYS on exFAT, and the default boot entry.** With a fresh `blank.img`, run `FDISK 2 /ESP:64` and
   `FDISK 2 /PRI /SPEC:07`, restart (the EFI System partition gets no letter, so the exFAT partition is D:), then
   `FORMAT D: /FS:EXFAT /Q /V:EXSYS /AUTOTEST` and `SYS D: /DEFAULT`. SYS formats the empty EFI System partition, puts
   the loader there and the system files on D:, and makes `DOS64 (EXSYS)` the default: `SYS /LIST` shows it first,
   marked `>`. Restarted with the same UEFI variables (`run-vm.sh` keeps them for its variant), the log shows
   `BdsDxe: starting Boot0009 "DOS64 (EXSYS)" from HD(1,MBR,...)/\EFI\BOOT\BOOTX64.EFI`, then
   `C: hd1p2 ... boot drive`: the exFAT volume is C:, and the first disk's system D:. `SYS /DEFAULT:0002` gives the
   firmware's own entry back the first place.
8. **LABEL.** On a formatted drive D:, `LABEL D:Hello Disk` sets the label (`VOL D:` shows `HELLO DISK`), and
   `LABEL D:waytoolonglabel` says `Volume label is longer than 11 characters`. `LABEL D:` shows the label and the
   serial number and asks for a new one; Enter, then `Y` to `Delete current volume label (Y/N)?`, removes it, and
   `VOL D:` says the volume is unlabeled.
9. **CHKDSK.** `C:\DOS64\CHKDSK` reports C:: the label and when it was written, the serial number, the bytes in
   hidden files, directories and user files and available, which add up to the total, and the allocation units.
   `CHKDSK C:\DOS64\*.EXE` adds `All specified file(s) are contiguous.` On a fresh `blank.img` partitioned with
   `FDISK 2 /PRI` and formatted with `FORMAT D: /S /Q /AUTOTEST`, `CHKDSK D:` finds no error and ends with code 0:
   with step 6's start from that disk alone, this is M10's exit criterion.
10. **CHKDSK finds errors.** On a FAT16 drive D: whose two FATs were given a chain of two clusters no file holds (on
    the host, with the VM stopped), `CHKDSK D: /F` first says it does not repair disks and to run SCANDISK, then
    reports `2 lost allocation units found in 1 chains.` and `8,192 bytes in lost allocation units`, and ends with
    `1 error found. Run SCANDISK D: to correct it.` and code 1.
11. **SCANDISK.** On the same disk, with a FAT16 drive D: and an exFAT drive E:, damage D: on the host with the VM
    stopped: a chain of two clusters in both FATs that no file holds, a cluster changed in the second FAT only, and a
    `?` in the short name of a directory. `SCANDISK D:` shows DOS64 ScanDisk's screen: the areas of drive D:, each
    ticked once checked, the Pause, More Info and Exit buttons, and the percent done with its yellow bar. It asks
    whether to scan the surface; `Y` opens the Surface Scan window, whose map of the clusters turns yellow as it is
    read, beside the counts of clusters, examined and bad, and the legend. It then says it found 3 problems, which it
    cannot repair yet, in red; View Log lists `The volume has FAT copies that differ`, `D:\S?B has a character DOS
    forbids in its short name` and the lost clusters, with the totals; its Save Log button writes the log to
    `C:\SCANDISK.LOG`, which `TYPE` shows; Exit puts the screen back. With the output redirected,
    `SCANDISK E: /SURFACE /NOSUMMARY > C:\SD.TXT` writes a report instead: every area OK, the surface
    scan OK, and `ScanDisk found no problems on drive E:.` Unit tests check much more (`FsCheck`), including the
    images Linux's tools make.
12. **The text-mode interface.** `C:\TESTS\TUIDEMO` fills the screen with a menu bar, a blue desktop and a cyan status
    bar. F10 highlights the bar with its letters; Down opens File, with `Open...` and its shortcut `F3`, `Print`
    greyed and a separator; Esc closes it and Alt-O opens Options. F3 shows the Open dialog, with its shadow: typing
    replaces the name, Alt-F and the arrows move in the list, Alt-R checks `Read only`, Alt-B chooses `Binary`, and
    Enter closes it; the desktop's first line then gives button 1 and what was chosen. Alt-H then A shows the About
    box; Alt-F then P a progress window that fills; Esc asks `Leave TUIDEMO?`, and Y puts the screen back as it was.
13. `vm-power quit`.

## Expected result

Each step reports as described.