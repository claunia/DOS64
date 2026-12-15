# FreeDOS CPIDOS

Code page fonts in CPI format, used for the console's built-in font and for the code pages `MODE` and `CHCP` can
load.

| Item     | Value
|----------|-------
| Package  | CPIDOS 3.0a (Code Page Information), FreeDOS base package `cpidos.zip`
| Origin   | https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/latest/base/cpidos.zip
| Author   | Henrique Peron
| License  | GNU General Public License version 2 or later (see `DOC/CPIDOS/README.TXT` and `DOC/CPIDOS/COPYING.TXT`)
| Imported | 2026-12-15

The `APPINFO`, `CPI`, `DOC` and `SOURCE` folders are the package's contents, unmodified. The `.CPX` files are CPI
files compressed with UPX; `decompressed/` holds the ones DOS64 uses, decompressed with `upx -d`, so that the build
does not need UPX:

- `decompressed/EGA.CPI`: code pages 437, 850, 852, 853, 857 and 858, from `CPI/EGA.CPX`.