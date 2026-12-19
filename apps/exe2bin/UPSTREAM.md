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