# Code page mappings

Unicode mappings of DOS code pages that Python's codecs do not have, which `tools/nls/gen_codepages.py` reads to
generate `lib/nls/src/codepages.c`. They give the code pages the FreeDOS keyboard layouts (`third_party/keyb_lay`) and
fonts (`third_party/cpidos`) use. Apple's mappings of the Macintosh encodings, which `tools/nls/gen_macencodings.py`
reads to generate `lib/nls/src/macencodings.c`, give AFP.IFS the names of AFP 2's servers (D398).

| Files                  | Origin | Version | License
|------------------------|--------|---------|--------
| `icu/*.ucm`            | ICU's charset data, https://github.com/unicode-org/icu-data, `charset/data/ucm` | commit 6eac2f4d349d9f4a0825103bb41845d8e5ab7add | Unicode License v3 (`icu/LICENSE`); the files' own notices say IBM and others
| `libiconv/cp853.h`     | GNU libiconv, https://git.savannah.gnu.org/git/libiconv.git, `lib/cp853.h` | commit 71d2eed23e94264abb1fff81a2caedff0a6ce170 | LGPL-2.1-or-later (`libiconv/COPYING.LIB`)
| `apple/*`              | Apple's mappings of the Mac OS legacy encodings, https://www.unicode.org/Public/MAPPINGS/VENDORS/APPLE/ | the files' version c02 or c03 of 2005-04-04 and 2005-04-05, downloaded 2026-12-25 | Unicode License v3 (`apple/LICENSE`), as unicode.org's Terms of Use give every data file under https://www.unicode.org/Public/; each file's own notice: "Copyright (c) 1994-2002, 2005 by Apple Computer, Inc., all rights reserved", with Apple's disclaimer of warranty
| `dosbox-staging/*`     | DOSBox Staging, https://github.com/dosbox-staging/dosbox-staging, `resources/mapping`, `resources/mapping-freedos.org` and `resources/mapping-wikipedia.org` | commit f293ff395acd917b175fb42ca36449a33c64a85b | GPL-2.0-or-later (`dosbox-staging/LICENSE`, `dosbox-staging/GPL-2.0.txt`)

Imported 2026-12-16, unmodified:

- `ibm-808_P100-1999.ucm`: code page 808, Cyrillic Russian with the euro.
- `ibm-848_P100-1999.ucm`: code page 848, Cyrillic Ukrainian with the euro.
- `ibm-849_P100-1999.ucm`: code page 849, Cyrillic Belarusian with the euro.
- `ibm-859_P100-1999.ucm`: code page 859, Latin-9.
- `ibm-872_P100-1999.ucm`: code page 872, Cyrillic South Slavic with the euro.
- `ibm-1131_P100-1997.ucm`: code page 1131, Cyrillic Belarusian.
- `cp853.h`: code page 853, Latin-3 (Maltese, Esperanto, Turkish).

Imported 2026-12-16 from DOSBox Staging, unmodified, for FreeDOS's own code pages (the 30000 series, 899, 58152,
58210, 58335, 59234, 59829, 60258, 60853, 62306) and the others of the CPIDOS fonts Python lacks (113, 667, 668,
770-778, 790, 851, 867, 895, 991, 1116-1119, 3012, 3021, 3845, 3846, 3848), whose tables DOSBox Staging wrote from
the fonts and published references:

- `mapping/MAIN.TXT`: the code pages, each with its bytes and the code page or file it extends.
- `mapping-freedos.org/CP_30000.TXT`, `CP_30006.TXT`, `CP_30034.TXT`: Saami, Vietnamese and Cherokee.
- `mapping-wikipedia.org/CP_773.TXT`, `CP_777.TXT`, `CP_778.TXT`, `CP_851.TXT`, `CP_899.TXT`, `CP_1117.TXT`,
  `CP_3021.TXT`, `CP_3848.TXT`: the tables those code pages extend.
- `LICENSE` and `GPL-2.0.txt`: DOSBox Staging's license notice and the GPL's text.

`tools/nls/codepages.py` checks those tables against the CPIDOS fonts and corrects them where the fonts show other
characters (D051).

Only the mapping data is used: the tables of 0x80-0xFF, from which DOS64's own tables are generated.

Imported 2026-12-25 from unicode.org, unmodified, for AFP 2's names in the Macintosh encoding nearest the DOS code
page: `ROMAN.TXT`, `CENTEURO.TXT` (Central European), `CYRILLIC.TXT`, `GREEK.TXT`, `TURKISH.TXT`, `ICELAND.TXT`,
`HEBREW.TXT`, `ARABIC.TXT`, `JAPANESE.TXT`, `CHINSIMP.TXT` (Simplified Chinese), `CHINTRAD.TXT` (Traditional Chinese)
and `KOREAN.TXT`, with Apple's `ReadMe.txt`. `LICENSE` is the Unicode License v3, from
https://www.unicode.org/license.txt.
unicode.org's Terms of Use (https://www.unicode.org/copyright.html) put every computer data file under
https://www.unicode.org/Public/ under that license "unless otherwise indicated by specific restriction, permission, or
license identified at the point of release"; Apple's files carry Apple's copyright, "all rights reserved", and a
disclaimer of warranty, and name no other license or restriction but the Apple logo's trademark (U+F8FF). Only the
mapping data is used: the generator takes each byte's or pair's Unicode character from them.