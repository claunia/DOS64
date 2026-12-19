# EDLIN

DOS64's EDLIN is ported from FreeDOS EDLIN, a line editor written in portable ISO C (roadmap, FreeDOS-based programs).

| Item     | Value
|----------|-------
| Package  | EDLIN 2.24, FreeDOS base package `edlin.zip` (MD5 `0b01aeb1e08246630fdfe6366d43a18f`)
| Origin   | https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base/edlin.zip
| Upstream | https://gitlab.com/FreeDOS/base/edlin (commit 672e026b)
| Author   | Gregory Pietsch
| License  | GPL-2.0-or-later (`COPYING`, and each source file's notice)
| Imported | 2026-12-19

The files are those of the package's `SOURCE/EDLIN/SOURCES.ZIP` that the program is built from, with its license and
authors. Left out are its documentation (README, NEWS, ChangeLog, TODO and the HTML manual), the build systems
(Autoconf, Borland, Open Watcom and Visual C++), the message catalogue code and catalogues (`catgets.c`, `nl_types.h`,
`msgscats.h`, `kit2msgs.c`, the `edlin.*` catalogues), `msgs-en.h`, the same as `msgs.h`, and the `malloc.c` and
`realloc.c` replacements for C libraries without them.
## Changes

FreeDOS EDLIN changes MS-DOS's syntax so as not to need control characters; DOS64's follows MS-DOS's EDLIN (D186):
lines are edited with DOS's editing keys and the old line as the template, text is taken as typed (Ctrl+V for a
control character) instead of with backslash escapes, insert mode ends with Ctrl+Z or Ctrl+C instead of a `.` line, R
separates its strings with Ctrl+Z, commands share a line separated by semicolons, E saves without asking and keeps the
old file as .BAK, and the messages are MS-DOS's. FreeDOS's `$` line number, `E` and `W` with a file name, and its
`?` help remain.