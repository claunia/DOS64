# stb

- **Origin**: https://github.com/nothings/stb
- **Version**: master (downloaded 2026-12-25)
- **License**: public domain (or MIT where public domain is not recognized)
- **Files**:
  - `stb_image.h` v2.34 — image loader (PNG, JPEG, etc.), used for PNG icon decoding (D344)
  - `stb_image_write.h` v1.19 — image writer (PNG, BMP, etc.), used by the GEM .RSC converter tool
  - `stb_truetype.h` v1.28 — TrueType font renderer, used for system font rendering in Sapphire
- **Used by**: Sapphire's icon rendering — PNG icons in the `.icon` section are decoded with stb_image;
  the GEM .RSC converter writes PNGs with stb_image_write; Sapphire's text rendering uses stb_truetype
  to rasterize the Atascii Basic system font
