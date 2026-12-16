# FC

DOS64's FC is written from scratch, not ported from FreeDOS FC 3.03 (GPL-2.0, Maurizio Spagni). FreeDOS FC finds
differences with Paul Heckel's algorithm, so its sets of differences and its output are not MS-DOS FC's, and it is
a large-model 16-bit program with its own long name calls and kitten catalogues (roadmap, FreeDOS-based programs,
step 4). DOS64's compares text the way MS-DOS FC is documented to: line by line, resynchronising at the nearest
place where `/nnnn` lines match again within its buffer of `/LBn` lines, and showing each set of differences with
the lines around it. The comparison is in lib/text, where it is tested on the host.

Its switches, output and messages follow MS-DOS FC (`/A`, `/B`, `/C`, `/L`, `/LBn`, `/N`, `/T`, `/W`, `/nnnn`,
binary comparison by default for `.EXE`, `.COM`, `.SYS`, `.OBJ`, `.LIB` and `.BIN`), with DR-DOS FC's `/Gn`, `/Mn`
and `@list`. DR-DOS FC's own output, which tells what to insert, delete or replace, is not offered, as the two
cannot be had at once. Exit codes: 0 when the files are the same, 1 when they differ, 2 after an error.