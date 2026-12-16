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
    ticked once checked, the Pause, More Info and Exit buttons, and the percent done with its yellow bar. Each
    problem it can repair stops the check with a Problem Found box: what is wrong, how Fix It would repair it, and
    Fix It, More Info and Don't Fix; the lost clusters also have Other Fix, which frees them. Don't Fix each time. It
    asks whether to scan the surface; `Y` opens the Surface Scan window, whose map of the clusters turns yellow as it
    is read, beside the counts of clusters, examined and bad, and the legend. It then says it found 3 problems and
    fixed 0, in red; View Log lists `The volume has FAT copies that differ (not fixed)`, `D:\S?B has a character DOS
    forbids in its short name (not fixed)` and the lost clusters, with the totals; its Save Log button writes the log
    to `C:\SCANDISK.LOG`, which `TYPE` shows; Exit puts the screen back. With the output redirected,
    `SCANDISK E: /SURFACE /NOSUMMARY > C:\SD.TXT` writes a report instead: every area OK, the surface
    scan OK, and `ScanDisk found no problems on drive E:.` Unit tests check much more (`FsCheck`), including the
    images Linux's tools make.
12. **SCANDISK repairs, and undoes them.** Keep a copy of D:'s damaged partition on the host. `SCANDISK D:` again,
    and Fix It each time. Before the first repair it offers to save undo information, with a button for each other
    drive it can write to and Skip Undo; choose C:. The results say it found and fixed 3 problems, and that
    `SCANDISK /UNDO` undoes them with `C:\SCANDISK.UND`. `DIR D:` shows the lost clusters as `FILE0000.CHK`, and on
    the host `fsck.fat -n` finds D: clean. `SCANDISK /UNDO` finds the undo file, asks whether to undo the repairs to
    D: made at that time, and Undo writes back what they changed and removes the undo file: D:'s partition is again
    the same, byte for byte, as the damaged copy. `SCANDISK D: /AUTOFIX /NOSAVE /NOSUMMARY > C:\SD.TXT` then fixes
    the same problems without asking: each `(fixed)`, the lost clusters freed rather than saved, and
    `ScanDisk found and fixed 3 problems on drive D:.`; `fsck.fat -n` finds D: clean.
13. **Bad clusters.** Format D: as FAT16 on the host, copy a file of 70,000 bytes to it, and find a sector of the
    disk in its third cluster. Start the `blank` variant with `BAD_SECTORS=<sector>`. `SCANDISK D: /SURFACE` scans
    the surface, shows that cluster with a red `B` in the map, and then says that the file has data in clusters the
    surface scan could not read, with Fix It to move it to good clusters and mark those bad. After Fix It, on the
    host only that cluster is marked bad (FFF7h) in the FAT, the file's chain goes round it, it differs from the
    original only in the 512 bytes of the sector that could not be read, which are zero, and `fsck.fat -n` finds D:
    clean. The kernel log reports the failed reads of that sector only.
14. **SCANDISK.INI and /CUSTOM.** `C:\DOS64\SCANDISK.INI` holds ScanDisk's settings, with a comment for each. Put
    one there, on the host, with `NumPasses=2` under `[Environment]` and `Surface=Always`, `SaveLog=Overwrite`,
    `DriveSummary=On` and `LostClust=Delete` under `[Custom]`, and give D: a lost chain of two clusters.
    `SCANDISK D: /CUSTOM` asks nothing: it frees the lost clusters, scans the surface, and says it found and fixed 1
    problem. `TYPE C:\SCANDISK.LOG` shows the log it saved, with the lost clusters `(fixed)`, and `DIR D:` has no
    `FILE0000.CHK`. Without /CUSTOM the [Custom] settings do nothing. `SCANDISK /CUSTOM /AUTOFIX` says they cannot be
    used together.
15. **SCANDISK /FRAGMENT.** On a FAT drive D: made on the host with `F1.TXT` and then `F2.BIN` (70,000 bytes) copied,
    `F1.TXT` deleted, then `Z.BIN` (20,000 bytes) and `Long name file.txt` copied: `SCANDISK /FRAGMENT D:\Z.BIN`
    says `D:\Z.BIN contains 2 noncontiguous blocks.`; `SCANDISK /FRAGMENT "D:\Long name file.txt"` that
    `D:\LONGNA~1.TXT is not fragmented.`; `SCANDISK /FRAGMENT D:\*.*` gives a line for each file and directory in
    the root, and `SCANDISK /FRAGMENT D:\SUB\*.TXT` those of SUB.
16. **The text-mode interface.** `C:\TESTS\TUIDEMO` fills the screen with a menu bar, a blue desktop and a cyan status
    bar. F10 highlights the bar with its letters; Down opens File, with `Open...` and its shortcut `F3`, `Print`
    greyed and a separator; Esc closes it and Alt-O opens Options. F3 shows the Open dialog, with its shadow: typing
    replaces the name, Alt-F and the arrows move in the list, Alt-R checks `Read only`, Alt-B chooses `Binary`, and
    Enter closes it; the desktop's first line then gives button 1 and what was chosen. Alt-H then A shows the About
    box; Alt-F then P a progress window that fills; Esc asks `Leave TUIDEMO?`, and Y puts the screen back as it was.
17. `vm-power quit`.

## Expected result

Each step reports as described.

## EDIT

1. **Documents and windows.** Copy a C file with a block comment over two lines and a `é` in code page 437 (82h),
   and a batch file with Unix line endings, to C:\. `C:\DOS64\EDIT HELLO.C UNIX.BAT` shows the MS-DOS Editor's
   screen: the menu bar, the C file in a window with its name on top and scroll bars, and the status bar with
   `F1=Help`, then `C CP437 CRLF INS Line:1 Col:1`. View lists both files; Split Window (Ctrl+F6) gives two
   windows, F6 moves between them, Alt+2 shows the batch file, whose status reads `LF`.
2. **Editing.** Type at the end, Shift and the arrows select, Shift+Del, Ctrl+Ins and Shift+Ins cut, copy and
   paste, Ctrl+Y deletes a line, Ctrl+Z undoes and Ctrl+Shift+Z redoes; the title gets a `*` while there are
   changes. Ctrl+Q F finds a word, which is selected, and F3 finds it again; Search, Replace changes each match
   after asking, or all of them as one change for undo.
3. **Saving.** File, Save As lists the files, directories and drives, and offers the encoding (code page, UTF-8,
   UTF-8 with BOM, UTF-16) and the line ending. Saving the batch file keeps its LF line endings (on the host,
   `mtype` and `od -c` show only `\n`). File, Exit with changes asks whether to save them, and puts the screen back.
4. **Large files.** A file of 200,000 lines (14.6 MB) opens in a few seconds; Ctrl+End goes to `Line:200000`, and
   typing and undoing there are immediate.
5. **Options.** Settings sets the tab stops, whether Tab inserts tab characters, syntax highlighting, and what new
   files are; Colors changes each colour. Both are kept in `C:\DOS64\EDIT.INI`.
6. **Syntax highlighting.** `C:\DOS64\SYNTAX` holds a definition for each language; the C file shows its
   `#include` line in the preprocessor colour, the comment over two lines, `int` and `void` as types, `return` as a
   keyword, the string and the numbers each in theirs, and the batch file its `rem` lines, `:loop` label,
   `%PATH%` and `echo` and `goto`. The status bar names the definition, and Options turns highlighting off.

## MEM

Start the `disk` variant as in the setup above.

1. **Summary.** `MEM` shows the table with the `Native`, `Firmware` and `Total memory` rows, Total = Used + Free in
   each, then `Largest executable program size`, which is the native free memory, `Largest contiguous free block`
   and `DOS64 is resident in the kernel's half of the address space.` With 512 MiB the native total is close to
   518,000K.
2. **/CLASSIFY.** `MEM /C` lists `DOS64.SYS`, `Kernel heap` and `System` as Kernel, `COMMAND.COM` and `MEM.EXE` as
   Program, `Firmware` and `Free`, then the summary; the sizes of the kernel's and programs' lines add up to the
   native Used figure.
3. **A driver and a TSR.** `DEVLOAD C:\SAMPLES\SAMPLE.SYS hello there`, then `C:\TESTS\TSR.EXE`. `MEM /C` now also
   lists `SAMPLE.SYS` as Driver (28K) and `TSR.EXE` as Resident, and the free memory went down by their sizes.
4. **/DEBUG.** `MEM /D` shows the firmware's memory map (Usable, Usable (boot), UEFI runtime code and data, ACPI,
   Kernel image, Page tables and so on), the kernel's memory, and the modules: `DOS64.SYS` with the devices CON, AUX,
   COM1 to COM4, PRN, LPT1 to LPT3, NUL, CLOCK$ and the disk under it, `SAMPLE.SYS` with `SAMPLE$` under it, then
   the blocks of `TSR.EXE`, `COMMAND.COM` and `MEM.EXE` (Environment, Program, Stack, Data, System), then the summary.
5. **/FREE.** `MEM /F` lists the free runs with their addresses; their total is the summary's free memory, and the
   largest is its largest contiguous block.
6. **/MODULE.** `MEM /M sample` shows `SAMPLE.SYS` at FFFFFFFFA0000000 and `Loaded as C:\SAMPLES\SAMPLE.SYS hello
   there`; `MEM /M:tsr.exe` the blocks of `TSR.EXE` and their total; `MEM /M SAMPLE$` says it is a device of
   `SAMPLE.SYS` and uses no memory of its own; `MEM /M nothing` says `NOTHING is not currently in memory.`
