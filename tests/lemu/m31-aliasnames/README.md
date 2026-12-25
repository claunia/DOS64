# M31: names the code page cannot spell are listed by their aliases

Checks D392's rule on DOS64: a long name with characters the active code page lacks is listed by its 8.3 alias, never
with `?` for them, and that alias finds the entry; once a code page that has the characters is active, the real name is
listed. COMMAND.COM's listings, DOS64's programs that show the files they find (XCOPY, ATTRIB, FIND, FC, MD5DEEP,
DELTREE, REPLACE, BACKUP and its log, RESTORE, UNDELETE), COPY, REN and DEL, COMMAND.COM's other messages, its prompt
and its windows, the dialogs and messages of EDIT, RBASIC and MAXVIEW, RBASIC's compiled programs, and DOS programs in
the VDM, through [DIRLIST.COM](../../programs16/dirlist.S) in `C:\TESTS`, follow it. The names are on an ext4 disk
read by EXT4.IFS, but the rule is the programs' and the VDM's, whatever the file system: the FSD gives the name in
UTF-8 as it is, with its alias.

[mkdisk.sh](mkdisk.sh) makes `m31-aliasnames-greek.img`: MBR, one partition of type 83h, ext4, label `GREEK`, holding
`Αλφα.txt` (`Hello from Greek`), `Ελληνικά\Βήτα.txt` (`Beta inside`) and `Plain.txt`, all dated 2026-12-25 12:00 UTC,
and the files given after its output directory in `Ελληνικά`: step 20 runs [ALIASES.EXE](../../programs/aliases.c)
there by its alias.

## Setup

```sh
cmake --build --preset uefi-debug --target images
L=build/uefi-debug/lemu
tests/lemu/vms/make-disk.sh $L/m31-aliasnames.img
tests/lemu/m31-aliasnames/mkdisk.sh $L build/uefi-debug/tests/programs/ALIASES.EXE
mmd -i $L/m31-aliasnames.img@@1M ::/W   # step 19's files, made in a scratch directory
mcopy -i $L/m31-aliasnames.img@@1M FOO FOO.TXT FO FO.TXT FOOX FOOD.TXT archive.tar.gz notes.2026.txt ::/W/
DISK_IMAGE=$L/m31-aliasnames.img tests/lemu/vms/run-vm.sh disk -name m31-aliasnames \
    -drive if=none,id=g,format=raw,file=$L/m31-aliasnames-greek.img -device ide-hd,drive=g,bus=ahci.1 &
```

`vm-wait` `m31-aliasnames`, then `serial-expect` `kernel ready` from cursor 0. Type with `type-text`; the console is in
a graphics mode, so read it with screenshots, or with the debug monitor's `screen` command (`serial-write` `screen\r`),
which shows bytes above 7Fh as dots.

## Steps

