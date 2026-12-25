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

Screenshots of MAXVIEW with the Atascii Basic default font captured in LEMU (QEMU q35,
1280x800 framebuffer, 512 MiB) at each scale, set by `Scale=` in SAPPHIRE.INI:

- **Scale 1**: glyphs rasterized at the native 8 pixels, drawn 1:1. Text is crisp and
  legible; MAXVIEW's windows keep their Sapphire-pixel sizes, so they occupy the top-left
  of the 1280x800 desktop.
- **Scale 2**: each Sapphire pixel becomes a 2x2 display block (16-pixel-effective text).
  The 640x400 desktop fills the screen; this is the scale all earlier testing used.
- **Scale 3**: 3x3 blocks (24-pixel-effective text). The desktop is 426x266 Sapphire
  pixels, so MAXVIEW's layout extends past the right edge; glyphs stay sharp.

At every scale the font renders through the same path: stb_truetype rasterizes at 8
pixels and the surface scale multiplies each pixel, so glyphs stay pixel-sharp with no
blur. The side-by-side comparison against GEM's own bitmap fonts is blocked on the
"GEM's bitmap fonts (D269)" task, which imports GEM's system font from the GPL release;
when that lands, the comparison should be repeated and written down here.
