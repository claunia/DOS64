# EXE2BIN

DOS64's EXE2BIN is ported from FreeDOS EXE2BIN, which is Open Watcom's EXE2BIN (roadmap, FreeDOS-based programs).

| Item     | Value
|----------|-------
| Package  | EXE2BIN 1.5a, FreeDOS base package `exe2bin.zip` (MD5 `43a2d0df15c5ebb2db1afaa292733f5c`)
| Origin   | https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base/exe2bin.zip
| Upstream | Open Watcom, `bld/exe2bin`
| Authors  | Sybase, Inc. and the Open Watcom contributors; packaged for FreeDOS by ramax@maks.bhg.ru
| License  | Sybase Open Watcom Public License 1.0 (`LICENSE.TXT`, and each source file's notice)
| Imported | 2026-12-19

The files are the package's `SOURCE/EXE2BIN/SOURCES.ZIP` sources the program is built from, with their contents
unmodified and their names in lower case, and the license from `DOC/EXE2BIN`. Left out are the makefile and `TRY.ASM`,
a test program.

The Open Watcom license is not compatible with the GPL, so EXE2BIN is a program aggregated with DOS64 and links nothing
of DOS64's but the SDK's runtime (Apache-2.0 WITH LLVM-exception): its own code stays under the Open Watcom license,
which allows distributing it, modified, with its source.
## Changes

As the Open Watcom license asks, the changes made to its files are listed here, and in the history of this directory.
The input's default `.EXE` and the output's `.BIN` come from a function of its own in place of Watcom's `_splitpath`
and `_makepath`, and the warnings of a 64-bit build are fixed. Following MS-DOS's EXE2BIN (D187): nothing is said when
the conversion works, so Open Watcom's banner (`banner.h`, `bancfg.h`) is gone; the switches are taken in either case
and anywhere on the line, with `/?`; a binary file with relocations and no `/L` asks `Fix-ups needed - base segment
(hex):`; the errors are MS-DOS's messages; and the relocations are sorted before they are applied, as the copy goes
through them in order and an .EXE file need not list them so.