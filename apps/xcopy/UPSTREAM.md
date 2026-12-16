# XCOPY

DOS64's XCOPY is written from scratch, not ported from FreeDOS XCOPY 1.7 (Rene Ableidinger, GPL-2.0-only). That
program is built on Turbo C's and Open Watcom's `dos.h` calls, holds paths in 80-byte buffers with 8.3 names, and
takes its messages from Kitten catalogs, so little of it would survive a port to long names and the DOS64 SDK. Its
GPL-2.0-only license also could not be combined in one program with the GPL-3.0-or-later code XCOPY shares with the
rest of DOS64 (lib/copy and lib/shell's wildcards), see D042 (roadmap, FreeDOS-based programs, step 4).

Its switches are the union of MS-DOS 6.22's, PC-DOS 7's and MS-DOS 7's, with Windows NT's `/Z` and `/EXCLUDE:`;
its messages, the file-or-directory question and its exit codes (0, 1, 2, 4 and 5) follow MS-DOS's XCOPY. Where
FreeDOS XCOPY's `/N` (skip existing files) conflicts with MS-DOS 7's `/N` (short names), MS-DOS's meaning is kept.