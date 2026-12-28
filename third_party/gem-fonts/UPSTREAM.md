# GEM's bitmap fonts

GEM's own bitmap fonts: the system fonts and GDOS's Swiss and Dutch in their sizes, imported
from a GEM source release under the GPL, for conversion to Sapphire's bitmap font format by
`tools/gemfonts` (D269).

## Origin

- **Release**: OpenGEM Release 7, a FreeGEM distribution, 9th January 2018
  (see `README-OpenGEM.txt`, copied from the release's `GEMAPPS/README.TXT`).
- **Copyright**: (C) 2001-2018 Shane Coughlan and the FreeGEM team; the font data itself
  derives from Digital Research's PC GEM (DR DOS era) font files, which the FreeGEM project
  redistributes under the GPL.
- **Source**: http://www.freegem.org (OpenGEM Release 7 binary distribution), directory
  `GEMAPPS/FONTS`. Downloaded 2026-02-14.
- **Licence**: GNU General Public License, version 2 or (at your option) any later version,
  as stated by the release itself in `README-OpenGEM.txt`; the full GPL v2 text the release
  carries is copied verbatim as `LICENSE-GPL-2.0.txt` (from the release's
  `GEMAPPS/GEMSYS/LICENSE.TXT`).

## Contents

### GDOS bitmap fonts (`.VGA`, VGA device)

PC GEM's GDOS bitmap font format (see `docs/sapphire/fonts.adoc` and `tools/gemfonts`):
a 152-byte header, a horizontal offset table, a character offset table and a 1bpp raster
form, raw or compressed (flags bit 0x20). Files whose character range does not fit one
section carry further sections chained through the header's next-set offset.

| File | Family | GDOS font ID | Point size | Sections |
|------|--------|--------------|------------|----------|
| `AA070GVP.VGA` | Swiss | 2 | 7 | 1 |
| `AA0100GV.VGA` | Swiss | 2 | 10 | 1 |
| `AA100GVP.VGA` | Swiss | 2 | 10 | 1 |
| `AA0140GV.VGA` | Swiss | 2 | 14 | 1 |
| `AA140GVP.VGA` | Swiss | 2 | 14 | 1 |
| `AA180GVP.VGA` | Swiss | 2 | 18 | 1 |
| `AA0200GV.VGA` | Swiss | 2 | 20 | 1 |
| `AA0280GV.VGA` | Swiss | 2 | 28 | 1 |
| `AA0360GV.VGA` | Swiss | 2 | 36 | 2 (chars 32-203, 204-225) |
| `AA360GVP.VGA` | Swiss | 2 | 36 | 1 |
| `AA0480GV.VGA` | Swiss | 2 | 48 | 2 (chars 32-131, 132-225) |
| `AI070GVP.VGA` | Dutch | 14 | 7 | 1 |
| `AI0100GV.VGA` | Dutch | 14 | 10 | 1 |
| `AI100GVP.VGA` | Dutch | 14 | 10 | 1 |
| `AI0140GV.VGA` | Dutch | 14 | 14 | 1 |
| `AI140GVP.VGA` | Dutch | 14 | 14 | 1 |
| `AI180GVP.VGA` | Dutch | 14 | 18 | 1 |
| `AI0200GV.VGA` | Dutch | 14 | 20 | 1 |
| `AI0280GV.VGA` | Dutch | 14 | 28 | 1 |
| `AI0360GV.VGA` | Dutch | 14 | 36 | 2 (chars 32-198, 199-225) |
| `AI360GVP.VGA` | Dutch | 14 | 36 | 1 |
| `AI0480GV.VGA` | Dutch | 14 | 48 | 3 (chars 32-127, 128-215, 216-225) |

The release ships two naming variants of several sizes (`AA0100GV.VGA` and `AA100GVP.VGA`,
etc.): identical headers and tables, rasters differing by scattered single pixels. Both are
imported as released; the converter treats them alike. Sizes 7 and 18 pt exist only in the
`GVP` variant, 20, 28 and 48 pt only in the `GV` variant, so together they cover 7-48 pt.
DOS64 also ships 72 pt, made by its build from the 36 pt files at twice their size
(`gemfonts --double`); no 72 pt file is imported.

Swiss (font ID 2) is GEM's Helvetica-like sans-serif, Dutch (font ID 14) its Times-like
serif. The release also carries these fonts for other devices (EGA, CGA, B30, ELQ, EPS, X20,
HPH) and outline (`.AFF`) fonts; only the VGA device and the system fonts below are imported.

`VGAFSTR.INF` is the release's own font assignment list for the VGA device, copied for
reference (it lists every section of the multi-section files with its seek offset).

### System fonts (`.PSF`)

`STANDARD.PSF`, `VIEWMAX.PSF`, `ROMAN.PSF`, `SANSERIF.PSF`, `MODERN.PSF`: Linux PSF1 console
fonts (magic `36 04`, mode 0, 16 bytes per character, 256 characters, 8x16 pixels) that
OpenGEM installs as GEM's system font choices.

## Format notes for the converter

Documented from Digital Research's own VDI source (DeltaSoft's `gdos.zip`, GPL-2.0,
`FONTS.A86`/`DECODE.A86`/`EQUATES.A86`) and verified against these files:

- Header 152 bytes, little-endian; flags at 66 (0x20 = compressed raster), table offsets at
  68/72/76 (section-relative), form width (bytes per row) at 80, form height at 82,
  next-set offset at 88 (absolute file offset, 0 = last section), compressed size at 150
  (bytes from the horizontal table offset to the end of the section's data).
- The offset table holds nchars+1 cumulative pixel columns: the raster form is a glyph
  atlas, glyph i occupying columns [off[i], off[i+1]) over all rows; the baseline row is
  the header's `top` field (offset 40).
- Compressed rasters are a bit stream (16-bit little-endian words read MSB-first, i.e.
  byte pairs swapped) of alternating zero-runs (prefix-coded lengths) and one-runs
  (unary), starting one imagined zero bit before the form, followed by a vertical XOR
  delta between rows that the decoder undoes top-down. See `tools/gemfonts/gdos.c`.
