// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sapphire.h
 * @brief Sapphire, DOS64's library for graphical programs (D251, D269, D343, D402): drawing, windows and events,
 * controls and resources, as GEM's VDI and AES gave theirs, with an API of its own.
 *
 * Programs include <sapphire/sapphire.h> and link the bindings (sdk/sapphire). The host, SAPPHIRE.EXE, maps the
 * program's .APP into its address space (D403) and passes a sap_host_api function table to its entry point: the
 * bindings call through the table, and the host carries each call out with the components of lib/sapphire. One
 * thread, one address space, no pipes (D343, D402).
 *
 * sap_init() takes the table the host passed and gives the sap_handle every other call takes. sap_exit() disconnects.
 *
 * The layers, each with its header:
 * - <sapphire/draw.h>: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 * - <sapphire/window.h>: windows with their parts, the desktop, and one wait for every event.
 * - <sapphire/control.h>: trees of objects, menus, dialogs, alerts.
 * - <sapphire/resource.h>: the .rsrc trees and .icon sections of D344.
 */

#ifndef DOS64_SDK_SAPPHIRE_SAPPHIRE_H
#define DOS64_SDK_SAPPHIRE_SAPPHIRE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The connection to the host, which sap_init() gives and sap_exit() takes back. */
    typedef struct sap_handle sap_handle;

    /* ----- The host API table (D343, D402, D403). */

    /* Forward declarations of the opaque handle types, defined in the layer headers below. */
    typedef struct sap_surface sap_surface;
    typedef struct sap_bitmap sap_bitmap;
    typedef struct sap_font sap_font;
    typedef struct sap_window sap_window;
    typedef struct sap_save sap_save;
    typedef struct sap_object sap_object;

    /** A colour: red, green, blue, alpha, 8 bits each (D269). */
    typedef struct
    {
        uint8_t r, g, b, a;
    } sap_colour;

    /** A rectangle: x, y, width, height. */
    typedef struct
    {
        int x, y, w, h;
    } sap_rect;

    /** What a scroll bar shows: @p first of @p total lines, @p visible at once. Mirrors the host's
     *  sap_scroll field for field (D403). */
    typedef struct
    {
        int total, visible, first;
    } sap_scroll;

    /** A point. */
    typedef struct
    {
        int x, y;
    } sap_point;

    /** An 8x8 pattern: a byte a row, bit 7 its left pixel. */
    typedef struct
    {
        uint8_t rows[8];
    } sap_pattern;

    /** A 1-bit image: mask says which pixels are drawn, image which take the foreground. */
    typedef struct
    {
        int            width, height;
        const uint8_t *mask;
        const uint8_t *image;
    } sap_1bit_bitmap;

    /** How a line is drawn by sap_draw_line_styled(); a style repeats every 8 pixels. */
    typedef enum
    {
        SAP_LINE_SOLID,   ///< A continuous line.
        SAP_LINE_DOTTED,  ///< Every other pixel.
        SAP_LINE_DASHED,  ///< Long dashes.
        SAP_LINE_DASHDOT  ///< A dash, a gap, a dot, a gap.
    } sap_line_style;

    /** Event kinds (D402). */
    typedef enum
    {
        SAP_EVENT_NONE,
        SAP_EVENT_KEY,
        SAP_EVENT_MOUSE,
        SAP_EVENT_ENTER,
        SAP_EVENT_LEAVE,
        SAP_EVENT_TIMER,
        SAP_EVENT_REDRAW,
        SAP_EVENT_TOPPED,
        SAP_EVENT_CLOSED,
        SAP_EVENT_MOVED,
        SAP_EVENT_SIZED,
        SAP_EVENT_SCROLLED,
        SAP_EVENT_MENU,
        SAP_EVENT_MESSAGE,
        /** A pull-down menu is opening, or its title changes: its command is the title's index. The host draws
         *  the pull-down when the program next waits, so the program can bring its items up to date first (D528). */
        SAP_EVENT_MENU_OPEN
    } sap_event_kind;

    /** An event (D402). */
    typedef struct
    {
        sap_event_kind kind;
        sap_window    *window;
        int            x, y;
        uint8_t        buttons;
        uint16_t       key;
        uint8_t        modifiers;
        sap_rect       rect;
        int            command;
        int            timer_id;
        void          *data;
        int            data_size;
    } sap_event;

    /** The parts of a window (D402), as SAP_EVENT_SCROLLED names the part scrolled in its rectangle's x.
     *  Keep in the same order as the host's sap_window_part in lib/sapphire/src/sap_window.h. */
    typedef enum
    {
        SAP_PART_NONE,
        SAP_PART_TITLE,
        SAP_PART_CLOSE,
        SAP_PART_FULL,
        SAP_PART_MINIMIZE,
        SAP_PART_MOVE,
        SAP_PART_SIZE,
        SAP_PART_INFO,
        SAP_PART_UP,
        SAP_PART_DOWN,
        SAP_PART_PAGE_UP,
        SAP_PART_PAGE_DOWN,
        SAP_PART_VSLIDER,
        SAP_PART_LEFT,
        SAP_PART_RIGHT,
        SAP_PART_PAGE_LEFT,
        SAP_PART_PAGE_RIGHT,
        SAP_PART_HSLIDER,
        SAP_PART_CONTENT
    } sap_window_part;

    /** The resource types (D344). */
    typedef enum
    {
        SAP_RESTYPE_TREE = 1,
        SAP_RESTYPE_MENU = 2,
        SAP_RESTYPE_STRING = 3,
        SAP_RESTYPE_IMAGE = 4,
        SAP_RESTYPE_CURSOR = 6,
        SAP_RESTYPE_FONT = 7,
        SAP_RESTYPE_DATA = 8
    } sap_resource_type;

    /* ----- Text attributes (D269), mirroring the host's own sap_text_attr field for field. */

    /** The text effects, as GEM's vst_effects gave them: a bitmask for sap_text_attr's effects. */
    #define SAP_TEXT_BOLD       0x01u  ///< Thickened: every ink pixel is also plotted one to the right.
    #define SAP_TEXT_LIGHT      0x02u  ///< Thinned: only every other ink pixel is plotted.
    #define SAP_TEXT_ITALIC     0x04u  ///< Slanted: the upper rows shift right.
    #define SAP_TEXT_UNDERLINED 0x08u  ///< A line under the text.
    #define SAP_TEXT_OUTLINED   0x10u  ///< Hollow: only the ink's edge pixels are plotted.

    /** The right-angle rotations, as GEM's vst_rotation gave them in tenths of degrees: quarter turns
     *  clockwise, for sap_text_attr's rotation. */
    #define SAP_TEXT_ROTATE_0   0u
    #define SAP_TEXT_ROTATE_90  1u  ///< The text reads top to bottom.
    #define SAP_TEXT_ROTATE_180 2u  ///< The text reads right to left, upside down.
    #define SAP_TEXT_ROTATE_270 3u  ///< The text reads bottom to top.

    /** The text alignments within the attr's box. */
    #define SAP_TEXT_ALIGN_LEFT   0u
    #define SAP_TEXT_ALIGN_CENTER 1u
    #define SAP_TEXT_ALIGN_RIGHT  2u
    #define SAP_TEXT_JUSTIFY      3u  ///< The characters spread so the text fills the box.

    /** The text encodings. */
    #define SAP_TEXT_ENCODING_DEFAULT   0u  ///< Each path's own: bitmap bytes are code-page codes, TrueType text is UTF-8.
    #define SAP_TEXT_ENCODING_CODEPAGE  1u  ///< The bytes are codes of the attr's code page.
    #define SAP_TEXT_ENCODING_UTF8      2u  ///< The text is UTF-8.

    /** Attributes for sap_draw_text_ex() and sap_draw_text_measure_ex() (D269). NULL means the defaults.
     *  The host reads this struct in the program's memory (D403), so it mirrors the host's own
     *  sap_text_attr field for field. */
    typedef struct
    {
        unsigned effects;    ///< A bitmask of SAP_TEXT_*.
        unsigned rotation;   ///< A SAP_TEXT_ROTATE_* value: quarter turns clockwise.
        unsigned alignment;  ///< A SAP_TEXT_ALIGN_* value; needs box_width to take effect.
        int      box_width;  ///< The box to align within, in Sapphire pixels; 0: no box.
        unsigned encoding;   ///< A SAP_TEXT_ENCODING_* value.
        uint16_t codepage;   ///< The code page for the encoding; 0: 437, the system's default.
    } sap_text_attr;

    /** The longest family or style name sap_font_info holds, with its terminating zero. */
    #define SAP_FONT_NAME_SIZE 64
    /** The longest file name sap_font_info holds, with its terminating zero. */
    #define SAP_FONT_FILE_SIZE 256

    /** A TrueType or OpenType font installed in Sapphire's FONTS directory, as sap_font_enumerate() reports it
     *  (D525). The host writes it in the program's memory, so its layout is part of the program's binary
     *  interface (D403). */
    typedef struct
    {
        char family[SAP_FONT_NAME_SIZE]; ///< The family's name from the font, e.g. "Arimo".
        char style[SAP_FONT_NAME_SIZE];  ///< The style's name from the font, e.g. "Bold Italic".
        char file[SAP_FONT_FILE_SIZE];   ///< The file's name, which sap_font_load() takes as a bare name.
    } sap_font_info;

    /* ----- The system theme (D269), mirroring the host's own sap_theme field for field. */

    /** The built-in theme presets, in the order the Color Schemes dialog lists them. */
    #define SAP_THEME_PRESET_DEFAULT    0 ///< The default theme, the purples-and-pinks scheme (D454).
    #define SAP_THEME_PRESET_VIEWMAX    1 ///< The classic ViewMAX Color scheme the default theme was (D454).
    #define SAP_THEME_PRESET_FREEGEM    2 ///< FreeGEM/OpenGEM's classic look.
    #define SAP_THEME_PRESET_MONOCHROME 3 ///< DR DOS 6's eight colour sets.
    #define SAP_THEME_PRESET_COLOR      4
    #define SAP_THEME_PRESET_LCD_PLASMA 5
    #define SAP_THEME_PRESET_BRIGHT     6
    #define SAP_THEME_PRESET_PASTEL     7
    #define SAP_THEME_PRESET_PASTURE    8
    #define SAP_THEME_PRESET_TRAD       9
    #define SAP_THEME_PRESET_SUNSET     10
    #define SAP_THEME_PRESET_COUNT      11

    /** The colours and patterns things are drawn with, which the themes change (D269). One theme is chosen
     *  for the whole of DOS64 and used by every program. The host reads this struct in the program's memory
     *  (D403), so it mirrors the host's own sap_theme field for field. */
    typedef struct
    {
        sap_colour  text, paper;
        sap_colour  mnemonic;
        sap_colour  highlight, shadow;
        sap_pattern desktop_pattern;
        sap_colour  desktop_fg, desktop_bg;
        sap_pattern face_pattern;
        sap_colour  face_fg, face_bg;
        sap_pattern title_pattern;
        sap_colour  title_fg, title_bg;
        sap_pattern inactive_pattern;
        sap_colour  inactive_fg, inactive_bg;
        sap_pattern info_pattern;
        sap_colour  info_fg, info_bg;
        sap_pattern track_pattern;
        sap_colour  track_fg, track_bg;
    } sap_theme;

    /**
     * The host's function table (D343, D402, D403). SAPPHIRE.EXE fills this in and passes it to the .APP's entry
     * point. The bindings call through it; the host carries each call out with the components of lib/sapphire.
     *
     * The first argument of every function is the host's context pointer, which the host sets in @c ctx and the
     * bindings pass back unchanged. Opaque handles (sap_surface*, sap_bitmap*, sap_font*, sap_window*, sap_save*)
     * are the host's, and the bindings pass them back unchanged. Object trees (sap_object*) are the program's, and
     * the host reads them in the program's memory (D403).
     */
    typedef struct sap_host_api
    {
        /** The host's context, passed as the first argument to every function below. */
        void *ctx;

        /* ----- Screen. */

        /** The screen surface, in Sapphire's pixels. */
        sap_surface *(*draw_screen)(void *ctx);

        /* ----- Drawing. */

        void (*draw_clip)(void *ctx, sap_rect r);
        void (*draw_unclip)(void *ctx);
        void (*draw_pixel)(void *ctx, int x, int y, sap_colour colour);
        void (*draw_fill)(void *ctx, sap_rect r, sap_colour colour);
        void (*draw_hline)(void *ctx, int x, int y, int w, sap_colour colour);
        void (*draw_vline)(void *ctx, int x, int y, int height, sap_colour colour);
        void (*draw_frame)(void *ctx, sap_rect r, int thickness, sap_colour colour);
        void (*draw_line)(void *ctx, int x0, int y0, int x1, int y1, sap_colour colour);
        void (*draw_round_box)(void *ctx, sap_rect r, int radius, sap_colour colour);
        void (*draw_disc)(void *ctx, int cx, int cy, int r, sap_colour colour);
        void (*draw_circle)(void *ctx, int cx, int cy, int r, sap_colour colour);
        void (*draw_ellipse)(void *ctx, sap_rect r, sap_colour colour);
        void (*draw_polygon)(void *ctx, const sap_point *points, int count, sap_colour colour);
        void (*draw_polyline)(void *ctx, const sap_point *points, int count, sap_colour colour);
        void (*draw_invert)(void *ctx, sap_rect r);
        void (*draw_flush)(void *ctx, sap_rect r);
        sap_colour (*draw_get_pixel)(void *ctx, int x, int y);
        void (*draw_pattern_fill)(void *ctx, sap_rect r, const sap_pattern *pattern, sap_colour foreground,
                                  sap_colour background);
        void (*draw_pattern_fill_over)(void *ctx, sap_rect r, const sap_pattern *pattern, sap_colour foreground);
        void (*draw_dotted_hline)(void *ctx, int x, int y, int w, sap_colour colour);

        /* ----- SVG rendering (D344). */

        /** Renders SVG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels.
         *  Returns 0 on success, -1 when the SVG cannot be parsed. */
        int (*draw_svg)(void *ctx, const char *svg_data, int svg_size, int x, int y, int width, int height);

        /* ----- PNG rendering (D344). */

        /** Renders PNG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels.
         *  Returns 0 on success, -1 when the PNG cannot be decoded. */
        int (*draw_png)(void *ctx, const unsigned char *png_data, int png_size, int x, int y, int width, int height);

        /* ----- Text. */

        int (*draw_text)(void *ctx, sap_font *font, int x, int y, const char *text, size_t length,
                         sap_colour foreground, sap_colour background);
        void (*draw_text_measure)(void *ctx, sap_font *font, const char *text, size_t length, int *w, int *height);

        /* ----- Bitmaps. */

        sap_bitmap *(*draw_bitmap_new)(void *ctx, int w, int height);
        void (*draw_bitmap_free)(void *ctx, sap_bitmap *b);
        void (*draw_copy)(void *ctx, int x, int y, sap_rect r);
        sap_bitmap *(*draw_bitmap_upload)(void *ctx, const sap_1bit_bitmap *b);
        void (*draw_bitmap_draw)(void *ctx, sap_bitmap *b, int x, int y, sap_colour foreground,
                                 sap_colour background);

        /* ----- Save and restore. */

        sap_save *(*draw_save)(void *ctx, sap_rect r);
        void (*draw_restore)(void *ctx, sap_save *save, sap_rect r);
        void (*draw_save_free)(void *ctx, sap_save *save);

        /* ----- Fonts. */

        sap_font *(*font_upload)(void *ctx, int height, const uint8_t *glyphs);
        void (*font_free)(void *ctx, sap_font *f);

        /* ----- Events. */

        void (*event_wait)(void *ctx, sap_event *e, unsigned milliseconds);
        void (*event_timer)(void *ctx, int timer_id, unsigned milliseconds);

        /* ----- Windows. */

        sap_window *(*window_create)(void *ctx, sap_rect r, const char *title);
        void (*window_destroy)(void *ctx, sap_window *w);
        void (*window_show)(void *ctx, sap_window *w, bool show);
        void (*window_top)(void *ctx, sap_window *w);
        void (*window_lower)(void *ctx, sap_window *w);
        void (*window_set_plain)(void *ctx, sap_window *w, bool plain);
        void (*window_move)(void *ctx, sap_window *w, int x, int y);
        void (*window_size)(void *ctx, sap_window *w, int width, int height);
        void (*window_set_title)(void *ctx, sap_window *w, const char *title);
        sap_rect (*window_content)(void *ctx, sap_window *w);

        /* ----- Draw target (D402): drawing goes to a window's content area, clipped to its visible part. */

        void (*draw_set_window)(void *ctx, sap_window *w);
        void (*draw_clear_window)(void *ctx);

        /* ----- Inter-program messages (D402). */

        void (*send_message)(void *ctx, sap_window *target, const void *data, int size);

        /* ----- Menus and dialogs. */

        void (*menu_bar_set)(void *ctx, const sap_object *tree);
        int (*dialog_run)(void *ctx, sap_object *tree);
        int (*dialog_alert)(void *ctx, int icon, const char *text, const char *buttons, int default_button);

        /* ----- Resources. */

        const char *(*resource_string)(void *ctx, int table_id, int string_id);
        const void *(*resource_data)(void *ctx, sap_resource_type type, int number, size_t *size);
        sap_font *(*resource_font)(void *ctx, int resource_id);
        void (*resource_font_free)(void *ctx, sap_font *f);
        sap_bitmap *(*resource_image)(void *ctx, int resource_id);
        sap_bitmap *(*resource_icon)(void *ctx, int icon_id, int width, int height);

        /* ----- Text with attributes (D269), appended so older programs' tables keep their layout. */

        /** Draws text with @p attr's effects, rotation, box and encoding (NULL: the defaults); returns
         *  the pen's x after it, or, under a rotation, the x just past the rotated block's right edge. */
        int (*draw_text_ex)(void *ctx, sap_font *font, int x, int y, const char *text, size_t length,
                            sap_colour foreground, sap_colour background, const sap_text_attr *attr);

        /** Measures text with @p attr's attributes (NULL: the defaults): the block's extent. */
        void (*draw_text_measure_ex)(void *ctx, sap_font *font, const char *text, size_t length, int *w, int *height,
                                     const sap_text_attr *attr);

        /* ----- The system theme (D269), appended so older programs' tables keep their layout. */

        /** The system theme, as a live pointer the program reads in its own address space (D343, D403). */
        const sap_theme *(*theme_get)(void *ctx);

        /** The system theme's selector name, as SAPPHIRE.INI gives it: a preset's name, or "Custom". */
        const char *(*theme_name)(void *ctx);

        /** Sets the system theme to @p theme (read in the program's memory, D403) under the selector name
         *  @p name, and persists it to SAPPHIRE.INI. Returns false when the file could not be written. */
        bool (*theme_set)(void *ctx, const sap_theme *theme, const char *name);

        /** The number of built-in theme presets. */
        int (*theme_preset_count)(void *ctx);

        /** Preset @p index's name, or NULL when out of range. */
        const char *(*theme_preset_name)(void *ctx, int index);

        /** Gives @p theme preset @p index's colours and patterns, written into the program's memory (D403);
         *  false when out of range. */
        bool (*theme_preset)(void *ctx, int index, sap_theme *theme);

        /* ----- The clipboard (D402), appended so older programs' tables keep their layout. */

        /** Empties the clipboard. A copy starts with this, then offers its formats. */
        void (*clipboard_clear)(void *ctx);

        /** Offers @p size bytes of @p data under the format @p name (MIME-style, as "text/plain"), copied
         *  into the host's store: a format of the same name is replaced, a new one appended while the
         *  clipboard has room (8 formats, 64 KB each). False when the name or size is bad, the clipboard
         *  is full, or memory runs out. */
        bool (*clipboard_offer)(void *ctx, const char *name, const void *data, int size);

        /** The number of formats the clipboard holds. */
        int (*clipboard_count)(void *ctx);

        /** Format @p index's name, in offer order, or NULL when out of range. */
        const char *(*clipboard_name)(void *ctx, int index);

        /** The named format's full size in bytes, 0 when not offered (names match without case). Copies up
         *  to @p size bytes into @p buffer when it is not NULL; the return is always the full size, so a
         *  caller sizes its buffer with a first call of NULL, 0. */
        int (*clipboard_get)(void *ctx, const char *name, void *buffer, int size);

        /**
         * The host's file selector (D402): a modal dialog with a directory field, the directory's
         * entries in a list (directories first, then the files matching @p pattern), and OK and
         * Cancel buttons. @p dir is the directory shown first, @p pattern an optional DOS wildcard
         * ("*.APP"), NULL or empty for every file. Choosing a directory navigates into it; a path
         * typed in the field and confirmed navigates or chooses, whichever it names. Returns 1 when
         * a file was chosen, its full path copied into @p out_path (up to @p out_size bytes), 0 when
         * cancelled.
         */
        int (*file_selector)(void *ctx, const char *title, const char *dir, const char *pattern,
                             char *out_path, int out_size);

        /**
         * Starts another Sapphire program (D402): @p path is a .APP or .ACC file, full or relative to
         * the caller's Sapphire directory when it has no drive or backslash. The new program runs as
         * its own coroutine, in a window of its own, and this one continues; nothing waits for it.
         * Returns 0 when the program was started, -1 when the image could not be loaded or started.
         */
        int (*exec)(void *ctx, const char *path);

        /**
         * Starts another Sapphire program (D402) and waits for it on the caller, as the accessory
         * shortcuts do: @p path is a .APP or .ACC file, full or relative to the caller's Sapphire
         * directory when it has no drive or backslash. While the caller is blocked, the host routes the
         * events past it to the new program (D253), so a windowless accessory that draws the whole
         * screen still gets the keys; when it ends, the host reaps it and the caller continues.
         * Returns 0 when the program ran, -1 when the image could not be loaded or started.
         */
        int (*exec_wait)(void *ctx, const char *path);

        /** Sets the window's information line, under its title bar; NULL or empty for none (D402). */
        void (*window_set_info)(void *ctx, sap_window *w, const char *info);

        /** Sets what the window's vertical scroll bar shows (D402). */
        void (*window_set_vscroll)(void *ctx, sap_window *w, sap_scroll scroll);

        /** Sets what the window's horizontal scroll bar shows (D402). */
        void (*window_set_hscroll)(void *ctx, sap_window *w, sap_scroll scroll);

        /** Toggles the window between its own size and the whole desktop (D402); the host sends
         *  SAP_EVENT_SIZED with the new rectangle. */
        void (*window_zoom)(void *ctx, sap_window *w);

        /** The desktop's rectangle, in Sapphire pixels: below the menu bar strip, what the background
         *  covers and a zoomed window fills (D402). */
        sap_rect (*desktop_rect)(void *ctx);

        /** Repaints the whole desktop after something drew over it outside the host, as a DOS program run
         *  at the command line does: the background and the window frames, the menu bar strip back, and
         *  every program asked to redraw its own (D253). */
        void (*desktop_redraw)(void *ctx);

        /* ----- The mouse pointer (D410), appended so older programs' tables keep their layout. */

        /** Chooses the pointer's shape, one of the SAP_POINTER_* ids. The host owns the shapes and draws the
         *  pointer itself in a native mode (D066); the change shows at once and lasts until another call or
         *  until the program ends, when the arrow comes back. */
        void (*pointer_shape)(void *ctx, int shape);

        /** Sets the pointer to the application's own cursor: @p masks are 16 rows of the screen mask then 16
         *  of the cursor mask, read in the program's memory (D403), and (@p hot_x, @p hot_y) the hot spot in
         *  mask pixels. The host copies the masks (D410). */
        void (*pointer_custom)(void *ctx, int hot_x, int hot_y, const uint16_t *masks);

        /* ----- DOS programs (D411), appended so older programs' tables keep their layout. */

        /** Runs a DOS program at the command line, as MAXVIEW's DOS commands do (D411, D448): the program has the
         *  whole display, in text mode, and the keyboard leaves key event mode while it runs. When it ends,
         *  prompt, unless it is NULL, is shown until a key is pressed. Returns the program's exit code, or a
         *  negated DOS64_E_* error. */
        int64_t (*exec_dos)(void *ctx, const char *path, const char *command_line, const char *prompt);

        /* ----- How the menus drop down (D457), appended so older programs' tables keep their layout. */

        /** Says whether the menus drop down as the pointer passes over their titles, @p on, or only when a title
         *  is clicked. It is one setting for every program's menu bar, kept by the host until another call. */
        void (*menu_hover)(void *ctx, int on);

        /* ----- Bitmaps off the screen as surfaces (D460), appended so older programs' tables keep their layout. */

        /** The surface of a bitmap sap_draw_bitmap_new() made, NULL for any other bitmap. */
        sap_surface *(*draw_bitmap_surface)(void *ctx, sap_bitmap *b);

        /** Says what the drawing calls that follow draw on: the bitmap off the screen whose surface @p s is, or
         *  the screen, for its surface and for NULL. The bindings call it around a drawing call whose surface is
         *  not the screen's. */
        void (*draw_target)(void *ctx, sap_surface *s);

        /** Copies @p r of the surface @p from to @p x, @p y of the surface @p to, each the screen's, NULL for
         *  it, or a bitmap's. */
        void (*draw_copy_between)(void *ctx, sap_surface *to, int x, int y, sap_surface *from, sap_rect r);

        /* ----- The file selector for saving (D461), appended so older programs' tables keep their layout. */

        /** The file selector, as file_selector, for the name to save a file under: a path typed in the field
         *  that names no file yet, in a directory that exists, is chosen too. */
        int (*file_selector_save)(void *ctx, const char *title, const char *dir, const char *pattern,
                                  char *out_path, int out_size);

        /* ----- Font files, text in a buffer and lines with a width (D463), appended likewise. */

        /** Loads a font file: a Sapphire bitmap font (.SBF), or a TrueType or OpenType font at an em of
         *  @p size pixels. A bare file name is one of Sapphire's own fonts. Returns NULL when it is no font. */
        sap_font *(*font_load)(void *ctx, const char *path, int size);

        /** Rasterizes @p text in @p font into @p coverage, @p width by @p height bytes, a byte a pixel from 0
         *  to 255. Returns 1, or 0 without memory. */
        int (*font_render)(void *ctx, sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                           uint8_t *coverage, int width, int height);

        /** A line in a sap_line_style, @p width pixels wide. */
        void (*draw_line_styled)(void *ctx, int x0, int y0, int x1, int y1, sap_colour colour, int style,
                                 int width);

        /** Lists the TrueType and OpenType fonts installed in Sapphire's FONTS directory (D525): up to @p max into
         *  @p out, and the number there are. Returns -1 without memory. */
        int (*font_enumerate)(void *ctx, sap_font_info *out, int max);
    } sap_host_api;

    /** Connects to the host through the function table @p api, which the host passed to the program's entry point.
     *  Returns NULL when @p api is NULL: a Sapphire program run without the host says so and exits (D343). */
    sap_handle *sap_init(const sap_host_api *api);

    /** Disconnects from the host. */
    void sap_exit(sap_handle *h);

    /** Starts another Sapphire program through the host, which runs it as its own coroutine (D402).
     *  Returns 0 when started, -1 when not; a NULL handle or a host without the call returns -1. */
    int sap_exec(sap_handle *h, const char *path);

    /** Starts another Sapphire program through the host and waits for it, as the accessory shortcuts do
     *  (D253): while this program is blocked, the host routes the events to the new one. Returns 0 when
     *  it ran, -1 when not; a NULL handle or a host without the call returns -1. */
    int sap_exec_wait(sap_handle *h, const char *path);

    /** Runs a DOS program at the command line through the host (D411, D448) and waits for it. The program has the
     *  whole display, in text mode, and reads its keys and its Ctrl+C as ever. When it ends, @p prompt, unless it
     *  is NULL, is shown until a key is pressed, so what the program wrote can be read; then the graphics come
     *  back, and every program is asked to redraw its own. Returns the program's exit code or a negated DOS64_E_*
     *  error; a NULL handle, a host without the call, or a NULL path returns -1. */
    int64_t sap_exec_dos(sap_handle *h, const char *path, const char *command_line, const char *prompt);

    /** Says whether the menus drop down as the pointer passes over their titles, as GEM's and ViewMAX's did, or
     *  only when a title is clicked, as they do until this is called (D457). The setting is the host's: it holds
     *  for every program's menu bar, until another call or until SAPPHIRE ends. The desktop sets it from its
     *  preferences. A NULL handle or a host without the call does nothing. */
    void sap_menu_set_hover(sap_handle *h, bool on);

    /** Asks the host to repaint the whole desktop after something drew over it outside the host, as a DOS
     *  program run at the command line does (D253); every program is asked to redraw its own. */
    void sap_desktop_redraw(sap_handle *h);

    /** The pointer's standardized shapes for sap_pointer_shape() (D410): the arrow, the hand with the index
     *  finger pointing up (a hyperlink, a drag), the forbidden signal (a movement that cannot be done), the
     *  palm stop signal (stopping an action in progress), and two joined arrows pointing left and right (a line
     *  between two panes, or anything else to be dragged sideways). */
