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

## Expected result

Each program does what its scenario says, with the messages it gives.