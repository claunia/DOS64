# SORT

DOS64's SORT is written from scratch, not ported from FreeDOS SORT 1.5.1 (GPL-2.0-or-later, James Lynch), a 16-bit
program that keeps its lines in far memory below 64 KiB, sorts them with the C library's `qsort` and takes its
collating order from DOS's NLS calls (roadmap, FreeDOS-based programs, step 4). DOS64's sorts any input that fits in
memory with a stable merge sort, in lib/text where it is tested on the host, and reads UTF-8 as well as code page text.

Its switches are MS-DOS and DR-DOS SORT's `/R` and `/+n`, with Windows NT SORT's input file, `/O`, `/L C`, `/REC`,
and `/M` and `/T`, which are accepted and change nothing because SORT works in memory. Lines sort by the collating
table of the current country for the active code page (`DOS64_SYS_NLS_COUNTRY_INFO`), as MS-DOS's SORT did, with
characters the code page lacks after the rest; without country data, without regard to case and with accented Latin
letters by their base letters.