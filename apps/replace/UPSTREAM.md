# REPLACE

DOS64's REPLACE is written from scratch, not ported from FreeDOS REPLACE 1.2a (Rene Ableidinger, GPL-2.0-only),
which is built on Borland C's `dos.h` calls and 8.3 names in 80-byte paths; its license also could not be combined
in one program with the GPL-3.0-or-later lib/copy it shares with XCOPY (D042; roadmap, FreeDOS-based programs, step
4).

Its switches are MS-DOS 6.22's and PC-DOS 7's (`/A /P /R /S /U /W`) and DR-DOS 7's `/H` and `/N`, which FreeDOS
REPLACE has too. Its messages and exit codes (0, 2, 3, 5, 8, 11 and 15) follow MS-DOS's REPLACE.