# M17: the remaining MS-DOS, PC-DOS and DR-DOS programs

Each program's scenario runs in the disk variant, `tests/lemu/vms/run-vm.sh disk`, unless it says otherwise.

## ASSIGN

1. **Assigning.** `ASSIGN Q=C`, then `ASSIGN /STATUS`: `Original Q: set to C:`. `DIR Q:\DOS64\A*.EXE` lists C:'s
   files under `Volume in drive Q is DOS64`.
2. **Its letter current.** `Q:` makes the prompt `Q:\>`; `CD \DOS64` and `CD` show `Q:\DOS64`; `C:` then `CD` show
   `C:\DOS64`, the same directory.
3. **The disk utilities refuse it.** `LABEL Q: FOO`, `CHKDSK Q:`, `FORMAT Q: /Q /AUTOTEST` and `SYS Q:` each say
   they cannot work on a SUBSTed or ASSIGNed drive; `VOL C:` still shows C:'s label.
4. **Errors.** `ASSIGN Q=Q` and `ASSIGN Q=Z` (no Z: drive) say `Invalid drive specification`.
5. **Ending.** `Q:`, then `ASSIGN`: the prompt is `C:\DOS64>`, and `ASSIGN /STATUS` lists nothing.

## JOIN

A second disk is needed: a FAT image with a file and a directory, `mkfs.fat -C -n JOINED join.img 32768`, `HELLO.TXT`
and `SUB` copied in with mtools, attached with `EXTRA="-drive if=none,id=d2,format=raw,file=join.img -device
ide-hd,drive=d2,bus=ahci.1"`; it is D:.

1. **Joining.** `JOIN D: C:\MNT` makes C:\MNT, which is not there, and `JOIN` lists `D: => C:\MNT`. `DIR C:\MNT`
   lists `SUB` and `HELLO.TXT` under `Directory of C:\MNT\*`; `TYPE C:\MNT\HELLO.TXT` shows its text.
2. **Its letter no drive.** `D:` says `Invalid drive specification "D:"`, and `DIR D:\` finds nothing.
3. **Through it.** `CD C:\MNT\SUB` makes the prompt `C:\MNT\SUB>`; `TRUENAME C:\MNT\SUB` is `C:\MNT\SUB`.
4. **Errors.** `MD C:\FULL`, `ECHO x > C:\FULL\X`, then, with D: not joined, `JOIN D: C:\FULL` says `Directory not
   empty - C:\FULL`; `JOIN C: C:\MNT`, C: being current, says `Invalid parameter - C:`.
5. **Ending.** `JOIN D: /D`: `JOIN` lists nothing, `DIR D:\` lists the disk again, and `RD C:\MNT` removes the
   directory.

## APPEND

`C:\TESTS\APPTEST` finds, opens or runs a file by its name, as a program would.

1. **Setup.** `MD C:\DATA`, `ECHO appended > C:\DATA\NOTE.TXT`, `COPY C:\TESTS\HWTEST.EXE C:\DATA\HW2.EXE`.
2. **Opening.** `APPEND C:\DATA`; `APPEND` shows `APPEND=C:\DATA`. `APPTEST OPEN NOTE.TXT` shows `appended`, and
   `FIND "app" NOTE.TXT` finds its line.
3. **Searching and running, with /X only.** `APPTEST FIND NOTE.TXT` and `APPTEST RUN HW2.EXE` fail; after `APPEND /X`,
   the first says `Found NOTE.TXT` and the second runs HWTEST, `Exit code 0`. COMMAND's own commands (DIR, TYPE,
   ATTRIB) list whole directories and match the names themselves, so /X does not reach them.
4. **/E.** `APPEND ;`, `SET APPEND=C:\DATA`, `APPEND /E`: `APPEND` shows `APPEND=C:\DATA`, from the variable, and
   `FIND "app" NOTE.TXT` finds the line again. `APPEND C:\X` then sets the shell's variable: `SET APPEND` shows
   `C:\X`, and `APPEND ;` removes it.
5. **Ending.** `APPEND /E` stays until a restart; without it, `APPEND ;` empties the list, `APPEND` says `No Append`
   and `APPTEST OPEN NOTE.TXT` fails.

## BACKUP

1. **Setup.** `MD C:\DOCS`, `MD C:\DOCS\OLD`, `ECHO first > "C:\DOCS\A long name.txt"`, `ECHO second >
   C:\DOCS\B.TXT`, `ECHO third > C:\DOCS\OLD\C.TXT`.
2. **To a directory.** `BACKUP C:\DOCS C:\SAVES /S /L` lists `\DOCS\A long name.txt`, `\DOCS\B.TXT` and
   `\DOCS\OLD\C.TXT`; C:\SAVES holds BACKUP.001 and CONTROL.001, and C:\BACKUP.LOG the date, then `001  \DOCS\...`
   for each file. CONTROL.001, copied out with mtools, starts with `DOS64BK ` and lists the three files with their long
   and short names.
3. **Adding what changed.** `ECHO changed > C:\DOCS\B.TXT`, then `BACKUP C:\DOCS C:\SAVES /S /M /A` lists only
   `\DOCS\B.TXT`, whose new text ends BACKUP.001.
4. **To a fixed drive.** With a second disk as D: (see JOIN), `BACKUP C:\DOCS\*.TXT D:` writes D:\BACKUP\BACKUP.001
   and CONTROL.001.
5. **Nothing lost by mistake.** `BACKUP C:\NOPE\*.* D:` says `Invalid path` and `BACKUP C:\DOCS\*.XYZ D:` `Warning!
   No files were found to back up`; D:\BACKUP keeps its files. `BACKUP C:\DOCS\B.TXT D:` says `Warning! The backup
   files in D:\BACKUP\ will be erased` and waits for a key before it erases them and backs up B.TXT.

## RESTORE

1. **Round trip.** After BACKUP's steps 1 to 3, `DELTREE /Y C:\DOCS`, then `RESTORE C:\SAVES C:\DOCS /S` says
   `*** Files were backed up` with the date and lists `\DOCS\A long name.txt`, `\DOCS\B.TXT` and `\DOCS\OLD\C.TXT`;
   `TYPE` shows `first`, `changed` and `third`, and DIR their old dates and times.
2. **/N and /D.** `RESTORE C:\SAVES C:\DOCS /S /N` says `Warning! No files were found to restore`, as every file is
   there; `RESTORE C:\SAVES C:\DOCS /S /D` lists the files and restores none.
3. **/P.** `ATTRIB +R C:\DOCS\OLD\C.TXT`, then `RESTORE C:\SAVES C:\DOCS\OLD\C.TXT /P` says `Warning! File
   C:\DOCS\OLD\C.TXT is a read-only file` and asks `Replace the file (Y/N)?`; N leaves it.
4. **/M and dates.** `ECHO y > "C:\DOCS\A long name.txt"`, then `RESTORE C:\SAVES C:\DOCS /S /M` restores only it,
   `first` again, without its archive bit, so a second one finds nothing. `/D /B:01-01-2000` lists nothing, `/D
   /A:01-01-2000 /L:00:00` every file.
5. **An MS-DOS backup.** A CONTROL.001 and BACKUP.001 in MS-DOS 3.3 to 5's format, written on the host into C:\OLDBK
   with `\OLD\ONE.TXT` and `\OLD\CAF\x82.TXT` (code page 437) dated 1993: `RESTORE C:\OLDBK C:\ /S` makes
   C:\OLD\ONE.TXT and C:\OLD\CAFé.TXT with their text and 1993 dates.

## BACKUP and RESTORE on diskettes

Add a floppy drive as in tests/lemu/m11-hardware (`-device isa-fdc,id=fdc -drive if=none,id=fl0,format=raw,file=f1.img
-device floppy,bus=fdc.0,unit=0,drive=fl0,drive-type=144`), with three 1.44 MB images made by `mkfs.fat -C f1.img
1440`, changed with the monitor's `change fl0 f2.img raw`. C:\SPAN holds BIG.BIN, 2,900,000 random bytes, A.TXT and
`Long name.txt`, copied in with mtools.

1. **Backing up.** `BACKUP C:\SPAN A:` asks `Insert backup diskette 01 in drive A:`, says `Diskette Number: 01` and
   `\SPAN\BIG.BIN`, then asks for diskette 02 when the first is full; with f2.img in, it lists A.TXT and `Long
   name.txt`. On the host, CONTROL.001 holds BIG.BIN's first part, not marked last, and CONTROL.002, marked as the last
   diskette, its second part and the other files; BACKUP.001 and BACKUP.002 put together give BIG.BIN.
2. **Restoring.** `DELTREE /Y C:\SPAN`, then `RESTORE A: C:\SPAN /S` with f2.img in says `Diskette out of sequence`
   and asks for diskette 01 again; with f1.img it lists `\SPAN\BIG.BIN` and asks for diskette 02, then lists the
   other two. BIG.BIN, copied out with mtools, is the same as the original.
3. **Adding.** `COPY C:\SPAN\BIG.BIN C:\SPAN\C.BIN`, then `BACKUP C:\SPAN A: /M /A` asks `Insert last backup
   diskette in drive A:` (f2.img) and puts C.BIN on it, on diskette 03 (f3.img) and on diskette 04 (f1.img), whose
   old backup files it erases after `Warning! The backup files in A:\ will be erased`. Only CONTROL.004 is marked as
   the last diskette, and C.BIN's three parts give the original.

## DISKCOPY and DISKCOMP

Add two 1.44M floppy drives as in tests/lemu/m11-hardware (`fl0` and `fl1`, `unit=0` and `unit=1`) with blank images
(`truncate -s 1474560`). Copy into C:\ with mtools DSKA0000.IMG and DSKA0010.IMG, DR-DOS DISKCOPY images of a 1.44M
and a 720K disk from Aaru's test images (`Media image formats/DRI DISKCOPY`, unpacked with `lzip -d`), and MINE.IMG,
made by `mkfs.fat -C -n MINE MINE.IMG 1440` with a HELLO.TXT in it.

1. **Image to diskette.** `DISKCOPY C:\MINE.IMG A:` asks `Insert TARGET diskette in drive A:`, shows `Copying 80
   tracks`, `18 sectors per track, 2 side(s)` and a new `Volume Serial Number is`, and asks `Copy another diskette
   (Y/N)?`.
2. **Diskette to diskette.** `DISKCOPY A: B: /V` asks for both diskettes at once and copies with another serial number;
   `TYPE B:\HELLO.TXT` shows `hello` and `VOL B:` the new number. `DISKCOMP A: B:` says `Compare OK`, the serial
   numbers left out. After `ECHO changed > B:\HELLO.TXT` it says `Compare error on` `side 1, track 0`.
3. **Images.** `DISKCOPY C:\DSKA0000.IMG C:\D0.IMG` writes a file that `cmp` finds identical to DSKA0000.IMG, and
   `DISKCOMP C:\DSKA0000.IMG C:\D0.IMG` says `Compare OK`. `DISKCOMP C:\DSKA0000.IMG C:\DSKA0010.IMG` says `Drive
   types or diskette types not compatible` and `Compare process ended`.
4. **A 720K disk.** With a blank 720K image in B: (`change fl1 f720.img raw`), `DISKCOPY C:\DSKA0010.IMG B: /V`,
   `DISKCOMP C:\DSKA0010.IMG B:` says `Compare OK`, and `DISKCOPY B: C:\O10.IMG` writes a file identical to
   DSKA0010.IMG, DR-DOS's footer included. With the 1.44M image in B: instead, DISKCOPY says `Formatting while copying`
   and, as QEMU cannot give a 1.44M image a 720K format, `Unrecoverable write error on drive B:` and `Copy process
   ended`; a program run after that, `DISKCOPY` again, starts as it should.
5. **One drive.** `DISKCOPY A: A:` asks for the source, reads it, then asks for the target (`change fl0` to a blank
   image); the copy differs from the source only in the serial number.

## EDLIN

T.TXT holds `first line`, `second line` and `third`, with CR LF line ends; S.TXT holds the commands `2`,
`SECOND line`, `#I`, `fourth`, `fifth`, a line of Ctrl+Z, `1,$Rline`, Ctrl+Z and `LINE` on one line, `1Sfif`,
`2,3,1M`, `1,1,#C`, `5D;L` and `E`, each ending with CR LF; both copied in with mtools.

