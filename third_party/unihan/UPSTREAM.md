# Unihan

The readings of the Han characters, with which the Korean and Chinese input methods find hanja and Chinese characters
(decision D060). `tools/nls/gen_ime.py` makes `\DOS64\FEPKO.DIC` and `\DOS64\FEPZH.DIC` from it at build time.

| Item     | Value
|----------|-------
| Package  | The Unihan database of Unicode 18.0.0, `Unihan.zip` (dated 2026-07-31)
| Origin   | https://www.unicode.org/Public/UCD/latest/ucd/Unihan.zip
| SHA-256  | `4c93ea9c1f636451729a840978f1667a53886af37ba854fdcce109721c63d43e` (the package)
| Authors  | Unicode, Inc. and the Ideographic Research Group
| License  | Unicode License v3 (`LICENSE`)
| Imported | 2026-12-16

Only the lines DOS64 needs are kept, in Unihan's own format, made with `tools/nls/import_unihan.py` from the package's
`Unihan_Readings.txt`, `Unihan_DictionaryLikeData.txt` and `Unihan_Variants.txt`: `Unihan_FEP.txt` has, for the
characters code pages 936, 949 and 950 have as pairs,

- `kMandarin`, `kXHC1983` and `kTGHZ2013`: their Mandarin readings, the last two with every reading of a character
  of several;
- `kHanyuPinlu`: the readings of the 3,799 most used characters, with how often each is used in the Xiandai Hanyu
  Pinlu Cidian, which orders the Chinese candidates;
- `kGradeLevel`: the school grade in which Hong Kong's children learn a character, which orders traditional
  characters the Pinlu Cidian does not count;
- `kSimplifiedVariant`: the simplified forms of traditional characters, whose frequencies they take;
- `kHangul`: the Hangul readings of hanja.

`LICENSE` is Unicode's own, unmodified.