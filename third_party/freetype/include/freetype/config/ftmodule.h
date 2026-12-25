/*
 * This file registers the FreeType modules compiled into the library.
 *
 * If you use GNU make, this file IS NOT USED!  Instead, it is created in
 * the objects directory (normally `<topdir>/objs/`) based on information
 * from `<topdir>/modules.cfg`.
 *
 * Please read `docs/INSTALL.ANY` and `docs/CUSTOMIZE` how to compile
 * FreeType without GNU make.
 *
 */

/* DOS64 local modification (see third_party/freetype/UPSTREAM.md): only the
 * SFNT container, the TrueType (glyf) driver and the antialiased smooth
 * renderer are registered.  Every other format driver is dead code for
 * DOS64 — sap_ttf_check() refuses any font that is not a TrueType glyf font
 * before FreeType sees it — so registering it would only grow SAPPHIRE.EXE
 * and widen the attack surface for fonts read from disk.  Unregistered
 * modules are not linked out of the static library. */
FT_USE_MODULE( FT_Driver_ClassRec, tt_driver_class )
FT_USE_MODULE( FT_Module_Class, sfnt_module_class )
FT_USE_MODULE( FT_Renderer_Class, ft_smooth_renderer_class )

/* EOF */