1. **A script.** `EDLIN T.TXT < S.TXT` says `End of input file`, then lists the lines; `TYPE T.TXT` shows
   `SECOND LINE`, `third`, `first LINE`, `fourth` and `SECOND LINE`, and `TYPE T.BAK` the three lines as they were.
2. **Editing a line.** `EDLIN T.TXT`, then `1`: the line is shown as `       1:*SECOND LINE` and asked for again;
   F1 copies a character of it, F2 and a letter up to that letter, F4 and a letter skip to it, F3 the rest, F5 shows
   `@` and starts again with the line typed as the template; Enter alone, or Esc then Enter, leaves the line.
3. **Inserting.** `4I` asks for lines with `       4:*`, `       5:*`; `C:\PATH\t` is kept as typed; Ctrl+C ends
   insert mode without the line being typed, and so does a line starting with F6 (`^Z`).
4. **Searching and replacing.** `1?SLINE` shows each line with `LINE` and asks `O.K.?`: N goes on to the next, Y
   stops there. `1,5?RLINE`, F6, `row` shows each line as it would be and asks the same. `S` and `R` alone take the
   last strings again.
5. **The rest.** `?` lists the commands, `A` says `End of input file`, `P` shows the lines after the current one,
   Ctrl+C at the `*` prompt gives a new prompt, `Q` asks `Abort edit (Y/N)?`. `EDLIN T.BAK` says `Cannot edit .BAK
   file--rename file`, and `EDLIN` alone `File name must be specified`.

## EXE2BIN

Three files made on the host: C.EXE, an .EXE with CS:IP 0000:0100 whose code is `B4 4C CD 21` and `COMTEST`;
B.EXE, with CS:IP 0000:0000, code `B8 00 00 BB 10 00` and `BINTEST`, and two relocations, at offsets 4 and 1, listed
in that order; and N.EXE, which is not an .EXE.

1. **A .COM file.** `EXE2BIN C C.COM` says nothing; C.COM is the code without the first 100h bytes.
2. **Relocations.** `EXE2BIN B` asks `Fix-ups needed - base segment (hex):`; with `1234`, B.BIN begins
   `B8 34 12 BB 44 12`. `EXE2BIN /R /L=0x2000 b.exe B2.BIN` lists the two relocations and writes `B8 00 20 BB 10 20`.
3. **Errors.** `EXE2BIN N` says `File cannot be converted`, `EXE2BIN NOPE` `File not found`, and `EXE2BIN` alone
   `Required parameter missing` and the usage.

## SMARTDRV

Add a 1.44M floppy drive as in tests/lemu/m11-hardware, with an image made by `mkfs.fat -C fa.img 1440`.

