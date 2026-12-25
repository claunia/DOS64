# Font candidate evaluation (D269)

Task: find an open-source TrueType font that looks close enough to GEM's (for DOS)
system font to serve as DOS64's system-wide default for menus and dialogs, with a
licence that lets DOS64 redistribute it, and that stb_truetype reads.

GEM for DOS / ViewMAX used an 8x8 proportional sans-serif bitmap font, descended
from the Atari ST system font (GEM's origin platform). Candidates were compared on
licence, similarity to that font, and stb_truetype compatibility.

## Candidates seen

### Atascii Basic — TAKEN

- **Source**: https://codeberg.org/Dmian/font-atascii (Damian Vila), `fonts/Atascii-Basic.ttf`, v2.000
- **Licence**: SIL Open Font License 1.1 — permits redistribution, modification and
  bundling with both Apache-2.0 (Sapphire components) and GPL-3.0 (applications) code.
- **Similarity**: based on the Atari ASCII and Atari ST charsets. The Atari ST is GEM's
  home platform and its system font is the direct ancestor of the GEM for DOS font.
  8x8 pixel design with wide strokes, meant for low-resolution screens. Monospaced
  (every glyph advances exactly 1 em; a proportional `Atascii-Mono.ttf` variant also
  exists in the project). Covers Western European languages, Greek, Hebrew and legacy
  computing symbols.
- **stb_truetype**: reads it correctly; 19 host unit tests pass against the real font
  data (init, measure, draw, glyph cache, UTF-8 multibyte).
- **Why taken**: closest ancestry to GEM's font, most permissive licence, designed for
  exactly our use case (low-resolution pixel rendering).

### PxPlus IBM EGA 8x8 — left

- **Source**: The Ultimate Oldschool PC Font Pack v2.2 (VileR), https://int10h.org/oldschool-pc-fonts/
- **Licence**: CC BY-SA 4.0 — copyleft; share-alike obligations sit awkwardly next to
  the Apache-2.0-licensed Sapphire components and SDK bindings.
- **Similarity**: proportional variant of the IBM EGA BIOS font. Clean 8x8 pixel design
  but PC BIOS ancestry, not GEM/Atari ancestry; glyph shapes are the classic IBM PC ones.
- **Why left**: licence less compatible with the SDK's Apache-2.0 components, and the
  IBM BIOS look is further from GEM's font than the Atari ST descent.

### PxPlus IBM BIOS — left

- **Source**: same pack as above.
- **Licence**: CC BY-SA 4.0 (same concern).
- **Similarity**: proportional variant of the original IBM PC BIOS font; the most
  "PC-native" look of the three finalists, but again BIOS ancestry rather than GEM's.
- **Why left**: same licence concern; furthest from GEM's font of the three finalists.

### mem (oidoid) — left

- **Source**: https://github.com/oidoid/mem
- **Licence**: GNU AGPL 3.0 — strong network copyleft, incompatible with the SDK's
  Apache-2.0 licensing and a poor fit for an OS component.
- **Why left**: licence.

### Perfect DOS VGA 437 / Modern DOS 8x8 / Public Pixel — left

- **Sources**: dafont.com, fonts2u.com, opengameart.org.
- **Why left**: monospaced IBM VGA recreations (GEM's font was proportional); licences
  unclear or non-redistributable (dafont "free for personal use" variants); nothing they
  offer over the taken candidate.

### font-atascii full variant — noted

- The same project also ships `Atascii-Mono.ttf` (a different monospaced design) and a
  variant with legacy computing symbols. The Basic variant without the legacy symbols
  was chosen for the smaller size and because Sapphire's text rendering is UTF-8 based.

## Result

`third_party/fonts/Atascii-Basic.ttf` (SIL OFL 1.1, see `OFL.txt`), staged as
`C:\DOS64\SAPPHIRE\ATASCIIC.TTF` — a file of its own, read by SAPPHIRE.EXE at run
time, never built into the host or a program. Rasterized with stb_truetype v1.28
(`third_party/stb/stb_truetype.h`, public domain). It is the default font for menus,
dialogs and program text; the BIOS bitmap font remains the fallback when the file is
missing or unreadable. Rendered at the native 8-pixel size; the surface scale
(SAPPHIRE.INI `Scale=`) handles display scaling.

## Comparison on screen

The side-by-side comparison against GEM's own bitmap fonts (`STANDARD.SBF`,
`SWISS14.SBF`, `DUTCH14.SBF`) was done on a running DOS64 in LEMU: nine boots,
each candidate staged as the default font, at `Scale=` 1, 2 and 3, with the
screenshots kept in `onscreen/`. Method, findings and conclusions are written
down in `ONSCREEN.md`. In short: the host rasterizes the default outline font
at a fixed 8 pixels whatever the scale, so Atascii Basic (a pixel font designed
for 8 px) stays legible at every scale while Arimo and Tinos are mush at that
size and only become usable if the host rasterizes at a larger, scale-aware
size — follow-up work. The surface scale block-magnifies text instead of
rerasterizing it.

---

# Swiss and Dutch outline candidates (D269)

GEM's GDOS shipped two text typefaces besides the system font: **Swiss** (font ID 2, a
Helvetica-like sans-serif, the UI face) and **Dutch** (font ID 14, a Times-like serif, the
document face). FreeGEM/OpenGEM Release 7 (GPL-2.0+) ships both as bitmaps in
`GEMAPPS/FONTS/` (`AA*.<device>` = Swiss, `AI*.<device>` = Dutch, 8 sizes x 8 devices) and
as Nimbus outlines (`NSANS*.AFF`, `NSERF*.AFF`). The GDOS bitmap format was reverse-engineered
for the comparison: 84-byte header (id, point, name, first/last char, metrics, flags, three
table offsets, form width/height), a per-char horizontal offset table, a cumulative pixel
column table, and one 1bpp raster form (MSB first) holding every glyph.

