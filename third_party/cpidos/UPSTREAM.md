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
- `decompressed/EGA6.CPI`: code pages 899, 30008, 58210, 59829, 60258 and 60853, from `CPI/EGA6.CPX`.
- `decompressed/EGA7.CPI`: code pages 30011, 30013, 30014, 30017, 30018 and 30019, from `CPI/EGA7.CPX`.
- `decompressed/EGA8.CPI`: code pages 770, 773, 774, 775, 777 and 778, from `CPI/EGA8.CPX`.
- `decompressed/EGA9.CPI`: code pages 858, 860, 861, 863, 865 and 867, from `CPI/EGA9.CPX`.
- `decompressed/EGA10.CPI`: code pages 667, 668, 790, 852, 991 and 3845, from `CPI/EGA10.CPX`.
- `decompressed/EGA11.CPI`: code pages 858, 30000, 30001, 30004, 30007 and 30009, from `CPI/EGA11.CPX`.
- `decompressed/EGA12.CPI`: code pages 852, 858, 30003, 30029, 30030 and 58335, from `CPI/EGA12.CPX`.
- `decompressed/EGA13.CPI`: code pages 852, 895, 30002, 58152, 59234 and 62306, from `CPI/EGA13.CPX`.
- `decompressed/EGA14.CPI`: code pages 30006, 30012, 30015, 30016, 30020 and 30021, from `CPI/EGA14.CPX`.
- `decompressed/EGA15.CPI`: code pages 30023, 30024, 30025, 30026, 30027 and 30028, from `CPI/EGA15.CPX`.
- `decompressed/EGA16.CPI`: code pages 858, 3021, 30005, 30022, 30031 and 30032, from `CPI/EGA16.CPX`.
- `decompressed/EGA17.CPI`: code pages 862, 864, 30033, 30034, 30039 and 30040, from `CPI/EGA17.CPX`.
- `decompressed/EGA18.CPI`: code pages 856, 3846 and 3848, from `CPI/EGA18.CPX`.