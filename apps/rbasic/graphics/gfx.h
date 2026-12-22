// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file gfx.h
 * @brief RBASIC's graphics: QBasic's graphics screens as surfaces in memory, and their statements (D322).
 *
 * A screen is the state SCREEN, COLOR, PALETTE, VIEW and WINDOW leave, the graphics cursor, and its pages: one byte
 * an attribute (the number a pixel holds, what POINT returns), whatever the mode, as DOS64's surfaces have (D021).
 * What an attribute looks like is the palette's business: rbg_rgb() gives it, so that whoever shows the visible
 * page (the IDE's output screen, a compiled program's runtime) only copies bytes and looks colours up.
 *
 * Every statement returns 0 or QBasic's error number (common/errors.h's RB_ERR_...). Coordinates are what the program
 * gave, in its WINDOW's units when it has one; STEP makes them relative to the graphics cursor. Nothing here calls
 * DOS64.
 */

#ifndef RBASIC_GRAPHICS_GFX_H
#define RBASIC_GRAPHICS_GFX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/errors.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* QBasic's error numbers the graphics statements raise. They become common/errors.h's when the parts are merged. */
#define RBG_OK 0

#define RBG_MAX_PAGES 8  ///< The most pages a mode has (SCREEN 7 on a VGA).

    /** How a mode's palette gives colours to attributes. */
    typedef enum
    {
        RBG_COLORS_CGA,   ///< 16 colours, 0 to 15, as the CGA showed them: SCREEN 1, 2, 7 and 8.
        RBG_COLORS_EGA,   ///< The EGA's 64 colours, 0 to 63: SCREEN 9.
        RBG_COLORS_MONO,  ///< Monochrome, 0 to 8, levels off, on and bright, some blinking: SCREEN 10.
        RBG_COLORS_VGA,   ///< The VGA's 262,144 colours, 65536 * blue + 256 * green + red, 0 to 63 each: 11 to 13.
    } rbg_color_space;

    /** A graphics mode as QBasic sets it up on a VGA. */
    typedef struct rbg_mode
    {
        int             number;        ///< SCREEN's number.
        int             width;         ///< Pixels across.
        int             height;        ///< Pixels down.
        int             pages;         ///< Screen pages.
        int             planes;        ///< Bit planes in GET's arrays and PAINT's tiles: 4, 2 or 1.
        int             bits;          ///< Bits a pixel has in a plane: 1, 2 (SCREEN 1) or 8 (SCREEN 13).
        int             attributes;    ///< Attributes: 2, 4, 16 or 256.
        rbg_color_space colors;        ///< What PALETTE's colours are.
        int             text_columns;  ///< Text columns.
        int             text_rows;     ///< Text rows.
        int             char_height;   ///< Pixel lines a character cell has.
        int             aspect;        ///< CIRCLE's default aspect, in 1/256ths: 4/3 of the pixels' height to width.
        int             foreground;    ///< The colour drawn when none is given.
    } rbg_mode;

    /** What PUT does with the pixels under the image. */
    typedef enum
    {
        RBG_PUT_XOR,  ///< The default.
        RBG_PUT_PSET,
        RBG_PUT_PRESET,
        RBG_PUT_AND,
        RBG_PUT_OR,
    } rbg_put_action;

    /** LINE's shapes. */
    typedef enum
    {
        RBG_LINE,
        RBG_BOX,         ///< B.
        RBG_BOX_FILLED,  ///< BF.
    } rbg_line_shape;

    /** A coordinate pair as a statement gives it. */
    typedef struct rbg_coord
    {
        double x;
        double y;
        bool   step;  ///< STEP: relative to the graphics cursor.
    } rbg_coord;

    /**
     * What DRAW asks the interpreter for: X and "=" are followed by VARPTR$'s three bytes, a type and an address,
     * which only the interpreter can follow. Either function may be NULL, which makes X or "=" an error.
     */
    typedef struct rbg_draw_env
    {
        void *ctx;
        /** The string variable ref names, for X. Returns 0 or an error number. */
        int (*string)(void *ctx, const unsigned char ref[3], const char **text, size_t *length);
        /** The numeric variable ref names, for "=". Returns 0 or an error number. */
        int (*number)(void *ctx, const unsigned char ref[3], double *value);
    } rbg_draw_env;

    /** A screen: the mode, its pages, and what the graphics statements left. Read its fields, change them with the
     * functions below. */
    typedef struct rbg_screen
    {
        const rbg_mode *mode;                 ///< NULL in SCREEN 0: graphics statements but PALETTE are illegal.
        uint8_t        *page[RBG_MAX_PAGES];  ///< Each width * height attributes, row after row.
        int             active_page;          ///< Where statements draw.
        int             visual_page;          ///< What is shown.
        int32_t         palette[256];         ///< Each attribute's colour, as the mode's rbg_color_space says; in
                                              ///< SCREEN 0, the EGA's colour of each of the 16 text attributes.
        uint16_t        palette_set;          ///< SCREEN 1: attributes PALETTE gave a colour, which COLOR keeps.
        int             cga_palette;          ///< SCREEN 1: COLOR's palette, 0 or 1.
        int             foreground;           ///< COLOR's foreground: the colour drawn when none is given.
        int             draw_color;           ///< DRAW's colour: its C, or the last PSET, LINE, CIRCLE or PAINT's.
        /* VIEW, in absolute pixels; the whole screen when none is set. */
        bool            view_set;
        bool            view_screen;  ///< VIEW SCREEN: coordinates stay absolute.
        int             view_x1, view_y1, view_x2, view_y2;
        /* WINDOW. */
        bool            window_set;
        bool            window_screen;  ///< WINDOW SCREEN: y grows downwards.
        double          window_x1, window_y1, window_x2, window_y2;
        /* The graphics cursor: in pixels of the view's frame (relative to a VIEW's corner), and in WINDOW's units. */
        double          cursor_x, cursor_y;
        double          cursor_lx, cursor_ly;
        /* DRAW. */
        int             draw_scale;  ///< S: 4 is one pixel a unit.
        int             draw_angle;  ///< TA, or A times 90, in degrees.
    } rbg_screen;

    /** The mode SCREEN's number names, or NULL. */
    const rbg_mode *rbg_mode_info(int number);

    /** A screen in SCREEN 0, with the text mode's palette. */
    void rbg_init(rbg_screen *s);
    /** Frees a screen's pages. */
    void rbg_free(rbg_screen *s);

    /**
     * SCREEN mode, , apage, vpage. A mode of -1 keeps the mode, a page of -1 its default: apage 0 on a change of mode
     * and the active page otherwise; vpage apage when apage is given, else 0 on a change of mode and the page shown. A
     * new mode clears its pages, resets the palette, COLOR, VIEW, WINDOW and DRAW's state, and puts the graphics cursor
     * in the middle; the same mode changes only the pages.
     */
    int      rbg_screen_set(rbg_screen *s, int mode, int apage, int vpage);
    /** COLOR: foreground and background (SCREEN 7 to 10), foreground (12, 13), background and palette (SCREEN 1). */
    int      rbg_color(rbg_screen *s, bool has_first, long first, bool has_second, long second);
    /**
     * PALETTE attribute, colour. A colour of -1 leaves the attribute as it is. In SCREEN 0 it takes attributes 0 to 15
     * and the EGA's colours, 0 to 63, as QBasic does on a VGA.
     */
    int      rbg_palette(rbg_screen *s, long attribute, long color);
    /**
     * PALETTE without arguments: the mode's own colours. Whoever keeps SCREEN 0 calls it when the text mode is set up
     * again in SCREEN 0 (WIDTH with other columns or rows, SCREEN 0 with a page), as QBasic resets the palette then.
     */
    int      rbg_palette_reset(rbg_screen *s);
    /**
     * PALETTE USING: one colour an attribute, from the array's element on; -1 leaves one as it is. Every colour is
     * checked before any changes, as on QBasic.
     */
    int      rbg_palette_using(rbg_screen *s, const int32_t *colors, size_t count);
    /** The colour an attribute shows, as 0xRRGGBB, SCREEN 0's too; blink chooses SCREEN 10's second phase. */
    uint32_t rbg_rgb(const rbg_screen *s, int attribute, bool blink);
    /** PCOPY source, destination. */
    int      rbg_pcopy(rbg_screen *s, int source, int destination);
    /** CLS's part in a graphics mode: clears the viewport and puts the graphics cursor in its middle. */
    int      rbg_cls(rbg_screen *s);

    /** VIEW [[SCREEN] (x1, y1)-(x2, y2) [, colour [, border]]]; set false for VIEW alone. */
    int rbg_view(rbg_screen *s, bool set, bool screen, double x1, double y1, double x2, double y2, bool has_color,
                 long color, bool has_border, long border);
    /** WINDOW [[SCREEN] (x1, y1)-(x2, y2)]; set false for WINDOW alone. */
    int rbg_window(rbg_screen *s, bool set, bool screen, double x1, double y1, double x2, double y2);
    /** PMAP(value, function). */
    int rbg_pmap(const rbg_screen *s, double value, long function, double *result);
    /** POINT(x, y): the attribute, or -1 outside the viewport. */
    int rbg_point(const rbg_screen *s, double x, double y, long *result);
    /** POINT(n): the graphics cursor, 0 and 1 in pixels, 2 and 3 in WINDOW's units. */
    int rbg_point_cursor(const rbg_screen *s, long n, double *result);

    /** PSET (PRESET when reset) coord [, colour]. */
    int rbg_pset(rbg_screen *s, rbg_coord at, bool has_color, long color, bool reset);
    /** LINE [from] - to [, colour [, B|BF [, style]]]; without from, from the graphics cursor. */
    int rbg_line(rbg_screen *s, const rbg_coord *from, rbg_coord to, bool has_color, long color, rbg_line_shape shape,
                 bool has_style, long style);
    /** CIRCLE centre, radius [, colour [, start [, end [, aspect]]]]. */
    int rbg_circle(rbg_screen *s, rbg_coord centre, double radius, bool has_color, long color, bool has_start,
                   double start, bool has_end, double end, bool has_aspect, double aspect);
    /**
     * PAINT coord [, colour or tile [, border [, background]]]: a tile when tile is not NULL, else the colour; a
     * background of NULL is none.
     */
    int rbg_paint(rbg_screen *s, rbg_coord at, bool has_color, long color, const uint8_t *tile, size_t tile_length,
                  bool has_border, long border, const uint8_t *background, size_t background_length);
    /** DRAW commands. */
    int rbg_draw(rbg_screen *s, const char *commands, size_t length, const rbg_draw_env *env);

    /** The bytes GET stores for an image of width by height pixels: the header and the rows. */
    size_t rbg_image_size(const rbg_screen *s, int width, int height);
    /** GET (x1, y1)-(x2, y2), array: into buffer, the array's bytes from the element given on (capacity of them). */
    int    rbg_get(rbg_screen *s, rbg_coord from, rbg_coord to, uint8_t *buffer, size_t capacity);
    /** PUT (x, y), array [, action]: from buffer, the array's bytes from the element given on. */
    int    rbg_put(rbg_screen *s, rbg_coord at, const uint8_t *buffer, size_t length, rbg_put_action action);

#ifdef __cplusplus
}
#endif

#endif