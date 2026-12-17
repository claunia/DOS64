# FreeDOS DEBUG

DEBUG for 16-bit DOS programs: the 8086 to 80386 assembler and disassembler, every MS-DOS DEBUG command and more, and
in its DEBUGX build the debugging of DPMI programs. DOS64's DEBUG hands 16-bit and DPMI programs to it (D096), and it
runs in the VDM as `\DOS64\VDM\DEBUG16.COM`.

| Item     | Value
|----------|-------
| Package  | DEBUG 2.51, FreeDOS base package `debug.zip` (MD5 `a65a46b0e4013ced1b25e9cd518ca653`)
| Origin   | https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/latest/base/debug.zip
| Upstream | https://github.com/Baron-von-Riedesel/DOS-debug
| Authors  | Paul Vojta; maintained by Andreas "Japheth" Grech
| License  | MIT (Paul Vojta's notice, `LICENSE.TXT`); Japheth's extensions are public domain
| Imported | 2026-12-17

The `APPINFO`, `BIN`, `DOC` and `SOURCE` folders are the package's contents, unmodified; `SOURCE/DEBUG/SOURCES.ZIP`
holds the NASM sources. `LICENSE.TXT` is the copyright notice from the head of `DEBUG.ASM` in those sources, without
its comment marks, so that it can go beside the program as the license asks.