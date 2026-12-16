# GNU Unifont

Glyphs of 16 lines for the console's double-byte code pages, 932 (Japanese), 936 (Simplified Chinese), 949 (Korean)
and 950 (Traditional Chinese), from which `tools/nls/gen_dbcs_font.py` makes `\DOS64\DBCSFONT.SYS` (decision D056).

| Item     | Value
|----------|-------
| Package  | GNU Unifont 18.0.02, `unifont-18.0.02.tar.gz`
| Origin   | https://ftp.gnu.org/gnu/unifont/unifont-18.0.02/
| SHA-256  | `a36f000d6f465880a285c0b9aa45bcbed66fb9a217e9d593efc81e8b7066f8c7` (the package)
| Authors  | Roman Czyborra, Paul Hardy and the Unifont contributors (see below)
| License  | GPL-2.0-or-later with the GNU font embedding exception, or OFL-1.1 (`COPYING`, `OFL-1.1.txt`)
| Imported | 2026-12-16

The license is the user's choice of the two; DOS64 takes the glyphs under GPL-2.0-or-later, which GPL-3.0-or-later
allows. The CJK ideographs come from Wen Quan Yi's glyphs, and unifont_jp's Japanese forms from the public domain
Izumi16 (izmg16) font, both under Unifont's license.

Only the glyphs DOS64 needs are kept, made from the package's precompiled `font/precompiled/unifont-18.0.02.hex`
(SHA-256 `4c69f0b8eaa326ff60604a12f41dea810941be7b6458737162df44d8de8d5f1a`) and `unifont_jp-18.0.02.hex`
(`1d538cbf923cfb78ff3ec95fcb7fb65e60d21f92b10320dfa73f6687266a7abb`) with `tools/nls/import_unifont.py`, in Unifont's
own `.hex` format (the code point, a colon, and the bitmap: 32 hexadecimal digits for 8x16 glyphs, 64 for 16x16 ones):

- `unifont-dbcs.hex`: the glyphs of every character the single bytes and pairs of the four code pages have, 33,745 of
  them. Code page 932's 1,880 user-defined characters (U+E000-U+E757) have none.
- `unifont_jp-932.hex`: unifont_jp's glyphs of code page 932's characters where they differ from Unifont's, 6,659 of
  them, so that Japanese text shows Japanese forms of the ideographs.

`COPYING` and `OFL-1.1.txt` are the package's own, unmodified.