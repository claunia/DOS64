# FreeType

- **Origin**: https://freetype.org — release tarball `freetype-2.15.0.tar.xz` from
  https://download.savannah.gnu.org/releases/freetype/
- **Version**: 2.15.0 (downloaded 2026-12-25)
- **License**: dual-licensed; DOS64 takes the **FreeType License (FTL)**, the BSD-style
  permissive option — see `docs/FTL.TXT` (the GPLv2 option is in `docs/GPLv2.TXT`, not taken).
  The FTL requires reproducing its copyright and license notices in copies and documentation,
  which this file and `docs/FTL.TXT` satisfy. Copyright 1996-2002, 2006 by David Turner,
  Robert Wilhelm, and Werner Lemberg; subsequent contributors as listed in the release.
- **Files**: `src/`, `include/`, `CMakeLists.txt`, `README`, `LICENSE.TXT`, the license
  texts in `docs/` and the three `builds/unix/` files its CMake build reads (`configure.raw`,
  `ftconfig.h.in`, `ftsystem.c`) are the unmodified release. Everything else in the tarball
  (other builds/, devel/, tests/, meson, autotools) is not vendored.
- **Local modifications** (the porter mechanism `docs/CUSTOMIZE` describes):
  - `include/freetype/config/ftmodule.h` registers only the SFNT container, the TrueType
    (glyf) driver and the smooth antialiased renderer. Every other format driver is dead
    code for DOS64 — `sap_ttf_check()` refuses any font that is not a TrueType glyf font
    before FreeType sees it — so registering it would only grow SAPPHIRE.EXE and widen the
    attack surface for fonts read from disk.
  - `include/freetype/config/ftoption.h` leaves `TT_CONFIG_OPTION_SUBPIXEL_HINTING`
    undefined, so the bytecode interpreter defaults to version 35 (classic full hinting in
    both axes, the crisp dark stems of Windows without ClearType) instead of version 40's
    ClearType-oriented subpixel mode.
  - The CMake build is invoked with `FT_DISABLE_ZLIB/BZIP2/PNG/HARFBUZZ/BROTLI` set, so no
    external compression or shaping library is needed.
- **Used by**: Sapphire's TrueType text rendering (`lib/sapphire/src/font.c`). FreeType runs
  the font's own TrueType hinting bytecode (interpreter v35), which snaps stems to the pixel grid
  — crisp dark text at UI sizes, where unhinted rendering gave grey mush. Compiled into
  SAPPHIRE.EXE and the host unit tests only; the SDK bindings `.APP` programs link never see it
  (D269, D403). The SDK's `FREETYPE` package (`sdk/libraries/freetype`, D567) is built from these
  sources too, with upstream's `ftmodule.h` and `ftoption.h` put back by its patch: update that patch with them.
