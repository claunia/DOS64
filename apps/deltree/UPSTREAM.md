# DELTREE

DOS64's DELTREE is written from scratch, not ported from FreeDOS DELTREE 1.02g (Charles Dye, GPL-2.0-or-later), which
is a 16-bit assembly program for DOS's INT 21h calls and 8.3 names (roadmap, FreeDOS-based programs, step 4; D042).

Its switch (`/Y`), its question for each match and its `Deleting ...` lines follow MS-DOS 6's DELTREE; PC-DOS 7's
and DR-DOS 7's have the same syntax. Wildcards match files and directories, hidden and system ones included, and
read-only, hidden and system files are deleted as any other. FreeDOS DELTREE's own additions (`/V` counts, `/X`
test runs, `/D` debugging) are not in the originals and are left out.

DR-DOS 6's XDEL is part of it (roadmap, M17): `/S` deletes a pattern's files in every subdirectory and keeps the
directories, `/D` removes the subdirectories left empty, `/O` overwrites files before deleting them, and `/N` is `/Y`.
XDEL's `/P` is DELTREE's question for each match, and its `/R` is not needed, as DELTREE deletes read-only files
anyway.