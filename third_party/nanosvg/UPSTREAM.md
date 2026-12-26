# nanosvg

- **Origin**: https://github.com/memononen/nanosvg
- **Version**: master (downloaded 2026-12-25)
- **License**: zlib (compatible with Apache-2.0 WITH LLVM-exception)
- **Files**: `nanosvg.h` (SVG parser), `nanosvgrast.h` (rasterizer)
- **Used by**: Sapphire's icon rendering (D344) — SVG icons in the `.icon` section are parsed and rasterized at the requested size
- **Changes**: `nanosvg.h` reads the plain numbers of a gradient in `objectBoundingBox` units (`x1`, `y1`, `x2`, `y2`,
  `cx`, `cy`, `fx`, `fy`, `r`) as fractions of the bounding box, as SVG says; upstream took them as pixels, and
  only percentages as fractions, so `y2="1"` drew a gradient one pixel long