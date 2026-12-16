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
- `decompressed/EGA2.CPI`: code pages 775, 859, 1116, 1117, 1118 and 1119, from `CPI/EGA2.CPX`.
- `decompressed/EGA3.CPI`: code pages 771, 772, 808, 855, 866 and 872, from `CPI/EGA3.CPX`.
- `decompressed/EGA4.CPI`: code pages 848, 849, 1125, 1131, 3012 and 30010, from `CPI/EGA4.CPX`.
- `decompressed/EGA5.CPI`: code pages 113, 737, 851, 852, 858 and 869, from `CPI/EGA5.CPX`.
- `decompressed/EGA9.CPI`: code pages 858, 860, 861, 863, 865 and 867, from `CPI/EGA9.CPX`.
- `decompressed/EGA17.CPI`: code pages 862, 864, 30033, 30034, 30039 and 30040, from `CPI/EGA17.CPX`.