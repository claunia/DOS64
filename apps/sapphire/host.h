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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file host.h
 * @brief SAPPHIRE's host: the functions the API table calls, declared with void* and primitive types so that
 * host_api.c (which includes the SDK headers) and host.c (which includes the lib/sapphire headers) can both
 * include this header without type conflicts (D343, D402, D403).
 *
 * The host runs each .APP on its own coroutine (D253): it loads the image, fills the sap_host_api table with
 * these functions, and starts a thread at the entry point. Each function carries the call out with the
 * components of lib/sapphire, on the coroutine that called. Object trees are read in the program's memory
 * (D403).
 */

#ifndef SAPPHIRE_HOST_HOST_H
#define SAPPHIRE_HOST_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <threads.h>

/** SAPPHIRE.INI, where the directory, the scale and the system theme are kept (D269, D343). */
#define SAPPHIRE_INI "C:\\DOS64\\SAPPHIRE.INI"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The host's state for one program, opaque to host_api.c. */
    typedef struct host_program host_program;

    /** Creates the host's state for one program. @p screen_pixels is the display's framebuffer, @p width by
     *  @p height pixels, @p pitch bytes a row, in the format @p format (0 = RGBA, 1 = indexed). @p red_shift,
     *  @p green_shift and @p blue_shift are the bit shifts of each colour in a 32-bit pixel, from the video map.
     *  @p sapphire_dir is the directory Sapphire's programs and accessories are in, from SAPPHIRE.INI (D343).
     *  @p scale is the display pixels per Sapphire pixel, 1 or more (D269). @p image_base is the program's loaded
     *  image, whose .rsrc and .icon sections the resource handlers read in place (D344).
     *  Returns NULL without memory. */
    host_program *host_program_new(void *screen_pixels, int width, int height, int pitch, int format,
                                   uint8_t red_shift, uint8_t green_shift, uint8_t blue_shift,
                                   const char *sapphire_dir, int scale, const void *image_base);

    /** Frees the host's state. */
    void host_program_free(host_program *p);

    /* ----- Running programs (D253): each a coroutine. */

    /** The display every program the host runs draws into, described once (D269). */
    typedef struct
    {
        void   *pixels;
        int     width, height, pitch;
        int     format;                     /* 0 = RGBA, 1 = indexed. */
        uint8_t red_shift, green_shift, blue_shift;
    } host_display;

    /** Starts the program at @p path as its own coroutine (D253): loads the image, creates the host's state
     *  and runs the entry point on a new thread. Returns the program, or NULL when it cannot start. */
    host_program *app_start(const char *path, const char *sapphire_dir, int scale, const host_display *display);

    /** Reaps the programs that have ended: joins their threads, asks the rest to redraw what they covered,
     *  unloads their images and frees them. */
    void app_reap(void);

    /** Waits until no program is left, reaping as they end. Returns the first program's exit code. */
    int app_wait_all(void);

    /** Marks the program as ended with @p exit_code; called from its own coroutine when its entry returns. */
    void host_program_finished(host_program *p, int exit_code);

    /** Fills the API table and starts the program's coroutine at @p entry, giving the new thread to
     *  @p out_thread. Returns 0 on success. */
    int host_api_start(host_program *p, void *entry, thrd_t *out_thread);

    /* ----- Input routing (D253): each hardware event goes to the program it is for. */

    void host_route_key(host_program *from, uint16_t key, uint8_t modifiers);
    void host_route_press(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers, int64_t ticks);
    void host_route_release(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers);
    void host_route_move(host_program *from, int x, int y, uint8_t buttons, uint8_t modifiers);

    /** True when an event is queued for the program. */
    bool host_input_waiting(host_program *p);

    /* ----- Screen. */

    void *host_draw_screen(host_program *p);

    /* ----- Drawing. */

    void host_draw_clip(host_program *p, int x, int y, int w, int h);
    void host_draw_unclip(host_program *p);
    void host_draw_pixel(host_program *p, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_fill(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_vline(host_program *p, int x, int y, int height, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_frame(host_program *p, int x, int y, int w, int h, int thickness, uint8_t r, uint8_t g, uint8_t b,
                         uint8_t a);
    void host_draw_line(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

    /** The widest line host_draw_line_styled() draws, in Sapphire pixels. */
    #define HOST_LINE_WIDTH_MAX 64

    /** A line in a style, 0 solid, 1 dotted, 2 dashed, 3 dash and dot, as the library's sap_line_style, and
     *  @p width Sapphire pixels wide, 1 to HOST_LINE_WIDTH_MAX (D463). */
    void host_draw_line_styled(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b,
                               uint8_t a, int style, int width);
    void host_draw_round_box(host_program *p, int x, int y, int w, int h, int radius, uint8_t r, uint8_t g, uint8_t b,
                             uint8_t a);
    void host_draw_disc(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_circle(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_ellipse(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_polygon(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_polyline(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
    void host_draw_invert(host_program *p, int x, int y, int w, int h);
    void host_draw_flush(host_program *p, int x, int y, int w, int h);
    void host_draw_get_pixel(host_program *p, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a);
    void host_draw_pattern_fill(host_program *p, int x, int y, int w, int h, const uint8_t *pattern,
                                uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb,
                                uint8_t ba);
    void host_draw_pattern_fill_over(host_program *p, int x, int y, int w, int h, const uint8_t *pattern, uint8_t fr,
                                     uint8_t fg, uint8_t fb, uint8_t fa);
    void host_draw_dotted_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a);

    /* ----- SVG rendering (D344). */

    /** Renders SVG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels. Returns 0 on success. */
    int host_draw_svg(host_program *p, const char *svg_data, int svg_size, int x, int y, int width, int height);

    /* ----- PNG rendering (D344). */

    /** Renders PNG data at @p x, @p y, scaled to @p width by @p height Sapphire pixels. Returns 0 on success. */
    int host_draw_png(host_program *p, const unsigned char *png_data, int png_size, int x, int y, int width, int height);

    /* ----- Text. */

    int host_draw_text(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr,
                       uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba);
    void host_draw_text_measure(host_program *p, void *font, const char *text, size_t length, int *w, int *height);
    /* The attr is the program's sap_text_attr, read in the program's memory (D403), as menu trees are. */
    int  host_draw_text_ex(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr,
                           uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba,
                           const void *attr);
    void host_draw_text_measure_ex(host_program *p, void *font, const char *text, size_t length, int *w,
                                   int *height, const void *attr);

    /* ----- Bitmaps. */

    /** Makes a bitmap off the screen of @p w by @p height Sapphire pixels, black, in the screen's format and
     *  scale (D460). Returns its handle, or NULL without memory or for a size that is not one. */
    void *host_draw_bitmap_new(host_program *p, int w, int height);

    /** Frees a bitmap of the program, of any kind: off the screen, uploaded, or decoded from its resources. */
    void host_draw_bitmap_free(host_program *p, void *b);

    /** The surface of a bitmap off the screen, which the drawing calls take (D460); NULL for any other bitmap. */
    void *host_draw_bitmap_surface(host_program *p, void *b);

    /** Says what the drawing calls that follow draw on (D460): the bitmap off the screen whose surface is
     *  @p surface, or the screen, for its surface, NULL or any other handle. The bindings set it around one
     *  drawing call and put the screen back after it, so the host's own drawing never meets it. */
    void host_draw_target(host_program *p, void *surface);

    /** Copies a rectangle of the screen to another place of it, in Sapphire pixels, clipped to the clip. */
    void host_draw_copy(host_program *p, int x, int y, int rx, int ry, int rw, int rh);

    /** Copies a rectangle of the surface @p from to @p x, @p y of the surface @p to, each the screen or a bitmap
     *  off it as host_draw_target() reads them, in Sapphire pixels, clipped to the clip of @p to (D460). */
    void host_draw_copy_between(host_program *p, void *to, int x, int y, void *from, int rx, int ry, int rw, int rh);

    /** Takes a copy of a picture of one colour: a bit a pixel, a row starting at a byte, its left pixel in bit 7;
     *  @p mask says which pixels are drawn, all when it is NULL, and @p image which take the foreground (D402).
     *  Returns its handle, or NULL. */
    void *host_draw_bitmap_upload(host_program *p, int width, int height, const uint8_t *mask, const uint8_t *image);

    /** Draws a bitmap with its top left at (@p x, @p y). One decoded from the resources (D344) is blended by its
     *  alpha and one off the screen (D460) is copied, in their own colours; one uploaded takes the foreground
     *  where its image is set and the background elsewhere in its mask, or nothing there when the background has
     *  no alpha (D402). */
    void host_draw_bitmap_draw(host_program *p, void *b, int x, int y, uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa,
                               uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba);

    /* ----- Save and restore. */

    void *host_draw_save(host_program *p, int x, int y, int w, int h);
    void host_draw_restore(host_program *p, void *save, int x, int y, int w, int h);
    void host_draw_save_free(host_program *p, void *save);

    /* ----- The mouse pointer (D066). */

#define POINTER_SHAPE_ARROW     0 ///< The arrow.
#define POINTER_SHAPE_HAND      1 ///< The hand with the index finger pointing up: a hyperlink, a drag.
#define POINTER_SHAPE_FORBIDDEN 2 ///< The forbidden signal: a movement that cannot be done.
#define POINTER_SHAPE_STOP      3 ///< The palm stop signal: stopping an action in progress.
#define POINTER_SHAPE_SIZE_H    4 ///< Two joined arrows, left and right: something to be dragged sideways.

    /** Draws the pointer at the mouse's display position @p mx, @p my, putting back what its last position
     *  covered. Called on every input poll, so the pointer follows the mouse and survives repaints. */
    void host_pointer_refresh(host_program *p, int mx, int my);

    /** Chooses one of the pointer's standardized shapes, a POINTER_SHAPE_* id, and draws it at once. The shape
     *  lasts until another pointer call or until the program ends, when the arrow comes back (D410). */
    void host_pointer_shape(host_program *p, int shape);

    /** Sets the pointer to the program's own cursor: @p masks are 16 rows of the screen mask then 16 of the
     *  cursor mask, read in the program's memory (D403), and (@p hot_x, @p hot_y) the hot spot in mask pixels,
     *  each 0 to 15. The host copies the masks; the cursor lasts until another pointer call or until the
     *  program ends, when the arrow comes back (D410). */
    void host_pointer_custom(host_program *p, int hot_x, int hot_y, const uint16_t *masks);

    /* ----- Fonts. */

    /** Takes a copy of a font of fixed cells: 256 characters 8 pixels wide, @p height bytes each. Returns its
     *  handle, or NULL. */
    void *host_font_upload(host_program *p, int height, const uint8_t *glyphs);

    /** Loads a font file (D463): a Sapphire bitmap font (.SBF), which has its own size, or a TrueType or
     *  OpenType font at an em of @p em Sapphire pixels, the default font's for 0 or less. A bare file name is
     *  looked for in the Sapphire directory's FONTS (D444). Returns its handle, or NULL when the file cannot be
     *  read or is no font. */
    void *host_font_load(host_program *p, const char *path, int em);

    /** Frees a font host_font_upload() or host_font_load() gave. */
    void host_font_free(host_program *p, void *f);

    /** The sizes of a font's family and style names, and of its file name, with their terminating zeros: the
     *  sizes of sap_font_info's (D525). */
    #define HOST_FONT_NAME_SIZE 64
    #define HOST_FONT_FILE_SIZE 256

    /** A TrueType or OpenType font installed in Sapphire's FONTS directory (D525), laid out as sap_font_info. */
    typedef struct host_font_info
    {
        char family[HOST_FONT_NAME_SIZE]; ///< The family's name, e.g. "Arimo".
        char style[HOST_FONT_NAME_SIZE];  ///< The style's name, e.g. "Bold Italic".
        char file[HOST_FONT_FILE_SIZE];   ///< The file's name, as sap_font_load() takes it as a bare name.
    } host_font_info;

    /** Lists the TrueType and OpenType fonts in the Sapphire directory's FONTS (D525) as host_fonts_scan() does,
     *  for the program's Sapphire directory. */
    int host_font_enumerate(host_program *p, host_font_info *out, int max);

    /** Lists the TrueType and OpenType fonts in Sapphire's FONTS directory under @p sapphire_dir (D525), in the
     *  order the directory lists them, into @p out up to @p max. Returns how many there are, whether they fit in
     *  @p out or not; @p out may be NULL with @p max 0, to count them. Implemented in fonts_scan.c, which needs
     *  dos64_find_*. */
    int host_fonts_scan(const char *sapphire_dir, host_font_info *out, int max);

    /** Rasterizes a text into the program's buffer (D463): @p width by @p height bytes, a byte a Sapphire
     *  pixel, 0 for no ink to 255 for all ink, the text's top left at the buffer's. The font is any handle the
     *  text calls take, NULL the default; the attr is the program's sap_text_attr, or NULL. Returns false
     *  without memory or for a size that is not one. */
    bool host_font_render(host_program *p, void *font, const char *text, size_t length, const void *attr,
                          uint8_t *coverage, int width, int height);

    /* ----- Events. */

    void host_event_wait(host_program *p, int *kind, void **window, int *x, int *y, uint8_t *buttons, uint16_t *key,
                         uint8_t *modifiers, int *rx, int *ry, int *rw, int *rh, int *command, int *timer_id,
                         void **data, int *data_size, unsigned milliseconds);
    void host_event_timer(host_program *p, int timer_id, unsigned milliseconds);

    /* ----- Windows. */

    void *host_window_create(host_program *p, int x, int y, int w, int h, const char *title);
    void host_window_destroy(host_program *p, void *w);
    void host_window_show(host_program *p, void *w, bool show);
    void host_window_top(host_program *p, void *w);
    void host_window_lower(host_program *p, void *w);
    void host_window_set_plain(host_program *p, void *w, bool plain);
    void host_window_move(host_program *p, void *w, int x, int y);
    void host_window_size(host_program *p, void *w, int width, int height);
    void host_window_set_title(host_program *p, void *w, const char *title);
    void host_window_set_info(host_program *p, void *w, const char *info);
    void host_window_set_vscroll(host_program *p, void *w, int total, int visible, int first);
    void host_window_set_hscroll(host_program *p, void *w, int total, int visible, int first);
    void host_window_zoom(host_program *p, void *w);
    void host_window_content(host_program *p, void *w, int *x, int *y, int *width, int *height);

    /* ----- The desktop (D402). */

    /** Sets the desktop's rectangle, in Sapphire pixels: what a zoomed window fills and the background
     *  covers. Called once at start-up, below the menu bar strip. */
    void host_set_desktop(int x, int y, int w, int h);

    /** The desktop's rectangle, in Sapphire pixels (D402). */
    void host_desktop_rect(int *x, int *y, int *w, int *h);

    /* ----- Draw target (D402). */

    void host_draw_set_window(host_program *p, void *w);
    void host_draw_clear_window(host_program *p);

    /* ----- Inter-program messages (D402). */

    void host_send_message(host_program *p, void *target, const void *data, int size);

    /* ----- Menus and dialogs. */

    void host_menu_bar_set(host_program *p, const void *tree);
    int host_dialog_run(host_program *p, void *tree);
    int host_dialog_alert(host_program *p, int icon, const char *text, const char *buttons, int default_button);

    /* ----- The file selector (D402). */

    /**
     * The host's file selector: a modal dialog with a directory field, the directory's entries in
     * a list, and OK and Cancel buttons. @p dir is the directory shown first, @p pattern an optional
     * DOS wildcard the files must match (NULL for all). Returns 1 when a file was chosen, its full
     * path copied into @p out_path (up to @p out_size bytes), 0 when cancelled.
     */
    int host_file_selector(host_program *p, const char *title, const char *dir, const char *pattern,
                           char *out_path, int out_size);

    /**
     * The file selector for saving (D461): host_file_selector(), but a path typed in the field that names
     * nothing yet, in a directory that exists, is chosen too, as the name of the file to make. Choosing a file
     * that exists gives it as well; whether to write over it is the program's to ask.
     */
    int host_file_selector_save(host_program *p, const char *title, const char *dir, const char *pattern,
                                char *out_path, int out_size);

    /* ----- Resources (D344). */

    /** A string from one of the program's string table resources, read in place from its loaded image.
     *  Returns NULL when it is not there. */
    const char *host_resource_string(host_program *p, int table_id, int string_id);

    /** A resource's data and size, read in place from the program's loaded image. Returns NULL when it is not
     *  there. */
    const void *host_resource_data(host_program *p, int type, int number, size_t *size);

    /** Loads a font resource, a TrueType file, at the height the host's default font draws at. The handle goes to
     *  host_resource_font_free(). Returns NULL when there is no such resource or it is not a font. */
    void *host_resource_font(host_program *p, int resource_id);

    /** Frees a font host_resource_font() loaded. */
    void host_resource_font_free(host_program *p, void *f);

    /** Decodes an image resource, a PNG file, at its own size into a colour bitmap handle. The handle goes to
     *  host_draw_bitmap_free() and is drawn with host_draw_bitmap_draw(). Returns NULL when there is no such
     *  resource or the PNG cannot be decoded. */
    void *host_resource_image(host_program *p, int resource_id);

    /** Decodes one of the program's .icon entries at @p width by @p height into a colour bitmap handle: a PNG of
     *  the exact size first, then an SVG rasterized at the size, then the nearest PNG scaled. The handle goes to
     *  host_draw_bitmap_free() and is drawn with host_draw_bitmap_draw(). Returns NULL when there is none. */
    void *host_resource_icon(host_program *p, int icon_id, int width, int height);

    /* ----- Accessories (D343). */

    /** Runs an accessory .ACC by path as its own coroutine, without waiting for it, as host_exec() does
     *  (D423). The same as host_exec() with a full path. */
    void host_run_accessory(host_program *p, const char *path);

    /* ----- Starting a program from a program (D402). */

    /** Starts the Sapphire program at @p path as its own coroutine, without waiting for it; a bare name
     *  (no drive, no backslash) resolves in the caller's Sapphire directory. Returns 0 when started. */
    int host_exec(host_program *p, const char *path);

    /** Starts the Sapphire program at @p path as its own coroutine and waits for it on this one: while this
     *  program is blocked, the router sends the events past it to the new one (D253). No in-tree caller has
     *  used it since accessories went modeless (D423). A bare name resolves in the caller's Sapphire
     *  directory. Returns 0 when it ran, -1 when not started. */
    int host_exec_wait(host_program *p, const char *path);

    /** Remembers the text screen SAPPHIRE was started from, @p state, a dos64_video_state that has to last as long
     *  as the session: what the DOS programs run from Sapphire are given (D448). */
    void host_set_text_screen(void *state);

    /** Shows that text screen again when Sapphire ends, with what it held, whatever DOS programs left on it. */
    void host_restore_text_screen(void);

    /** Runs a DOS program at the command line, as MAXVIEW's DOS commands do (D411): it has the whole display, in
     *  text mode (D448), and the keyboard leaves key event mode while it runs, so it reads the type-ahead buffer
     *  and its Ctrl+C works as ever. When it ends, @p prompt, unless it is NULL, is shown until a key is pressed;
     *  then Sapphire takes the display back and every program is asked to redraw its own. Returns the program's
     *  exit code or a negated DOS64_E_* error. */
    int64_t host_exec_dos(host_program *p, const char *path, const char *command_line, const char *prompt);

    /** Says whether the menus drop down as the pointer passes over their titles or only when clicked (D457):
     *  one setting for every program's menu bar. */
    void host_menu_hover(host_program *p, bool on);

    /** Repaints the whole desktop after something drew over it outside the host, as a DOS program run at
     *  the command line does: the background and the window frames, the menu bar strip back, and every
     *  program asked to redraw its own (D253). */
    void host_desktop_redraw(host_program *p);

    /* ----- The system theme (D269). */

    /**
     * Reads the theme from SAPPHIRE.INI into the host's system theme, with the selector name it was read
     * under. Called on every program start, so a change CONFIGURE makes to the file applies to the next
     * program; without the file, or without a Theme key in it, the theme is the default.
     */
    void host_theme_load(void);

    /** The system theme, as a live pointer the program reads in its own address space (D343, D403). */
    const void *host_theme_get(void);

    /** The system theme's selector name, as SAPPHIRE.INI gives it: a preset's name, or "Custom". */
    const char *host_theme_name(void);

    /**
     * Sets the system theme to @p theme (a sap_theme, read in the program's memory, D403) under the selector
     * name @p name, changes the running program's theme with it, and persists it to SAPPHIRE.INI, keeping the
     * file's other keys. Returns false when the file could not be written; the theme is set either way.
     */
    bool host_theme_set(host_program *p, const void *theme, const char *name);

    /** The number of built-in theme presets. */
    int host_theme_preset_count(void);

    /** Preset @p index's name, or NULL when out of range. */
    const char *host_theme_preset_name(int index);

    /** Gives @p theme (a sap_theme in the program's memory, D403) preset @p index's colours and patterns;
     *  false when out of range. */
    bool host_theme_preset(int index, void *theme);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_HOST_H