The same sentence — "The quick brown fox jumps over the lazy dog 0123456789" — was rendered
in GEM's own 10pt bitmaps (decoded from the .VGA files) and in every outline candidate;
the image is `swiss-dutch-comparison.png` in this directory. GEM bitmaps are upscaled 2x
nearest; outlines are rendered at 26px with greyscale edges, so weight differs — judge
letterforms.

## Candidates seen

### Arimo — TAKEN for Swiss

- **Source**: https://github.com/googlefonts/Arimo, v1.33, Regular/Bold/Italic/BoldItalic
- **Licence**: SIL Open Font License 1.1 (embedded in the font and in `ARIMO-OFL.txt`;
  earlier releases were Apache 2.0, the current upstream is OFL 1.1)
- **Similarity**: metrically compatible with Arial; visually near-identical to Liberation
  Sans in the comparison. Clean Helvetica-line letterforms close to GEM's Swiss bitmap.
- **Why taken**: picked in the side-by-side comparison; OFL 1.1 matches the licence of the
  already-adopted Atascii Basic and permits redistribution with both Apache-2.0 components
  and GPL applications.

### Tinos — TAKEN for Dutch

- **Source**: https://github.com/googlefonts/Tinos, v1.340, Regular/Bold/Italic/BoldItalic
- **Licence**: SIL Open Font License 1.1 (embedded in the font and in `TINOS-OFL.txt`;
  earlier releases were Apache 2.0, the current upstream is OFL 1.1)
- **Similarity**: metrically compatible with Times New Roman; near-identical to Liberation
  Serif in the comparison. Times-line serifs close to GEM's Dutch bitmap.
- **Why taken**: picked in the side-by-side comparison; same licence reasoning as Arimo.

### Liberation Sans / Liberation Serif — left

- **Source**: liberationfonts/liberation-fonts v2.1.5 (Debian fonts-liberation2 2.1.5-1)
- **Licence**: SIL OFL 1.1
- **Why left**: visually near-identical to Arimo/Tinos in the comparison (all are
  Arial/Times metric clones); Arimo and Tinos were picked over them. Kept as equivalents
  if a substitute is ever needed.

### Nimbus Sans / Nimbus Roman — left

- **Source**: ArtifexSoftware/urw-base35-fonts (the fonts inside FreeGEM's own NSANS*/NSERF*
  .AFF outlines)
- **Licence**: AGPL-3.0 with font exception
- **Why left**: letter-for-letter what GEM shipped as outlines, but AGPL copyleft sits
  awkwardly next to the SDK's Apache-2.0 components; OFL candidates were preferred.
  Also CFF-outline OTF, which stb_truetype does not read.

### FreeSans / FreeSerif — left

- **Source**: GNU FreeFont 20120503 (ftp.gnu.org/gnu/freefont)
- **Licence**: GPL-3.0 with font exception
- **Why left**: rounder, wider letterforms further from GEM's bitmaps in the comparison;
  GPL copyleft less permissive than OFL.

## Decision record (2026-12-25, confirmed from the on-screen comparison)

Arimo and Tinos are adopted as the outline equivalents of GEM's Swiss and Dutch
families, staged in `\DOS64\SAPPHIRE`. They do **not** replace Atascii Basic:
the default font for menus and dialogs remains Atascii Basic, chosen from the
on-screen comparison in `ONSCREEN.md` — at the host's fixed 8-pixel
rasterization Atascii is the only candidate that stays legible at scales 1, 2
and 3, while Arimo and Tinos are mush at that size. Serving Arimo or Tinos as
defaults needs the host to rasterize the default font at a larger, scale-aware
size first; that is follow-up work. Font selection between the families is
future work (the text task's font system and the control panel).

Note (2026-12-25): the renderer switched from stb_truetype to FreeType with hinting, and the
default moved to a 16-pixel em, so the legibility reasoning above described the old unhinted path —
Arimo hinted at em 16 is now crisp and legible (see ONSCREEN.md's addendum and
`onscreen/vm-ft-arimo-scale1.png`). The decision to keep Atascii Basic as the default stands; it
was made for the pixel font's GEM look.