#define SAP_POINTER_ARROW     0
#define SAP_POINTER_HAND      1
#define SAP_POINTER_FORBIDDEN 2
#define SAP_POINTER_STOP      3
#define SAP_POINTER_SIZE_H    4

    /** Chooses one of the pointer's standardized shapes, a SAP_POINTER_* id (D410). The host owns the shapes
     *  and draws the pointer itself in a native mode (D066); the change shows at once and lasts until another
     *  pointer call or until the program ends, when the arrow comes back. A NULL handle or a host without the
     *  call does nothing. */
    void sap_pointer_shape(sap_handle *h, int shape);

    /** Sets the pointer to the application's own cursor (D410): @p masks are 16 rows of the screen mask then
     *  16 of the cursor mask, and (@p hot_x, @p hot_y) the hot spot in mask pixels, each 0 to 15. The host
     *  copies the masks; the cursor lasts until another pointer call or until the program ends, when the arrow
     *  comes back. A NULL handle, a host without the call, or NULL @p masks does nothing. */
    void sap_pointer_custom(sap_handle *h, int hot_x, int hot_y, const uint16_t masks[32]);

#ifdef __cplusplus
}
#endif

#include <sapphire/draw.h>
#include <sapphire/window.h>
#include <sapphire/control.h>
#include <sapphire/resource.h>

#endif  // DOS64_SDK_SAPPHIRE_SAPPHIRE_H
