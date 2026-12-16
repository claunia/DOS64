# FreeDOS keyboard layouts

The keyboard layout sources of FreeDOS's KEYB, from which DOS64's `KEYBOARD.SYS` is generated at build time
(`tools/nls/gen_keyboard.py`): 103 layouts, many with several code pages and keyboard ids.

| Item     | Value
|----------|-------
| Package  | KEYB layouts 3.1a, FreeDOS base package `keyb_lay.zip`
| Origin   | https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.3/base/keyb_lay.zip
| Author   | Henrique Peron
| License  | GNU General Public License version 2 or later (see `DOC/KEYB/LAYOUTS/README.TXT` and `COPYING.TXT`)
| Imported | 2026-12-16

The `APPINFO`, `BIN`, `DOC` and `SOURCE` folders are the package's contents, unmodified. The `.KEY` files in
`SOURCE/KEYB/LAYOUTS` are the sources DOS64 reads; `BIN` holds FreeDOS's compiled libraries, which DOS64 does not use.
Only the data is used: FreeDOS's KEYB program is not, and DOS64's KEYB is written from scratch.