1. **Status.** `SMARTDRV /S` shows the room (`1,011 elements of 4,096 bytes` with 512 MiB, 1/128 of the memory, as
   the serial log's `[block] 1011 disk buffers`), the hits and misses, the cache size and a table where A: and B:
   have read caching only and C: read and write caching, and says written data goes out after `2,000 ms` and before
   each program ends. `MEM /S` shows the same buffers.
2. **Changes.** `SMARTDRV 8192 /N C` says nothing; `SMARTDRV` then shows `8,388,608 bytes`, C: without write caching,
   and no writing at each program's end. `SMARTDRV C+ /F` turns both back on.
3. **Write-through.** `ECHO through > A:\WT.TXT`, then the monitor's `quit` at once: `mdir` of the image on the host
   lists WT.TXT. After `SMARTDRV A+ /N`, `ECHO behind > A:\WB.TXT` and `quit` at once, WB.TXT is not there.
4. **No caching and reset.** `SMARTDRV A- /R /V` shows A: and B: with no caching; `TYPE A:\WT.TXT` reads it from the
   diskette.
5. **Errors.** `SMARTDRV Q:` says `Invalid drive specification - Q:`, `SMARTDRV 10` `Invalid cache size`, `SMARTDRV
   /E:3000` `Invalid element size` and `SMARTDRV /Z` `Invalid switch`.

## RAMDRIVE.SYS

1. **Loading.** `DEVLOAD C:\DOS64\RAMDRIVE.SYS` says `RAMDRIVE: RAM disk D:, 64 KB, 512-byte sectors, 64 directory
   entries`; `DEVLOAD C:\DOS64\RAMDRIVE.SYS 1024 512 128 /E` makes E: and `... 65536` F:, the serial log naming
   them ram0 to ram2. `VOL D:` shows the label RAMDRIVE.
2. **Using.** `COPY C:\DOS64\RAMDRIVE.SYS F:\`, `FC /B` finds no differences, and `CHKDSK F:` shows 67,039,232
   bytes in 2,048-byte allocation units.
3. **CONFIG.SYS.** With `DEVICE=C:\DOS64\RAMDRIVE.SYS 2048 1024 128` in C:\CONFIG.SYS, the disk is D: at start, and
   `CHKDSK D:` shows 1,024-byte allocation units.
4. **Errors.** A size of 8, a sector size of 300, and `/Z`, an invalid switch, each show only DEVLOAD's `Unknown or
   incorrect parameter in command line`; `128 256 /Q` loads quietly.

## /? after every command

1. **Internal commands.** `IF /?` shows IF's usage, a sentence, its syntax and its conditions, without running HELP;
   `dir /?` in lower case shows DIR's, and `DIR /? | MORE` pages it. `CD /?` and `CHDIR /?` show the same text.
2. **Programs.** A batch file runs each program of \DOS64 with `/?`, its output going to a file of its own: each file
   holds the program's usage, and none has a line wider than 79 columns. FDISK /? lists its switches without starting
   its menus.

## HELP

1. **Contents.** `HELP` shows the contents: the menu bar, the title, the start-up and command-line topics, then
   generated lists of the internal commands, the programs, the drivers and the directives, and the status bar.
2. **Links.** Tab three times and Enter open BOOT, with `<BOOT> <Notes> <Examples>` at the top; Alt+B goes back,
   Alt+C to the contents, F1 to HELP's own topic, whose `<Notes>` page Tab, Tab and Enter open. Esc ends HELP.
3. **A topic.** `HELP DIR` opens DIR, its main page COMMAND.COM's `DIR /?` text. Search > Find with `write-behind`
   goes to SMARTDRV's topic and marks the word.
4. **As text.** `HELP LOADER.INI | MORE` writes LOADER.INI's pages as text: every loader setting. `HELP NOPE > NUL`
   sets ERRORLEVEL 1.
5. **The build's check.** Without apps/help/topics/TELNET.txt, mkhelp fails with `no help topic for: TELNET`.

## SETVER

1. **The version.** `C:\TESTS\DOSVER`, a 16-bit program the VDM runs, shows `DOS 5.00, true 5.00`, from INT 21h
   AH=30h and AX=3306h.
2. **A program's version.** `SETVER DOSVER.COM 3.30` says `Version table successfully updated`; `SETVER` lists
   `DOSVER.COM    3.30`; `C:\TESTS\DOSVER` shows `DOS 3.30, true 5.00` and leaves ERRORLEVEL 3.
3. **Taking it out.** `SETVER DOSVER.COM /DELETE /QUIET` says nothing, and DOSVER shows 5.00 again.
4. **Errors.** `SETVER X.EXE 1.5` says `Invalid version number, format must be 2.11 - 9.99`, `SETVER C:\X.EXE 5.0`
   `Invalid filename`, and `SETVER NOPE.EXE /D` `Specified entry was not found in the version table`.

## MIRROR

Boot with a 1.44 MB FAT12 diskette in A:, an exFAT disk as D: and a FAT32 one as E: (`mkfs.fat -C`, `mkfs.exfat`,
`mkfs.fat -F 32`).

1. **The images.** `MIRROR C: A: D: E:` says `Drive X:'s system area is saved` for each. `DIR /A A:` shows
   MIRROR.FIL and MIRORSAV.FIL, of 512 bytes; MIRROR.FIL holds the header, the two tables and the 33 sectors of the
   boot sector, FATs and root directory.
2. **The backup.** `MIRROR A:` again leaves MIRROR.BAK beside the new MIRROR.FIL; `MIRROR A: /1` leaves none.
3. **On the host.** With the VM stopped, each image's MIRORSAV.FIL names MIRROR.FIL's runs, whose header, ranges and
   data checksum are right: FAT12 and FAT16 save the system area, FAT32 the root's cluster with it, and exFAT its boot
   regions, its FAT, its root directory, its allocation bitmap and its up-case table.
4. **The partition tables.** `MIRROR /PARTN`, then Enter, writes A:\PARTNSAV.FIL with a record for each fixed disk.

## FORMAT's UNFORMAT information

Boot with a FAT12 diskette with files in A:, an exFAT disk as D: and a FAT32 one as E:, copies of their images kept.

1. **A diskette.** `FORMAT A: /V:NEW /AUTOTEST` says `Checking existing disk format.`, `Saving UNFORMAT
   information.` and `Verifying 1.44M`; `FORMAT A: /U /AUTOTEST` saves nothing and formats the tracks.
2. **Fixed disks.** `FORMAT E: /Q /V:F32 /AUTOTEST` and `FORMAT D: /Q /FS:EXFAT /V:EX /AUTOTEST` say `Saving UNFORMAT
   information.`; each new volume has MIRORSAV.FIL, its one cluster in use.
3. **On the host.** Each image's MIRORSAV.FIL names a MIRROR.FIL of the image's own format (`by 2`), whose saved range
   starts at sector 0 and holds the copy's sectors, but for the FAT and directory sectors that list MIRROR.FIL
   itself. Every other sector that differs between the copy and the formatted image is MIRROR.FIL's, or one of the old
   volume's FAT, bitmap and directory sectors that list it.

## UNFORMAT

With the disks FORMAT's scenario formatted:

1. **Checking.** `UNFORMAT A: /J` says the last image was saved by FORMAT, of a FAT12 volume, and how many of its
   sectors differ from the drive; it writes nothing.
2. **Putting back.** `UNFORMAT A: /L`, `UNFORMAT D:` and `UNFORMAT E:`, answered Y, say `Drive X: is put back`; /L
   lists README.MD, ROADMAP.MD and MIRROR.FIL. On the host, `fsck.fat -n` and `fsck.exfat -n` find the three volumes
   clean, E:'s DOCS tree is back, and the files are the same as in the copies.
3. **The prior image.** After `MIRROR A:` twice, `UNFORMAT A: /TEST` names the last and the prior image, takes P,
   and shows `Would write sectors 0 to 32.` without writing.
4. **Without MIRORSAV.FIL.** After `FORMAT A: /Q /AUTOTEST` of the diskette with DOCS and TOOLS, then
   `ATTRIB -R -H -S A:\MIRORSAV.FIL` and `DEL A:\MIRORSAV.FIL`, `UNFORMAT A:` says `Searching drive A: for an
   image...` and `An image was found.`; answered Y, `DIR /S /B A:\` shows DOCS, DOCS\SUB and TOOLS with their files,
   and `fsck.fat -n` finds the diskette clean.
5. **Partition tables.** After `MIRROR /PARTN`, `UNFORMAT /PARTN /L` lists disk 1's two partitions, types 06 and EF;
   `UNFORMAT /PARTN`, answered Y, writes them back.

## UNFORMAT without an image

1. **A diskette.** A FAT12 diskette with DOCS (TESTING.md, and SUB with README.md) and TOOLS (AGENTS.md), made with
   mtools, is formatted with `FORMAT A: /Q /AUTOTEST`. `UNFORMAT A: /U /L` lists `\SUBDIR.1\README.MD` and
   `\SUBDIR.2\AGENTS.MD`: DOCS's first cluster went to the new MIRORSAV.FIL, so its subdirectory SUB comes back on
   its own. Answered Y, `fsck.fat -n` finds the diskette clean.
2. **FAT32.** A volume DOS64's `FORMAT D: /Q /FS:FAT32` made, given X with Y under it, Z, and files copied from
   C:\DOS64, is formatted again the same way. `UNFORMAT D: /U`, answered Y, gives SUBDIR.1 (X, with Y) and SUBDIR.2
   (Z); `fsck.fat -n` finds it clean and the files are the same as C:\DOS64's.
3. **exFAT.** The same on a disk made with mkfs.exfat and formatted by `FORMAT D: /Q /FS:EXFAT /AUTOTEST`: after the
   second format, `UNFORMAT D: /U` finds 3 directories and 19 files (each directory's short names file with them),
   `FC /B D:\SUBDIR.1\Y\MIRROR.EXE C:\DOS64\MIRROR.EXE` finds no differences, and `fsck.exfat -n` finds it clean.
4. **Another layout.** A volume mkfs.fat made, formatted by DOS64's FORMAT, has its clusters elsewhere:
   `UNFORMAT D: /U` says `No directories were found`.

## UNDELETE

With the FAT12 diskette with DOCS (TESTING.md, SUB with README.md) and TOOLS (AGENTS.md) in A:, made with mtools:

1. **Settings.** `UNDELETE /STATUS` says protection is off; `UNDELETE /SA` says `Drive A: is protected by the Delete
   Sentry.` and writes C:\DOS64\UNDELETE.INI.
2. **The Sentry.** `DEL A:\DOCS\TESTING.MD`, then `DIR /A A:\SENTRY` shows CONTROL.FIL and D0000001.DEL of 14,879
   bytes. `UNDELETE A:\DOCS /LIST` says `Delete Sentry: 1 deleted file.` and lists TESTING.md; `UNDELETE
   A:\DOCS\*.MD /ALL` puts it back.
3. **The Tracker.** `UNDELETE /TA`, `DEL A:\TOOLS\AGENTS.MD`, then `UNDELETE A:\TOOLS /ALL` uses the Delete Tracker,
   says `Its data can be put back.` and puts AGENTS.md back.
4. **Directory entries.** `UNDELETE /UNLOAD`, `DEL A:\DOCS\SUB\README.MD`, then `UNDELETE A:\DOCS\SUB /DOS` shows
   `?EADME.MD`, which mtools gave no long name, and asks for its first character.
5. **On the host.** `fsck.fat -n` finds the diskette clean, and the three files are the same as before.
6. **MIRROR.** `MIRROR /TA` says `The Delete Tracker protects drive A:.`, `UNDELETE /STATUS` shows it, and `MIRROR /U`
   stops it.

## Firmware tables

`C:\TESTS\FWTABLES` reads the SMBIOS structure table, which walks to its end-of-table structure, and every ACPI
table, the root first, each adding up to zero but the FACS, with an FACP and a DSDT among them; it writes
`FWTABLES: all passed` to the serial port.

## SYSINFO

1. **The report.** `SYSINFO /R:C:\SI.TXT` says `The report is written in C:\SI.TXT.`; the file has a page for each
   of Summary, DOS64, Drives, Drivers and programs, Environment, Startup files, Processor and Processor features. On
   QEMU with KVM, Summary names the host's processor and `Yes (KVM)`, and Processor its microarchitecture and caches.
2. **The screens.** `SYSINFO` shows the list of pages on the left, in a double frame, and Summary on the right. Down
   six times shows Processor; Tab gives its window the double frame, and PgDn scrolls it to the caches, the
   addresses, the virtual machine and the extensions.
3. **SMBIOS.** In the report, Summary names `QEMU Standard PC (Q35 + ICH9, 2009)` and the EDK II firmware; Memory
   lists DIMM 0 of the VM's memory and the firmware's memory map; SMBIOS decodes QEMU's eleven structures, from BIOS
   Information to System Boot Information. Before stopping the VM, `SMARTDRV /C` writes the report out.
4. **Buses.** With `-device qemu-xhci,id=xhci -device usb-tablet,bus=xhci.0`, ACPI lists QEMU's XSDT, FACP, APIC,
   HPET, MCFG, WAET, BGRT, DSDT and FACS and the namespace's devices, as `\_SB.PCI0.SF8.COM1  PNP0501  Serial port`;
   PCI names `8086:2922` the ICH9 SATA controller with `BAR 5 Memory at 81042000, 4 KB` and no unused BAR; USB names
   `0627:0001` the QEMU Tablet on `xhci0:5`, at high speed.
5. **Devices.** With an NVMe disk (`-device nvme,serial=NV1234`), a CD (`ide-cd`), a USB disk (`usb-storage`) and
   `intel-hda` with `hda-duplex`, Storage gives hd0's model `QEMU HARDDISK`, its SMART attributes and `No attribute
   is failing`; cd0 as an ATAPI CD/DVD; nvme0n1's model `QEMU NVMe Ctrl`, serial `NV1234` and its health log; and
   usb0's INQUIRY. After `DEVLOAD C:\DOS64\HDA.SYS`, Sound shows `Intel HD Audio` at 48000 Hz; after `DEVLOAD
   C:\DOS64\VIRTIO.SYS`, Network shows eth0 at `10.0.2.15, mask 255.255.255.0, from DHCP`. Ports shows COM1, COM2
   and LPT1; Keyboard and mouse, the lock keys and the PS/2 devices.
6. **Processor benchmark.** End in the list shows it after about four seconds: prime sieves and CRC-32 a second,
   MFLOPS, read, write and copy bandwidth as bars, and the latency from 4 KB to 64 MB, a few nanoseconds in the first
   cache and many more past the last.
7. **Disk benchmark.** With an NVMe disk, the last page gives hd0's and nvme0n1's sequential reads (about 100 and 175
   MB/s on KVM), random reads, access times and cached reads, then `C: file write` at tens of MB/s; `DIR
   C:\SYSINFO.TMP` then finds no file, and `CHKDSK C:` finds the volume as it was.
8. **Keys.** F1 shows the PCI and USB databases' versions, F5 collects the page again, Ctrl+S saves the report, and
   Esc ends SYSINFO and gives back the screen as it was.

## POWER

1. **The state.** `POWER` shows `Setting:   ADV:REG`, the processor idle most of the time since start-up, `AC line:
   no AC adapter tells` and `Batteries: none`, as QEMU has neither.
2. **Polling.** `C:\TESTS\POLLTEST` writes `POLLTEST: all passed` to the serial port: polling the keyboard for two
   seconds leaves the processor idle more than half the time with ADV:MAX, and busy with STD.
3. **The setting.** `POWER ADV:MAX` shows `Setting:   ADV:MAX` and the times a polling program was halted;
   `POWER NOPE` says `Invalid parameter - NOPE`.

## PRINT

With `-parallel file:lpt.txt`, LPT1 writes into lpt.txt on the host.

1. **Printing.** `DIR C:\DOS64 > C:\A.TXT` and `MEM > C:\B.TXT`, then `PRINT /D:LPT1 C:\A.TXT C:\B.TXT` says
   `Resident part of PRINT installed, printing on LPT1.` and lists A.TXT being printed and B.TXT in the queue; a few
   seconds later `PRINT` says `The PRINT queue is empty.`, and lpt.txt starts with A.TXT then B.TXT, byte for byte.
2. **Canceling.** `PRINT C:\DOS64\SYSINFO.IDS`, then `PRINT /T` says `All files canceled by operator.`; lpt.txt
   ends with `C:\DOS64\SYSINFO.IDS canceled by operator`, a line end and a form feed.
3. **Again.** A second `PRINT /D:LPT2 X.TXT` says that /D is ignored, and prints on LPT1.

## DEFRAG

With a blank 1.44 MB diskette in A: (`mkfs.fat -C fl.img 1440`) holding MK.BAT, which appends `DIR C:\DOS64`'s
output in turns to A.TXT, B.TXT, C.TXT and H.TXT, then to SUB\D.TXT and A.TXT, hides H.TXT and deletes B.TXT; and a
second disk with an exFAT partition as D: (`-device ide-hd,bus=ide.2`), MK.BAT run there too.

1. **The recommendation.** `DEFRAG A:` shows the map with H.TXT's pieces as X, unmovable, and the gaps B.TXT left, and
   recommends Full Optimization with the share of the data in files not in pieces.
2. **Optimizing.** Optimize shows r and W in the blocks being read and written, the cluster, the gauge and the elapsed
   time, and ends with `Drive A: is optimized.`; the data is packed, A.TXT and C.TXT whole after H.TXT's pieces.
3. **At once.** `DEFRAG A: /FF /SN- /V` optimizes without asking and prints `Drive A: is optimized.`; `ECHO %?` gives
   0. On the host, `fsck.fat -n` finds nothing, every file is X.TXT repeated as many times as MK.BAT appended it,
   and `mdir` lists SUB first, then X.TXT, MK.BAT, H.TXT, C.TXT and A.TXT.
4. **Stopping.** `DEFRAG A: /H`, Optimize, then Esc asks whether to stop; Stop says it was stopped before it finished,
   and on the host the diskette is clean, every file whole.
5. **exFAT and the tools.** `DEFRAG` asks for a drive; on D: Information gives the Disk Statistics, the Fragmentation
   Report (the directories as a tree, each file's share in one piece, its pieces and clusters) and the Walk Map, whose
   Enter lists the files in a block. Options set Full, File Reorder, sorting by extension, read after write and
   clearing unused space; Alt+B optimizes. On the host `fsck.exfat -n` finds D: clean and the files intact.
6. **The boot drive.** `DEFRAG C: /U` locks C: while COMMAND.COM runs from it, optimizes and gives 0; `fsck.fat -n`
   finds C: clean.

## SETUP

The DVD (`dos64-dvd.iso`, first in the boot order), started with `Start installation`, with a blank 1 GiB disk as disk
1, and a 512 MiB MBR disk as disk 2 with a 200 MiB FAT16 partition (type 06h) holding KEEP.TXT and free space after it.

1. **The screens.** `SETUP` shows the welcome, then the disks, where the one it runs from is marked, then where DOS64
   goes on the chosen disk: erasing it, its free space, or its partitions with their drive letters, the EFI System
   partition greyed. The settings list the partition table, the file system, the size, the components with the room
   they take, and the boot entry; Components toggles the demos, the SDK and the test programs.
2. **Erasing a disk.** On disk 1, with the test programs, Y installs it in under a minute. On the host, `sfdisk -d`
   shows a GPT with a FAT32 basic data partition at 1 MiB and an 8 MiB EFI System partition after it; `fsck.fat -n`
   finds both clean, and every file of `stage-live` that the components hold is the same on the disk.
3. **Starting it.** Without the DVD, the firmware starts DOS64 from disk 1; `SYS /LIST` shows Boot#### DOS64 first, on
   GPT #2 BOOTX64.EFI.
4. **Free space.** `SETUP /DISK:2 /FREE /FS:EXFAT /WITHOUT:SDK /Y` adds an EFI System partition and an exFAT one after
   it; `fsck.exfat -n` finds it clean and its files are the source's.
5. **Keeping files.** `SETUP E: /KEEP /M /Y` on the FAT16 partition writes DOS64's files over it and leaves KEEP.TXT;
   the partition keeps its type, 06h. With the SDK on a drive too small for it, `SETUP F: /KEEP /Y` says how many MB
   more it needs and writes nothing.
6. **Restarting.** Formatting partition 1 through the screens makes it FAT32 (0Ch); the last screen offers only
   ENTER=Restart, which starts DOS64 again.
7. **exFAT without an EFI System partition.** On a disk with one FAT16 partition, `SETUP /DISK:1 /PART:1 /FS:EXFAT /M
   /Y` gives the partition's first 8 MiB to a new EFI System partition (EFh) and makes the rest exFAT (07h); both are
   clean, and DOS64 starts from it alone. On a disk whose four primary slots are taken, the screens grey exFAT for its
   partitions and its free space with "no room in the partition table".

## REXX

A disk made by `tests/lemu/vms/make-disk.sh`, every package installed, with TEST.REX, HALT.REX, BAD.REX, RXU.REX,
HELLO.BAT, DOUBLE.BAT, PLAIN.BAT, ENV.BAT and TESTDUMP.BAT copied to its root with mtools. TEST.REX:

```rexx
/* DOS64's REXX test */
parse version v; say 'Hello from' v 'on' address()
parse arg first rest
say 'Arguments:' first '/' rest
say '2**100 =' 2**100 ', 22/7 =' 22/7
numeric digits 30
say 'sqrt-ish:' 2/3
call lineout 'C:\REXXTEST.TXT', 'first line'
call lineout 'C:\REXXTEST.TXT', 'second line'
call lineout 'C:\REXXTEST.TXT'
say 'Size:' stream('C:\REXXTEST.TXT', 'c', 'query size')
do while lines('C:\REXXTEST.TXT') > 0
  say 'Read:' linein('C:\REXXTEST.TXT')
end
call stream 'C:\REXXTEST.TXT', 'c', 'close'
'VER'
say 'RC of VER:' rc
address command 'ECHO through ADDRESS COMMAND'
address system 'DIR /B C:\DOS64\R*.EXE' with output stem out.
say 'Captured' out.0 'lines; first:' out.1
say 'Directory:' directory()
say 'Done'
```

HALT.REX is `signal on halt`, a loop of 100 that SAYs `tick` and its number and calls `sleep 1`, then `say 'not
halted'`, and a `halt:` label that SAYs `HALT trapped at line` and SIGL. BAD.REX holds `say (`.

1. **A script.** `REXX TEST.REX a b` says `Hello from REXX-Regina_3.9.6 5.00 29 Apr 2024 on SYSTEM`, the arguments
   `a / b`, `1.26765061E+30` and `3.14285714`, thirty digits of 2/3, `Size: 25` and the two lines read back; VER's line
   and `RC of VER: 0`, `through ADDRESS COMMAND`, `Captured 3 lines; first: REPLACE.EXE`, `Directory: C:\` and
   `Done`.
2. **Ctrl-C.** `REXX HALT.REX`, then Ctrl-C after a few ticks: `^C` shows on a line of its own and the script says
   `HALT trapped at line 4`, never `not halted`.
3. **Errors.** `REXX BAD` finds BAD.REX and says `Error 64 running "C:\BAD.REX": [Syntax error while parsing]` and
   `Error 64.1`; `ECHO %?` gives 192, Regina's -64.
4. **PC-DOS's utilities.** RXU.REX calls each of them: `RXCLS` clears the screen; `RXDOSVER()` gives `7.10`,
   `RXGETDRV()` `C:`; `RXMKDIR`, `RXCHDIR`, `RXCREATE`, `RXDELETE` and `RXRMDIR` give 0, `RXCREATE` with `NEW` on a file
   that is there 80, a second `RXDELETE` 2 and `RXCHDIR('Z:\BAD')` 3; `RXGETDIR()` gives `\RXT` in it; `RXISDIR` 0 for
   a file, 1 for a directory and nothing for a name that is not there; `RXFINFO('*.TXT')` the file, its size, date,
   time and `-A---`; `RXDINFO('C:')` the drive, its free and total bytes and its label; `RXCHDRV('Q:')` 15;
   `RXQSYS('CPU')` `80686`. `RXCLS 30, 12, 10, 14, 69` paints a blue box, `RXWRSCR('Yellow on blue', 30)` writes in
   it and returns 0, and `RXWRSCR('Hello World', 30)` at row 24, column 75 writes `Hello` and returns 6;
   `RXGETKEY('NOECHO')` gives the key without showing it.
5. **Programs in .BAT files.** HELLO.BAT (`/*` comment, `parse source src`, `say "Source:" src`, `parse arg a`,
   `say "Args:" a "Twice:" DOUBLE(21)`, `exit 3`), DOUBLE.BAT (`/*` comment, its PARSE SOURCE said, `return arg(1) *
   2`) and PLAIN.BAT (`@ECHO OFF`, `ECHO plain batch`, `CALL HELLO x y`, `ECHO back, errorlevel %?`). `HELLO a b`
   says `Source: DOS COMMAND C:\HELLO.BAT`, `In DOUBLE: DOS FUNCTION C:\DOUBLE.BAT` and `Args: a b Twice: 42`, and
   `ECHO %?` gives 3; `PLAIN` says `plain batch`, HELLO's lines with `x y`, then `back, errorlevel 3`; `REXX HELLO`
   finds HELLO.BAT.
6. **DOSENVIRONMENT.** ENV.BAT sets `REXXVAR` to `hello from REXX` and `GONE` to nothing with `VALUE(...,
   'DOSENVIRONMENT')`, reads REXXVAR back and runs `ECHO In the script: %REXXVAR%`. After `SET GONE=still here`,
   `ENV` says `Read back: hello from REXX` and `In the script: hello from REXX`; then at the prompt
   `ECHO After: %REXXVAR% [%GONE%]` says `After: hello from REXX []`.
7. **REXXDUMP.** TESTDUMP.BAT, the PC-DOS 7 reference's example (`one = 1`, `two = 2`, `sum = one + two`, then
   `"REXXDUMP"` between two SAYs) with `list.5 = "Hi"` and `list.x = "there"` added: `TESTDUMP` shows
   `Source info: DOS COMMAND C:\TESTDUMP.BAT`, then `LIST.5="Hi"`, `LIST.X="there"`, `ONE="1"`, `SUM="3"` and
   `TWO="2"` between the SAYs; `TESTDUMP > DUMP.TXT` puts the same in the file.
8. **The usage.** `REXX /?` and `REXX -h` show the usage and leave `%?` 0; `REXX -v` says
   `REXX-Regina_3.9.6 5.00 29 Apr 2024 (64 bit)`.

## Raw floppy IOCTLs

The live USB image with a 1.44M FAT12 image in drive A: (`-drive if=none,id=f0,format=raw,file=fd.img -device
isa-fdc -device floppy,drive=f0,unit=0`). `C:\TESTS\RAWFD` reads the boot sector by its ID and finds it the same as
sector 0; a sector numbered 81h is an error; formatting needs the lock; with it, track 79 head 1 is formatted with its
own IDs and fill (QEMU writes zeros), sector 5 written by its ID reads back; the disk reads again once unlocked; and
the hard disk answers DOS64_E_NOT_SUPPORTED. AUX says `RAWFD.EXE: all passed`.

## XDF

The live USB image with a 1.44M FAT12 image in drive A:, as for the raw floppy IOCTLs, and an XDF disk image,
`mf2hd.xdf` of Aaru's test images, as an AHCI disk.

1. **Switching.** `XDF /U` says `Cannot unload; XDF not previously loaded.` and leaves `%?` 1; `XDF` says
   `XDF support loaded.`, a second `XDF` `XDF already loaded -- to unload, type "XDF /U"` and 1; `XDF /U` says
   `XDF unloaded.`. The kernel log says `XDF on` and `XDF off`.
2. **Standard disks.** With XDF on, `DIR A:` lists HI.TXT: a disk that is not XDF is read as before.
3. **XDF's volume.** The XDF image's drive is FAT12 with 23 sectors a track: `DIR` lists its files, `DISK 4`.
4. **XDFCOPY.** With MF2HD.XDF, the XDF image, and STD.IMG, a 1.44M one, on C:, and a 1.44M image on a USB drive,
   D:: `XDFCOPY C:\MF2HD.XDF C:\OUT.XDF` says `XDF 1.86M 3.5" diskette copied.` and OUT.XDF is the same as
   MF2HD.XDF on the host; `XDFCOPY C:\STD.IMG C:\X.XDF` says `C:\STD.IMG is not a correct diskette image file.`;
   `XDFCOPY A: C:\X.XDF /Y` says `The diskette in drive A: is not an XDF diskette.` and leaves `%?` 1; `XDFCOPY D:
   C:\X.XDF /Y` says `Drive D: is not a floppy controller drive, which XDF diskettes need.`; `XDFCOPY C:\MF2HD.XDF
   A: /Y` formats cylinder 0 and then fails on QEMU's controller with XDFCOPY's write error.
5. **Real hardware.** QEMU's controller finds sectors by their place in a linear image, not by their ID fields, so an
   XDF disk is tried on a machine with a floppy controller: with `XDF`, `DIR A:` lists an XDF disk's files, a file
   copied to it and back is the same, and SCANDISK finds the disk clean; with `XDF /U`, the drive cannot read it.
   `XDFCOPY A: C:\DISK.XDF` makes an image of an XDF disk, `XDFCOPY C:\DISK.XDF A:` writes it to a blank disk,
   which then reads the same with `XDF`, and `XDFCOPY A: A:` copies one with a disk change. In a 2.88M drive, an
   image of 3,768,320 bytes with XDF's 3.68M boot sector is written to an extra-high density disk the same way,
   `XDFCOPY` says `XDF 3.68M 3.5" diskette copied.`, and the disk reads with `XDF`; in a 1.44M drive XDFCOPY says
   `Drive A: cannot write XDF 3.68M 3.5" diskettes.`

## MAXVIEW

MAXVIEW is driven with the keyboard, and with the mouse where a step says so; each step's screen is compared with
what it describes.

1. **Starting.** `MAXVIEW /?` shows its usage; `HELP MAXVIEW` its topic. `MAXVIEW` shows the menu bar (File, Options,
   View, Help, MAXVIEW), the top window split into C:'s tree and C:\ itself, and the bottom window with the drives, in
   the Color scheme: blue on grey between the windows, cyan and grey scroll bars.
2. **Running.** `COPY C:\DEV\SAMPLES\HELLO\HELLO.EXE "C:\Hello World.exe"` first. The arrows move the frame to `Hello
   World.exe`; Enter shows Open Application, `a b` and Enter run it on a cleared screen, `argv[1] = "a"`, and a key
   comes back. Options' Enter DOS commands gives COMMAND.COM's prompt, and `EXIT` comes back.
3. **Files.** A NOTE.TXT in C:\: File's Show contents shows its text, Ctrl+T in hexadecimal; Copy to C:\DEMOS asks
   first and DIR C:\DEMOS then lists it with its time; Delete asks first and it is gone; File's Undelete runs
   UNDELETE, which puts it back as ?OTE.TXT with its first letter typed. Find with `HELLO*.*` lists
   C:\DEV\SAMPLES\HELLO\HELLO.EXE, and Go To shows it selected. Format diskette on the hard disk says it formats only
   diskettes. With the mouse, NOTE.TXT dragged onto DEMOS asks to copy it there.
4. **Applications.** With HELLO.EXE selected, Options' Configure application, `HLO` in the first Documents field,
   Takes parameters off, the Games icons (Up in the Icon type window), Install: HELLO.EXE and any *.HLO show the
   Games icons, and opening an .HLO runs `C:\HELLO.EXE` with its name at once.
5. **Colours and settings.** Options' Color schemes previews each set as Up and Down choose it; Pastel and OK color
   the desktop green, yellow and cyan. View's Show as text, then Save preferences, then File's Exit to DOS:
   \DOS64\MAXVIEW.INI has `CurrentColor=4` and `View=1`, and MAXVIEW starts again in Pastel and as text.
6. **Accessories.** MAXVIEW's Calculator, `12*3=` and `M+` typed: 36, with an m. A click in a window sends it behind,
   showing only between the windows; Tab from the bottom window brings it back with 36; Alt+F4 closes it; dragged by
   its title bar with the mouse, it moves. The Clock shows the time and date; Right twice and Up add a minute to the
   system's time, which TIME then shows; Enter gives A and 12 : 00 am, and Space shows the alarm's note.
7. **Help.** F1 drops down the Help menu; each of its topics lists keys; F1 in any dialog shows its help. F10 drops
   down the MAXVIEW menu, and Information shows MAXVIEW's box with DOS64's version.
8. **Passwords.** With the PASSWORD scenario's disk attached, from its FAT16 drive's `\T`: selecting R.TXT and File's
   Show contents shows the Password Protected File dialog, R.TXT in its frame; `bad` adds `Wrong Password`, `fpw`
   shows the file. File's Password on PLAIN.TXT shows Assign / Remove File Password, `Name: PLAIN.TXT`, the field and
   the Protection group; `abc`, Delete/Write/Read and Assign make `PASSWORD` at the prompt show `rwd` for it. Options'
   Global password with `dpw` lets `TYPE \P\Q.TXT` read it until `PASSWORD /NG`. From the drive's root, opening P
   shows the Password Protected Folder dialog, and `dpw` lists Q.TXT.
9. **Running protected programs.** `C:\TESTS\HWTEST.EXE`, copied to the FAT16 drive as `\T\HW.EXE` and `\X\HW2.EXE`,
   `PASSWORD \T\HW.EXE /R:HPW` and `PASSWORD \X /P:XPW`: at the prompt `\T\HW.EXE` and `\T\HW.EXE;BAD` say `Invalid
   password`, `\T\HW.EXE;HPW` and `\X;XPW\HW2.EXE` run it, and `\X\HW2.EXE` says `Invalid password`. In MAXVIEW, opening
   HW.EXE asks for its password, then for its parameters, and runs it; opening X asks for its password, and HW2.EXE
   then runs, and Enter DOS commands from there gives the prompt in X.

## DOSKEY

1. **Macros.** `DOSKEY LL=DIR /W $*` and `DOSKEY BACK=CD ..$TCD`; `DOSKEY /M` lists `BACK=CD ..$TCD` and
   `LL=DIR /W $*`, and `ALIAS` the same as `BACK=CD ..^CD` and `LL=DIR /W %$`.
2. **Running them.** In C:\DOS64, `BACK` goes to C:\ and shows `C:\`; `LL C:\DEV\SAMPLES` lists C:\DEV\SAMPLES across.
3. **Removing.** `DOSKEY LL=`: `DOSKEY /M` lists only BACK, and `LL` is an unknown command.
4. **The history.** `DOSKEY /H` lists the lines typed, oldest first, as `HISTORY` does.
5. **The rest.** `DOSKEY /OVERSTRIKE`: a new line's typed text replaces what is under the cursor; `DOSKEY /INSERT`
   inserts again. `DOSKEY /REINSTALL /BUFSIZE=1024` says nothing; `DOSKEY /X` says `Invalid parameter "/X"` and
   `DOSKEY =X` `Invalid macro definition`. `DOSKEY /?` and `HELP DOSKEY` show its usage and topic.

## SCHEDULER

`SCHEDULER.INI` in C:\DOS64, written on the host for a minute or two ahead, as `[Event]`, `Date=yyyy-mm-dd`,
`Time=hh:mm`, `Frequency=Daily`, `Command=ECHO Ran at %_TIME > C:\SCHED.TXT`; the guest's clock is the host's.

1. **Loading.** `SCHEDULER /LOAD` says `SCHEDULER is resident, with 1 event scheduled.`; a second `SCHEDULER /LOAD` says
   it is already resident.
2. **Over a graphics program.** `MAXVIEW`; at the event's minute a box shows the command and counts down from 15
   seconds; at 0, or with Enter, the command runs, and MAXVIEW's screen comes back as it was and answers its keys.
   `TYPE C:\SCHED.TXT` shows `Ran at` and the time.
3. **Leaving one out.** With a One Time Only event a minute ahead and the prompt waiting, Esc in the box: the screen
   comes back and the event's file is not made.
4. **Unloading.** `SCHEDULER /U` says `SCHEDULER unloaded.`, and again `SCHEDULER is not resident.`
5. **The calendar.** With `SCHEDULER /LOAD` resident, `SCHEDULER`: the month shows a diamond on each day the events of
   SCHEDULER.INI occur, and the selected day is today. PgDn, Ctrl+Right and Home move a month, a year and back to today.
   `A` opens the Schedule or Edit an Event window on the selected day; a time of `25:00` gives an error and keeps it
   open; a time a few minutes ahead and `ECHO Ran at %_TIME > C:\SCHED.TXT` with OK list the event, and the day gets
   its diamond. `X` and OK in the Close window write SCHEDULER.INI (`TYPE` shows the new `[Event]`), and at its minute
   the resident part warns and runs it.
6. **Changing events.** `SCHEDULER`, `O` and All in Options list every event; Tab, an event and Enter open it in the
   window, Daily and OK change it (every day from its date gets the diamond), and Del deletes the event selected.
   `SCHEDULER BACKUP C:\WORK A: /S` and Ins: the window's command is `BACKUP C:\WORK A: /S`; Browse, `[DOS64]` and a
   program put its full path there. Esc, then `X`, clearing the check box and OK leave SCHEDULER.INI as it was.

## ACCESS

The `shell` VM with `AUDIO=pcspk`, so that LEMU's sound tool hears the aids' sirens and beeps.

1. **The keys alone.** Before ACCESS has run: Shift five times sounds a siren of about 300 ms, and Shift then 8
   types `*`; Shift with X held together types `X` and turns StickyKeys off again (another siren). Num Lock held 5
   seconds sounds a siren, and Caps Lock then beeps for 60 ms. The note and the arrow show in the top left corner for
   about a second (LEMU's `frames` keeps them).
2. **The menus.** `ACCESS` opens with the Adjust menu. StickyKeys: Left on its first line and Enter; File's
   Install/Run and Yes: `The access aids now have these settings.`, and Shift then 8 types `*`.
3. **The dialogs.** Keyboard Response: an acceptance delay and a debounce time both set, and Enter, says that
   SlowKeys and BounceKeys cannot both be on; F1 explains the dialog. ShowSounds: Screen flash on turns the visual
   note off.
4. **Saving.** File's Save Settings and Yes writes `C:\DOS64\ACCESS.INI` (`TYPE` shows each aid's section, the
   acceptance delay and the debounce time at 0). With the flash chosen and installed, a siren swaps the screen's
   colours for a moment.
5. **Start-up.** `ACCESS /A` counts 20 seconds: Esc says the aids are left as they are; with no key, the settings
   saved are installed. `ACCESS /X` installs them at once.
6. **MouseKeys and SerialKeys.** In EDIT, left Alt, left Shift and Num Lock together sound a siren; keypad 7 held
   two seconds moves the pointer to the menu bar, and keypad 5 opens the menu under it. With SerialKeys on COM2
   (set in ACCESS), `echo Hi` and a carriage return sent to COM2 type and run the command.

## PASSWORD

Two disks are needed besides DOS64's. `pw.img`, 200 MiB, has a FAT16 partition of 32 MiB at sector 2048 and a FAT32
one after it, each with `\T\R.TXT`, `W.TXT`, `D.TXT`, `PLAIN.TXT` and `\P\Q.TXT`, made with sfdisk, mformat and mcopy.
`drdos.img` is a copy of a hard disk DR DOS 6 was installed on, where its PASSWORD protected `C:\T\R.TXT /R:FPW`,
`W.TXT /W:FPW`, `D.TXT /D:FPW` and `C:\PP /P:DIR`. They are attached with `-drive
if=none,id=pw,format=raw,file=pw.img -device ide-hd,drive=pw,bus=ahci.1` and the same for `drdos.img` on `ahci.2`, as
extra arguments of `run-vm.sh disk`; DR DOS's disk is D:, the FAT16 partition E: and the FAT32 one F: (or the letters
the boot shows).

1. **Setting.** `PASSWORD E:\T\R.TXT /R:FPW`, `PASSWORD E:\T\W.TXT /W:FPW`, `PASSWORD E:\T\D.TXT /D:FPW` and `PASSWORD
   E:\P /P:DPW` show `rwd  E:\T\R.TXT`, `-wd  E:\T\W.TXT`, `--d  E:\T\D.TXT` and `rwd  E:\P`; the same on F:.
   `PASSWORD E:\T` lists the four files, `---` for PLAIN.TXT.
2. **What they protect.** `TYPE E:\T\R.TXT` says `Invalid password "E:\T\R.TXT"`; `TYPE E:\T\R.TXT;FPW` shows it.
   `ECHO x>>E:\T\W.TXT` is refused and `TYPE E:\T\W.TXT` works; `DEL E:\T\D.TXT`, `REN E:\T\D.TXT X.TXT` and
   `ATTRIB +R E:\T\D.TXT` are refused. `TYPE E:\P\Q.TXT` and `CD E:\P` are refused; `TYPE E:\P;DPW\Q.TXT` and `DIR
   E:\P;DPW` work, and after `CD E:\P;DPW`, `E:` and `TYPE Q.TXT` work without it. On F:, `DIR /A F:\T` does not show
   DOS64.PWD.
3. **Asking.** `PASSWORD E:\T\W.TXT /N` asks `E:\T\W.TXT ...file password?`, showing a star for each character: a
   wrong one says `<invalid password>`, FPW removes it, `---  E:\T\W.TXT`. `PASSWORD E:\T\W.TXT /W:*` asks twice,
   `Please enter required password:` and `Verify password:`.
4. **Levels and errors.** `PASSWORD E:\T\D.TXT;FPW /R` shows `rwd`; `PASSWORD E:\T\PLAIN.TXT /R` says `...protection
   level not changed: file has no password`; `PASSWORD E:\T\R.TXT /N /R:X` says `Invalid attempt to both set file
   protection level (with /R option)` and `and remove it with /N option.`; `/R:A.B` says `Invalid character '.' in
   password`; `PASSWORD E:\T\NONE.TXT /D:X` says `...file not found`.
5. **The global password.** `PASSWORD /G:FPW`, then `TYPE E:\T\R.TXT` works and `TYPE E:\P\Q.TXT` does not;
   `PASSWORD /NG` closes R.TXT again.
6. **Lists and /S.** `ECHO E:\T\*.TXT>C:\L.FL`, then `PASSWORD @C:\L.FL` lists E:\T's files; `PASSWORD E:\ /S` lists
   every file of E: but those in E:\P.
7. **Read from DR DOS 6.** `D:`, `CD \T`, `PASSWORD` shows DR DOS's levels, `rwd  D:R.TXT`, `-wd  D:W.TXT` and `--d
   D:D.TXT`; `TYPE R.TXT;FPW` shows it, and `DIR \PP;DIR` lists C:\PP's files.
8. **Read by DR DOS 6.** `MD D:\X`, `ECHO alpha>D:\X\A.TXT` and the same for B.TXT and C.TXT, `MD D:\X\D`, `ECHO in
   d>D:\X\D\IN.TXT`; `PASSWORD D:\X\A.TXT /R:ALPHA`, `D:\X\B.TXT /W:BETA`, `D:\X\C.TXT /D:GAMMA`, `D:\X\D /P:DELTA`;
   `REBOOT /P`. Booted from `drdos.img` with `qemu-system-i386 -machine pc -m 16`, in C:\X: DR DOS's `PASSWORD`
   shows `rwd`, `-wd` and `--d`; `TYPE A.TXT` says `Invalid Password` and `TYPE A.TXT;ALPHA` shows it; `ECHO x>>B.TXT`
   is refused and `TYPE B.TXT` works; `DEL C.TXT` says `File not erased: C.TXT - Invalid Password`; `TYPE D\IN.TXT`
   is refused and `TYPE D;DELTA\IN.TXT` shows it.

## LOCK

1. **Refusals.** `LOCK` says `A password must be given to lock the computer, as system security is not on.`; `LOCK
   ABCDEFGHIJKLM` and `LOCK TWO WORDS` say `Invalid password: it is one word of 12 characters at most.`
2. **Locked.** `LOCK Secret1` shows LOCK.TXT: the blue DOS64 box, `This computer is locked.`, the Password box with
   its field in reverse colours, and the cyan line at the bottom.
3. **Nothing else gets in.** Ctrl+C, Ctrl+Break and Ctrl+Alt+Del change nothing: the screen stays, and the computer does
   not restart.
4. **A wrong password.** Typing `wrong` and Enter shows LOCK.ERR's red box, `The password is not right.`, until Enter;
   then LOCK.TXT again with an empty field. Backspace takes the last star back.
5. **Unlocking.** `SECRET1` and Enter clears the screen and gives the prompt back; Ctrl+Alt+Del restarts the computer
   again.
6. **DR-DOS's screens.** With a copy of a disk DR DOS 6 was installed on as D: (see PASSWORD), `COPY
   C:\DOS64\LOCK.EXE D:\DRDOS\LOCKX.EXE` and `D:\DRDOS\LOCKX XYZ` show DR DOS's LOCK.TXT, red, with the field in
   reverse colours after `Password:`; a wrong password shows its LOCK.ERR, `Failed to Unlock - Try Again`, and XYZ
   unlocks it.

## LOGIN

A copy of the disk of the PASSWORD scenario that DR DOS 6 was installed on, with security turned on by its SETUP, the
Master Key MASTERKEY1 and the User Key USERKEY, is attached as D:
(`-drive if=none,id=dr,format=raw,file=secure.img -device ide-hd,drive=dr,bus=ahci.1`). A disk made by
`tests/lemu/vms/make-disk.sh`, started with `DISK_IMAGE`, gets `INSTALL=C:\DOS64\LOGIN.EXE C:\DOS64` at the end of its
CONFIG.SYS, with mtools, and a small program of the SDK's that calls `dos64_security_set()`, as CONFIGURE will.

1. **Another disk secured.** At start-up LOGIN shows LOGIN.TXT: the blue DOS64 box, `System security`, the Key box.
   `userkey` shows LOGIN.ERR's red box, `The key is not right.`, until Enter: DOS64 did not start from D:, and only its
   Master Key opens it. `masterkey1` gives the prompt, and `DIR /B D:\DRDOS\USER.*` lists USER.INF and USER.SYS.
2. **Without the key.** Started again, with LOGIN taken out of CONFIG.SYS, `DIR D:\` finds nothing: D: is closed.
3. **The prompt.** `LOGIN` says `Security path is C:\DOS64`; `LOGIN C:\` makes it `C:\`; `LOGIN C:\NOTHERE` says
   `Invalid path - C:\NOTHERE`.
4. **DOS64's own disk.** The program turns security on with the Master Key MASTER1 and the User Key USER1: the MBR's
   first partition becomes type C6h and holds the key, and C:\DOS64\USER.SYS is made. Started again, LOGIN asks, and
   `USER1` gives the prompt; so does `MASTER1`. With MASTER1 the program turns it off: the type is 06h again.
5. **Nothing else gets in.** While LOGIN waits, Ctrl+C, Ctrl+Break and Ctrl+Alt+Del change nothing.
6. **LOCK takes the keys.** With security on, `LOCK` alone locks the computer and `user1`, or `MASTER1`, unlocks
   it; `LOCK ABC` refuses `user1` with LOCK.ERR, and only ABC unlocks it. With security off, `LOCK` alone says a
   password must be given.

## FILELINK

DOS64's COM2 is joined to DR DOS 6's COM1 through a relay on the host that copies the bytes both ways (and can log
them): two TCP listeners, 5101 and 5102, with TCP_NODELAY on. DOS64 starts with `COM2=tcp:127.0.0.1:5101,nodelay=on
tests/lemu/vms/run-vm.sh disk`. DR DOS 6 is the installed disk of the PASSWORD scenario, in a stock QEMU `-machine pc
-m 16 -icount shift=9,sleep=on -serial tcp:127.0.0.1:5102,nodelay=on`: without `-icount` its FILELINK's delays,
calibrated in loops, are far too short, and without `nodelay` the 40 ms of TCP's delayed ACKs make it time out. DR's
FILELINK finds its port's IRQ by writing the MSR, which raises no interrupt on QEMU's UART, so each run of it is
stopped where it gives up (`debug-run` at CS:338Fh) and sent on as if IRQ 4 had answered (CS:338Bh, AL = 0Ch). Its
C:\T holds R.TXT, with the read password FPW, and others. DOS64 starts from a disk made by
`tests/lemu/vms/make-disk.sh`, with `DISK_IMAGE`.

1. **DOS64 master, DR slave.** DR runs `FILELINK SLAVE COM1:9600` in C:\T. On DOS64, `FILELINK DIR COM2:9600` lists
   C:\T as DR's own master does: `DIRECTORY` for . and .., `--a-h-  458  12-20-26  12:42a  c:\t\r.txt`, and
   `total files`, `total bytes` and `disk free space`.
2. **TRANSMIT /S.** C:\OUT holds HI.TXT and DEEP\BIG.EXE (a copy of HELP.EXE); `FILELINK TRA C:\OUT\*.* NEW /S COM2`
   shows both and `2 File(s) transferred`, and `FILELINK DIR NEW /S COM2` lists them in c:\t\new and
   c:\t\new\deep with their sizes and times.
3. **Questions and passwords.** `FILELINK REC R.TXT C:\IN COM2` asks whether "in" is a file or a directory; D, then
   `c:\t\r.txt ...file password ?`, which takes `bad` and asks again, and FPW brings it.
4. **RECEIVE /S.** `FILELINK REC NEW\*.* C:\BACK /S COM2` brings the tree back, and `FC /B` finds BIG.EXE the same.
5. **/U.** `FILELINK TRA C:\OUT\HI.TXT NEW /U COM2` gets DR's `...later version` note and `0 File(s) transferred`.
6. **DR master, DOS64 slave.** DOS64 runs `FILELINK SLAVE COM2` in C:\OUT. DR's `FILELINK DIR /S` lists HI.TXT and
   DEEP\BIG.EXE; `FILELINK TRA C:\CONFIG.SYS FROMDR` asks DR's user whether FROMDR is a file or a directory, and D
   puts it in C:\OUT\FROMDR; `FILELINK REC *.* C:\GOT /S` brings the three files, and DR's `FC /B` finds BIG.EXE the
   same; `FILELINK QUIT` says `Remote FILELINK terminated`, and DOS64's prompt comes back.
7. **SETUP and the slave's end.** `FILELINK SETUP COM2:96` says `FILELINK configured for COM2:9600`, and `FILELINK SET`
   shows it; `FILELINK SLA /X` says the X option is active and waits, and Ctrl+C ends it.

## DELTREE's XDEL switches

C:\W holds A.BAK, KEEP.TXT, S1\B.BAK, S1\S2\C.BAK and the empty directory E.

1. **/S and /D.** `DELTREE C:\W\*.BAK /S /D` shows `Path:  C:\w`, `Files: *.bak`, that files of the subdirectories
   will be deleted and empty subdirectories removed, and asks `Is this what you wish to do? [yn]`. Y deletes A.BAK,
   S1\B.BAK and S1\S2\C.BAK, then removes S1\S2, S1 and E; `DIR /S /B C:\W` lists only KEEP.TXT.
2. **/O.** PLAIN.TXT and WIPED.TXT hold a line of text. `DELTREE /Y C:\W\PLAIN.TXT` and
   `DELTREE /O /N C:\W\WIPED.TXT` delete them without asking; `UNDELETE C:\W\*.TXT /ALL` puts both back, as
   #LAIN.TXT and #IPED.TXT: the first still has its text, the second only zeros (`DEBUG`'s `D` shows them).

## DIR's XDIR switches

C:\X holds the files DR-DOS 6's XDIR /C was measured on: E.BIN (empty), ONE.BIN (01h), TWO.BIN (01h 02h), S1.BIN
(00h 01h), FF.BIN (FFh), FF2.BIN (FFh FFh), ABC.BIN ("abc"), TXT.BIN ("123456789"), Z256.BIN (256 zeros) and BIG.BIN
(bytes 0 to 255, 300 times), copied in with mtools. `ATTRIB +H` ONE.BIN, `ATTRIB +R` TWO.BIN and `ATTRIB +S +H`
FF.BIN.

1. **Checksums.** `DIR /Y C:\X` shows XDIR's numbers before the names: ABC.BIN 0556, BIG.BIN 5A74, E.BIN 0000,
   FF2.BIN 05FA, S1.BIN 0002, TWO.BIN 0008, TXT.BIN C78A, Z256.BIN 0000, and `Master checksum: 2D58`, XDIR's 2F58 less
   the hidden ONE.BIN (0002) and FF.BIN (01FE), which DIR leaves out; `DIR /Y +H+S C:\X` shows FF.BIN 01FE and ONE.BIN
   0002.
2. **Selections.** As XDIR listed them: `DIR +HR -S C:\X` ONE.BIN and TWO.BIN; `DIR -H -D C:\X` all but ONE.BIN,
   FF.BIN, . and ..; `DIR +D C:\` only the directories; and `DIR /A:H C:\X` FF.BIN and ONE.BIN, without . and ...

## Expected result

Each program does what its scenario says, with the messages it gives.

## Cleaning up

Once the sections run have passed, delete the disks they made in `build/uefi-debug/lemu`: the second disks, the
diskettes, and the disks of `make-disk.sh` by the names they were given. The disks DR DOS 6 was installed on,
`drdos.img` and `secure.img`, stay: no script can make them again. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh join.img f1.img f2.img f3.img f720.img fa.img fl.img fd.img pw.img <the others>
```