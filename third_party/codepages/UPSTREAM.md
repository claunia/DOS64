# Code page mappings

Unicode mappings of DOS code pages that Python's codecs do not have, which `tools/nls/gen_codepages.py` reads to
generate `lib/nls/src/codepages.c`. They give the code pages the FreeDOS keyboard layouts (`third_party/keyb_lay`) and
fonts (`third_party/cpidos`) use.

| Files                  | Origin | Version | License
|------------------------|--------|---------|--------
| `icu/*.ucm`            | ICU's charset data, https://github.com/unicode-org/icu-data, `charset/data/ucm` | commit 6eac2f4d349d9f4a0825103bb41845d8e5ab7add | Unicode License v3 (`icu/LICENSE`); the files' own notices say IBM and others
| `libiconv/cp853.h`     | GNU libiconv, https://git.savannah.gnu.org/git/libiconv.git, `lib/cp853.h` | commit 71d2eed23e94264abb1fff81a2caedff0a6ce170 | LGPL-2.1-or-later (`libiconv/COPYING.LIB`)

Imported 2026-12-16, unmodified:

- `ibm-808_P100-1999.ucm`: code page 808, Cyrillic Russian with the euro.
- `ibm-848_P100-1999.ucm`: code page 848, Cyrillic Ukrainian with the euro.
- `ibm-849_P100-1999.ucm`: code page 849, Cyrillic Belarusian with the euro.
- `ibm-859_P100-1999.ucm`: code page 859, Latin-9.
- `ibm-872_P100-1999.ucm`: code page 872, Cyrillic South Slavic with the euro.
- `ibm-1131_P100-1997.ucm`: code page 1131, Cyrillic Belarusian.
- `cp853.h`: code page 853, Latin-3 (Maltese, Esperanto, Turkish).

Only the mapping data is used: the tables of 0x80-0xFF, from which DOS64's own tables are generated.
