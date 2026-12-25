# Outline fonts compared on screen with GEM's bitmap fonts

Method and findings of the on-screen comparison required by the M34 roadmap
("Outline fonts that come with DOS64"). The candidate documents are in
`CANDIDATES.md`; this file records what was seen when the candidates were
compared against GEM's own bitmap fonts on a running DOS64.

## Method

A throwaway test program (`FONTCMP.APP`, not part of the repository) parsed
GEM's `.SBF` bitmap font files itself and blitted the string
`Hamburgfontstiv` with each GEM font, immediately followed by the same string
drawn through Sapphire's normal text path with the default outline font, so
both appear side by side on the same screen:

- `STANDARD.SBF` — GEM's system font, fixed 8x16 cell.
- `SWISS14.SBF` — GEM Swiss, proportional, 21-pixel cell height.
- `DUTCH14.SBF` — GEM Dutch, proportional, 21-pixel cell height.

For each boot, one candidate TrueType font was staged as
`C:\DOS64\SAPPHIRE\ATASCIIC.TTF` (the file name the host loads as its default
font at run time), and `SAPPHIRE.INI` set `Scale=` to 1, 2 or 3. Nine boots
were captured in LEMU (QEMU q35, 1280x800 framebuffer, 512 MiB) on the
known-good kernel, one screenshot per candidate per scale:

| Candidate (as default) | Scale 1 | Scale 2 | Scale 3 |
|---|---|---|---|
| Atascii Basic | `onscreen/atascii-scale1.png` | `onscreen/atascii-scale2.png` | `onscreen/atascii-scale3.png` |
| Arimo | `onscreen/arimo-scale1.png` | `onscreen/arimo-scale2.png` | `onscreen/arimo-scale3.png` |
| Tinos | `onscreen/tinos-scale1.png` | `onscreen/tinos-scale2.png` | `onscreen/tinos-scale3.png` |

## What was seen

**The host rasterizes the default outline font at a fixed 8 pixels.**
`load_default_font` in `apps/sapphire/host.c` calls
`sap_ttf_init(data, size, 8.0f)` whatever the display scale, so the outline
font's glyphs are always an 8-pixel rasterization; the surface scale then
multiplies each pixel into a block. GEM's bitmap fonts, blitted as bitmaps,
scale the same way. Nothing rerasterizes at larger scales.

**Scale 1 (1280x800 desktop, 1:1 pixels).** GEM's bitmaps draw crisply at
their native sizes: STANDARD at 8x16, SWISS14 and DUTCH14 at their 21-pixel
cells. The default outline font is far smaller than all of them — an 8-pixel
rasterization next to 16- and 21-pixel bitmaps. With Atascii Basic staged,
the outline text is small but perfectly legible: Atascii is a pixel font
designed for exactly this size, so its 8-pixel rasterization is clean. With
Arimo or Tinos staged, the same 8-pixel rasterization is mush: stems collapse,
counters fill in, and the string is barely readable. Arimo and Tinos are text
faces meant for 10-12 pt and up; at 8 pixels they have no room to render.

**Scale 2 (640x400 desktop, 2x2 blocks).** Everything block-doubles. GEM's
bitmaps show hard 2x2 blocks and stay crisp; the outline font is its 8-pixel
rasterization doubled, not a 16-pixel rerasterization. Atascii doubled still
reads cleanly. Arimo and Tinos doubled are legible-ish but visibly wrong:
the letterforms are those of an 8-pixel rasterization blown up, with the
mushiness of scale 1 magnified.

**Scale 3 (426x266 desktop, 3x3 blocks).** Same story tripled. GEM's bitmaps
show hard 3x3 blocks; the outline font is the 8-pixel rasterization tripled.
Atascii holds up; Arimo and Tinos do not.

**Size mismatch with GEM's Swiss and Dutch.** GEM's SWISS14 and DUTCH14 use
21-pixel cells; the default outline font renders at 8 pixels. Even where
Atascii is legible, it is not a like-for-like substitute in size for GEM's
proportional fonts — a host that wanted to offer Swiss/Dutch equivalents as
defaults would need to rasterize them at a larger size (16 px or more, or
scale-aware), which the current fixed 8-pixel host does not do.

## Conclusions drawn from the comparison

1. At the host's current fixed 8-pixel rasterization, **Atascii Basic is the
   only candidate that works as the default font** for menus, dialogs and
   program text; Arimo and Tinos are illegible at that size.
2. Arimo and Tinos remain the right outline equivalents of GEM's Swiss and
   Dutch (see `CANDIDATES.md`), but serving them as defaults needs a host
   change first: rasterize the default font at a larger, ideally scale-aware
   size instead of the fixed 8 pixels. That is follow-up work, not done here.
3. The surface scale block-magnifies text instead of rerasterizing it; sharp
   large text at scales 2 and 3 needs the same scale-aware rasterization.

The default for menus and dialogs chosen from this comparison is recorded in
`CANDIDATES.md`'s decision record.

## Addendum (2026-12-25): the renderer switched to FreeType

The comparison above was made with stb_truetype, which does no hinting; its legibility findings
described that renderer. The renderer is now FreeType (FTL license, vendored in
`third_party/freetype`), which runs the font's TrueType hinting bytecode (classic v35 interpreter)
and snaps stems to the pixel grid. `onscreen/ft-compare-1x.png` (and `ft-compare-4x.png`) shows the
same string at the same em sizes rendered three ways — the old stb path, FreeType unhinted, and
FreeType hinted: the hinted rows are dark and crisp where the old rows were grey mush, and Atascii
Basic is byte-identical in all three (a pixel font without instructions renders unhinted either
way). Two LEMU boots verify the new host in the VM at the 16-pixel em default:
`onscreen/vm-ft-atascii-scale1.png` (Atascii Basic as the default font) and
`onscreen/vm-ft-arimo-scale1.png` (Arimo staged as the default font) — Arimo hinted at em 16 is
crisp and fully legible in MAXVIEW, which the fixed-8-pixel stb rendering never achieved. The
default-font decision (Atascii Basic) is unchanged; see CANDIDATES.md's decision record.