1. **Code page 437 lists the aliases.** `DEVLOAD C:\DOS64\EXT4.IFS`, then `DIR D:\`: `lost+found`, `______~1`
   (`<DIR>`), `Plain.txt` (7) and `__Φα~1.TXT` (18): code page 437 has φ and α, which the alias keeps, and not the
   other letters, which became `_`. No `?` anywhere.
2. **The aliases find the files, and Tab completes them.** `TYPE D:\__` and Tab twice completes `D:\__Φα~1.TXT`
   (the first Tab gives the directory); Enter shows `Hello from Greek`. `TYPE D:\______~1\__` and Tab completes
   `__τα~1.TXT`; Enter shows `Beta inside`.
3. **TREE and DIR's paths.** `TREE /F D:\` draws `lost+found`, `Plain.txt`, `__Φα~1.TXT` and `______~1` with
   `__τα~1.TXT` below it. `DIR /S /B D:\` gives `D:\______~1\__τα~1.TXT` among the others, and `DIR /S D:\*.TXT` heads
   the second directory `Directory of  D:\______~1\*.TXT`.
4. **Code page 737 lists the names.** `NLSFUNC`, `COUNTRY 030`, `CHCP 737` (`CHCP` says `Active code page: 737`), then
   `DIR D:\` lists `Ελληνικά` and `Αλφα.txt`, TREE `/F D:\` the same with `Βήτα.txt` below `Ελληνικά`, and
   `DIR /S /B D:\` gives `D:\Ελληνικά\Βήτα.txt`, headers `Directory of  D:\Ελληνικά\*.TXT`.
5. **Back to 437.** `COUNTRY 001`, `CHCP 437`, `DIR /S /B D:\`: the aliases again, as in step 3.
6. **XCOPY.** `XCOPY D:\ C:\GL\ /S /L /F` lists `D:\Plain.txt -> C:\GL\Plain.txt`, `D:\__Φα~1.TXT ->
   C:\GL\__Φα~1.TXT` and `D:\______~1\__τα~1.TXT -> C:\GL\______~1\__τα~1.TXT` and makes nothing; `XCOPY D:\ C:\GR\
   /S /F` the same with `C:\GR`, then `3 File(s) copied`, and `XCOPY D:\ C:\GQ\ /S` lists the sources alone.
7. **ATTRIB, FIND, FC, MD5DEEP.** `C:\DOS64\ATTRIB C:\GR\*.* /S` lists `C:\GR\Plain.txt`, `C:\GR\__Φα~1.TXT` and
   `C:\GR\______~1\__τα~1.TXT`, each with `A`; `FIND /C "e" D:\*.TXT` heads `D:\PLAIN.TXT: 0` and
   `D:\__Φα~1.TXT: 1`; `FC D:\*.TXT C:\GR\` says `Comparing files D:\__Φα~1.TXT and C:\GR\__Φα~1.TXT`;
   `MD5DEEP -r -b C:\GR` ends its lines with `Plain.txt`, `__Φα~1.TXT` and `__τα~1.TXT`, and `MD5DEEP -r -l GR` with
   `GR\______~1\__τα~1.TXT`.
8. **REPLACE, BACKUP, RESTORE, DELTREE.** `REPLACE D:\*.TXT C:\GR /P` asks `Replace C:\GR\__Φα~1.TXT? (Y/N)`; after `MD
   C:\GA`, `REPLACE D:\*.TXT C:\GA /A` shows `Adding C:\GA\__Φα~1.TXT`. `BACKUP C:\GR\*.* C:\BK /S` lists
   `\GR\__Φα~1.TXT` and `\GR\______~1\__τα~1.TXT`, and `RESTORE C:\BK C:\GR\*.* /S /D` the same. `DELTREE /Y
   C:\GR\______~1`, then `RESTORE C:\BK C:\GR\*.* /S` lists `\GR\______~1\__τα~1.TXT`, made again. `DELTREE C:\GR\*.*`
   asks `Delete file "C:\GR\__Φα~1.TXT"? [yn]` and `Delete directory "C:\GR\______~1" and all its subdirectories?
   [yn]` (answer N), and `DELTREE /Y C:\GA\*.*` shows `Deleting C:\GA\__Φα~1.TXT...`.
9. **DOS programs.** `C:\TESTS\DIRLIST D:\*.*` lists `LOST_F~1 <DIR>`, `PLAIN.TXT: Plain`, `__Φα~1.TXT: Hello from
   Greek` and `______~1 <DIR>`: the alias in code page 437's bytes, which opens the file. `C:\TESTS\DIRLIST /L D:\*.*`
   lists `lost+found (LOST_F~1)`, `Plain.txt` and the aliases alone, and `C:\TESTS\DIRLIST D:\______~1\*.*` gives
   `__τα~1.TXT: Beta inside`. After `NLSFUNC`, `COUNTRY 030` and `CHCP 737`, `C:\TESTS\DIRLIST /L D:\*.*` lists
   `Αλφα.txt (ΑΛΦΑ.TXT): Hello from Greek` and `Ελληνικά (ΕΛΛΗΝΙΚΑ) <DIR>`, opened by the long names, and
   `C:\DOS64\ATTRIB D:\*.* /S` gives `D:\Ελληνικά\Βήτα.txt`.
10. **BACKUP's log, RESTORE /D and UNDELETE.** With `C:\GR` as step 6 makes it (code page 437), `BACKUP C:\GR\*.* C:\BK
    /S /L:C:\BK.LOG`, then `TYPE C:\BK.LOG`: the date, then `001  \GR\Plain.txt`, `001  \GR\__Φα~1.TXT` and `001
    \GR\______~1\__τα~1.TXT`. `DELTREE /Y C:\GR\______~1`, then `RESTORE C:\BK C:\GR\*.* /S /D` lists
    `\GR\______~1\__τα~1.TXT`, the directory not on the disk by the alias it will get. `DEL C:\GR\__*.TXT`, then
    `UNDELETE C:\GR\*.* /LIST` lists `__Φα~1.TXT`, 18 bytes, `Its data can be put back`; `UNDELETE C:\GR\*.* /ALL`
    says `__Φα~1.TXT is put back`, and `DIR C:\GR /B` lists it.
11. **EDIT.** In `C:\GR` (with `______~1` back: `RESTORE C:\BK C:\GR\*.* /S`), `EDIT`, Alt+F, O: Files lists
    `Plain.txt` and `__Φα~1.TXT`, Dirs/Drives `..`, `______~1`, the drives; entering `______~1` heads `C:\GR\______~1`
    and lists `__τα~1.TXT`. Opening `__Φα~1.TXT` from the list shows `Hello from Greek`, titled `__Φα~1.TXT`; Save As
    gives File Name `__Φα~1.TXT`. After `NLSFUNC`, `COUNTRY 030` and `CHCP 737`, the Open dialog lists `Αλφα.txt` and
    `Ελληνικά`.
12. **RBASIC.** `RBASIC`, Alt+F, O, File Name `*.TXT`: Files lists `Plain.txt` and `__Φα~1.TXT`, Dirs/Drives
    `______~1`; opening the second titles the window `__Φα~1.TXT`. With code page 737, `Αλφα.txt` and `Ελληνικά`, and
    the title `Αλφα.txt`.
13. **MAXVIEW.** `MAXVIEW` in `C:\GR` (screenshots): the window `C:\GR\*.*` shows `______~1`, `Plain.txt` and
    `__Φα~1.TXT`; opening `______~1` titles it `C:\GR\______~1\*.*`, shows `__τα~1.TXT`, and the tree `______~1` below
    `GR`. File, Find (Alt+F, N), Drive to search `D:\`: `D:\Plain.txt`, `D:\__Φα~1.TXT`, `D:\______~1` and
    `D:\______~1\__τα~1.TXT`. With code page 737 the window and Find File's list show `Ελληνικά`, `Αλφα.txt` and
    `D:\Ελληνικά\Βήτα.txt`.
14. **COPY and REN, and the wildcards' characters.** In `C:\GR` as step 6 makes it, with code page 437: `COPY __*.TXT
    ??.BAK` says `C:\GR\__Φα~1.TXT => C:\GR\__~1.BAK`: `?` takes a whole letter, so the copy is `Αλ.BAK`,
    shown by the alias it got; `COPY __*.TXT *.BAS` says `=> C:\GR\__Φα~1.BAS`; `REN __*.BAK ?x.BAK` says
    `C:\GR\__~1.BAK -> C:\GR\_X~1.BAK`. No `?` in any of them.
15. **RBASIC's Make EXE File and a compiled program's error.** `ECHO PRINT 1 / 0 > __` and Tab twice completes
    `__Φα~1.BAS`. `RBASIC`, Alt+F, O, File Name `*.BAS`, open `__Φα~1.BAS`; Alt+R, X: EXE File Name holds
    `C:\GR\__Φα~1.EXE`, the alias it will get; Make EXE says `C:\GR\__Φα~1.EXE made.`. Exit; `__` and Tab twice gives
    `__Φα~1.EXE`, which says `Division by zero in line 1 of __Φα~1.BAS`.
16. **MAXVIEW's dialogs and wildcards** (screenshots). `ATTRIB +R __*.TXT`, `MAXVIEW`. View, Wildcards `????.*`: the
    window, titled `C:\GR\????.*`, shows `______~1`, `__Φα~1.BAS`, `__Φα~1.EXE` and `__Φα~1.TXT`, the names of four
    Greek letters, and not `Plain.txt` or `_X~1.BAK`. Select `__Φα~1.TXT`: Info/Rename's Name holds `__Φα~1.TXT`; OK
    leaves the name as it is. Delete, OK: `C:\GR\__Φα~1.TXT is read-only.` Show contents titles its window
    `C:\GR\__Φα~1.TXT` and shows `Hello from Greek`. Password (Alt+F, P): `Name: __Φα~1.TXT`. Find File, `????.*` on
    `D:\`: `D:\__Φα~1.TXT` and `D:\______~1\__τα~1.TXT`. Open `C:` then `GR` in the bottom window, select `__Φα~1.BAS`
    there, Copy, OK: Name Conflict During Copy shows `Current name: __Φα~1.BAS` and New name `__Φα~1.BAS`; type
    `KOPIA.BAS`, OK, and `KOPIA.BAS` is made. Exit.
17. **The long names kept.** `NLSFUNC`, `COUNTRY 030`, `CHCP 737`, `DIR /B`: `Ελληνικά`, `KOPIA.BAS`, `Plain.txt`,
    `Αx.BAK`, `Αλφα.BAS`, `Αλφα.EXE` and `Αλφα.txt`: the executable got the long name, and Info/Rename left the name.
18. **COMMAND.COM's messages, the prompt and the windows.** With code page 437 (`COUNTRY 001`, `CHCP 437`) and EXT4.IFS
    loaded: `D:`, `CD ______~1`: the prompt is `D:\______~1>`, and `CD` and `TRUENAME .` give `D:\______~1`. `CD \`,
    `PUSHD D:\______~1`, `DIRS` (`D:\`), `POPD`. `RD D:\______~1` says `Unable to remove directory "D:\______~1"`,
    `CD D:\______~1\NOPE` `Invalid directory "D:\______~1\NOPE"` and `ECHO hi > D:\______~1` `Cannot create
    "D:\______~1"`. `SUBST X: D:\______~1`, then `SUBST` lists `X: => D:\______~1`. In `D:\______~1`, `LIST __` and Tab
    completes `__τα~1.TXT`: LIST's status line shows `__τα~1.TXT`, and I's Information window
    `File: D:\______~1\__τα~1.TXT` (Esc twice). `SELECT TYPE (D:\*.*)` lists `lost+found`, `Plain.txt`, `__Φα~1.TXT`
    and `______~1` (Esc). Ctrl+PgUp's Directories window lists `D:\______~1` among the others, and `DIRHISTORY` the
    same. After `NLSFUNC`, `COUNTRY 030` and `CHCP 737`, the prompt is `D:\Ελληνικά>` at once, the directory entered
    by its alias kept, and `CD` and `TRUENAME .` give `D:\Ελληνικά`; `COUNTRY 001` and `CHCP 437` bring back
    `D:\______~1`. No `?` in any of them.
19. **Wildcards as on DOS.** In `C:\W`, with the files `FOO`, `FOO.TXT`, `FO`, `FO.TXT`, `FOOX`, `FOOD.TXT`,
    `archive.tar.gz` and `notes.2026.txt` (put there with mtools before the VM starts): `DIR /B FOO.*` lists `FOO` and
    `FOO.TXT`, `DIR /B FOO.` `FOO`, `DIR /B FO??` `FO`, `FOO` and `FOOX`, `DIR /B FO??.TXT` `FO.TXT`, `FOO.TXT` and
    `FOOD.TXT`, `DIR /B *.` `FO`, `FOO` and `FOOX`, `DIR /B *.GZ` `archive.tar.gz`, `DIR /B *.TXT` the three .TXT files
    and `notes.2026.txt`, and `FOR %f IN (FOO.*) DO ECHO %f` `FOO` and `FOO.TXT`, as MS-DOS 6.22 lists them. A DOS
    program's search keeps MS-DOS's own: `C:\TESTS\DIRLIST FOO.*` gives `FOO` and `FOO.TXT`, `C:\TESTS\DIRLIST FO??`
    `FO`, `FOO` and `FOOX`, and `C:\TESTS\DIRLIST F*O.*` every name that starts with F, as MS-DOS ignores what follows a
    `*` in a part.
20. **An alias works as the name for as long as it names the entry.** With EXT4.IFS and NLSFUNC loaded and code page
    437 (`COUNTRY 001`, `CHCP 437`): `D:`, `CD ______~1`, then `COUNTRY 030` and `CHCP 737`: the prompt is
    `D:\Ελληνικά>` (a font change redraws the lines before it in the new font), `CD` gives `D:\Ελληνικά` and `DIR /B`
    lists `ALIASES.EXE` and `Βήτα.txt`; `COUNTRY 001` and `CHCP 437`: `CD` gives `D:\______~1` again. `CD \`, `SUBST
    X: D:\______~1`, `SUBST` lists `X: => D:\______~1`; after `COUNTRY 030` and `CHCP 737` `SUBST` lists `X: =>
    D:\Ελληνικά` and `DIR /B X:\` the two files; after `COUNTRY 001` and `CHCP 437` `SUBST` lists `X: =>
    D:\______~1` and `TRUENAME X:\` gives `D:\______~1`; `SUBST X: /D`. `D:\______~1\ALIASES.EXE D:\______~1\__`,
    Tab (`__τα~1.TXT`), ` 30 737`: the program, run by its alias, opens the file by its alias, makes Greece and code
    page 737 current, reads on through the same handle, and opens itself by the path its PIB gives: `Read: Beta inside`,
    `ALIASES.EXE: all passed` (on COM1 too), and `CHCP` says 437 again. `MD "C:\Long Directory Name"`, `CD "C:\Long
    Directory Name"`, then `RD C:\LONGDI~1` from D: says `Unable to remove directory "C:\LONGDI~1"`; `CD C:` and
    `TRUENAME C:\LONGDI~1` give `C:\Long Directory Name`; after `C:`, `CD \` and `D:`, `RD C:\LONGDI~1` removes it.
21. `vm-power quit`.

FILELINK's messages follow the rule too, but it needs a second computer on a null-modem cable (see
[m17-programs](../m17-programs/README.md)), so it is not run here.

Run on 2026-12-25 with the uefi-debug build: steps 1 to 5 as written. Steps 6 to 9 on 2026-12-25 (KVM=0, as the host's
KVM failed to start VMs that day): every step as written. Steps 10 to 13 on 2026-12-25 (KVM=0, the host's KVM stopping
the VM with an entry failure): every step as written. Steps 14 to 17 on 2026-12-25 (KVM=0, the host's KVM unusable
while VMware's vmmon is loaded): every step as written. Steps 18 and 19 on 2026-12-25 (KVM=0): every step as written.
Step 20 on 2026-12-25 (KVM=0): every step as written, which checks step 18's code page change as it is now written.

## Cleaning up

```sh
tests/lemu/vms/clean.sh m31-aliasnames.img m31-aliasnames-greek.img
```