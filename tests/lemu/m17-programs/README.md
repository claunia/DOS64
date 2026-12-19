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
   `FIND "app" NOTE.TXT` finds the line again. `APPEND C:\X` then says to use `SET APPEND=C:\X`.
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

## Expected result

Each program does what its scenario says, with the messages it gives.