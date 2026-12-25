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

/** A text block's layout within its box (D269): where the ink starts along the baseline, and how the
 *  justify's extra space spreads over the gaps between the drawn characters. */
typedef struct
{
    int offset;  ///< The ink's start within the block, along the baseline.
    int extra;   ///< The justify's extra space to spread over the gaps.
    int gaps;    ///< The gaps between the drawn characters.
} text_layout;

/** Computes the layout of ink @p ink_width pixels wide, drawn as @p chars characters, within a box
 *  @p box_width pixels wide, per @p alignment (D269). Without a box the ink starts at the block's
 *  start; a text wider than its box sticks out of it. */
static inline text_layout text_layout_compute(unsigned alignment, int box_width, int ink_width, int chars)
{
    text_layout l = {0, 0, 0};

    if(box_width <= 0) return l;

    switch(alignment & 3)
    {
        case SAP_TEXT_ALIGN_CENTER: l.offset = (box_width - ink_width) / 2; break;
        case SAP_TEXT_ALIGN_RIGHT:  l.offset = box_width - ink_width;       break;
        case SAP_TEXT_JUSTIFY:
            l.gaps = chars > 1 ? chars - 1 : 0;
            l.extra = box_width - ink_width;
            if(l.extra < 0) l.extra = 0;
            break;
        default: break;
    }

    return l;
}

/** The space the justify adds after the gap @p gap: the extra spread evenly, the remainder to the
 *  first gaps (D269). */
static inline int text_justify_share(const text_layout *l, int gap)
{
    if(l->gaps <= 0 || gap >= l->gaps) return 0;

    int share = l->extra / l->gaps;

    if(gap < l->extra % l->gaps) share += 1;

    return share;
}

#endif
