/* SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception */
/*
 * Sapphire: the DOS64 graphical environment's rotated text block transform (D269).
 *
 * Shared by the bitmap and the TrueType text paths, so a rotated block measures and draws
 * identically whichever font kind it uses.
 */

#ifndef SAP_TEXT_XFORM_H
#define SAP_TEXT_XFORM_H

#include "sap_font.h"

/** A rotated text block's transform (D269): it maps offsets within the unrotated block, @p a pixels of ink
 *  width and @p h of height, to screen positions, turning the block @p rotation quarter turns clockwise
 *  about its top-left corner, which stays at (@p x, @p y). */
typedef struct
{
    int      x, y;      ///< The block's top-left corner on screen.
    int      a, h;      ///< The unrotated block's ink width and height.
    unsigned rotation;  ///< Quarter turns clockwise, 0-3.
} text_xform;

/** Maps an unrotated block offset (@p dx, @p dy) to its screen position under @p xf's rotation (D269). */
static inline void text_map(const text_xform *xf, int dx, int dy, int *sx, int *sy)
{
    switch(xf->rotation & 3)
    {
        case SAP_TEXT_ROTATE_90:  *sx = xf->x + xf->h - 1 - dy; *sy = xf->y + dx;              break;
        case SAP_TEXT_ROTATE_180: *sx = xf->x + xf->a - 1 - dx; *sy = xf->y + xf->h - 1 - dy; break;
        case SAP_TEXT_ROTATE_270: *sx = xf->x + dy;              *sy = xf->y + xf->a - 1 - dx; break;
        default:                  *sx = xf->x + dx;              *sy = xf->y + dy;              break;
    }
}

#endif
