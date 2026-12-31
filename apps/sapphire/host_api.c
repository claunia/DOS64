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
 * @file host_api.c
 * @brief Builds the sap_host_api function table SAPPHIRE.EXE passes to a .APP's entry point (D343, D402, D403).
 *
 * Each function here adapts the SDK's public types to the primitive types of host.h, calls the corresponding
 * host_* function (implemented in host.c with the components of lib/sapphire), and adapts the result back. The
 * SDK headers and the lib/sapphire headers define the same POD types with the same layouts, so the adaptations
 * are field-by-field copies; opaque handles pass through as void*.
 *
 * This file includes the SDK headers (for sap_host_api) and host.h (for the host_* functions), never the
 * lib/sapphire headers: host.c includes those.
 */

#include <stdlib.h>
#include <string.h>
#include <threads.h>

#include <sapphire/sapphire.h>

#include "alert.h"
#include "clipboard.h"
#include "host.h"

/* The host's alert icon ids must stay the SDK's SAP_ICON_*, or a program's icon draws as another. */
_Static_assert(SAP_ICON_NOTE == ALERT_ICON_NOTE, "alert icon ids must match the SDK's SAP_ICON_*");
_Static_assert(SAP_ICON_READ == ALERT_ICON_READ, "alert icon ids must match the SDK's SAP_ICON_*");
_Static_assert(SAP_ICON_STOP == ALERT_ICON_STOP, "alert icon ids must match the SDK's SAP_ICON_*");

/* The host's pointer shape ids must stay the SDK's SAP_POINTER_*, or a program's shape draws as another. */
_Static_assert(SAP_POINTER_ARROW == POINTER_SHAPE_ARROW, "pointer shape ids must match the SDK's SAP_POINTER_*");
_Static_assert(SAP_POINTER_HAND == POINTER_SHAPE_HAND, "pointer shape ids must match the SDK's SAP_POINTER_*");
_Static_assert(SAP_POINTER_FORBIDDEN == POINTER_SHAPE_FORBIDDEN, "pointer shape ids must match the SDK's SAP_POINTER_*");
_Static_assert(SAP_POINTER_STOP == POINTER_SHAPE_STOP, "pointer shape ids must match the SDK's SAP_POINTER_*");
_Static_assert(SAP_POINTER_SIZE_H == POINTER_SHAPE_SIZE_H, "pointer shape ids must match the SDK's SAP_POINTER_*");

/* ----- Screen. */

static sap_surface *api_draw_screen(void *ctx)
{
    return (sap_surface *)host_draw_screen((host_program *)ctx);
}

/* ----- Drawing. */

static void api_draw_clip(void *ctx, sap_rect r)
{
    host_draw_clip((host_program *)ctx, r.x, r.y, r.w, r.h);
}

static void api_draw_unclip(void *ctx)
{
    host_draw_unclip((host_program *)ctx);
}

