# SKK-JISYO

The readings of Japanese words, with which the Japanese input method converts kana to kanji (decision D060).
`tools/nls/gen_ime.py` makes `\DOS64\FEPJA.DIC` from it at build time.

| Item     | Value
|----------|-------
| File     | `SKK-JISYO.ML`, the medium-large dictionary of the SKK input method
| Origin   | https://github.com/skk-dev/dict, `SKK-JISYO.ML`
| Version  | commit f415e667775957326de57a26ae891b155b567d6c (2019-04-27), the file's last change
| SHA-256  | `c171229dd49c1c48a3be4e245d767b1c6580c16d8406a3652483429e9beaad98`
| Authors  | Masahiko Sato, Hironobu Takahashi, the SKK Development Team and the others its header names
| License  | GPL-2.0-or-later (the file's header)
| Imported | 2026-12-16, unmodified

The file is in EUC-JP, as SKK keeps it. Each line gives a reading in hiragana and its words, most used first:
`かんじ /漢字/感じ/幹事/`. The okuri-ari entries, first, are the stems of words with okurigana followed by the first
letter of the okurigana's romaji (`かk /書/` for 書く); the okuri-nasi entries follow. The medium-large dictionary,
about 48,000 readings, was chosen over the large one (175,000) to keep the image small; GPL-2.0-or-later allows
DOS64, under GPL-3.0-or-later, to use it.