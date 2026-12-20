# M21: CONFIGURE

Checks CONFIGURE's pages and that what it writes takes effect when DOS64 starts again (D259).

## Setup

Build the uefi-debug preset. Put in `dos64.img` a `CONFIG.SYS` of `REM before CONFIGURE` and `FILES=40`, and an
`AUTOEXEC.BAT` of `@ECHO OFF`, `PATH C:\DOS64` and `PROMPT $P$G` (`mcopy -o -i build/uefi-debug/images/dos64.img@@1M`),
and start the `disk` variant with LEMU's QEMU (`LEMU_QEMU=... tests/lemu/vms/run-vm.sh disk -accel tcg`).

## Frame: country, code page, keyboard and screen

1. `CONFIGURE` shows the Country page, COUNTRY.SYS's countries by code and name, `001 United States` chosen; Back is
   disabled. Esc leaves it with `CONFIGURE: nothing was changed`, and `TYPE CONFIG.SYS` shows the file as it was.
2. Again: `049 Germany`, Next; the Code page page lists 850 (`the country's own`), 858 and 437; Next; the Keyboard page
   lists `(none: the US layout)` then KEYBOARD.SYS's codes in order, GR chosen for Germany; Next; the Screen page,
   `50 lines` (Alt+5); Next; the last page shows Country `049 Germany`, Code page `850`, Keyboard `GR`, Screen `50
   lines`. Write says both files were written.
3. `CONFIG.SYS` is its two lines and `COUNTRY=049,850`; `AUTOEXEC.BAT` its three and `KEYB GR,850` and
   `MODE CON LINES=50`.
4. After Ctrl+Alt+Del the screen has 50 lines; `COUNTRY` says `Country code: 49`; `KEYB` says GR and code page 850,
   and the keys Y and Z are swapped, as on a German keyboard.
5. With `COUNTRY=049,850` in CONFIG.SYS, the Country page opens on `049 Germany`, scrolled to it.

Last run on 2026-12-20, in LEMU's QEMU: as written.