static void api_draw_pixel(void *ctx, int x, int y, sap_colour colour)
{
    host_draw_pixel((host_program *)ctx, x, y, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_fill(void *ctx, sap_rect r, sap_colour colour)
{
    host_draw_fill((host_program *)ctx, r.x, r.y, r.w, r.h, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_hline(void *ctx, int x, int y, int w, sap_colour colour)
{
    host_draw_hline((host_program *)ctx, x, y, w, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_vline(void *ctx, int x, int y, int height, sap_colour colour)
{
    host_draw_vline((host_program *)ctx, x, y, height, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_frame(void *ctx, sap_rect r, int thickness, sap_colour colour)
{
    host_draw_frame((host_program *)ctx, r.x, r.y, r.w, r.h, thickness, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_line(void *ctx, int x0, int y0, int x1, int y1, sap_colour colour)
{
    host_draw_line((host_program *)ctx, x0, y0, x1, y1, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_round_box(void *ctx, sap_rect r, int radius, sap_colour colour)
{
    host_draw_round_box((host_program *)ctx, r.x, r.y, r.w, r.h, radius, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_disc(void *ctx, int cx, int cy, int r, sap_colour colour)
{
    host_draw_disc((host_program *)ctx, cx, cy, r, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_circle(void *ctx, int cx, int cy, int r, sap_colour colour)
{
    host_draw_circle((host_program *)ctx, cx, cy, r, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_ellipse(void *ctx, sap_rect r, sap_colour colour)
{
    host_draw_ellipse((host_program *)ctx, r.x, r.y, r.w, r.h, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_polygon(void *ctx, const sap_point *points, int count, sap_colour colour)
{
    host_draw_polygon((host_program *)ctx, (const int *)points, count, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_polyline(void *ctx, const sap_point *points, int count, sap_colour colour)
{
    host_draw_polyline((host_program *)ctx, (const int *)points, count, colour.r, colour.g, colour.b, colour.a);
}

static void api_draw_invert(void *ctx, sap_rect r)
{
    host_draw_invert((host_program *)ctx, r.x, r.y, r.w, r.h);
}

static void api_draw_flush(void *ctx, sap_rect r)
{
    host_draw_flush((host_program *)ctx, r.x, r.y, r.w, r.h);
}

static sap_colour api_draw_get_pixel(void *ctx, int x, int y)
{
    sap_colour c = {0, 0, 0, 0xFF};
    host_draw_get_pixel((host_program *)ctx, x, y, &c.r, &c.g, &c.b, &c.a);
    return c;
}

static void api_draw_pattern_fill(void *ctx, sap_rect r, const sap_pattern *pattern, sap_colour foreground,
                                  sap_colour background)
{
    host_draw_pattern_fill((host_program *)ctx, r.x, r.y, r.w, r.h, pattern->rows, foreground.r, foreground.g,
                           foreground.b, foreground.a, background.r, background.g, background.b, background.a);
}

static void api_draw_pattern_fill_over(void *ctx, sap_rect r, const sap_pattern *pattern, sap_colour foreground)
{
    host_draw_pattern_fill_over((host_program *)ctx, r.x, r.y, r.w, r.h, pattern->rows, foreground.r, foreground.g,
                                foreground.b, foreground.a);
}

static void api_draw_dotted_hline(void *ctx, int x, int y, int w, sap_colour colour)
{
    host_draw_dotted_hline((host_program *)ctx, x, y, w, colour.r, colour.g, colour.b, colour.a);
}

/* ----- SVG rendering (D344). */

static int api_draw_svg(void *ctx, const char *svg_data, int svg_size, int x, int y, int width, int height)
{
    return host_draw_svg((host_program *)ctx, svg_data, svg_size, x, y, width, height);
}

/* ----- PNG rendering (D344). */

static int api_draw_png(void *ctx, const unsigned char *png_data, int png_size, int x, int y, int width, int height)
{
    return host_draw_png((host_program *)ctx, png_data, png_size, x, y, width, height);
}

/* ----- Text. */

static int api_draw_text(void *ctx, sap_font *font, int x, int y, const char *text, size_t length,
                         sap_colour foreground, sap_colour background)
{
    return host_draw_text((host_program *)ctx, font, x, y, text, length, foreground.r, foreground.g, foreground.b,
                          foreground.a, background.r, background.g, background.b, background.a);
}

static void api_draw_text_measure(void *ctx, sap_font *font, const char *text, size_t length, int *w, int *height)
{
    host_draw_text_measure((host_program *)ctx, font, text, length, w, height);
}

static int api_draw_text_ex(void *ctx, sap_font *font, int x, int y, const char *text, size_t length,
                            sap_colour foreground, sap_colour background, const sap_text_attr *attr)
{
    return host_draw_text_ex((host_program *)ctx, font, x, y, text, length, foreground.r, foreground.g, foreground.b,
                             foreground.a, background.r, background.g, background.b, background.a, attr);
}

static void api_draw_text_measure_ex(void *ctx, sap_font *font, const char *text, size_t length, int *w,
                                     int *height, const sap_text_attr *attr)
{
    host_draw_text_measure_ex((host_program *)ctx, font, text, length, w, height, attr);
}

/* ----- Bitmaps. */

static sap_bitmap *api_draw_bitmap_new(void *ctx, int w, int height)
{
    return (sap_bitmap *)host_draw_bitmap_new((host_program *)ctx, w, height);
}

static void api_draw_bitmap_free(void *ctx, sap_bitmap *b)
{
    host_draw_bitmap_free((host_program *)ctx, b);
}

static void api_draw_copy(void *ctx, int x, int y, sap_rect r)
{
    host_draw_copy((host_program *)ctx, x, y, r.x, r.y, r.w, r.h);
}

static void api_draw_copy_between(void *ctx, sap_surface *to, int x, int y, sap_surface *from, sap_rect r)
{
    host_draw_copy_between((host_program *)ctx, to, x, y, from, r.x, r.y, r.w, r.h);
}

static sap_surface *api_draw_bitmap_surface(void *ctx, sap_bitmap *b)
{
    return (sap_surface *)host_draw_bitmap_surface((host_program *)ctx, b);
}

static void api_draw_target(void *ctx, sap_surface *s)
{
    host_draw_target((host_program *)ctx, s);
}

static sap_bitmap *api_draw_bitmap_upload(void *ctx, const sap_1bit_bitmap *b)
{
    return (sap_bitmap *)host_draw_bitmap_upload((host_program *)ctx, b->width, b->height, b->mask, b->image);
}

static void api_draw_bitmap_draw(void *ctx, sap_bitmap *b, int x, int y, sap_colour foreground, sap_colour background)
{
    host_draw_bitmap_draw((host_program *)ctx, b, x, y, foreground.r, foreground.g, foreground.b, foreground.a,
                          background.r, background.g, background.b, background.a);
}

/* ----- Save and restore. */

static sap_save *api_draw_save(void *ctx, sap_rect r)
{
    return (sap_save *)host_draw_save((host_program *)ctx, r.x, r.y, r.w, r.h);
}

static void api_draw_restore(void *ctx, sap_save *save, sap_rect r)
{
    host_draw_restore((host_program *)ctx, save, r.x, r.y, r.w, r.h);
}

static void api_draw_save_free(void *ctx, sap_save *save)
{
    host_draw_save_free((host_program *)ctx, save);
}

/* ----- Fonts. */

static sap_font *api_font_upload(void *ctx, int height, const uint8_t *glyphs)
{
    return (sap_font *)host_font_upload((host_program *)ctx, height, glyphs);
}

static void api_font_free(void *ctx, sap_font *f)
{
    host_font_free((host_program *)ctx, f);
}

/* ----- Events. */

static void api_event_wait(void *ctx, sap_event *e, unsigned milliseconds)
{
    int      kind, x, y, rx, ry, rw, rh, command, timer_id, data_size;
    void    *window, *data;
    uint8_t  buttons, modifiers;
    uint16_t key;

    host_event_wait((host_program *)ctx, &kind, &window, &x, &y, &buttons, &key, &modifiers, &rx, &ry, &rw, &rh,
                    &command, &timer_id, &data, &data_size, milliseconds);

    e->kind      = (sap_event_kind)kind;
    e->window    = (sap_window *)window;
    e->x         = x;
    e->y         = y;
    e->buttons   = buttons;
    e->key       = key;
    e->modifiers = modifiers;
    e->rect      = (sap_rect){rx, ry, rw, rh};
    e->command   = command;
    e->timer_id  = timer_id;
    e->data      = data;
    e->data_size = data_size;
}

static void api_event_timer(void *ctx, int timer_id, unsigned milliseconds)
{
    host_event_timer((host_program *)ctx, timer_id, milliseconds);
}

/* ----- Windows. */

static sap_window *api_window_create(void *ctx, sap_rect r, const char *title)
{
    return (sap_window *)host_window_create((host_program *)ctx, r.x, r.y, r.w, r.h, title);
}

static void api_window_destroy(void *ctx, sap_window *w)
{
    host_window_destroy((host_program *)ctx, w);
}

static void api_window_show(void *ctx, sap_window *w, bool show)
{
    host_window_show((host_program *)ctx, w, show);
}

static void api_window_top(void *ctx, sap_window *w)
{
    host_window_top((host_program *)ctx, w);
}

static void api_window_lower(void *ctx, sap_window *w)
{
    host_window_lower((host_program *)ctx, w);
}

static void api_window_set_plain(void *ctx, sap_window *w, bool plain)
{
    host_window_set_plain((host_program *)ctx, w, plain);
}

static void api_window_move(void *ctx, sap_window *w, int x, int y)
{
    host_window_move((host_program *)ctx, w, x, y);
}

static void api_window_size(void *ctx, sap_window *w, int width, int height)
{
    host_window_size((host_program *)ctx, w, width, height);
}

static void api_window_set_title(void *ctx, sap_window *w, const char *title)
{
    host_window_set_title((host_program *)ctx, w, title);
}

static void api_window_set_info(void *ctx, sap_window *w, const char *info)
{
    host_window_set_info((host_program *)ctx, w, info);
}

static void api_window_set_vscroll(void *ctx, sap_window *w, sap_scroll scroll)
{
    host_window_set_vscroll((host_program *)ctx, w, scroll.total, scroll.visible, scroll.first);
}

static void api_window_set_hscroll(void *ctx, sap_window *w, sap_scroll scroll)
{
    host_window_set_hscroll((host_program *)ctx, w, scroll.total, scroll.visible, scroll.first);
}

static void api_window_zoom(void *ctx, sap_window *w)
{
    host_window_zoom((host_program *)ctx, w);
}

static sap_rect api_desktop_rect(void *ctx)
{
    sap_rect r = {0, 0, 0, 0};
    (void)ctx;
    host_desktop_rect(&r.x, &r.y, &r.w, &r.h);
    return r;
}

static sap_rect api_window_content(void *ctx, sap_window *w)
{
    sap_rect r = {0, 0, 0, 0};
    host_window_content((host_program *)ctx, w, &r.x, &r.y, &r.w, &r.h);
    return r;
}

/* ----- Draw target and messages (D402). */

static void api_draw_set_window(void *ctx, sap_window *w)
{
    host_draw_set_window((host_program *)ctx, w);
}

static void api_draw_clear_window(void *ctx)
{
    host_draw_clear_window((host_program *)ctx);
}

static void api_send_message(void *ctx, sap_window *target, const void *data, int size)
{
    host_send_message((host_program *)ctx, target, data, size);
}

/* ----- Menus and dialogs. */

static void api_menu_bar_set(void *ctx, const sap_object *tree)
{
    host_menu_bar_set((host_program *)ctx, tree);
}

static int api_dialog_run(void *ctx, sap_object *tree)
{
    return host_dialog_run((host_program *)ctx, tree);
}

static int api_dialog_alert(void *ctx, int icon, const char *text, const char *buttons, int default_button)
{
    return host_dialog_alert((host_program *)ctx, icon, text, buttons, default_button);
}

/* ----- Resources. */

static const char *api_resource_string(void *ctx, int table_id, int string_id)
{
    return host_resource_string((host_program *)ctx, table_id, string_id);
}

static const void *api_resource_data(void *ctx, sap_resource_type type, int number, size_t *size)
{
    return host_resource_data((host_program *)ctx, (int)type, number, size);
}

static sap_font *api_resource_font(void *ctx, int resource_id)
{
    return (sap_font *)host_resource_font((host_program *)ctx, resource_id);
}

static void api_resource_font_free(void *ctx, sap_font *f)
{
    host_resource_font_free((host_program *)ctx, f);
}

static sap_bitmap *api_resource_image(void *ctx, int resource_id)
{
    return (sap_bitmap *)host_resource_image((host_program *)ctx, resource_id);
}

static sap_bitmap *api_resource_icon(void *ctx, int icon_id, int width, int height)
{
    return (sap_bitmap *)host_resource_icon((host_program *)ctx, icon_id, width, height);
}

/* ----- The system theme (D269). */

static const sap_theme *api_theme_get(void *ctx)
{
    (void)ctx;
    return (const sap_theme *)host_theme_get();
}

static const char *api_theme_name(void *ctx)
{
    (void)ctx;
    return host_theme_name();
}

static bool api_theme_set(void *ctx, const sap_theme *theme, const char *name)
{
    return host_theme_set((host_program *)ctx, theme, name);
}

static int api_theme_preset_count(void *ctx)
{
    (void)ctx;
    return host_theme_preset_count();
}

static const char *api_theme_preset_name(void *ctx, int index)
{
    (void)ctx;
    return host_theme_preset_name(index);
}

static bool api_theme_preset(void *ctx, int index, sap_theme *theme)
{
    (void)ctx;
    return host_theme_preset(index, theme);
}

/* ----- The clipboard (D402): one store for every program, so the wrappers ignore the context. */

static void api_clipboard_clear(void *ctx)
{
    (void)ctx;
    host_clipboard_clear();
}

static bool api_clipboard_offer(void *ctx, const char *name, const void *data, int size)
{
    (void)ctx;
    return host_clipboard_offer(name, data, size);
}

static int api_clipboard_count(void *ctx)
{
    (void)ctx;
    return host_clipboard_count();
}

static const char *api_clipboard_name(void *ctx, int index)
{
    (void)ctx;
    return host_clipboard_name(index);
}

static int api_clipboard_get(void *ctx, const char *name, void *buffer, int size)
{
    (void)ctx;
    return host_clipboard_get(name, buffer, size);
}

static int api_file_selector(void *ctx, const char *title, const char *dir, const char *pattern,
                             char *out_path, int out_size)
{
    return host_file_selector((host_program *)ctx, title, dir, pattern, out_path, out_size);
}

static sap_font *api_font_load(void *ctx, const char *path, int size)
{
    return (sap_font *)host_font_load((host_program *)ctx, path, size);
}

/* The host's record of a font is the SDK's, byte for byte, as the program reads it (D525). */
_Static_assert(sizeof(sap_font_info) == sizeof(host_font_info), "font records must match the SDK's sap_font_info");
_Static_assert(SAP_FONT_NAME_SIZE == HOST_FONT_NAME_SIZE, "font name sizes must match the SDK's");
_Static_assert(SAP_FONT_FILE_SIZE == HOST_FONT_FILE_SIZE, "font file sizes must match the SDK's");

/** The most fonts copied to a program in one call; the count still says how many there are. */
#define ENUMERATE_MAX 256

static int api_font_enumerate(void *ctx, sap_font_info *out, int max)
{
    if(!out || max <= 0) return host_font_enumerate((host_program *)ctx, NULL, 0);

    int             room = max < ENUMERATE_MAX ? max : ENUMERATE_MAX;
    host_font_info *list = calloc((size_t)room, sizeof(*list));

    if(!list) return -1;

    int count = host_font_enumerate((host_program *)ctx, list, room);
    int copy  = count < room ? count : room;

    for(int i = 0; i < copy; i++) memcpy(&out[i], &list[i], sizeof(*list));

    free(list);

    return count;
}

static int api_font_render(void *ctx, sap_font *font, const char *text, size_t length, const sap_text_attr *attr,
                           uint8_t *coverage, int width, int height)
{
    return host_font_render((host_program *)ctx, font, text, length, attr, coverage, width, height) ? 1 : 0;
}

static void api_draw_line_styled(void *ctx, int x0, int y0, int x1, int y1, sap_colour colour, int style, int width)
{
    host_draw_line_styled((host_program *)ctx, x0, y0, x1, y1, colour.r, colour.g, colour.b, colour.a, style, width);
}

static int api_file_selector_save(void *ctx, const char *title, const char *dir, const char *pattern,
                                  char *out_path, int out_size)
{
    return host_file_selector_save((host_program *)ctx, title, dir, pattern, out_path, out_size);
}

static int api_exec(void *ctx, const char *path)
{
    return host_exec((host_program *)ctx, path);
}

static int api_exec_wait(void *ctx, const char *path)
{
    return host_exec_wait((host_program *)ctx, path);
}

static int64_t api_exec_dos(void *ctx, const char *path, const char *command_line, const char *prompt)
{
    return host_exec_dos((host_program *)ctx, path, command_line, prompt);
}

static void api_desktop_redraw(void *ctx)
{
    host_desktop_redraw((host_program *)ctx);
}

static void api_menu_hover(void *ctx, int on)
{
    host_menu_hover((host_program *)ctx, on != 0);
}

static void api_pointer_shape(void *ctx, int shape)
{
    host_pointer_shape((host_program *)ctx, shape);
}

static void api_pointer_custom(void *ctx, int hot_x, int hot_y, const uint16_t *masks)
{
    host_pointer_custom((host_program *)ctx, hot_x, hot_y, masks);
}

/* ----- The table. */

/** Fills @p api with the host's functions, with @p ctx as the context pointer. */
void host_api_init(sap_host_api *api, void *ctx)
{
    memset(api, 0, sizeof(*api));

    api->ctx = ctx;

    api->draw_screen = api_draw_screen;

    api->draw_clip              = api_draw_clip;
    api->draw_unclip            = api_draw_unclip;
    api->draw_pixel             = api_draw_pixel;
    api->draw_fill              = api_draw_fill;
    api->draw_hline             = api_draw_hline;
    api->draw_vline             = api_draw_vline;
    api->draw_frame             = api_draw_frame;
    api->draw_line              = api_draw_line;
    api->draw_round_box         = api_draw_round_box;
    api->draw_disc              = api_draw_disc;
    api->draw_circle            = api_draw_circle;
    api->draw_ellipse           = api_draw_ellipse;
    api->draw_polygon           = api_draw_polygon;
    api->draw_polyline          = api_draw_polyline;
    api->draw_invert            = api_draw_invert;
    api->draw_flush             = api_draw_flush;
    api->draw_get_pixel         = api_draw_get_pixel;
    api->draw_pattern_fill      = api_draw_pattern_fill;
    api->draw_pattern_fill_over = api_draw_pattern_fill_over;
    api->draw_dotted_hline      = api_draw_dotted_hline;
    api->draw_svg               = api_draw_svg;
    api->draw_png               = api_draw_png;

    api->draw_text         = api_draw_text;
    api->draw_text_measure = api_draw_text_measure;

    api->draw_bitmap_new    = api_draw_bitmap_new;
    api->draw_bitmap_free   = api_draw_bitmap_free;
    api->draw_copy          = api_draw_copy;
    api->draw_bitmap_upload = api_draw_bitmap_upload;
    api->draw_bitmap_draw   = api_draw_bitmap_draw;

    api->draw_bitmap_surface = api_draw_bitmap_surface;
    api->draw_target         = api_draw_target;
    api->draw_copy_between   = api_draw_copy_between;

    api->file_selector_save = api_file_selector_save;

    api->font_load        = api_font_load;
    api->font_render      = api_font_render;
    api->draw_line_styled = api_draw_line_styled;
    api->font_enumerate   = api_font_enumerate;

    api->draw_save       = api_draw_save;
    api->draw_restore    = api_draw_restore;
    api->draw_save_free  = api_draw_save_free;

    api->font_upload = api_font_upload;
    api->font_free   = api_font_free;

    api->event_wait  = api_event_wait;
    api->event_timer = api_event_timer;

    api->window_create     = api_window_create;
    api->window_destroy    = api_window_destroy;
    api->window_show       = api_window_show;
    api->window_top        = api_window_top;
    api->window_lower      = api_window_lower;
    api->window_set_plain  = api_window_set_plain;
    api->window_move       = api_window_move;
    api->window_size       = api_window_size;
    api->window_set_title  = api_window_set_title;
    api->window_content    = api_window_content;

    api->draw_set_window   = api_draw_set_window;
    api->draw_clear_window = api_draw_clear_window;
    api->send_message      = api_send_message;

    api->menu_bar_set  = api_menu_bar_set;
    api->dialog_run    = api_dialog_run;
    api->dialog_alert  = api_dialog_alert;

    api->resource_string     = api_resource_string;
    api->resource_data       = api_resource_data;
    api->resource_font       = api_resource_font;
    api->resource_font_free  = api_resource_font_free;
    api->resource_image      = api_resource_image;
    api->resource_icon       = api_resource_icon;

    api->draw_text_ex         = api_draw_text_ex;
    api->draw_text_measure_ex = api_draw_text_measure_ex;

    api->theme_get          = api_theme_get;
    api->theme_name         = api_theme_name;
    api->theme_set          = api_theme_set;
    api->theme_preset_count = api_theme_preset_count;
    api->theme_preset_name  = api_theme_preset_name;
    api->theme_preset       = api_theme_preset;

    api->clipboard_clear = api_clipboard_clear;
    api->clipboard_offer = api_clipboard_offer;
    api->clipboard_count = api_clipboard_count;
    api->clipboard_name  = api_clipboard_name;
    api->clipboard_get   = api_clipboard_get;

    api->file_selector = api_file_selector;
    api->exec          = api_exec;
    api->exec_wait     = api_exec_wait;
    api->window_set_info    = api_window_set_info;
    api->window_set_vscroll = api_window_set_vscroll;
    api->window_set_hscroll = api_window_set_hscroll;
    api->window_zoom        = api_window_zoom;
    api->desktop_rect       = api_desktop_rect;
    api->desktop_redraw     = api_desktop_redraw;
    api->pointer_shape      = api_pointer_shape;
    api->pointer_custom     = api_pointer_custom;
    api->exec_dos           = api_exec_dos;
    api->menu_hover         = api_menu_hover;
}

/* ----- The program's coroutine (D253). */

/** The API table and entry point a program's coroutine runs with; freed by the coroutine when it ends. */
struct app_thread
{
    sap_host_api  api;
    host_program *p;
    int         (*entry)(const sap_host_api *);
};

static int app_thread_main(void *arg)
{
    struct app_thread *t = arg;
    int result = t->entry(&t->api);

    host_program_finished(t->p, result);
    free(t);
    return 0;
}

int host_api_start(host_program *p, void *entry, thrd_t *out_thread)
{
    struct app_thread *t = malloc(sizeof *t);

    if(!t) return -1;

    host_api_init(&t->api, p);
    t->p     = p;
    t->entry = (int (*)(const sap_host_api *))entry;

    if(thrd_create(out_thread, app_thread_main, t) != thrd_success)
    {
        free(t);
        return -1;
    }

    return 0;
}
