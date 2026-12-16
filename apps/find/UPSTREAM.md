# FIND

DOS64's FIND is written from scratch, not ported from FreeDOS FIND 3.0b (GPL-2.0-or-later, Jim Hall, Eric Auer and
Imre Leber), which is built around 16-bit DOS: Turbo C's far buffers, its own long name calls through INT 21h
AX=71xxh and the kitten message catalogues. What is left of it once those are replaced is its search loop, and DOS64's
needs one that reads UTF-8 and code page text alike and folds case for both, which it shares with SORT and FC in
lib/text (roadmap, FreeDOS-based programs, step 4).

Its switches, output (the `---------- NAME` headings, `[n]` line numbers, counts) and exit codes follow MS-DOS
FIND; `/F` and `/S` come from DR-DOS FIND, and `/U` and `/B` are accepted as DR-DOS has them. Unlike MS-DOS's, file
names may have wildcards, as with DR-DOS's.