7. **/PAGE.** `MEM /D /P` stops after each screen with `Press any key to continue . . .`, and a key shows the next.
8. **Errors.** `MEM /X` says `Invalid switch - /X`, `MEM extra` `Too many parameters - extra`; `MEM /C/F` runs
   both; `MEM /?` shows the help. (`MEM /M` without a name is DR DOS's map, see "MEM: DR DOS's switches".)

## MODE

Start the VM with a second serial port and a parallel port: COM2 on a pseudo-terminal made with
`socat -d -d pty,raw,echo=0,link=com2a pty,raw,echo=0,link=com2b` (QEMU `-serial file:s.log -serial /dev/pts/N`, N
being where `com2a` points, with `cat com2b` reading what the guest sends), and `-parallel file:lpt1.log`. The QEMU
monitor's `i/b 0x2fb` reads COM2's line control register.

1. **Status.** `MODE` lists LPT1 (`LPT1: not rerouted`, `Retry=NONE`, `Printer ready`), CON (`Columns=80`,
   `Lines=25`, `Rate=20`, `Delay=2`), COM1 (`Baud=115200`, `Parity=NONE`, `Data=8`, `Stop=1`) and COM2 (9600, 8N1),
   each under `Status for device ...:`; absent ports are left out. `MODE COM3` says `Illegal device name - COM3`;
   `MODE LPT2 /STATUS` says `Printer port not present`.
2. **Screen lines.** `MODE CON LINES=50` clears the screen and shows 50 lines in the 8x8 font; `MODE CON` then says
   `Lines=50`. `MODE CO80,43` gives 43 lines, `MODE 40` 40 columns and 25 lines, after which `MODE CON LINES=43` says
   `Function not supported on this computer - 43`. `MODE MONO`, `MODE CON COLS=80 LINES=25` and `MODE CO80` go back.
3. **Typematic.** `MODE CON RATE=1 DELAY=4` then `MODE CON` shows `Rate=1` and `Delay=4`; `MODE CON RATE=33` says
   `Invalid parameter - RATE=33`. Keys still work. (QEMU's PS/2 keyboard does not repeat by itself, so the repeat is
   seen only on real hardware.)
4. **Serial ports.** `MODE COM2:96,E,7,1` says `COM2: 9600,e,7,1,-`, and `i/b 0x2fb` reads 0x1a. `MODE COM2 BAUD=19200
   PARITY=N DATA=8 STOP=2 RETRY=P` says `COM2: 19200,n,8,2,p`; `stty -a -F /dev/pts/N` on the host shows
   `speed 19200 baud` and `cstopb` (a Linux pseudo-terminal always reports cs8 and no parity), and `i/b 0x2fb` 0x07.
   `ECHO HELLO > COM2` arrives on `com2b`. `MODE COM1 97` says `Invalid baud rate specified`, `MODE COM2 96,N,8,1.5`
   `Invalid parameter - 1.5`.
5. **Printers.** `MODE LPT1:132,8` says `LPT1: set for 132` and `Printer lines per inch set`, and `lpt1.log` starts
   with 0Fh, 1Bh `0`. `MODE LPT1=COM2` says `LPT1: rerouted to COM2:`, and `ECHO REROUTED > LPT1` arrives on COM2;
   `MODE` shows the rerouting. `MODE LPT1` says `LPT1: not rerouted`, and LPT1's output goes to `lpt1.log` again.
   `MODE LPT2:132`, with no LPT2, says `Printer error`; after `MODE LPT2 RETRY=R` it succeeds, dropping the output.
6. **Code pages.** `MODE CON CP SELECT=850` says `Code page operation not supported on this device` (until the code
   page task is done). `MODE XYZ` says `Invalid parameter - XYZ`.

## SUBST

1. **Making and listing.** `MD C:\WORK\SUB`, `ECHO hello > C:\WORK\SUB\F.TXT`, then `SUBST X: C:\WORK`. `SUBST`
   alone lists `X: => C:\WORK`, and the kernel log says `X: is C:\WORK`. `DIR X:\` shows `SUB` and the free space of
   C:, and `TYPE X:\SUB\F.TXT` shows `hello`.
2. **The drive in the shell.** `X:` then `CD SUB`: `CD` shows `X:\SUB`; `TRUENAME F.TXT` shows `C:\WORK\SUB\F.TXT`
   and `TRUENAME X:\` `C:\WORK`. `CD ..` twice stays at `X:\`, the second saying the directory is invalid.
   `COPY F.TXT G.TXT` makes `C:\WORK\SUB\G.TXT`.
3. **Errors.** `SUBST X: C:\WORK` again and `SUBST C: C:\WORK` say `Invalid parameter - X:` and `- C:`;
   `SUBST Y: C:\NOPE` says `Path not found - C:\NOPE`; `SUBST X: /D` on X: itself says `Invalid parameter - X:`;
   `SUBST Q: /D` the same for Q:. `SUBST Y: X:\SUB` lists as `Y: => C:\WORK\SUB`. With `LASTDRIVE=M` in CONFIG.SYS
   and a restart, `SUBST N: C:\WORK` says `Invalid parameter - N:`.
4. **In use.** While X: exists `RD C:\WORK` cannot remove it, nor C:\WORK\SUB while Y: does.
5. **Disk utilities refuse it.** `LABEL X: FOO` and `LABEL X:` say `Cannot LABEL a SUBSTed or ASSIGNed drive`,
   `FORMAT X: /Q /AUTOTEST` `Cannot format an ASSIGNed or SUBSTed drive.`, `CHKDSK X:` `Cannot CHKDSK a SUBSTed or
   ASSIGNed drive`, `SCANDISK X:` `ScanDisk cannot check a SUBSTed or ASSIGNed drive - X:` and `SYS X:`
   `Cannot SYS to a SUBSTed or ASSIGNed drive`. C: is untouched.
6. **Ending it.** `C:`, then `SUBST X: /D`: `SUBST` lists only Y:, and `DIR X:\` finds nothing.

## CHOICE

1. **In a batch file.** A batch file with `CHOICE /C:ABC /T:B,2 Pick one` followed by `IF ERRORLEVEL 3 GOTO THREE`
   and `IF ERRORLEVEL 2 GOTO TWO` shows `Pick one[A,B,C]?`, and after two seconds `B` and goes to `TWO`. Run again,
   pressing `c` takes it to `THREE` at once; pressing `x` or F1 beeps and keeps waiting.
2. **Defaults.** `CHOICE` alone shows `[Y,N]?`; `Y` gives ERRORLEVEL 1 and `N` 2. `CHOICE /N /C:yn` shows nothing,
   `CHOICE /S /C:yn` shows `[y,n]?` and takes only lower-case keys. `CHOICE /C ABC /T 3 /D C /M "Windows style"`
   shows `Windows style [A,B,C]?` and takes C after three seconds (ERRORLEVEL 3).
3. **Redirected input.** `ECHO y | CHOICE "Pipe test "` answers `Y` by itself (ERRORLEVEL 1). With a file holding
   `xq`, `CHOICE /C:XYZ < FILE` takes `X`; `CHOICE /C:Q < EMPTY.TXT` ends with ERRORLEVEL 255, and
   `CHOICE /C:XYZ /T:Z,0 < EMPTY.TXT` takes Z.
4. **Errors.** Each gives ERRORLEVEL 255: `CHOICE /T:Q,5` (`Timeout default not in specified (or default)
   choices.`), `CHOICE /T:5` (`incorrect timeout syntax`), `CHOICE /X` (`invalid switch - /X`) and
   `CHOICE one /N two` (`only one prompt string allowed`). `CHOICE /?` shows the help.

## ATTRIB

The shell's ATTRIB is internal, so these steps run `ATTRIB.EXE`.

1. **Listing.** In a directory with `ONE.TXT`, `A long file name.txt`, `SUB\TWO.TXT` and
   `Long Directory\THREE.DAT`, `ATTRIB.EXE` lists `A          C:\T\ONE.TXT` and the long name, and no directories.
2. **Changes.** `ATTRIB.EXE +R ONE.TXT` and `ATTRIB.EXE +H -A "A long file name.txt"` print nothing; the listing
   then shows `A    R     ` and `    H      `. `ATTRIB.EXE -A "A long file name.txt"` says
   `Not resetting hidden file - C:\T\A long file name.txt` and changes nothing.
3. **/S, /D and directories.** `ATTRIB.EXE +S /S *.DAT` marks THREE.DAT system; `ATTRIB.EXE /S` lists the files of
   every directory below. `ATTRIB.EXE +R SUB` changes the directory itself, `ATTRIB.EXE /D` lists SUB and
   `Long Directory` with the files, and `ATTRIB.EXE C:\T\A*.*` matches long names.
4. **Errors.** `ATTRIB.EXE NOTHING.XYZ` says `File not found - NOTHING.XYZ` with ERRORLEVEL 1, `ATTRIB.EXE +Q X`
   `Parameter format not correct - +Q`, and `ATTRIB.EXE /X` `Invalid switch - /X`.
5. **The internal ATTRIB still works.** `ATTRIB -R ONE.TXT` and `ATTRIB` list in 4DOS's form (`___A_  C:\T\ONE.TXT`).

## XCOPY

The XCOPY, DELTREE and REPLACE steps use a tree made on the host in the system partition of a copy of `dos64.img`
(at offset 1 MiB, with mtools) before the `disk` variant starts: `C:\SRC` with `Long File Name.txt`, `A.TXT`,
`RO.TXT` (read-only), `HID.TXT` (hidden), `SYS.DAT` (system) and `X.BAK` (archive attribute cleared); the
directories `Sub Directory` (with `A.TXT` and `Deeper\Deep note.txt`), `EMPTY`, `OBJ` (with `MAIN.O`) and `HIDDIR`
(hidden, with `IN.TXT`); and `C:\EXCL.LST` holding the line `\obj\`. `ECHO %?` shows each exit code.

1. **A tree.** `XCOPY C:\SRC C:\D1\ /S /E` says `Reading source file(s)...`, lists the seven files that are neither
   hidden nor system as `C:\SRC\...`, long names included, and `7 File(s) copied`; exit code 0. `DIR /S /A /B C:\D1`
   has `EMPTY` too, and no `HID.TXT`, `SYS.DAT` or `HIDDIR`. The copy of `RO.TXT` is not read-only, and the copies
   have their sources' dates.
2. **/H /K /I.** `XCOPY C:\SRC C:\D2 /S /H /K /I` copies ten files without asking, and `ATTRIB /S C:\D2\*.*` shows
   `HID.TXT` hidden, `SYS.DAT` system, `RO.TXT` read-only and `X.BAK` without the archive attribute.
3. **Nothing to copy.** `XCOPY C:\SRC\*.ZZZ C:\D3\` says `File not found - C:\SRC\*.ZZZ` and `0 File(s) copied`;
   exit code 1.
4. **/L /F.** `XCOPY C:\SRC\*.TXT C:\D4\ /L /F` lists `C:\SRC\A.TXT -> C:\D4\A.TXT` and the others and `3 File(s)`;
   `C:\D4` is not made.
5. **/T /E and /EXCLUDE:.** `XCOPY C:\SRC C:\D5\ /T /E` makes only the directories, empty ones included.
   `XCOPY C:\SRC C:\D6\ /S /EXCLUDE:C:\EXCL.LST` copies six files and nothing of `OBJ`.
6. **/M and /A.** `XCOPY C:\SRC\*.* C:\D7\ /M` copies the three visible files with the archive attribute and clears
   it on the sources; `XCOPY C:\SRC\*.* C:\D8\ /A` then finds none (exit code 1).
7. **Errors.** `XCOPY C:\SRC C:\SRC\IN\ /S` says `Cannot perform a cyclic copy`, `XCOPY C:\SRC C:\X /J` says
   `Invalid switch - /J`, `XCOPY C:\SRC C:\X\ /D:13-45-2020` says `Invalid date`: exit code 4 each.
   `XCOPY C:\SRC\A.TXT C:\SRC\ /Y` says `File cannot be copied onto itself` (4).
8. **Updating.** `XCOPY C:\SRC\*.* C:\D1\ /U /Y /Q` copies only the four files `C:\D1` has; `XCOPY C:\SRC\*.* C:\D1\
   /D /Y` copies none, as none is newer. `XCOPY C:\SRC C:\D9\ /S /N` gives the copies short names: `SUBDIR~1`,
   `LONGFI~1.TXT` and `SUBDIR~1\DEEPER\DEEPNO~1.TXT`.
9. **Renaming, read-only targets, COPYCMD.** `XCOPY C:\SRC\*.TXT C:\D10\*.OLD /I /V` makes `A.OLD`,
   `Long File Name.OLD` and `RO.OLD`. After `ATTRIB +R C:\D10\A.OLD`, `XCOPY C:\SRC\A.TXT C:\D10\A.OLD /Y` says
   `Access denied - C:\D10\A.OLD` (exit code 5), and with `/R` it copies. With `/C` an access denied file is
   reported and the rest are copied (exit code 5). After `SET COPYCMD=/Y` XCOPY overwrites without asking.
10. **Questions.** At the prompt, `XCOPY SRC\A.TXT NEWNAME.TXT` asks `Does NEWNAME.TXT specify a file name`, `or
    directory name on the target`, `(F = file, D = directory)?`; F copies it as that file. Run again, it asks
    `Overwrite C:\NEWNAME.TXT (Yes/No/All)?`; N leaves it. `XCOPY SRC\*.TXT ND /P` asks D or F, then
    `SRC\A.TXT (Y/N)?` for each file. `XCOPY SRC\*.TXT ND /W` says `Press any key to begin copying file(s)`, and
    All at the overwrite question copies the rest without asking. Ctrl-C at a question shows `^C` and ends XCOPY with
    exit code 2.

## DELTREE

Uses the tree of the XCOPY section.

1. **A tree with every attribute.** `XCOPY C:\SRC C:\T1\ /E /H /K /Q`, then `DELTREE /Y C:\T1` says
   `Deleting C:\T1...` and removes it all, the hidden directory, the hidden, system and read-only files included;
   exit code 0.
2. **Wildcards.** With a new copy in `C:\T2`, `DELTREE /Y C:\T2\*.TXT C:\T2\S*` deletes the `.TXT` files (hidden and
   read-only ones too), `SYS.DAT` and `Sub Directory`, a line for each; `EMPTY`, `OBJ`, `HIDDIR` and `X.BAK` stay.
3. **Questions.** At the prompt, `DELTREE T\*` asks `Delete file "T\A.TXT"? [yn]` for files and
   `Delete directory "T\EMPTY" and all its subdirectories? [yn]` for directories; one key answers, and only the
   matches answered Y are deleted.
4. **The current directory.** After `CD T\OBJ`, `DELTREE \T` and Y says `Cannot delete the current directory - \T`
   and deletes nothing (exit code 1).
5. **Errors.** `DELTREE /Q C:\T2` says `Invalid switch - /Q`, `DELTREE` alone `Required parameter missing` and
   `DELTREE /Y C:\` `Invalid path - C:\`, each with exit code 1. A name that matches nothing does nothing.

## REPLACE

Uses the tree of the XCOPY section. Make `C:\R` with `SUB`, copy `RO.TXT` to `C:\R` and make it read-only, copy
`X.BAK` and `Long File Name.txt` to `C:\R\SUB`, and `ECHO old > C:\R\A.TXT`.

1. **Read-only files.** `REPLACE C:\SRC\*.TXT C:\R` says `Replacing C:\R\A.TXT`, then
   `Access denied - C:\R\RO.TXT` and `1 file(s) replaced`; exit code 5.
2. **/R /S.** `REPLACE C:\SRC\*.* C:\R /R /S` replaces `A.TXT`, `RO.TXT` (which stays read-only) and the two files of
   `SUB`, `4 file(s) replaced`, exit code 0. The copies have the sources' dates, so `REPLACE C:\SRC\*.* C:\R /S /U /R`
   then says `No files replaced`.
3. **/A, /N and /H.** `REPLACE C:\SRC\*.* C:\NEW /A /N` lists four `Adding` lines but adds nothing;
   `REPLACE C:\SRC C:\NEW /A /H` adds six files, hidden and system ones too.
4. **Questions.** At the prompt, with older files in `R`, `REPLACE R\*.TXT SRC /U /P /W` says
   `Press any key to continue . . .`, then asks `Replace C:\SRC\A.TXT? (Y/N)` for each newer file; one key answers.
   `REPLACE SRC\*.* R /A /P` asks `Add C:\R\X.BAK? (Y/N)`.
5. **Errors.** `REPLACE C:\SRC\*.* C:\NEW /A /S` says `Invalid parameter combination` (11); `REPLACE C:\SRC\*.ZZZ
   C:\NEW` `No files found - C:\SRC\*.ZZZ` (2); a source or destination directory that is not there
   `Path not found - ...` (3); `REPLACE` alone `Source path required` (11); `/Q` `Invalid switch - /Q` (11); and
   `Q:\` as the destination `Invalid drive specification` (15).

## FIND

1. At the prompt on C:, make the test files: `ECHO apple pie> F1.TXT`, `ECHO Banana split>> F1.TXT`,
   `ECHO APPLE juice>> F1.TXT`, `ECHO "quoted" apple>> F1.TXT`, `ECHO another apple> F2.TXT` and
   `ECHO Long name with Apple> "Long name.txt"`.
2. `FIND "apple" F1.TXT` shows a blank line, `---------- F1.TXT`, then `apple pie` and `"quoted" apple`;
   `ECHO %?` gives 0. `FIND /I /N "apple" F1.TXT F2.TXT` adds `APPLE juice` and numbers the lines `[1]`, `[3]` and
   `[4]`, with a heading for each file.
3. `FIND /C /I "apple" *.TXT` gives a `---------- NAME: count` line for each text file, `LONG NAME.TXT: 1` among
   them. `FIND /V /C "" F1.TXT` counts the 4 lines. `FIND """quoted""" F1.TXT` shows only the quoted line.
4. `FIND "zzz" F1.TXT` shows only the heading and `ECHO %?` gives 1. `FIND "x" NOFILE.TXT` says
   `FIND: File not found - NOFILE.TXT`, `FIND apple F1.TXT` says `FIND: Parameter format not correct` and
   `FIND /Q "a" F1.TXT` says `FIND: Invalid switch - /Q`; each gives 2.
5. Pipes: `DIR /B | FIND /I "txt"` lists the text files, `TYPE F1.TXT | FIND /C "apple"` gives `2`, and
   `FIND "apple" < F2.TXT` gives `another apple` without a heading.
6. `MD SUB`, `COPY F2.TXT SUB`, then `FIND /F /S /I "apple" \*.TXT` lists the names of the files that have it,
   `\SUB\F2.TXT` among them.

## SORT

1. At the prompt on C:, make `S1.TXT` with the lines `pear`, `Apple`, `banana`, `apple`, `Cherry`, `éclair`, `Egg`
   and `zebra` (`ECHO pear> S1.TXT`, then `ECHO Apple>> S1.TXT` and so on).
2. `SORT < S1.TXT` gives `Apple`, `apple`, `banana`, `Cherry`, `éclair`, `Egg`, `pear`, `zebra`: case is ignored, the
   two apples keep their order, and `éclair` sorts as `eclair`. `ECHO %?` gives 0.
3. `TYPE S1.TXT | SORT /R` gives the reverse, from `zebra` to `Apple` and `apple`. `SORT /+2 S1.TXT` sorts from the
   second letter: `banana`, `éclair`, `pear`, `zebra`, `Egg`, `Cherry`, `Apple`, `apple`. `SORT /L C S1.TXT` sorts
   by bytes: capitals first and `éclair` last.
4. `DIR /B | SORT /R` lists the root in reverse order.
5. `SORT /X S1.TXT` says `SORT: Invalid switch - /X`, `SORT NOFILE.TXT` says `SORT: File not found - NOFILE.TXT`,
   `SORT /L FR S1.TXT` says `SORT: Invalid locale - FR` and `SORT /REC 5 S1.TXT` that a line is longer than the
   record length; each gives 1.
6. Large input: copy to C: a 2.5 MB text file of 150,000 random lines of letters, digits and blanks (`BIG.TXT`).
   `SORT BIG.TXT /O BIGS.TXT /M 1024 /T C:\` takes about a second; after `vm-power quit`, `BIGS.TXT` on the host is
   the same as `LC_ALL=C sort -f -s` gives for `BIG.TXT`, line ends aside.

## FC

1. At the prompt on C:, make `A.TXT` with the lines `a`, `b`, `c`, `d`; `B.TXT` with `a`, `x`, `c`, `d`; `A.BAK` the
   same as `A.TXT`; `B.BAK` with `a`, `X`, `c`, `d`; and `C.TXT` with `A`, `B`, `C`, `D`. Copy to C: two short binary
   files `P1.BIN` (`MZ` and the bytes 1, 2, 3, 4) and `P2.BIN` (`MZ`, 1, 9, 3, 4, 5), and `L1.TXT` and `L2.TXT` of
   30 lines `line0` to `line29`, where lines 5 to 19 of `L2.TXT` are `other5` to `other19`.
2. `FC A.TXT B.TXT` shows `Comparing files A.TXT and B.TXT`, then `***** A.TXT` with `a`, `b`, `c`,
   `***** B.TXT` with `a`, `x`, `c`, and `*****`; `ECHO %?` gives 1. `FC A.TXT A.BAK` says
   `FC: no differences encountered` and gives 0. `FC /C A.TXT C.TXT` finds no differences, and `FC /N A.TXT B.TXT`
   numbers the lines `    1:  a`.
3. `FC P1.BIN P2.BIN` compares bytes, as `.BIN` files are binary: `00000003: 02 09` and
   `FC: P2.BIN longer than P1.BIN`. `FC /B A.TXT B.TXT` gives `00000003: 62 78`; `FC /B /M1 P1.BIN P2.BIN` stops
   after 1 mismatch.
4. `FC /A L1.TXT L2.TXT` shows `line4`, `...`, `line20` for each file. `FC /LB10 L1.TXT L2.TXT` shows ten lines of
   each and `Resync failed.  Files are too different.`
5. A file with `a`, a tab and `b` matches one with `a       b`, but not with `/T`; with `/W`, `  x   y ` matches
   `x y`.
6. Wildcards: `FC ?.TXT *.BAK` compares `A.TXT` with `A.BAK` and `B.TXT` with `B.BAK`, and says that it cannot open
   `C.BAK`. `MD SUB`, `COPY A.TXT SUB`, `COPY B.BAK SUB\B.TXT`, then `FC *.TXT SUB` compares each text file with the
   one of the same name in SUB. A file `LIST.LST` with the lines `A.TXT` and `B.TXT`: `FC @LIST.LST SUB` compares
   those two.
7. `FC A.TXT` says `FC: Insufficient number of file specifications`, `FC A.TXT NONE.TXT` that it cannot open
   `NONE.TXT`, and `FC /Z A.TXT B.TXT` `FC: Invalid switch - /Z`; each gives 2.

## MORE

1. Copy to C: `NUM.TXT`, 60 lines `line 1` to `line 60` where line 5 is 80 `X`s, line 6 is 100 `Y`s, line 7 is
   `tab`, a tab, `here`, a tab, `end`, and lines 10 to 13 are empty; `FF.TXT` with `page1 a`, `page1 b`, then a form
   feed before `page2 a` and `page2 b`; and `SHORT.TXT` with two lines.
2. `TYPE NUM.TXT | MORE` fills the screen to `line 23` with `-- More --` on its last row: the 80 `X`s take one row,
   the `Y`s two, and the tabs stop every 8 columns. Enter shows one more line, `=` shows `-- Line: 24 --` until a key
   is pressed, and Space shows the next page, to `line 48`. `P`, `3` and Enter show three more lines, to `line 51`;
   `S`, `5` and Enter show `line 52`, skip five lines and show `line 58` to `line 60`, back at the prompt.
3. `MORE /E /C /T4 NUM.TXT FF.TXT` clears the screen, shows the tabs every 4 columns and `-- More (nn%) --`; `F`
   goes on with `FF.TXT` on a cleared screen, where the form feed shows as a character. `MORE /P FF.TXT` stops after
   `page1 b` instead. `Q` at the prompt, or Ctrl-C, ends MORE.
4. `MORE /S +8 NUM.TXT SHORT.TXT > AUX` copies `line 9`, one empty line, `line 14` to `line 60` and `SHORT.TXT` to
   AUX without stopping, as its output is not the console. `MORE < SHORT.TXT` shows the two lines and no prompt.
5. With the console in 50 rows (`MODE CON LINES=50`, or a program calling `dos64_video_text_rows(50)`),
   `TYPE NUM.TXT | MORE /E` fills 49 rows before the prompt.
6. `DIR | MORE` stops after each screen of a long listing, such as `DIR /S C:\ | MORE`. `MORE /X` says
   `MORE: Invalid switch - /X`, and `MORE NOFILE.TXT` `Cannot access file NOFILE.TXT`.

## KEYB

Type with `key` and the `us` layout: the keys are the physical ones, which KEYB turns into the layout's characters.

1. **No layout.** `KEYB` says `KEYB has not been installed` and `Current CON code page: 437`.
2. **German.** `KEYB GR` says nothing and ends with code 0; `KEYB` then says
   `Current keyboard code: GR  code page: 437`. Type `echo ` and then the keys Y, Z, `[`, `;`, `'` and `-`: the line
   shows `zyüöäß`. AltGr+Q gives `@`, AltGr+8 `[`, AltGr+0 `}`. The key left of 1 is the circumflex dead key: it and
   then E give `ê`, it and Space `^`, it and X `^x`. `=` is the acute dead key (with A: `á`), Shift+`=` the grave
   one (with E: `è`). Enter echoes the same characters.
3. **Switching.** Ctrl+Alt+F1 brings back the US layout (Y types `y`), Ctrl+Alt+F2 the German one (Y types `z`).
4. **French.** `KEYB FR`: Q, W, A and Z type `a`, `z`, `q` and `w`; the top row gives `&é"'(-è_çà)=` and, with
   Shift or Caps Lock, the digits. `[` is the circumflex dead key and Shift+`[` the diaeresis (with I: `ï`);
   AltGr+0 gives `@`, AltGr+2 is the tilde dead key (with N: `ñ`), and `'` gives `ù`.
5. **Errors.** `KEYB XX` says `Invalid keyboard code specified` (code 1), `KEYB GR,866` `Invalid code page specified`
   (code 1), `KEYB GR /ID:999` `Invalid keyboard ID specified` (code 1), `KEYB GR,,C:\NONE.SYS`
   `Bad or missing Keyboard Definition File` (code 2), and `KEYB GR,850` while the console has code page 437 installs
   the layout and warns `Code page specified is inconsistent with the selected code page`.
6. **Two alphabets.** With `COUNTRY=007` in `C:\CONFIG.SYS` and a restart, `KEYB RU`, then Alt+Right Shift: Q, W, E,
   R, T, Y type `йцукен` in code page 866's font; Alt+Left Shift goes back to `qwerty`.
7. **The code page follows CHCP.** With `COUNTRY=049,850` and `INSTALL=C:\DOS64\NLSFUNC.EXE` in `C:\CONFIG.SYS` and a
   restart, `KEYB GR`: AltGr+E gives nothing in code page 850, which has no euro sign; after `CHCP 858` it gives `€`.

## Country data, NLSFUNC and CHCP

1. **Default.** Without a COUNTRY line, `COUNTRY` says `Country code: 1` and `CHCP` `Active code page: 437`; `DIR`
   shows `12-16-2026  17:05` and sizes as `56,708`, and `DATE` asks `New date (mm-dd-yy)`.
2. **COUNTRY=.** Put `COUNTRY=049,850` in `C:\CONFIG.SYS` (for example with `ECHO COUNTRY=049,850> C:\CONFIG.SYS`) and
   restart. The kernel log says `country 49, code page 850` and that the code page 850 font came from
   `C:\DOS64\EGA.CPI`. `DIR C:\DOS64\COUNTRY.SYS` shows the date as `16.12.2026`, the size as `56.708` and free
   space with dots; `ECHO %_DATE %_TIME %_COUNTRY %_CODEPAGE` shows `16.12.26 17:05:09 49 850`; `DATE` asks
   `New date (dd.mm.yy)` and takes `24.12.2026`, which `DATE /T` then shows as `Thu  Dec 24, 2026`.
3. **Other formats.** `COUNTRY=041,,C:\DOS64\COUNTRY.SYS` gives `6,38` times and `56'708` sizes in DIR, and
   `TIME /T` `6,39,51`; `COUNTRY=046` gives `2026-12-16` dates; `COUNTRY=007` gives code page 866 and `56 708`.
4. **Errors.** `COUNTRY=999` reports at start-up `Invalid country code or code page` and
   `Error in CONFIG.SYS line 1`, and the United States stay.
5. **CHCP needs NLSFUNC.** With `COUNTRY=049,850` and no NLSFUNC, `CHCP 437` says `NLSFUNC not installed`. `NLSFUNC`
   says nothing, and again `NLSFUNC already installed`.
6. **CHCP.** With an `ECHO` line in a batch file holding the bytes 9Bh, D5h and B5h: in code page 850 they show as
   `ø ı Á`; after `CHCP 858` the D5h becomes `€`, and after `CHCP 437` they show as `¢ ╒ ╡` (the whole screen changes
   font at once). `CHCP 866` says `Invalid code page "866"`, as Germany has no data for it, and `CHCP` says
   `Active code page: 437`. `COUNTRY 1` makes `%_DATE` `12-16-26` while keeping the code page.

## SORT and the country's collating table

1. **Swedish order.** Put `COUNTRY=046,850` in `C:\CONFIG.SYS` and restart. A file `SV.TXT` with the lines `Zeta`,
   `Äpple` (byte 8Eh), `Apa`, `Ödla` (byte 99h), `zebra`, `Åsa` (in UTF-8) and `Olle`: `SORT SV.TXT` gives `Apa`,
   `Olle`, `zebra`, `Zeta`, `Åsa`, `Äpple`, `Ödla`, case ignored and Å, Ä and Ö after Z; `SORT /R < SV.TXT` the
   reverse; `SORT /L C SV.TXT` the bytes' order, `Apa`, `Olle`, `Zeta`, `zebra`, `Äpple`, `Ödla`, `Åsa`.
2. **Without country data.** With no COUNTRY line, Å, Ä and Ö sort with A and O.

## MODE and code pages

1. **Status.** Without a COUNTRY line, `MODE CON CP` (or `MODE CON CP /STATUS`) shows
   `Active code page for device CON is 437`, `Hardware code pages:` with `code page 437`, `Prepared code pages:` with
   `code page not prepared`, and `MODE status code page function completed`. `MODE CON` and `MODE` show the same block
   after the console's lines and key rate.
2. **Select.** `MODE CON CP SELECT=850`, without NLSFUNC, says `MODE select code page function completed`; the screen
   changes to code page 850's font and `CHCP` says `Active code page: 850`.
3. **Prepare.** `MODE CON CP PREP=((852,850) \DOS64\EGA.CPI)` says `Previously prepared code page replaced` (850's
   font was loaded for the SELECT) and `MODE prepare code page function completed`; the status then lists 850 and 852
   as prepared.
4. **Errors.** `MODE CON CP SEL=852` says `Code page 852 is not valid for the current country` (the United States
   have 437 and 850); `MODE CON CP PREP=((850) NOFILE.CPI)` `Failure to access code page font file`;
   `MODE CON CP PREP=((737) \DOS64\EGA.CPI)` `Device or code page missing from font file`;
   `MODE CON CP PREP=((850 \DOS64\EGA.CPI)` `Invalid parameter - \DOS64\EGA.CPI`; `MODE LPT1 CP /STA`
   `Code page operation not supported on this device`.
5. **Refresh.** `MODE CON CP REF` says `MODE refresh code page function completed`; `MODE CON CP SEL=437` goes back.

## EDIT and the active code page

1. **Setup.** Put `COUNTRY=049,437` and `INSTALL=C:\DOS64\NLSFUNC.EXE` in `C:\CONFIG.SYS`, restart, and run `KEYB GR`
   and `CHCP 850`.
2. **UTF-8 files.** `EDIT U8.TXT`, a UTF-8 file holding `À é § Ø`, shows those four characters (in code page 437 À, §
   and Ø would be `?`), with `UTF-8` in the status bar.
3. **Typing.** File, New: the status bar says `CP850`. Shift+´ then Shift+A, Shift+3, Ö, Ä, ß, Y, a blank, ´ then E
   type `À§öäßz é`. File, Save As `NEU.TXT` with `Code page` chosen: the file holds the bytes `B7 F5 94 84 E1 7A 20 82`
   and CR LF, code page 850's.

## Short names in the active code page

A second disk, a 32 MiB FAT16 volume made on the host with `mkfs.fat -F 16 -n DATA`, holds files copied with mtools
under `default_codepage=437` (`S¥437.TXT`, `Σ437.TXT`: bytes 9Dh and E4h) and under `default_codepage=850`
(`SØ850.TXT`, `Ã850.TXT`, the directory `DIRØ` with `IN.TXT` in it: bytes 9Dh and C7h). The commands are in a UTF-8
batch file, since COMMAND passes a line's bytes on unchanged; output is redirected to files on C: and read on the host.

1. **437.** After `NLSFUNC`, `DIR /B D:\` lists `DIR¥`, `S¥437.TXT`, `S¥850.TXT`, `Σ437.TXT` and `╟850.TXT`;
   `CD D:\DIR¥` works, `TYPE D:\S¥850.TXT` and `TYPE D:\σ437.TXT` show the files.
2. **CHCP 850.** In `D:\DIR¥`, `CHCP 850`: `CD` shows `D:\DIRØ` and `TYPE IN.TXT` still works. `DIR /B D:\` now
   lists `DIRØ`, `SØ437.TXT`, `SØ850.TXT`, `Ã850.TXT` and `õ437.TXT`, and `TYPE` finds `SØ437.TXT`, `ã850.TXT` and
   `õ437.TXT`.
3. **New names in 850.** `ECHO one > àRBOL.TXT`, `ECHO two > "Ãrvore longa.txt"`, `ECHO three > café.txt`,
   `ECHO four > ÉTÉ.TXT` and `MD ØRE` work; `DIR /X` shows the aliases `ÀRBOL~1.TXT`, `ÃRVORE~1.TXT` and
   `CAFÉ~1.TXT` in their column, and `ÉTÉ.TXT` and `ØRE` with no long name. `TYPE Àrbol.txt`, `TYPE ãRVORE~1.TXT`,
   `TYPE CAFÉ~1.TXT` and `TYPE été.txt` show them. `LABEL D:DATAØ` makes `VOL D:` say `DATAØ`.
4. **Back to 437.** After `CHCP 437`, `DIR D:\` shows `DIR¥`, `¥RE`, `S¥850.TXT`, `╟850.TXT` and the alias
   `╟RVORE~1.TXT` beside `Ãrvore longa.txt`; `TYPE ╟RVORE~1.TXT` and `TYPE ╖RBOL~1.TXT` find them, and `VOL D:` says
   `DATA¥`. On the host, `mdir` with code page 850 shows the names DOS64 made as they were typed.
5. **CHKDSK and SCANDISK.** `CHKDSK D:` and `SCANDISK D: /CHECKONLY`, in 850 and in 437, report no errors and
   `ScanDisk found no problems on drive D:`.

## Console text in UTF-8

1. **Output in the code page.** Put a UTF-8 batch file `C:\U8.BAT` on the image from the host (`mcopy`), holding
   `ECHO acc: éàç euro: € box: ┌─┐ mixed: ╒═╕ L-stroke: Ł han: 中 smile: ☺`. In code page 437 it shows
   `acc: éàç euro: ? box: ┌─┐ mixed: ╒═╕ L-stroke: L han: ? smile: ☺`: each character in one cell, the euro sign and
   the Chinese one, which 437 lacks, as `?`, and Ł as its letter. With `NLSFUNC` and `CHCP 850` the corners of the mixed
   box become `╔ ╗`, as 850 has no mixed ones; with `COUNTRY 33` and `CHCP 858` the euro sign shows as `€`. A program
   that writes `caf` and the first byte of `é` in one write and the second byte in the next shows `café`.
2. **Code page text.** A file of code page bytes, such as `ECHO` followed by 82h, 20h and 9Bh, still shows `é ¢` in code
   page 437, as bytes that start no UTF-8 sequence are taken as the code page's. Two code page bytes that happen to make
   a UTF-8 sequence (such as D5h B5h) show as that character, or `?`.
3. **Long names.** Copy files named `Résumé été.txt`, `Ñandú año.doc`, `Łódź-plan.txt` and
   `Crème brûlée recipe long name.txt` to `C:\LFN` from the host. `DIR \LFN` shows them with their accents, `Łódź` as
   `Lódz` in 437; `DIR /W \LFN` and `DIR /X \LFN` keep their columns lined up.
4. **Typing in the shell.** `KEYB FR`, then type `echo ` and the keys 2, 7, 9, 0 (`éèçà`): the line shows them, Left
   and Right move over one character each, Backspace takes one character, and Enter echoes `éèçà`. `INKEY %%k` and `é`
   make `ECHO [%k]` show `[é]`; `INPUT /L3 %%t` takes three accented characters and no more.
5. **Typing into a program.** A program reading standard input with `fgets` gets `é` typed with KEYB FR as the bytes
   C3h A9h; Backspace in the console's line input takes the whole character.
6. **Redirection.** `ECHO éè > T.TXT` (typed with KEYB FR) and a program's redirected output write UTF-8 to the file:
   on the host `od -c` shows `303 251 303 250`; `TYPE T.TXT` shows `éè` again, in 437 or 850.
7. **TUI programs.** In `EDIT`, the keys 2, 7, 9 with KEYB FR type `éèç`, as before: lib/tui reads the console in the
   code page while its screen is open.

## DEBUG

1. **Code in the work area.** `C:\DOS64\DEBUG` gives the `-` prompt. `A 100`, then `MOV RCX,3`, `DEC RCX`, `JNZ 107`
   and `INT3` and an empty line, assembles a loop: each line's address is shown before it. `U 100 L D` lists it back,
   with its bytes. `G` runs it to the INT 3: the registers show RCX 0 and ZR, and the next instruction. `T =100`
   runs the first instruction again; `P 3` three more, each with the registers.
2. **Memory.** `F 200 L 10 41 42` fills, `D 200 L 20` shows `ABAB...` with the characters on the right, `S 200 L 20
   41 42` lists every place, `E 300 90 90` writes two NOPs that `U 300 L 2` shows, `M 200 L 4 400` copies, `C`
   compares, `H 10 4` gives `14` and `C`, `R RAX` asks for a new value with `:`.
3. **Files and disks.** `N C:\DBGOUT.BIN`, `R RCX` to 10, then `W 200` writes 16 bytes; `L 500` loads them back.
   `L 600 2 0 1` reads drive C:'s first sector, which `D 7F0 L 10` shows ending in `55 AA`.
4. **A program.** `N C:\SAMPLES\HELLO.EXE` and `L` load it stopped at its entry: `R` shows RIP there and `PUSH RBP`.
   `G` runs it: it prints its lines, then `Program terminated normally (0)`. `XS` says `EMS not installed`, a wrong
   command puts `^ Error` under it, and `Q` leaves.

## XCOPY /Z

These steps use a second disk made on the host, kept across restarts: a 600 MiB image with one FAT32 partition
(`sfdisk`, then `mkfs.fat -F32 --offset 2048`) holding `\SRC\BIG.BIN`, 128 MiB of random bytes (`mcopy`), attached as
a second AHCI disk, where it is drive `D:`. A copy of 128 MiB takes about a minute and a half.

1. **Ctrl-C.** `XCOPY D:\SRC\BIG.BIN D:\DST\ /Z /I` shows the copy's percentage; Ctrl-C at about 15% shows `^C` and
   `0 File(s) copied` at once, and `ECHO %?` says 2. `DIR /A D:\DST` shows `BIG.BIN`, a multiple of 4 MiB long
   (18,874,368 bytes), and the hidden 58-byte `BIG.BIN.$XZ`.
2. **Resume.** The same `XCOPY D:\SRC\BIG.BIN D:\DST\ /Z /I` does not ask to overwrite `BIG.BIN` and starts counting
   from where it stopped (14%).
3. **Power cut.** At about 40%, power the VM off (`quit` in the QEMU monitor, or kill QEMU). On the host,
   `mdir -a -i data.img@@1M ::/DST` shows `BIG.BIN` at the last 4 MiB step and `BIG.BIN.$XZ`, and the copy is the
   start of the source (`mcopy -n -i data.img@@1M ::/DST/BIG.BIN /dev/stdout | cmp - big.bin` stops only at its end).
4. **Resume after the restart.** Start the VM again with the same disks and run the same XCOPY: it ends with
   `1 File(s) copied` in about the time the rest of the file takes. `DIR /A D:\DST` shows `BIG.BIN` at 134,217,728
   bytes with the source's date, and no `BIG.BIN.$XZ`; on the host `cmp` finds the copy and the source the same.
5. **Whole copies are not resumed.** Once more the same XCOPY asks `Overwrite D:\DST\BIG.BIN (Yes/No/All)?`, as there
   is no restart record.

## MEM: DR DOS's switches

Start the VM with a second disk, as for the XCOPY /Z steps, so that there are two disks.

1. **/H.** `MEM /H` shows the same help as `MEM /?`, with the second syntax line `MEM [/A] [/B] [/S] [/M] [/P]` and
   the lines of /B, /S, /M, /A and /H.
2. **/B.** `MEM /B /P` lists `Memory Blocks`: `DOS64.SYS` as Kernel, the blocks of `COMMAND.COM` and `MEM.EXE`
   (Environment, System, Program, Stack, Data), `System`, then the areas the firmware keeps (`Firmware` with
   `ACPI storage`, `UEFI runtime data`, `UEFI runtime code`, `ACPI tables`), pausing with
   `Press any key to continue . . .`; the summary follows.
3. **/S.** `MEM /S` shows `256 buffers of 4,096 bytes (1,024K) at physical address ...`, how many are in use and
   waiting to be written, a line for each disk (`hd0` with drive `C`, `hd1` with `D`, sector 512) and the read and
   write counts. With `BUFFERS=1000` in `C:\CONFIG.SYS` and a restart it says 1,000 buffers. Right after
   `COPY C:\COMMAND.COM D:\`, `MEM /S` shows buffers of `hd1`, some of them waiting; two seconds later none are.
4. **/M.** `MEM /M` draws 16 lines of 48 characters from address 0 to the end of RAM, with `.` for free memory,
   `#` for used, `KKK` for the kernel image, `F` near the end for the firmware's runtime memory and `R` for a hole of
   reserved memory, then `Each character is 684K of physical memory:` (with 512 MiB) and the legend. `MEM /M MEM`
   still shows MEM.EXE's blocks, as MS-DOS's /MODULE does.
5. **/A.** `MEM /A /P` shows /DEBUG's report, then the disk buffers, the map and the summary, a screen at a time.

## Newer code pages, double-byte country data and keyboard planes

1. **Arabic.** With `COUNTRY=785` in `C:\CONFIG.SYS` and a restart, `CHCP` says `Active code page: 864` and the kernel
   log that its font came from `C:\DOS64\EGA17.CPI`; `COUNTRY` says `Country code: 785`. `KEYB AR` installs the
   Arabic AZERTY layout (id 462): Q, W, E type `aze` and 1 `&`; after Alt+Right Shift the same keys type Arabic
   letters (`ضصث`), and AltGr+Q types dad with its tail fragment, two characters. Alt+Left Shift goes back.
2. **Baltic.** With `COUNTRY=370` and a restart, `CHCP` says `775` (font from `EGA2.CPI`), and `KEYB LT`: the keys 1
   to 8 type `ąčęėįšųū`, `=` types `ž`, and Shift+1 `Ą`. `COUNTRY=371` with `KEYB LV`, and `COUNTRY=372` with
   `KEYB ET`, take code page 775 too; `COUNTRY=356` with `KEYB MT` takes 853.
3. **Caps Lock planes.** With `COUNTRY=041` and `KEYB SG`: `[` types `ü` and Shift+`[` `è`; with Caps Lock on they
   type `Ü` and `È`.
4. **Decimal key and one Ctrl key.** `KEYB BR`: the keypad's decimal key types `,` with Num Lock on. With
   `COUNTRY=002,850` and `KEYB CF /ID:445`: Right Ctrl+1 types `¹` and Right Ctrl+Shift+1 `¡`, while 1 and Shift+1
   still type `1` and `!`.
5. **Double-byte code pages.** A program calling `DOS64_SYS_NLS_DBCS` (0x0F20) for country 81 and code page 932 gets
   `06 00 81 9F E0 FC 00 00`, for 82, 86 and 88 with 949, 936 and 950 `04 00 81 FE 00 00`, and for the current
   country `02 00 00 00`; `DOS64_SYS_NLS_COUNTRY_INFO` for 81 and 932 gives the currency `\` and year-month-day
   dates, for 82 and 949 the full-width won sign `A3 DC`. With `COUNTRY=081` and `NLSFUNC`, `CHCP 932` says
   `Code page 932 not prepared for all devices`, as the console cannot show double-byte code pages yet, and the code
   page stays 437. `\DOS64\DBCS.SYS` holds the double-byte characters.

## COMMAND: batch files and other lines in UTF-8 or a code page

Make the files on the host and copy them to `C:\` with mtools. `U8.BAT` is saved in UTF-8, and `CP.BAT` and `CP.BTM`
are the same text saved in code page 850 (`é` as 82h, `Ø` as 9Dh: `iconv -t CP850`):

    @ECHO OFF
    ECHO [%0] codepage %_CODEPAGE%
    TYPE café.txt
    TYPE SØ.TXT
    GOTO étiquette
    ECHO not jumped
    :étiquette
    GOSUB sübr Zoë
    DIR /B /ON *.TXT
    GOTO fin
    :sübr [nom]
    ECHO in sübr with %nom
    RETURN
    :fin

1. **Code page 850.** `NLSFUNC`, `CHCP 850`, then `ECHO café> café.txt` and `ECHO sø> SØ.TXT`. `U8`, `CP` and
   `CALL CP.BTM` each show `codepage 850`, `café`, `sø`, `in sübr with Zoë`, and `DIR` lists `café.txt` and `SØ.TXT`;
   none shows `not jumped`.
2. **Code page 437.** After `CHCP 437`, `U8` shows `café` but not `sø`: the short name's 9Dh is now `¥`, and `DIR`
   lists `S¥.TXT`. `CP` and `CALL CP.BTM` still show `sø`: the batch file's 9Dh reads as `¥`
   too and names the same entry (D052).
3. **Mixed lines.** A batch file whose `GOTO ünïcode` line is UTF-8 and whose `:ünïcode` label line is in code page
   850 jumps to the label.
4. **Redirected input.** A file `CMDS.TXT` in code page 850 with `TYPE café.txt`, `ECHO é Ø` and `EXIT`:
   `COMMAND < CMDS.TXT > OUT.TXT` writes `café` and `é Ø` to `OUT.TXT` in UTF-8. `INPUT %%a < INP.TXT`, with
   `naïve` in code page 850 in `INP.TXT`, sets `a` to `naïve`.
5. **Aliases and history.** `ALIAS /R AL.TXT`, with `tcafé=TYPE café.txt` in code page 850, defines `tcafé`, which
   shows `café`; `HISTORY /R HIST.TXT` with `ECHO histoire é` in code page 850 adds it to the history. `ALIAS > A.TXT`
   and `HISTORY > H.TXT` write them in UTF-8 (`é` as C3h A9h).

## MEM: Novell DOS 7's switches

1. **/I.** `MEM /I` lists `Installed Devices` with their names, types and what added them: `CON`, `AUX`, `COM1` to
   `COM4`, `PRN`, `LPT1` to `LPT3`, `NUL` and `CLOCK$` as Device and `hd0` as Disk device, all added by `DOS64.SYS`;
   after `DEVLOAD C:\SAMPLES\SAMPLE.SYS`, `SAMPLE$` comes first, a Device added by `SAMPLE.SYS`. The summary follows.
2. **/HELP.** `MEM /HELP` shows the same help as `MEM /?` and `MEM /H`, with `MEM [/A] [/B] [/I] [/S] [/M] [/P]` and
   the line of /I; `MEM /HELPX` says `Invalid switch - /HELPX` and `MEM /I:X` `Invalid switch - /I:X`.
3. **Together.** `MEM /I /F` lists the devices, the free runs and the summary; `MEM /PROGRAM` shows the same list as
   `MEM /C`.

   dates, for 82 and 949 the full-width won sign `A3 DC`. With `COUNTRY=081` and `NLSFUNC`, `CHCP 932` makes code page
   932 active, as the steps of the double-byte code pages on the console show. `\DOS64\DBCS.SYS` holds the
   double-byte characters.

## Double-byte code pages on the console

Copy text files to `C:\` first: `SJIS.TXT` in Shift-JIS (`シフトJISの日本語テキスト：表示テスト` and
`半角ｶﾀｶﾅもOK`), `UTF8.TXT` with Japanese in UTF-8, `GBK.TXT` in GBK, `UHC.TXT` in code page 949, `BIG5.TXT` in
Big5, and `UTF8ZH.TXT` with Chinese and Korean in UTF-8. The batch files below are UTF-8.

1. **Japanese.** With `COUNTRY=081` in `C:\CONFIG.SYS`, after `NLSFUNC`, `CHCP 932` works, and the kernel log says
   `country 81, code page 932`. `TYPE SJIS.TXT` shows both lines in kanji, kana and half-width katakana, each
   full-width character two cells wide, `表` (95 5C) included; `TYPE UTF8.TXT` shows its Japanese the same way.
2. **Japanese names.** A batch file with `ECHO x > 日本語.TXT`, `ECHO x > 漢字のファイル名です.TXT` and `MD 漢字`:
   `DIR /W` lists `[漢字]`, `日本語.TXT` and `漢字のファイル名です.TXT` with its columns in line; `DIR /X *.TXT` gives
   the long name the short name `漢字の~1.TXT` (three whole characters before the tail) and `日本語.TXT` none, as it
   is an 8.3 name. `CHCP 437` then shows the same short names as their bytes in code page 437.
3. **Wrapping.** A Shift-JIS file of `A` and 44 characters: `TYPE` shows `A` and 39 characters, leaves the last
   column blank and starts the next line with the 40th character, never half of one.
4. **Chinese and Korean.** `COUNTRY=086` with `CHCP 936` and `TYPE GBK.TXT`, `COUNTRY=082` with `CHCP 949` and
   `TYPE UHC.TXT`, `COUNTRY=088` with `CHCP 950` and `TYPE BIG5.TXT` show their text; `TYPE UTF8ZH.TXT` shows the
   Chinese in 936 and 950 and the Korean in 949, and `?` for the characters the code page lacks. Names made with
   `ECHO x > 中文长文件名测试.TXT` (936), `한국어긴파일이름.TXT` (949) and `繁體中文長檔名測試.TXT` (950) get the
   short names `中文长~1.TXT`, `한국어~1.TXT` and `繁體中~1.TXT`.
5. **EDIT.** In code page 936, `EDIT GBK.TXT` draws its frames, menus and scroll bars with `+`, `-`, `|` and `:`, and
   the file's characters two cells wide, as the steps of EDIT in double-byte code pages show.
6. **Without the font.** With `\DOS64\DBCSFONT.SYS` renamed, `CHCP 932` says
   `Code page 932 not prepared for all devices` and the code page stays as it was.

## Keys beyond F12, key releases and layout layers

A batch file that shows each key's code helps: `:L`, `INKEY Key: %%K`, `ECHO [%K]`, `GOTO L`. QEMU's `sendkey`
names for the Japanese keys are `henkan`, `muhenkan`, `katakanahiragana`, `ro` and `yen`.

1. **Japanese keys.** `KEYB JP` (in code page 437): Henkan shows `[@167]`, Shift+Henkan `[@168]`, Muhenkan
   `[@171]`, Hiragana/Katakana `[@182]`, Ro `\` and Shift+Ro `_`, Yen `\`. Caps Lock alone is the Eisu key and shows
   `[@179]` without turning Caps Lock on; Shift+Caps Lock turns it on, and Q then types `Q`.
2. **Kana Lock.** Alt+Hiragana turns Kana Lock on: Shift+Ro types `|`, and letters type nothing, as code page 437
   has no katakana. Caps Lock shows `[@179]` and, when released, turns Kana Lock off: Shift+Ro types `_` again.
   Alt+Hiragana twice turns it on and off.
3. **Layers.** With `COUNTRY=007` and `KEYB RU`, Q types `q`; after Alt+Right Shift Q types `й` and W `ц`;
   Alt+Left Shift goes back to `q`.

## FreeDOS's own code pages and their layouts

Each step sets `COUNTRY=` in `C:\CONFIG.SYS` and restarts; the key batch file of the previous section shows what each
key types.

1. **Armenian.** `COUNTRY=374`: `CHCP` says `Active code page: 899` and the kernel log that its font came from
   `C:\DOS64\EGA6.CPI`. `KEYB HY`: Q and W type `q` and `w`; after Alt+Right Shift they type `փ` and `բ`, and
   Shift+Q `Փ`; Alt+Left Shift goes back.
2. **Azeri.** `COUNTRY=994`: code page 60258, from `EGA6.CPI`. `ECHO INFO DIR` shows a plain I, as the kernel puts
   ASCII's I back in place. `KEYB AZ`: the comma key types `ı` and Shift with it `I`; Shift+I types `İ` (D059); after
   Alt+Right Shift, Q and W type `й` and `ц`.
3. **Georgian.** `COUNTRY=995`: code page 59829. `KEYB KA`, then Alt+Right Shift: Q, W and E type Georgian letters
   (`ღ`, `წ`, `ე`).
4. **Vietnamese.** `COUNTRY=084`: code page 30006, from `EGA14.CPI`. `KEYB VI`: 1 to 4 type `ăâêô`, `[` and `]` type
   `ư` and `ơ`, and 0 types `đ`.
5. **Kazakh.** `COUNTRY=997`: code page 58152, from `EGA13.CPI`. `KEYB KK`, then Alt+Right Shift: Q types `й`.

## CONFIG.SYS in UTF-8 or a code page

First, with `COUNTRY=034,850` in `C:\CONFIG.SYS` and a UTF-8 batch file, `MD C:\DRIVERS\CAFÉ`,
`MD C:\DRIVERS\DRVØ` and `MD C:\ÁPPS`, and copy `C:\SAMPLES\SAMPLE.SYS` into both driver directories and
`C:\SAMPLES\HELLO.EXE` into `C:\ÁPPS`; with mtools, copy `COMMAND.COM` to `C:\SHØ`. The short names hold code page
850's bytes (`Ø` is 9Dh, `Á` B5h). Then save this `CONFIG.SYS` in code page 850 (`iconv -t CP850`), its COUNTRY line
last:

    DEVICE=C:\DRIVERS\CAFÉ\SAMPLE.SYS
    DEVICE=C:\DRIVERS\DRVØ\SAMPLE.SYS
    INSTALL=C:\ÁPPS\HELLO.EXE
    SET GRÜSS=Ñandú Ø
    SHELL=C:\SHØ\COMMAND.COM C:\SHØ /P
    ECHO Señal ¡ok! Ø
    COUNTRY=034,850

1. **Code page 850.** Start-up shows `Señal ¡ok! Ø` and HELLO's greeting with `argv[0] = "C:\ÁPPS\HELLO.EXE"`; the
   kernel log says `country 34, code page 850` before `lines not in UTF-8 read in code page 850`, and loads
   `SAMPLE.SYS` from both directories. `SET` lists `GRÜSS=Ñandú Ø` and `COMSPEC=C:\SHØ\COMMAND.COM`, and `MEM /I`
   two `SAMPLE$` devices.
2. **UTF-8.** The same file saved in UTF-8 does the same.
3. **A menu.** With `COUNTRY=034,850` before `[MENU]` and, in code page 850, `MENUITEM=UNO, Configuración con Ø` and
   `MENUITEM=DOS, Español ñ`, the start-up menu shows both texts with their letters, `Ø` included. Item 1's
   `DEVICE=C:\DRIVERS\DRVØ\SAMPLE.SYS` loads its driver.
4. **Confirmed.** With `?COUNTRY=034,850` first, the line asks `(Y/N)?`; after `Y` the country is selected after the
   other lines, which are still read in code page 850: `SET X=Ø` sets `X=Ø`, and `DEVICE=C:\DRIVERS\CAFÉ\SAMPLE.SYS`
   loads, as `É` is 90h in code page 437 too.

## CHKDSK, SCANDISK, FORMAT, SYS and LABEL in double-byte code pages

With `COUNTRY=081,932` in `C:\CONFIG.SYS`, a second disk with a FAT partition as `D:`, and a UTF-8 batch file:
`ECHO x > C:\日本語.TXT`, `MD C:\漢字`, `ECHO x > C:\漢字\表示.TXT`, and a copy of `CHKDSK.EXE` in `C:\CHK`, where
no `DBCS.SYS` is beside it.

1. **LABEL.** `LABEL C:日本ラベル` sets the label, 10 bytes in code page 932 though 15 in UTF-8, and `VOL C:` shows
   it; `LABEL C:日本ラベル長` says `Volume label is longer than 11 characters`.
2. **CHKDSK.** `CHKDSK C: /V` lists `C:\日本語.TXT`, `C:\漢字` and `C:\漢字\表示.TXT`, and
   `Volume 日本ラベル created ...`; `C:\CHK\CHKDSK C: /V` shows their pairs as `?`.
3. **SCANDISK.** `SCANDISK C: /CHECKONLY > report` shows `FAT16 volume 日本ラベル` and finds no problems.
4. **FORMAT.** `FORMAT D: /Q /V:漢字ラベル /AUTOTEST` labels the volume `漢字ラベル`; with `/V:漢字ラベル長い` the label is
   cut to the same 10 bytes.
5. **SYS.** `SYS D:` says `System transferred`, and `CHKDSK D: /V` lists the files it wrote beside `D:\表示.TXT`.

## EDIT in double-byte code pages

Copy the files of the double-byte console's steps to `C:\`, with `UTF8JP.TXT` holding Japanese in UTF-8 with LF line
endings, and give `SJIS.TXT` a third line of `A` and 56 kanji and kana. Typed pairs come from `KEYSTACK` in a batch
file: `T.BAT` with `KEYSTACK @79 147 250 130 160` (End, `日` and `あ` in Shift-JIS) and `EDIT UTF8JP.TXT`.

1. **Shift-JIS.** With `COUNTRY=081`, `NLSFUNC` and `CHCP 932`, `EDIT SJIS.TXT` shows the file's kanji, kana and
   full-width characters two cells wide and its half-width katakana one; the status bar says `CP932 CRLF`. The third
   line's last kanji, cut by the window's right edge, is a blank.
2. **Moving.** Right three times on the first line moves over three characters: `Col:7`. Down twice and End scroll the
   window sideways; `Col:114`, and the first column, the second half of a kanji, is a blank.
3. **Deleting.** Backspace takes the last kanji whole (`Col:112`), Ctrl+Home and Del the first one.
4. **Selecting and finding.** Shift+Right three times selects two kanji and a letter; Search > Find shows them in its
   field, Backspace takes `J` and then a whole kanji, and Enter finds and selects the two kanji.
5. **Saving.** File > Save, then `TYPE SJIS.TXT` shows the changed text, and the file is still Shift-JIS.
6. **Typing.** `T` opens `UTF8JP.TXT` with `日あ` typed at the end of its first line (`UTF-8 LF`, `Col:34`). The File
   menu and the Save As dialog over the text blank the halves of the characters their edges cut, never joining them
   with their frames. Save As offers `Code page 932`; saving as `NEW.TXT` in it and `EDIT NEW.TXT` show the same text
   and `CP932`.
7. **Chinese and Korean.** With `COUNTRY=086` and `CHCP 936`, `KEYSTACK @79 214 208` before `EDIT GBK.TXT` types
   `中`; File > Save writes it in GBK (`D6 D0`). The same with `COUNTRY=082`, `CHCP 949`, `KEYSTACK @79 199 209` and
   `UHC.TXT` types `한` (`C7 D1`), and with `COUNTRY=088`, `CHCP 950`, `KEYSTACK @79 164 164` and `BIG5.TXT`, `中`
   (`A4 A4`).

## Letters with marks in FreeDOS's code pages

Each step sets `COUNTRY=` in `C:\CONFIG.SYS`, restarts and selects the code page with `MODE CON CP SELECT`. The text
files are copied to `C:\` with mtools: one in UTF-8, written once in NFC and once in NFD, and one in the code page.

1. **Lithuanian accented.** `COUNTRY=370`, `MODE CON CP SELECT=777`. `TYPE` of a UTF-8 file with `ą́ ą̃ L̃ į̇̃ ė̃`, in
   NFC and in NFD, and of a file with the bytes 89h, B5h, A6h, E7h and 8Bh: the three lines show the same five
   glyphs. `ECHO x > ą́L̃.TXT` and `ECHO y > ą̃.TXT` (in NFD) in a UTF-8 batch file, then `DIR`: the names show with
   their marks, and the aliases on the disk are `ED A6 ~1` and `BD ~1`.
2. **Beninese.** `COUNTRY=229`, `MODE CON CP SELECT=30027`. `TYPE` of `ɛ̆ Ɛ̆ ɔ̆ Ɔ̆ ŭ Ŭ ẹ̀ ɔ́` in UTF-8 and of the bytes
   E7h E8h FCh FDh F4h F6h 84h ECh show the same glyphs, breves on all six. `ECHO z > Ɛ̆Ŭ.TXT` makes an 8.3 name that
   `DIR` shows, and `TYPE ɛ̆ŭ.txt` finds it in lower case. `KEYB BN`: Shift with the ù key (the breve dead key) and
   then the open e key, U, the open o key and Shift+U type `ɛ̆ŭɔ̆Ŭ`.
3. **Azeri.** `COUNTRY=994` (code page 60258), `KEYB AZ`: Shift+I types `İ`, the comma key `ı`, Shift with it `I`.
4. **FreeDOS's fonts of IBM's code pages.** `COUNTRY=048` (852; the kernel log says its font came from
   `C:\DOS64\EGA.CPI`): `TYPE` of `€ ÷ ±` in UTF-8 shows `€ ÷ ?`, and the byte AAh shows `€`. `COUNTRY=380` with
   `MODE CON CP SELECT=1125`: the same file shows `? ÷ ±`, and the bytes FAh and FBh `÷ ±`.

## Kana Lock's half-width katakana in code page 932

With `COUNTRY=081` in `C:\CONFIG.SYS`, and `NLSFUNC`, `CHCP 932` and `KEYB JP` in `C:\AUTOEXEC.BAT`:

1. **The layout.** The kernel log says `layout JP for code page 932`.
2. **Kana.** Type `ECHO `, then Alt+Hiragana (`alt-katakanahiragana`) turns Kana Lock on: A, S, D and F type `ﾁﾄｼﾊ`,
   Shift+3 `ｧ`, Shift+E `ｨ` and Shift+comma `､`, each one cell wide. Caps Lock, the Eisu key, turns Kana Lock off
   when released: ` > KANA.TXT` and Enter type as ASCII again.
3. **Read back.** `TYPE KANA.TXT` shows `ﾁﾄｼﾊｧｨ､`, written in UTF-8 by COMMAND.

## Input methods: FEP

Each step sets `COUNTRY=` in `C:\CONFIG.SYS` and has `NLSFUNC`, `CHCP` with the code page and `C:\DOS64\FEP` in
`C:\AUTOEXEC.BAT`, which says `FEP installed`; `FEP` again says `FEP is already installed`. While a method is on, the
bottom row shows it at its right end, and what is being composed shows at the cursor in reverse colours.

1. **Japanese.** `COUNTRY=081`, `CHCP 932`. Type `ECHO x > `, Alt+` (`alt-grave_accent`): the bottom row shows
   `[かな]`. `kanji` shows `かんじ`, Space `漢字`; Enter puts it on the command line; Alt+` turns FEP off, and `.TXT`
   and Enter make the file: `DIR /B *.TXT` lists `漢字.TXT`. With FEP on, `kanji` and Space three times open the
   candidate list on the bottom row (`1漢字 2幹事 3感じ ...`, `3/10`), 1 to 9 choosing; `nihongonobunshou` and Space
   show `日本語の文章` in three segments, the first highlighted, which Right moves to and F7 makes katakana;
   `kaku` and Space show `書く`.
2. **Japanese with Kana Lock.** Add `KEYB JP` before `FEP`. Alt+Hiragana turns Kana Lock on and Alt+` FEP: T, Y, D and
   `[` (`ｶﾝｼﾞ`) show `かんじ`, and Space or Henkan `漢字`. Without FEP, Kana Lock types half-width katakana.
3. **Korean.** `COUNTRY=082`, `CHCP 949`. Type `MD `, Shift+Space (`[한글]`), `gksrmf`: `한` goes to the command line
   and `글` shows at the cursor; Shift+Space turns FEP off, giving `글`, and Enter makes `한글`, which `DIR /B /AD`
   lists. With FEP on, `wnd` (`중`) and F9 list `1中 2重 3衆 4仲` on the bottom row, and 1 types `中`.
4. **Chinese, pinyin.** `COUNTRY=086`, `CHCP 936`. Type `MD `, Ctrl+Space (`[拼音]`), `zhongguo`: the bottom row lists
   `1中 2种 3種 4重 ...`; Space takes `中` and lists `国` first, and Space again gives `中国` to the command line.
   Ctrl+Space and Enter make `中国`.
5. **Chinese, zhuyin.** `COUNTRY=088`, `CHCP 950`. Type `MD `, Ctrl+Space (`[注音]`), `5j/` shows `ㄓㄨㄥ`, Space (the
   first tone) lists `1中 2鐘 3鍾 4終 ...`; `jp6` (`ㄨㄣˊ`) takes `中` and lists `1文 2聞 3紋 ...`, and 1 types `文`.
   Ctrl+Space and Enter make `中文`. With `FEP /P`, code page 950 takes pinyin: `taiwan` lists `1太 2台 3臺 ...`.

## EDIT and file names in the code page

Copy files with long names to `C:\` with mtools in a UTF-8 locale: `Ñandú.txt` for code page 850, and `日本語.TXT`
in Shift-JIS for code page 932.

1. **Accented names.** After `NLSFUNC` and `CHCP 850`, `EDIT` and File > Open list `Ñandú.txt` as it is, and opening
   it from the list puts `Ñandú.txt` in the window's title. The Open dialog's OK and Cancel sit below the lists.
2. **Saving under an accented name.** File > Save As shows `Ñandú.txt` in File Name; four Backspaces and `2.txt`
   save it as `Ñandú2.txt`, which View lists as `2 Ñandú2.txt` and `mdir` shows with that long name.
3. **Kanji names.** With `COUNTRY=081`, `NLSFUNC` and `CHCP 932`, File > Open lists `日本語.TXT` and opens it, its
   name in the title. In Save As five Backspaces take `.TXT` and `語`, and `2.TXT` saves `日本2.TXT`, an 8.3 name
   whose bytes are the code page's (`93 FA 96 7B 32`), and the title shows it.

## Text-mode screens in other code pages

Each step sets `COUNTRY=` in `C:\CONFIG.SYS`, runs `NLSFUNC` and `CHCP`, and then opens `EDIT`'s View menu, its
Options > Settings dialog and Search > Find, and runs `SCANDISK C:`; `\TESTS\TUIDEMO` shows the desktop's shade.

1. **Code page 437.** The View menu marks the active document with `√`, the radio buttons are `(•)`, the scroll bars
   are shades with arrows, and ScanDisk marks the areas it checked with `√` and its buttons with `◄` and `►` and a
   half-block shadow.
2. **Code page 850.** The same, but the check marks are `*`, as code page 850 has no `√`.
3. **Code page 866.** With `COUNTRY=007`, everything as in 437, `√` included, which code page 866 has.
4. **Code page 932.** Frames and lines in `+`, `-` and `|`, scroll bars of `:` with a `#` thumb, `*` for the check
   marks, ScanDisk's progress bar in `#` and its buttons without a shadow; no katakana anywhere.

## ACPI floppy controller detection

Boot the `q35` machine three times and read the kernel log on COM1 (`[acpi]` lines).

1. **No controller.** Without floppy devices the log shows `AML namespace: DSDT revision 1, 0 SSDTs, ... objects`,
   `0 _INI methods run` and `no floppy disk controller (PNP0700)`, with no `AML error` line, and the shell starts.
2. **One drive.** With `-drive if=none,id=f0,format=raw,file=fd.img -device isa-fdc -device floppy,drive=f0,unit=0`
   and a 1.44 MB image, the log shows `floppy disk controller \_SB_.PCI0.SF8_.FDC0 at 3f0h, IRQ 6, DMA 2` and
   `floppy drive A: present, type 4 (1.44 MiB), 83 cylinders, 2 heads, 24 sectors` (QEMU's `_FDI` gives the largest
   geometry the drive type takes).
3. **Two drives.** Adding `-device floppy,drive=f1,unit=1,drive-type=120` with a 1.2 MB image adds
   `floppy drive B: present, type 2 (1.2 MiB), 83 cylinders, 2 heads, 20 sectors`.
4. **Power off.** `REBOOT /P` logs `switching off` and QEMU exits. With UEFI's `ResetSystem` left out of
   `power_off()`, it logs `entering S5 through ACPI` and QEMU exits all the same.

## Mouse

The PS/2 mouse is always there on the q35 machine; LEMU's `mouse-move`, `mouse-button` and `mouse-wheel` (or QEMU's
monitor commands `mouse_move dx dy [dz]` and `mouse_button`) drive it. The kernel log says `[mouse] PS/2 mouse with
five buttons: 5 buttons and a wheel`. Movement faster than 64 mickeys a second counts twice, as on Microsoft's driver:
to land on a given cell, move to the top left corner first and then in steps of at most 60 mickeys a second apart
(8 mickeys a cell across, 16 down).

1. **The cursor at the prompt.** `C:\TESTS\MOUSETST` prints `Mouse: 5 buttons, kind 4, IRQ 12, wheel 1, 1 mice,
   screen 640x200` and shows the cursor, a cell with its colours inverted, in the middle of the screen. Moving the
   mouse moves it a cell at a time, the text under it coming back as it leaves; the last row shows `X=`, `Y=` in
   multiples of 8, the buttons, the wheel's steps (positive towards the user), the left button's presses and releases
   and the event handler's calls with the conditions it saw (`87` after moving, clicking and turning the wheel). A key
   ends it and the cursor goes.
2. **The graphics cursor.** `C:\TESTS\MOUSETST /G` switches to 640x480 in 16 colours with colour bars: the cursor is a
   white arrow with a black edge, drawn over the bars without changing them, and `X=` and `Y=` count pixels.
3. **EDIT.** `EDIT` with a file of a hundred lines. A click in the text puts the cursor there (the status line shows
   its line and column); a drag, or Shift and a click, selects. The wheel scrolls the window three lines a step,
   the cursor staying where it was. Holding the button on the scroll bar's down arrow scrolls on until it is let go;
   dragging the thumb to the bottom shows the end. Pressing File and dragging to Exit, letting go there, ends EDIT; a
   click on File leaves the menu open for a click on an item. In File > Open, a double click on a directory goes into
   it, and the wheel scrolls the file list, which has a scroll bar when it is longer than its box.
4. **ScanDisk.** `SCANDISK C:`: a click on Yes starts the surface scan, View Log shows the log, which the wheel
   scrolls, and OK and Exit end it. With `NumPasses=400` in `C:\DOS64\SCANDISK.INI`, `SCANDISK C: /SURFACE` is slow
   enough to click More Info, OK and Exit while it scans. With `Mouse=Off` there, ScanDisk shows no cursor and ignores
   the mouse.

## Floppy disk controller and FORMAT of floppies

Add an ISA floppy controller and drives to the VM, with images made by `mkfs.fat -C` and files copied by mtools:
`-device isa-fdc,id=fdc -drive if=none,id=fl0,format=raw,file=a.img` and
`-device floppy,bus=fdc.0,unit=0,drive=fl0,drive-type=144`, and `unit=1` for B:. QEMU's drive types are `144`, `288`
and `120`; the change and eject steps use the monitor's `change fl0 <image> raw [read-only]` and `eject -f fl0`.

1. **Detection.** The serial log shows `[fdc] controller at 3F0h, 82077AA, drive types 40 in CMOS`, one
   `[fdc] fd0: drive 0, 3.5" 1.44M` line for each drive, and `A: fd0, floppy`; when a disk is first used,
   `[fdc] fd0: 1440K disk`.
2. **Every format.** `DIR`, `TYPE` and `COPY` to and from A: and B: work with 720K and 1.44M disks in 1.44M drives, a
   1.68M DMF disk (`mkfs.fat -C -g 2/21 -f 2 -r 16 -s 4 dmf.img 1680`) in a 1.44M drive, 2.88M in a 2.88M drive, and
   1.2M, 360K and 160K disks in 1.2M drives; the log names each disk's size, and `fsck.fat -n` finds the images
   clean after the VM is closed.
3. **Disk change.** With A: listed, `eject -f fl0` and `DIR A:` give `Not ready reading drive A` and
   `Abort, Retry, Ignore, Fail?`; `change fl0 b.img raw` to a disk of another size and `R` list the new disk.
4. **Write protection.** `change fl0 a.img raw read-only`: `COPY C:\AUTOEXEC.BAT A:\` gives
   `Write protect error writing drive A`; changing to a writable disk and `R` copies the file.
5. **One drive for A: and B:.** With one drive, the log lists `B: fd0, floppy` as well. `DIR A:` then `DIR B:` asks
   `Insert diskette for drive B: and press any key when ready`; copying a 300 KB file from A: to B:, swapping the
   images at each prompt, gives a file `cmp` finds identical.
6. **FORMAT /F.** In a 1.44M drive holding a 720K image, `FORMAT A: /F:720 /U` asks for the diskette, shows
   `Formatting 720K` and the percentage, `Format complete.`, asks for the label, gives the summary
   (730,112 bytes total) and asks `Format another (Y/N)?`; `CHKDSK A:` shows the label and 713 free allocation units.
7. **Safe and quick formats.** `FORMAT A: /AUTOTEST` on a 1.44M disk shows `Checking existing disk format.` and
   `Verifying 1.44M`; `/Q` shows `QuickFormatting 1.44M`; `/U` shows `Formatting 1.44M`.
8. **Other sizes.** `FORMAT A: /U /AUTOTEST` formats a 2.88M disk in a 2.88M drive, and `FORMAT B: /4 /U /AUTOTEST`
   a 360K disk in a 1.2M drive (QEMU's 1.2M drive does not double-step: the log says so once); both pass
   `fsck.fat`.
9. **Switches.** `FORMAT A: /T:80 /N:9 /F:720` gives `Parameters not compatible`, `FORMAT A: /F:2.88` in a 1.44M
   drive and `FORMAT A: /4` give `Parameters not supported by drive`, `FORMAT A: /F:999` gives
   `Invalid media size - 999`, and `FORMAT C: /F:720` `Parameters not supported by drive`, all before asking for
   a diskette.