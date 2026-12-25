# stb

- **Origin**: https://github.com/nothings/stb
- **Version**: master (downloaded 2026-12-25)
- **License**: public domain (or MIT where public domain is not recognized)
- **Files**:
  - `stb_image.h` v2.34 — image loader (PNG, JPEG, etc.), used for PNG icon decoding (D344)
  - `stb_image_write.h` v1.19 — image writer (PNG, BMP, etc.), used by the GEM .RSC converter tool
- **Used by**: Sapphire's icon rendering — PNG icons in the `.icon` section are decoded with stb_image;
  the GEM .RSC converter writes PNGs with stb_image_write
- **Removed**: `stb_truetype.h` v1.28 was Sapphire's TrueType renderer until 2026-12-25; it does no
  hinting, so small outline text rendered as grey mush. Replaced by FreeType (third_party/freetype,
  FTL license), which runs the font's hinting bytecode and snaps stems to the pixel grid.
