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
 * @file host_api_tests.cpp
 * @brief Unit tests for the bindings' argument marshaling (D343, D402, D403): host_api.c adapts the SDK's public
 * types to the primitive types of host.h, and these tests check each adaptation against recording host_* stubs.
 *
 * The target compiles apps/sapphire/host_api.c with the SDK headers and these stubs instead of host.c, so no
 * component of lib/sapphire takes part: what is tested is only how the table's functions break the SDK types into
 * primitives, pass handles and pointers through, and pack the results back.
 */

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <vector>
#include <string>

#include <gtest/gtest.h>

#include <sapphire/sapphire.h>

#include "clipboard.h"
#include "host.h"

extern "C" void host_api_init(sap_host_api *api, void *ctx);

namespace
{

/* ----- The recorded call. */

struct RecordedCall
{
    std::string              name;
    const void              *ctx = nullptr;
    std::vector<int64_t>     ints;   /* Integer arguments, in order. */
    std::vector<const void *> ptrs;  /* Pointer arguments, in order. */
};

RecordedCall g_call;
int          g_calls = 0;

/* Values the stubs return or write through out-parameters, set by each test. */
void        *g_return_pointer = nullptr;
int          g_return_int = 0;
const char  *g_return_string = nullptr;
uint8_t      g_pixel[4] = {0, 0, 0, 0};
int          g_content[4] = {0, 0, 0, 0};
int          g_desktop[4] = {0, 0, 0, 0};
int          g_measure[2] = {0, 0};
size_t       g_resource_size = 0;
const void  *g_resource_data = nullptr;

struct
{
    int      kind;
    void    *window;
    int      x, y;
    uint8_t  buttons;
    uint16_t key;
    uint8_t  modifiers;
    int      rx, ry, rw, rh;
    int      command;
    int      timer_id;
    void    *data;
    int      data_size;
} g_event;

void record(const char *name, const void *ctx)
{
    g_call       = RecordedCall();
    g_call.name  = name;
    g_call.ctx   = ctx;
    g_calls++;
}

}  // namespace

/* ----- Recording stubs for the host_* functions host_api.c calls. */

extern "C"
{

void *host_draw_screen(host_program *p)
{
    record("host_draw_screen", p);
    return g_return_pointer;
}

void host_draw_clip(host_program *p, int x, int y, int w, int h)
{
    record("host_draw_clip", p);
    g_call.ints = {x, y, w, h};
}

void host_draw_unclip(host_program *p)
{
    record("host_draw_unclip", p);
}

void host_draw_pixel(host_program *p, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_pixel", p);
    g_call.ints = {x, y, r, g, b, a};
}

void host_draw_fill(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_fill", p);
    g_call.ints = {x, y, w, h, r, g, b, a};
}

void host_draw_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_hline", p);
    g_call.ints = {x, y, w, r, g, b, a};
}

void host_draw_vline(host_program *p, int x, int y, int height, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_vline", p);
    g_call.ints = {x, y, height, r, g, b, a};
}

void host_draw_frame(host_program *p, int x, int y, int w, int h, int thickness, uint8_t r, uint8_t g, uint8_t b,
                     uint8_t a)
{
    record("host_draw_frame", p);
    g_call.ints = {x, y, w, h, thickness, r, g, b, a};
}

void host_draw_line(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_line", p);
    g_call.ints = {x0, y0, x1, y1, r, g, b, a};
}

void host_draw_round_box(host_program *p, int x, int y, int w, int h, int radius, uint8_t r, uint8_t g, uint8_t b,
                         uint8_t a)
{
    record("host_draw_round_box", p);
    g_call.ints = {x, y, w, h, radius, r, g, b, a};
}

void host_draw_disc(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_disc", p);
    g_call.ints = {cx, cy, radius, r, g, b, a};
}

void host_draw_circle(host_program *p, int cx, int cy, int radius, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_circle", p);
    g_call.ints = {cx, cy, radius, r, g, b, a};
}

void host_draw_ellipse(host_program *p, int x, int y, int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_ellipse", p);
    g_call.ints = {x, y, w, h, r, g, b, a};
}

void host_draw_polygon(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_polygon", p);
    g_call.ptrs = {points};
    g_call.ints = {count, r, g, b, a};
}

void host_draw_polyline(host_program *p, const int *points, int count, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_polyline", p);
    g_call.ptrs = {points};
    g_call.ints = {count, r, g, b, a};
}

void host_draw_invert(host_program *p, int x, int y, int w, int h)
{
    record("host_draw_invert", p);
    g_call.ints = {x, y, w, h};
}

void host_draw_flush(host_program *p, int x, int y, int w, int h)
{
    record("host_draw_flush", p);
    g_call.ints = {x, y, w, h};
}

void host_draw_get_pixel(host_program *p, int x, int y, uint8_t *r, uint8_t *g, uint8_t *b, uint8_t *a)
{
    record("host_draw_get_pixel", p);
    g_call.ints = {x, y};
    *r = g_pixel[0];
    *g = g_pixel[1];
    *b = g_pixel[2];
    *a = g_pixel[3];
}

void host_draw_pattern_fill(host_program *p, int x, int y, int w, int h, const uint8_t *pattern, uint8_t fr,
                            uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    record("host_draw_pattern_fill", p);
    g_call.ptrs = {pattern};
    g_call.ints = {x, y, w, h, fr, fg, fb, fa, br, bg, bb, ba};
}

void host_draw_pattern_fill_over(host_program *p, int x, int y, int w, int h, const uint8_t *pattern, uint8_t fr,
                                 uint8_t fg, uint8_t fb, uint8_t fa)
{
    record("host_draw_pattern_fill_over", p);
    g_call.ptrs = {pattern};
    g_call.ints = {x, y, w, h, fr, fg, fb, fa};
}

void host_draw_dotted_hline(host_program *p, int x, int y, int w, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    record("host_draw_dotted_hline", p);
    g_call.ints = {x, y, w, r, g, b, a};
}

int host_draw_svg(host_program *p, const char *svg_data, int svg_size, int x, int y, int width, int height)
{
    record("host_draw_svg", p);
    g_call.ptrs = {svg_data};
    g_call.ints = {svg_size, x, y, width, height};
    return g_return_int;
}

int host_draw_png(host_program *p, const unsigned char *png_data, int png_size, int x, int y, int width, int height)
{
    record("host_draw_png", p);
    g_call.ptrs = {png_data};
    g_call.ints = {png_size, x, y, width, height};
    return g_return_int;
}

int host_draw_text(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr, uint8_t fg,
                   uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    record("host_draw_text", p);
    g_call.ptrs = {font, text};
    g_call.ints = {x, y, (int64_t)length, fr, fg, fb, fa, br, bg, bb, ba};
    return g_return_int;
}

void host_draw_text_measure(host_program *p, void *font, const char *text, size_t length, int *w, int *height)
{
    record("host_draw_text_measure", p);
    g_call.ptrs = {font, text};
    g_call.ints = {(int64_t)length};
    *w      = g_measure[0];
    *height = g_measure[1];
}

int host_draw_text_ex(host_program *p, void *font, int x, int y, const char *text, size_t length, uint8_t fr,
                      uint8_t fg, uint8_t fb, uint8_t fa, uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba,
                      const void *attr)
{
    record("host_draw_text_ex", p);
    g_call.ptrs = {font, text, attr};
    g_call.ints = {x, y, (int64_t)length, fr, fg, fb, fa, br, bg, bb, ba};
    return g_return_int;
}

void host_draw_text_measure_ex(host_program *p, void *font, const char *text, size_t length, int *w, int *height,
                               const void *attr)
{
    record("host_draw_text_measure_ex", p);
    g_call.ptrs = {font, text, attr};
    g_call.ints = {(int64_t)length};
    *w      = g_measure[0];
    *height = g_measure[1];
}

void *host_draw_bitmap_new(host_program *p, int w, int height)
{
    record("host_draw_bitmap_new", p);
    g_call.ints = {w, height};
    return g_return_pointer;
}

void host_draw_bitmap_free(host_program *p, void *b)
{
    record("host_draw_bitmap_free", p);
    g_call.ptrs = {b};
}

void host_draw_copy(host_program *p, int x, int y, int rx, int ry, int rw, int rh)
{
    record("host_draw_copy", p);
    g_call.ints = {x, y, rx, ry, rw, rh};
}

void host_draw_copy_between(host_program *p, void *to, int x, int y, void *from, int rx, int ry, int rw, int rh)
{
    record("host_draw_copy_between", p);
    g_call.ptrs = {to, from};
    g_call.ints = {x, y, rx, ry, rw, rh};
}

void *host_draw_bitmap_surface(host_program *p, void *b)
{
    record("host_draw_bitmap_surface", p);
    g_call.ptrs = {b};
    return g_return_pointer;
}

void host_draw_target(host_program *p, void *surface)
{
    record("host_draw_target", p);
    g_call.ptrs = {surface};
}

void *host_draw_bitmap_upload(host_program *p, int width, int height, const uint8_t *mask, const uint8_t *image)
{
    record("host_draw_bitmap_upload", p);
    g_call.ptrs = {mask, image};
    g_call.ints = {width, height};
    return g_return_pointer;
}

void host_draw_bitmap_draw(host_program *p, void *b, int x, int y, uint8_t fr, uint8_t fg, uint8_t fb, uint8_t fa,
                           uint8_t br, uint8_t bg, uint8_t bb, uint8_t ba)
{
    record("host_draw_bitmap_draw", p);
    g_call.ptrs = {b};
    g_call.ints = {x, y, fr, fg, fb, fa, br, bg, bb, ba};
}

void *host_draw_save(host_program *p, int x, int y, int w, int h)
{
    record("host_draw_save", p);
    g_call.ints = {x, y, w, h};
    return g_return_pointer;
}

void host_draw_restore(host_program *p, void *save, int x, int y, int w, int h)
{
    record("host_draw_restore", p);
    g_call.ptrs = {save};
    g_call.ints = {x, y, w, h};
}

void host_draw_save_free(host_program *p, void *save)
{
    record("host_draw_save_free", p);
    g_call.ptrs = {save};
}

void *host_font_upload(host_program *p, int height, const uint8_t *glyphs)
{
    record("host_font_upload", p);
    g_call.ptrs = {glyphs};
    g_call.ints = {height};
    return g_return_pointer;
}

void host_font_free(host_program *p, void *f)
{
    record("host_font_free", p);
    g_call.ptrs = {f};
}

void host_event_wait(host_program *p, int *kind, void **window, int *x, int *y, uint8_t *buttons, uint16_t *key,
                     uint8_t *modifiers, int *rx, int *ry, int *rw, int *rh, int *command, int *timer_id, void **data,
                     int *data_size, unsigned milliseconds)
{
    record("host_event_wait", p);
    g_call.ints = {(int64_t)milliseconds};
    *kind      = g_event.kind;
    *window    = g_event.window;
    *x         = g_event.x;
    *y         = g_event.y;
    *buttons   = g_event.buttons;
    *key       = g_event.key;
    *modifiers = g_event.modifiers;
    *rx        = g_event.rx;
    *ry        = g_event.ry;
    *rw        = g_event.rw;
    *rh        = g_event.rh;
    *command   = g_event.command;
    *timer_id  = g_event.timer_id;
    *data       = g_event.data;
    *data_size  = g_event.data_size;
}

void host_event_timer(host_program *p, int timer_id, unsigned milliseconds)
{
    record("host_event_timer", p);
    g_call.ints = {timer_id, (int64_t)milliseconds};
}

void *host_window_create(host_program *p, int x, int y, int w, int h, const char *title)
{
    record("host_window_create", p);
    g_call.ptrs = {title};
    g_call.ints = {x, y, w, h};
    return g_return_pointer;
}

void host_window_destroy(host_program *p, void *w)
{
    record("host_window_destroy", p);
    g_call.ptrs = {w};
}

void host_window_show(host_program *p, void *w, bool show)
{
    record("host_window_show", p);
    g_call.ptrs = {w};
    g_call.ints = {show ? 1 : 0};
}

void host_window_top(host_program *p, void *w)
{
    record("host_window_top", p);
    g_call.ptrs = {w};
}

void host_window_lower(host_program *p, void *w)
{
    record("host_window_lower", p);
    g_call.ptrs = {w};
}

void host_window_set_plain(host_program *p, void *w, bool plain)
{
    record("host_window_set_plain", p);
    g_call.ptrs = {w};
    g_call.ints = {plain ? 1 : 0};
}

void host_window_move(host_program *p, void *w, int x, int y)
{
    record("host_window_move", p);
    g_call.ptrs = {w};
    g_call.ints = {x, y};
}

void host_window_size(host_program *p, void *w, int width, int height)
{
    record("host_window_size", p);
    g_call.ptrs = {w};
    g_call.ints = {width, height};
}

void host_window_set_title(host_program *p, void *w, const char *title)
{
    record("host_window_set_title", p);
    g_call.ptrs = {w, title};
}

void host_window_content(host_program *p, void *w, int *x, int *y, int *width, int *height)
{
    record("host_window_content", p);
    g_call.ptrs = {w};
    *x      = g_content[0];
    *y      = g_content[1];
    *width  = g_content[2];
    *height = g_content[3];
}

void host_draw_set_window(host_program *p, void *w)
{
    record("host_draw_set_window", p);
    g_call.ptrs = {w};
}

void host_draw_clear_window(host_program *p)
{
    record("host_draw_clear_window", p);
}

void host_send_message(host_program *p, void *target, const void *data, int size)
{
    record("host_send_message", p);
    g_call.ptrs = {target, data};
    g_call.ints = {size};
}

void host_menu_bar_set(host_program *p, const void *tree)
{
    record("host_menu_bar_set", p);
    g_call.ptrs = {tree};
}

int host_dialog_run(host_program *p, void *tree)
{
    record("host_dialog_run", p);
    g_call.ptrs = {tree};
    return g_return_int;
}

int host_dialog_alert(host_program *p, int icon, const char *text, const char *buttons, int default_button)
{
    record("host_dialog_alert", p);
    g_call.ptrs = {text, buttons};
    g_call.ints = {icon, default_button};
    return g_return_int;
}

const char *host_resource_string(host_program *p, int table_id, int string_id)
{
    record("host_resource_string", p);
    g_call.ints = {table_id, string_id};
    return g_return_string;
}

const void *host_resource_data(host_program *p, int type, int number, size_t *size)
{
    record("host_resource_data", p);
    g_call.ints = {type, number};
    *size = g_resource_size;
    return g_resource_data;
}

void *host_resource_font(host_program *p, int resource_id)
{
    record("host_resource_font", p);
    g_call.ints = {resource_id};
    return g_return_pointer;
}

void host_resource_font_free(host_program *p, void *f)
{
    record("host_resource_font_free", p);
    g_call.ptrs = {f};
}

void *host_resource_image(host_program *p, int resource_id)
{
    record("host_resource_image", p);
    g_call.ints = {resource_id};
    return g_return_pointer;
}

void *host_resource_icon(host_program *p, int icon_id, int width, int height)
{
    record("host_resource_icon", p);
    g_call.ints = {icon_id, width, height};
    return g_return_pointer;
}

const void *host_theme_get(void)
{
    record("host_theme_get", nullptr);
    return g_return_pointer;
}

const char *host_theme_name(void)
{
    record("host_theme_name", nullptr);
    return g_return_string;
}

bool host_theme_set(host_program *p, const void *theme, const char *name)
{
    record("host_theme_set", p);
    g_call.ptrs = {theme, name};
    return g_return_int != 0;
}

int host_theme_preset_count(void)
{
    record("host_theme_preset_count", nullptr);
    return g_return_int;
}

const char *host_theme_preset_name(int index)
{
    record("host_theme_preset_name", nullptr);
    g_call.ints = {index};
    return g_return_string;
}

bool host_theme_preset(int index, void *theme)
{
    record("host_theme_preset", nullptr);
    g_call.ints = {index};
    g_call.ptrs = {theme};
    return g_return_int != 0;
}

void host_clipboard_clear(void)
{
    record("host_clipboard_clear", nullptr);
}

bool host_clipboard_offer(const char *name, const void *data, int size)
{
    record("host_clipboard_offer", nullptr);
    g_call.ptrs = {name, data};
    g_call.ints = {size};
    return g_return_int != 0;
}

int host_clipboard_count(void)
{
    record("host_clipboard_count", nullptr);
    return g_return_int;
}

const char *host_clipboard_name(int index)
{
    record("host_clipboard_name", nullptr);
    g_call.ints = {index};
    return g_return_string;
}

int host_clipboard_get(const char *name, void *buffer, int size)
{
    record("host_clipboard_get", nullptr);
    g_call.ptrs = {name, buffer};
    g_call.ints = {size};
    return g_return_int;
}

void *host_font_load(host_program *p, const char *path, int em)
{
    record("host_font_load", p);
    g_call.ptrs = {path};
    g_call.ints = {em};
    return g_return_pointer;
}

int host_font_enumerate(host_program *p, host_font_info *out, int max)
{
    record("host_font_enumerate", p);
    g_call.ints = {max};

    /* The fonts are named Font0, Font1 and so on; there are g_return_int of them. */
    for(int i = 0; out && i < max && i < g_return_int; i++) snprintf(out[i].family, HOST_FONT_NAME_SIZE, "Font%d", i);

    return g_return_int;
}

bool host_font_render(host_program *p, void *font, const char *text, size_t length, const void *attr,
                      uint8_t *coverage, int width, int height)
{
    record("host_font_render", p);
    g_call.ptrs = {font, text, attr, coverage};
    g_call.ints = {(int64_t)length, width, height};
    return g_return_int != 0;
}

void host_draw_line_styled(host_program *p, int x0, int y0, int x1, int y1, uint8_t r, uint8_t g, uint8_t b,
                           uint8_t a, int style, int width)
{
    record("host_draw_line_styled", p);
    g_call.ints = {x0, y0, x1, y1, r, g, b, a, style, width};
}

int host_file_selector_save(host_program *p, const char *title, const char *dir, const char *pattern,
                            char *out_path, int out_size)
{
    record("host_file_selector_save", p);
    g_call.ptrs = {title, dir, pattern, out_path};
    g_call.ints = {out_size};
    return g_return_int;
}

int host_file_selector(host_program *p, const char *title, const char *dir, const char *pattern,
                       char *out_path, int out_size)
{
    record("host_file_selector", p);
    g_call.ptrs = {title, dir, pattern, out_path};
    g_call.ints = {out_size};
    return g_return_int;
}

int host_exec(host_program *p, const char *path)
{
    record("host_exec", p);
    g_call.ptrs = {path};
    return g_return_int;
}

int host_exec_wait(host_program *p, const char *path)
{
    record("host_exec_wait", p);
    g_call.ptrs = {path};
    return g_return_int;
}

int64_t host_exec_dos(host_program *p, const char *path, const char *command_line, const char *prompt)
{
    record("host_exec_dos", p);
    g_call.ptrs = {path, command_line, prompt};
    return g_return_int;
}

void host_menu_hover(host_program *p, bool on)
{
    record("host_menu_hover", p);
    g_call.ints = {on ? 1 : 0};
}

void host_desktop_redraw(host_program *p)
{
    record("host_desktop_redraw", p);
}

void host_pointer_shape(host_program *p, int shape)
{
    record("host_pointer_shape", p);
    g_call.ints = {shape};
}

void host_pointer_custom(host_program *p, int hot_x, int hot_y, const uint16_t *masks)
{
    record("host_pointer_custom", p);
    g_call.ints = {hot_x, hot_y};
    g_call.ptrs = {masks};
}

void host_window_set_info(host_program *p, void *w, const char *info)
{
    record("host_window_set_info", p);
    g_call.ptrs = {w, info};
}

void host_window_set_vscroll(host_program *p, void *w, int total, int visible, int first)
{
    record("host_window_set_vscroll", p);
    g_call.ptrs = {w};
    g_call.ints = {total, visible, first};
}

void host_window_set_hscroll(host_program *p, void *w, int total, int visible, int first)
{
    record("host_window_set_hscroll", p);
    g_call.ptrs = {w};
    g_call.ints = {total, visible, first};
}

void host_window_zoom(host_program *p, void *w)
{
    record("host_window_zoom", p);
    g_call.ptrs = {w};
}

void host_desktop_rect(int *x, int *y, int *w, int *h)
{
    record("host_desktop_rect", NULL);
    *x = g_desktop[0];
    *y = g_desktop[1];
    *w = g_desktop[2];
    *h = g_desktop[3];
}

void host_program_finished(host_program *p, int exit_code)
{
    record("host_program_finished", p);
    g_call.ints = {exit_code};
}

}  // extern "C"

namespace
{

class HostApiTest : public ::testing::Test
{
protected:
    sap_host_api api;
    int          ctx_sentinel = 0;

    void SetUp() override
    {
        g_calls          = 0;
        g_call           = RecordedCall();
        g_return_pointer = nullptr;
        g_return_int     = 0;
        g_return_string  = nullptr;
        std::memset(g_pixel, 0, sizeof(g_pixel));
        std::memset(g_content, 0, sizeof(g_content));
        std::memset(g_measure, 0, sizeof(g_measure));
        g_resource_size = 0;
        g_resource_data = nullptr;
        std::memset(&g_event, 0, sizeof(g_event));

        host_api_init(&api, &ctx_sentinel);
    }
};

TEST_F(HostApiTest, TableIsFullyPopulated)
{
    EXPECT_EQ(api.ctx, &ctx_sentinel);

    EXPECT_NE(api.draw_screen, nullptr);
    EXPECT_NE(api.draw_clip, nullptr);
    EXPECT_NE(api.draw_unclip, nullptr);
    EXPECT_NE(api.draw_pixel, nullptr);
    EXPECT_NE(api.draw_fill, nullptr);
    EXPECT_NE(api.draw_hline, nullptr);
    EXPECT_NE(api.draw_vline, nullptr);
    EXPECT_NE(api.draw_frame, nullptr);
    EXPECT_NE(api.draw_line, nullptr);
    EXPECT_NE(api.draw_round_box, nullptr);
    EXPECT_NE(api.draw_disc, nullptr);
    EXPECT_NE(api.draw_circle, nullptr);
    EXPECT_NE(api.draw_ellipse, nullptr);
    EXPECT_NE(api.draw_polygon, nullptr);
    EXPECT_NE(api.draw_polyline, nullptr);
    EXPECT_NE(api.draw_invert, nullptr);
    EXPECT_NE(api.draw_flush, nullptr);
    EXPECT_NE(api.draw_get_pixel, nullptr);
    EXPECT_NE(api.draw_pattern_fill, nullptr);
    EXPECT_NE(api.draw_pattern_fill_over, nullptr);
    EXPECT_NE(api.draw_dotted_hline, nullptr);
    EXPECT_NE(api.draw_svg, nullptr);
    EXPECT_NE(api.draw_png, nullptr);
    EXPECT_NE(api.draw_text, nullptr);
    EXPECT_NE(api.draw_text_measure, nullptr);
    EXPECT_NE(api.draw_text_ex, nullptr);
    EXPECT_NE(api.draw_text_measure_ex, nullptr);
    EXPECT_NE(api.draw_bitmap_new, nullptr);
    EXPECT_NE(api.draw_bitmap_free, nullptr);
    EXPECT_NE(api.draw_copy, nullptr);
    EXPECT_NE(api.draw_bitmap_upload, nullptr);
    EXPECT_NE(api.draw_bitmap_draw, nullptr);
    EXPECT_NE(api.draw_save, nullptr);
    EXPECT_NE(api.draw_restore, nullptr);
    EXPECT_NE(api.draw_save_free, nullptr);
    EXPECT_NE(api.font_upload, nullptr);
    EXPECT_NE(api.font_free, nullptr);
    EXPECT_NE(api.event_wait, nullptr);
    EXPECT_NE(api.event_timer, nullptr);
    EXPECT_NE(api.window_create, nullptr);
    EXPECT_NE(api.window_destroy, nullptr);
    EXPECT_NE(api.window_show, nullptr);
    EXPECT_NE(api.window_top, nullptr);
    EXPECT_NE(api.window_move, nullptr);
    EXPECT_NE(api.window_size, nullptr);
    EXPECT_NE(api.window_set_title, nullptr);
    EXPECT_NE(api.window_content, nullptr);
    EXPECT_NE(api.draw_set_window, nullptr);
    EXPECT_NE(api.draw_clear_window, nullptr);
    EXPECT_NE(api.send_message, nullptr);
    EXPECT_NE(api.menu_bar_set, nullptr);
    EXPECT_NE(api.dialog_run, nullptr);
    EXPECT_NE(api.dialog_alert, nullptr);
    EXPECT_NE(api.resource_string, nullptr);
    EXPECT_NE(api.resource_data, nullptr);
    EXPECT_NE(api.resource_font, nullptr);
    EXPECT_NE(api.resource_font_free, nullptr);
    EXPECT_NE(api.resource_image, nullptr);
    EXPECT_NE(api.resource_icon, nullptr);
}

TEST_F(HostApiTest, RectsAndColoursBreakIntoPrimitives)
{
    api.draw_fill(api.ctx, {1, 2, 3, 4}, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_fill");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8}));

    api.draw_frame(api.ctx, {1, 2, 3, 4}, 9, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_frame");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 9, 5, 6, 7, 8}));

    api.draw_copy(api.ctx, 7, 8, {1, 2, 3, 4});
    EXPECT_EQ(g_call.name, "host_draw_copy");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{7, 8, 1, 2, 3, 4}));

    api.draw_clip(api.ctx, {1, 2, 3, 4});
    EXPECT_EQ(g_call.name, "host_draw_clip");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4}));

    api.draw_invert(api.ctx, {1, 2, 3, 4});
    EXPECT_EQ(g_call.name, "host_draw_invert");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4}));

    api.draw_pixel(api.ctx, 10, 20, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_pixel");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{10, 20, 5, 6, 7, 8}));

    api.draw_line(api.ctx, 1, 2, 3, 4, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_line");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8}));

    api.draw_round_box(api.ctx, {1, 2, 3, 4}, 5, {6, 7, 8, 9});
    EXPECT_EQ(g_call.name, "host_draw_round_box");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9}));

    api.draw_disc(api.ctx, 10, 20, 30, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_disc");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{10, 20, 30, 5, 6, 7, 8}));

    api.draw_ellipse(api.ctx, {1, 2, 3, 4}, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_ellipse");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8}));
}

TEST_F(HostApiTest, GetPixelComesBackAsAColour)
{
    g_pixel[0] = 9;
    g_pixel[1] = 8;
    g_pixel[2] = 7;
    g_pixel[3] = 6;

    sap_colour c = api.draw_get_pixel(api.ctx, 3, 4);
    EXPECT_EQ(g_call.name, "host_draw_get_pixel");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3, 4}));
    EXPECT_EQ(c.r, 9);
    EXPECT_EQ(c.g, 8);
    EXPECT_EQ(c.b, 7);
    EXPECT_EQ(c.a, 6);
}

TEST_F(HostApiTest, PointArraysPassAsIntPointers)
{
    sap_point points[2] = {{1, 2}, {3, 4}};

    api.draw_polygon(api.ctx, points, 2, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_polygon");
    ASSERT_EQ(g_call.ptrs.size(), 1u);
    EXPECT_EQ(g_call.ptrs[0], points);
    /* The host reads the points as interleaved x, y ints. */
    const int *as_ints = static_cast<const int *>(g_call.ptrs[0]);
    EXPECT_EQ(as_ints[0], 1);
    EXPECT_EQ(as_ints[1], 2);
    EXPECT_EQ(as_ints[2], 3);
    EXPECT_EQ(as_ints[3], 4);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{2, 5, 6, 7, 8}));

    api.draw_polyline(api.ctx, points, 2, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_polyline");
    EXPECT_EQ(g_call.ptrs[0], points);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{2, 5, 6, 7, 8}));
}

TEST_F(HostApiTest, PatternFillsPassTheRowsAndFlattenBothColours)
{
    sap_pattern pattern;
    std::memset(pattern.rows, 0xAA, sizeof(pattern.rows));

    api.draw_pattern_fill(api.ctx, {1, 2, 3, 4}, &pattern, {5, 6, 7, 8}, {9, 10, 11, 12});
    EXPECT_EQ(g_call.name, "host_draw_pattern_fill");
    ASSERT_EQ(g_call.ptrs.size(), 1u);
    EXPECT_EQ(g_call.ptrs[0], pattern.rows);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}));

    api.draw_pattern_fill_over(api.ctx, {1, 2, 3, 4}, &pattern, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_pattern_fill_over");
    EXPECT_EQ(g_call.ptrs[0], pattern.rows);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8}));
}

TEST_F(HostApiTest, EventWaitUnpacksThePrimitiveOutParameters)
{
    g_event.kind      = SAP_EVENT_SIZED;
    g_event.window    = (void *)0x1234;
    g_event.x         = 10;
    g_event.y         = 20;
    g_event.buttons   = 3;
    g_event.key       = 0x1B;
    g_event.modifiers = 5;
    g_event.rx        = 1;
    g_event.ry        = 2;
    g_event.rw        = 3;
    g_event.rh        = 4;
    g_event.command   = 77;
    g_event.timer_id  = 88;

    sap_event e;
    std::memset(&e, 0xFF, sizeof(e));
    api.event_wait(api.ctx, &e, 500);

    EXPECT_EQ(g_call.name, "host_event_wait");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{500}));
    EXPECT_EQ(e.kind, SAP_EVENT_SIZED);
    EXPECT_EQ(e.window, (sap_window *)0x1234);
    EXPECT_EQ(e.x, 10);
    EXPECT_EQ(e.y, 20);
    EXPECT_EQ(e.buttons, 3);
    EXPECT_EQ(e.key, 0x1B);
    EXPECT_EQ(e.modifiers, 5);
    EXPECT_EQ(e.rect.x, 1);
    EXPECT_EQ(e.rect.y, 2);
    EXPECT_EQ(e.rect.w, 3);
    EXPECT_EQ(e.rect.h, 4);
    EXPECT_EQ(e.command, 77);
    EXPECT_EQ(e.timer_id, 88);
    EXPECT_EQ(e.data, nullptr);
    EXPECT_EQ(e.data_size, 0);
}

/* A message's event carries the data the host keeps for it (D402). */
TEST_F(HostApiTest, EventWaitPassesAMessagesData)
{
    char text[] = "ping";

    g_event.kind      = SAP_EVENT_MESSAGE;
    g_event.window    = (void *)0x1234;
    g_event.data      = text;
    g_event.data_size = 5;

    sap_event e;
    api.event_wait(api.ctx, &e, 0);

    EXPECT_EQ(e.kind, SAP_EVENT_MESSAGE);
    EXPECT_EQ(e.data, (void *)text);
    EXPECT_EQ(e.data_size, 5);
}

TEST_F(HostApiTest, EventTimerPassesIdAndMilliseconds)
{
    api.event_timer(api.ctx, 5, 250);
    EXPECT_EQ(g_call.name, "host_event_timer");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{5, 250}));
}

TEST_F(HostApiTest, WindowHandlesPassThroughUnchanged)
{
    g_return_pointer = (void *)0xABCD;

    sap_window *w = api.window_create(api.ctx, {1, 2, 3, 4}, "Title");
    EXPECT_EQ(g_call.name, "host_window_create");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4}));
    ASSERT_EQ(g_call.ptrs.size(), 1u);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "Title");
    EXPECT_EQ(w, (sap_window *)0xABCD);

    api.window_move(api.ctx, w, 10, 20);
    EXPECT_EQ(g_call.name, "host_window_move");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{10, 20}));

    api.window_size(api.ctx, w, 100, 200);
    EXPECT_EQ(g_call.name, "host_window_size");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{100, 200}));

    api.window_show(api.ctx, w, true);
    EXPECT_EQ(g_call.name, "host_window_show");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1}));

    api.window_show(api.ctx, w, false);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{0}));

    api.window_set_title(api.ctx, w, "Other");
    EXPECT_EQ(g_call.name, "host_window_set_title");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "Other");

    api.window_top(api.ctx, w);
    EXPECT_EQ(g_call.name, "host_window_top");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);

    api.window_lower(api.ctx, w);
    EXPECT_EQ(g_call.name, "host_window_lower");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);

    api.window_set_plain(api.ctx, w, true);
    EXPECT_EQ(g_call.name, "host_window_set_plain");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1}));

    api.window_destroy(api.ctx, w);
    EXPECT_EQ(g_call.name, "host_window_destroy");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);

    api.draw_set_window(api.ctx, w);
    EXPECT_EQ(g_call.name, "host_draw_set_window");
    EXPECT_EQ(g_call.ptrs[0], (void *)0xABCD);

    api.draw_clear_window(api.ctx);
    EXPECT_EQ(g_call.name, "host_draw_clear_window");
}

TEST_F(HostApiTest, WindowContentPacksTheOutParameters)
{
    g_content[0] = 5;
    g_content[1] = 6;
    g_content[2] = 7;
    g_content[3] = 8;

    sap_rect r = api.window_content(api.ctx, (sap_window *)0x999);
    EXPECT_EQ(g_call.name, "host_window_content");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x999);
    EXPECT_EQ(r.x, 5);
    EXPECT_EQ(r.y, 6);
    EXPECT_EQ(r.w, 7);
    EXPECT_EQ(r.h, 8);
}

TEST_F(HostApiTest, SendMessagePassesTargetDataAndSize)
{
    const char payload[] = "ping";
    api.send_message(api.ctx, (sap_window *)0x777, payload, 4);
    EXPECT_EQ(g_call.name, "host_send_message");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x777);
    EXPECT_EQ(g_call.ptrs[1], payload);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{4}));
}

TEST_F(HostApiTest, TextDrawFlattensBothColoursAndReturnsTheHostResult)
{
    g_return_int = 42;
    sap_font *font = (sap_font *)0x777;

    int rc = api.draw_text(api.ctx, font, 1, 2, "Hi", 2, {3, 4, 5, 6}, {7, 8, 9, 10});
    EXPECT_EQ(rc, 42);
    EXPECT_EQ(g_call.name, "host_draw_text");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x777);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "Hi");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    g_measure[0] = 33;
    g_measure[1] = 14;
    int w = 0, h = 0;
    api.draw_text_measure(api.ctx, font, "Hi", 2, &w, &h);
    EXPECT_EQ(g_call.name, "host_draw_text_measure");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{2}));
    EXPECT_EQ(w, 33);
    EXPECT_EQ(h, 14);
}

TEST_F(HostApiTest, TextExPassesTheAttrThroughAndFlattensBothColours)
{
    g_return_int = 42;
    sap_font     *font = (sap_font *)0x777;
    sap_text_attr attr{SAP_TEXT_BOLD, SAP_TEXT_ROTATE_90, SAP_TEXT_ALIGN_CENTER, 20, SAP_TEXT_ENCODING_UTF8, 437};

    int rc = api.draw_text_ex(api.ctx, font, 1, 2, "Hi", 2, {3, 4, 5, 6}, {7, 8, 9, 10}, &attr);
    EXPECT_EQ(rc, 42);
    EXPECT_EQ(g_call.name, "host_draw_text_ex");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x777);
    EXPECT_EQ(g_call.ptrs[2], &attr) << "the attr passes through, read in the program's memory (D403)";
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    g_measure[0] = 33;
    g_measure[1] = 14;
    int w = 0, h = 0;
    api.draw_text_measure_ex(api.ctx, font, "Hi", 2, &w, &h, &attr);
    EXPECT_EQ(g_call.name, "host_draw_text_measure_ex");
    EXPECT_EQ(g_call.ptrs[2], &attr);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{2}));
    EXPECT_EQ(w, 33);
    EXPECT_EQ(h, 14);

    /* A NULL attr passes as NULL: the defaults. */
    api.draw_text_ex(api.ctx, font, 1, 2, "Hi", 2, {3, 4, 5, 6}, {7, 8, 9, 10}, nullptr);
    EXPECT_EQ(g_call.name, "host_draw_text_ex");
    EXPECT_EQ(g_call.ptrs[2], nullptr);
}

/* ----- The mirrored sap_text_attr layout (D403): the SDK header against the host's private one. */

extern "C"
{
    extern const unsigned long sap_attr_lib_size;
    extern const unsigned long sap_attr_lib_offsets[];
    extern const unsigned long sap_attr_lib_offset_count;
    extern const unsigned long sap_attr_lib_constants[];
    extern const unsigned long sap_attr_lib_constant_count;
    extern const unsigned long sap_attr_sdk_size;
    extern const unsigned long sap_attr_sdk_offsets[];
    extern const unsigned long sap_attr_sdk_offset_count;
    extern const unsigned long sap_attr_sdk_constants[];
    extern const unsigned long sap_attr_sdk_constant_count;
}

TEST_F(HostApiTest, TextAttrLayoutMatchesBetweenSdkAndHost)
{
    ASSERT_EQ(sap_attr_lib_offset_count, sap_attr_sdk_offset_count);
    ASSERT_EQ(sap_attr_lib_constant_count, sap_attr_sdk_constant_count);

    EXPECT_EQ(sap_attr_lib_size, sap_attr_sdk_size) << "the mirrored struct's size";

    for(unsigned long i = 0; i < sap_attr_lib_offset_count; i++)
        EXPECT_EQ(sap_attr_lib_offsets[i], sap_attr_sdk_offsets[i]) << "field offset " << i;

    for(unsigned long i = 0; i < sap_attr_lib_constant_count; i++)
        EXPECT_EQ(sap_attr_lib_constants[i], sap_attr_sdk_constants[i]) << "constant " << i;
}

/* ----- The mirrored sap_theme layout (D403): the SDK header against the host's private one. */

extern "C"
{
    extern const unsigned long sap_theme_lib_size;
    extern const unsigned long sap_theme_lib_offsets[];
    extern const unsigned long sap_theme_lib_offset_count;
    extern const unsigned long sap_theme_lib_constants[];
    extern const unsigned long sap_theme_lib_constant_count;
    extern const unsigned long sap_theme_sdk_size;
    extern const unsigned long sap_theme_sdk_offsets[];
    extern const unsigned long sap_theme_sdk_offset_count;
    extern const unsigned long sap_theme_sdk_constants[];
    extern const unsigned long sap_theme_sdk_constant_count;
}

TEST_F(HostApiTest, ThemeLayoutMatchesBetweenSdkAndHost)
{
    ASSERT_EQ(sap_theme_lib_offset_count, sap_theme_sdk_offset_count);
    ASSERT_EQ(sap_theme_lib_constant_count, sap_theme_sdk_constant_count);

    EXPECT_EQ(sap_theme_lib_size, sap_theme_sdk_size) << "the mirrored struct's size";

    for(unsigned long i = 0; i < sap_theme_lib_offset_count; i++)
        EXPECT_EQ(sap_theme_lib_offsets[i], sap_theme_sdk_offsets[i]) << "field offset " << i;

    for(unsigned long i = 0; i < sap_theme_lib_constant_count; i++)
        EXPECT_EQ(sap_theme_lib_constants[i], sap_theme_sdk_constants[i]) << "constant " << i;
}

TEST_F(HostApiTest, ThemeGetReturnsTheLivePointer)
{
    g_return_pointer = (void *)0x1234;

    const sap_theme *t = api.theme_get(api.ctx);
    EXPECT_EQ(g_call.name, "host_theme_get");
    EXPECT_EQ(t, (const sap_theme *)0x1234);
}

TEST_F(HostApiTest, ThemeNameReturnsTheSelectorName)
{
    g_return_string = "FreeGEM";

    EXPECT_STREQ(api.theme_name(api.ctx), "FreeGEM");
    EXPECT_EQ(g_call.name, "host_theme_name");
}

TEST_F(HostApiTest, ThemeSetPassesThemeAndNameThrough)
{
    sap_theme t{};

    g_return_int = 1;
    EXPECT_TRUE(api.theme_set(api.ctx, &t, "Custom"));
    EXPECT_EQ(g_call.name, "host_theme_set");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_EQ(g_call.ptrs[0], &t);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "Custom");
}

TEST_F(HostApiTest, ThemePresetCountAndName)
{
    g_return_int = 10;
    EXPECT_EQ(api.theme_preset_count(api.ctx), 10);
    EXPECT_EQ(g_call.name, "host_theme_preset_count");

    g_return_string = "Sunset";
    EXPECT_STREQ(api.theme_preset_name(api.ctx, 9), "Sunset");
    EXPECT_EQ(g_call.name, "host_theme_preset_name");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{9}));
}

TEST_F(HostApiTest, ThemePresetWritesIntoTheProgramsMemory)
{
    sap_theme t{};

    g_return_int = 1;
    EXPECT_TRUE(api.theme_preset(api.ctx, 3, &t));
    EXPECT_EQ(g_call.name, "host_theme_preset");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3}));
    EXPECT_EQ(g_call.ptrs[0], &t);
}

TEST_F(HostApiTest, ABitmapsSurfaceTheTargetAndTheCopyBetweenSurfaces)
{
    ASSERT_NE(api.draw_bitmap_surface, nullptr);
    ASSERT_NE(api.draw_target, nullptr);
    ASSERT_NE(api.draw_copy_between, nullptr);

    g_return_pointer = (void *)0x777;
    EXPECT_EQ(api.draw_bitmap_surface(api.ctx, (sap_bitmap *)0x555), (sap_surface *)0x777);
    EXPECT_EQ(g_call.name, "host_draw_bitmap_surface");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x555);

    api.draw_target(api.ctx, (sap_surface *)0x777);
    EXPECT_EQ(g_call.name, "host_draw_target");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x777);

    api.draw_copy_between(api.ctx, (sap_surface *)0x111, 1, 2, (sap_surface *)0x777, {3, 4, 5, 6});
    EXPECT_EQ(g_call.name, "host_draw_copy_between");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x111);
    EXPECT_EQ(g_call.ptrs[1], (void *)0x777);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6}));
}

TEST_F(HostApiTest, BitmapUploadFlattensTheStruct)
{
    const uint8_t mask[4]  = {1, 2, 3, 4};
    const uint8_t image[4] = {5, 6, 7, 8};
    sap_1bit_bitmap b = {16, 8, mask, image};

    g_return_pointer = (void *)0x555;
    sap_bitmap *bm = api.draw_bitmap_upload(api.ctx, &b);
    EXPECT_EQ(bm, (sap_bitmap *)0x555);
    EXPECT_EQ(g_call.name, "host_draw_bitmap_upload");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{16, 8}));
    EXPECT_EQ(g_call.ptrs[0], mask);
    EXPECT_EQ(g_call.ptrs[1], image);

    api.draw_bitmap_draw(api.ctx, bm, 1, 2, {3, 4, 5, 6}, {7, 8, 9, 10});
    EXPECT_EQ(g_call.name, "host_draw_bitmap_draw");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x555);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));

    api.draw_bitmap_free(api.ctx, bm);
    EXPECT_EQ(g_call.name, "host_draw_bitmap_free");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x555);

    g_return_pointer = (void *)0x556;
    EXPECT_EQ(api.draw_bitmap_new(api.ctx, 32, 64), (sap_bitmap *)0x556);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{32, 64}));
}

TEST_F(HostApiTest, SaveAndRestorePassTheHandleAndTheRect)
{
    g_return_pointer = (void *)0x333;

    sap_save *s = api.draw_save(api.ctx, {1, 2, 3, 4});
    EXPECT_EQ(s, (sap_save *)0x333);
    EXPECT_EQ(g_call.name, "host_draw_save");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4}));

    api.draw_restore(api.ctx, s, {5, 6, 7, 8});
    EXPECT_EQ(g_call.name, "host_draw_restore");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x333);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{5, 6, 7, 8}));

    api.draw_save_free(api.ctx, s);
    EXPECT_EQ(g_call.name, "host_draw_save_free");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x333);
}

TEST_F(HostApiTest, FontUploadPassesHeightAndGlyphs)
{
    const uint8_t glyphs[16] = {0};

    g_return_pointer = (void *)0x666;
    sap_font *f = api.font_upload(api.ctx, 16, glyphs);
    EXPECT_EQ(f, (sap_font *)0x666);
    EXPECT_EQ(g_call.name, "host_font_upload");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{16}));
    EXPECT_EQ(g_call.ptrs[0], glyphs);

    api.font_free(api.ctx, f);
    EXPECT_EQ(g_call.name, "host_font_free");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x666);
}

TEST_F(HostApiTest, SvgAndPngPassBuffersAndReturnCodes)
{
    const char svg[] = "<svg/>";
    g_return_int = -1;
    EXPECT_EQ(api.draw_svg(api.ctx, svg, 6, 1, 2, 30, 40), -1);
    EXPECT_EQ(g_call.name, "host_draw_svg");
    EXPECT_EQ(g_call.ptrs[0], svg);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{6, 1, 2, 30, 40}));

    const unsigned char png[] = {0x89, 0x50, 0x4E, 0x47};
    g_return_int = 0;
    EXPECT_EQ(api.draw_png(api.ctx, png, 4, 5, 6, 70, 80), 0);
    EXPECT_EQ(g_call.name, "host_draw_png");
    EXPECT_EQ(g_call.ptrs[0], png);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{4, 5, 6, 70, 80}));
}

TEST_F(HostApiTest, MenusAndDialogsPassTreesAndReturnCodes)
{
    sap_object *tree = (sap_object *)0x888;

    api.menu_bar_set(api.ctx, tree);
    EXPECT_EQ(g_call.name, "host_menu_bar_set");
    EXPECT_EQ(g_call.ptrs[0], tree);

    g_return_int = 2;
    EXPECT_EQ(api.dialog_run(api.ctx, tree), 2);
    EXPECT_EQ(g_call.name, "host_dialog_run");
    EXPECT_EQ(g_call.ptrs[0], tree);

    g_return_int = 1;
    EXPECT_EQ(api.dialog_alert(api.ctx, 3, "Text", "OK|Cancel", 0), 1);
    EXPECT_EQ(g_call.name, "host_dialog_alert");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "Text");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "OK|Cancel");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3, 0}));
}

TEST_F(HostApiTest, ResourcesPassIdsAndComeBack)
{
    g_return_string = "Hello";
    const char *s = api.resource_string(api.ctx, 3, 7);
    EXPECT_EQ(s, g_return_string);
    EXPECT_EQ(g_call.name, "host_resource_string");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3, 7}));

    g_resource_size = 42;
    g_resource_data = (const void *)0x999;
    size_t size = 0;
    const void *d = api.resource_data(api.ctx, SAP_RESTYPE_STRING, 5, &size);
    EXPECT_EQ(d, (const void *)0x999);
    EXPECT_EQ(size, 42u);
    EXPECT_EQ(g_call.name, "host_resource_data");
    /* The enum is cast to the host's int type. */
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{SAP_RESTYPE_STRING, 5}));

    g_return_pointer = (void *)0x444;
    EXPECT_EQ(api.resource_font(api.ctx, 9), (sap_font *)0x444);
    EXPECT_EQ(g_call.name, "host_resource_font");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{9}));

    api.resource_font_free(api.ctx, (sap_font *)0x444);
    EXPECT_EQ(g_call.name, "host_resource_font_free");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x444);

    g_return_pointer = (void *)0x445;
    EXPECT_EQ(api.resource_image(api.ctx, 10), (sap_bitmap *)0x445);
    EXPECT_EQ(g_call.name, "host_resource_image");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{10}));

    g_return_pointer = (void *)0x446;
    EXPECT_EQ(api.resource_icon(api.ctx, 11, 16, 32), (sap_bitmap *)0x446);
    EXPECT_EQ(g_call.name, "host_resource_icon");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{11, 16, 32}));
}

TEST_F(HostApiTest, ScreenComesBackAsASurface)
{
    g_return_pointer = (void *)0x222;
    EXPECT_EQ(api.draw_screen(api.ctx), (sap_surface *)0x222);
    EXPECT_EQ(g_call.name, "host_draw_screen");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
}

TEST_F(HostApiTest, ClipboardClearEmptiesTheStore)
{
    api.clipboard_clear(api.ctx);
    EXPECT_EQ(g_call.name, "host_clipboard_clear");
}

TEST_F(HostApiTest, ClipboardOfferPassesNameDataAndSizeThrough)
{
    const char data[4] = {1, 2, 3, 4};

    g_return_int = 1;
    EXPECT_TRUE(api.clipboard_offer(api.ctx, "text/plain", data, 4));
    EXPECT_EQ(g_call.name, "host_clipboard_offer");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "text/plain");
    EXPECT_EQ(g_call.ptrs[1], (const void *)data);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{4}));
}

TEST_F(HostApiTest, ClipboardCountAndNameEnumerateTheFormats)
{
    g_return_int = 2;
    EXPECT_EQ(api.clipboard_count(api.ctx), 2);
    EXPECT_EQ(g_call.name, "host_clipboard_count");

    g_return_string = "text/html";
    EXPECT_STREQ(api.clipboard_name(api.ctx, 1), "text/html");
    EXPECT_EQ(g_call.name, "host_clipboard_name");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1}));
}

TEST_F(HostApiTest, ClipboardGetPassesNameBufferAndSizeThrough)
{
    char buffer[8];

    g_return_int = 11;
    EXPECT_EQ(api.clipboard_get(api.ctx, "text/plain", buffer, sizeof(buffer)), 11);
    EXPECT_EQ(g_call.name, "host_clipboard_get");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "text/plain");
    EXPECT_EQ(g_call.ptrs[1], (void *)buffer);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{(int64_t)sizeof(buffer)}));
}

TEST_F(HostApiTest, FileSelectorPassesTitleDirPatternAndBufferThrough)
{
    char path[32];

    g_return_int = 1;
    EXPECT_EQ(api.file_selector(api.ctx, "Open", "C:\\DOS64", "*.APP", path, sizeof(path)), 1);
    EXPECT_EQ(g_call.name, "host_file_selector");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "Open");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "C:\\DOS64");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[2]), "*.APP");
    EXPECT_EQ(g_call.ptrs[3], (void *)path);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{(int64_t)sizeof(path)}));
}

TEST_F(HostApiTest, FontsOfTheFontsDirectoryAreListedUpToTheRoomGiven)
{
    ASSERT_NE(api.font_enumerate, nullptr);

    /* Counting: no buffer, the host asked for none. */
    g_return_int = 3;
    EXPECT_EQ(api.font_enumerate(api.ctx, nullptr, 0), 3);
    EXPECT_EQ(g_call.name, "host_font_enumerate");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{0}));

    /* Listing into room for two of three: two copied, and the count still says three. */
    sap_font_info fonts[2] = {};
    EXPECT_EQ(api.font_enumerate(api.ctx, fonts, 2), 3);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{2}));
    EXPECT_STREQ(fonts[0].family, "Font0");
    EXPECT_STREQ(fonts[1].family, "Font1");

    /* A host with none. */
    g_return_int = 0;
    EXPECT_EQ(api.font_enumerate(api.ctx, fonts, 2), 0);
}

TEST_F(HostApiTest, FontFilesTextInABufferAndStyledLines)
{
    ASSERT_NE(api.font_load, nullptr);
    ASSERT_NE(api.font_render, nullptr);
    ASSERT_NE(api.draw_line_styled, nullptr);

    g_return_pointer = (void *)0x888;
    EXPECT_EQ(api.font_load(api.ctx, "SWISS10.SBF", 14), (sap_font *)0x888);
    EXPECT_EQ(g_call.name, "host_font_load");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "SWISS10.SBF");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{14}));

    sap_text_attr attr = {};
    uint8_t       ink[6];

    g_return_int = 1;
    EXPECT_EQ(api.font_render(api.ctx, (sap_font *)0x888, "abc", 3, &attr, ink, 3, 2), 1);
    EXPECT_EQ(g_call.name, "host_font_render");
    EXPECT_EQ(g_call.ptrs[0], (void *)0x888);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "abc");
    EXPECT_EQ(g_call.ptrs[2], (void *)&attr);
    EXPECT_EQ(g_call.ptrs[3], (void *)ink);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3, 3, 2}));

    g_return_int = 0;
    EXPECT_EQ(api.font_render(api.ctx, nullptr, "abc", 3, nullptr, ink, 3, 2), 0);

    api.draw_line_styled(api.ctx, 1, 2, 3, 4, {5, 6, 7, 8}, SAP_LINE_DASHED, 4);
    EXPECT_EQ(g_call.name, "host_draw_line_styled");
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{1, 2, 3, 4, 5, 6, 7, 8, SAP_LINE_DASHED, 4}));
}

TEST_F(HostApiTest, TheFileSelectorForSavingIsItsOwnEntry)
{
    char path[32];

    ASSERT_NE(api.file_selector_save, nullptr);

    g_return_int = 1;
    EXPECT_EQ(api.file_selector_save(api.ctx, "Save", "C:\\NOTES", "*.TXT", path, sizeof(path)), 1);
    EXPECT_EQ(g_call.name, "host_file_selector_save");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "Save");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "C:\\NOTES");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[2]), "*.TXT");
    EXPECT_EQ(g_call.ptrs[3], (void *)path);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{(int64_t)sizeof(path)}));
}

TEST_F(HostApiTest, ExecPassesPathThrough)
{
    g_return_int = 0;
    EXPECT_EQ(api.exec(api.ctx, "WINDEMO.APP"), 0);
    EXPECT_EQ(g_call.name, "host_exec");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "WINDEMO.APP");
}

TEST_F(HostApiTest, ExecWaitPassesPathThrough)
{
    g_return_int = 0;
    EXPECT_EQ(api.exec_wait(api.ctx, "CALC.ACC"), 0);
    EXPECT_EQ(g_call.name, "host_exec_wait");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "CALC.ACC");
}

TEST_F(HostApiTest, ExecDosPassesPathAndCommandLineThrough)
{
    g_return_int = 0;
    EXPECT_EQ(api.exec_dos(api.ctx, "C:\\COMMAND.COM", "/C DIR", "Press a key"), 0);
    EXPECT_EQ(g_call.name, "host_exec_dos");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[0]), "C:\\COMMAND.COM");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "/C DIR");
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[2]), "Press a key");
}

TEST_F(HostApiTest, MenuHoverPassesTheSettingThrough)
{
    api.menu_hover(api.ctx, 1);
    EXPECT_EQ(g_call.name, "host_menu_hover");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_EQ(g_call.ints[0], 1);

    api.menu_hover(api.ctx, 0);
    EXPECT_EQ(g_call.ints[0], 0);
}

TEST_F(HostApiTest, DesktopRedrawPassesThrough)
{
    api.desktop_redraw(api.ctx);
    EXPECT_EQ(g_call.name, "host_desktop_redraw");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
}

TEST_F(HostApiTest, WindowSetInfoPassesThrough)
{
    sap_window *w = reinterpret_cast<sap_window *>(0x1234);
    api.window_set_info(api.ctx, w, "3 files");
    EXPECT_EQ(g_call.name, "host_window_set_info");
    EXPECT_EQ(g_call.ptrs[0], (void *)w);
    EXPECT_STREQ(static_cast<const char *>(g_call.ptrs[1]), "3 files");
}

TEST_F(HostApiTest, WindowSetVscrollPassesFieldsThrough)
{
    sap_window *w = reinterpret_cast<sap_window *>(0x1234);
    api.window_set_vscroll(api.ctx, w, (sap_scroll){100, 20, 5});
    EXPECT_EQ(g_call.name, "host_window_set_vscroll");
    EXPECT_EQ(g_call.ptrs[0], (void *)w);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{100, 20, 5}));
}

TEST_F(HostApiTest, WindowSetHscrollPassesFieldsThrough)
{
    sap_window *w = reinterpret_cast<sap_window *>(0x1234);
    api.window_set_hscroll(api.ctx, w, (sap_scroll){256, 80, 12});
    EXPECT_EQ(g_call.name, "host_window_set_hscroll");
    EXPECT_EQ(g_call.ptrs[0], (void *)w);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{256, 80, 12}));
}

TEST_F(HostApiTest, WindowZoomPassesThrough)
{
    sap_window *w = reinterpret_cast<sap_window *>(0x1234);
    api.window_zoom(api.ctx, w);
    EXPECT_EQ(g_call.name, "host_window_zoom");
    EXPECT_EQ(g_call.ptrs[0], (void *)w);
}

TEST_F(HostApiTest, DesktopRectComesFromTheHost)
{
    g_desktop[0] = 0; g_desktop[1] = 18; g_desktop[2] = 640; g_desktop[3] = 382;
    sap_rect r = api.desktop_rect(api.ctx);
    EXPECT_EQ(g_call.name, "host_desktop_rect");
    EXPECT_EQ(r.x, 0);
    EXPECT_EQ(r.y, 18);
    EXPECT_EQ(r.w, 640);
    EXPECT_EQ(r.h, 382);
}

TEST_F(HostApiTest, PointerShapePassesThrough)
{
    api.pointer_shape(api.ctx, SAP_POINTER_HAND);
    EXPECT_EQ(g_call.name, "host_pointer_shape");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{SAP_POINTER_HAND}));
}

TEST_F(HostApiTest, PointerCustomPassesThrough)
{
    static const uint16_t masks[32] = {0xFFFF};
    api.pointer_custom(api.ctx, 3, 4, masks);
    EXPECT_EQ(g_call.name, "host_pointer_custom");
    EXPECT_EQ(g_call.ctx, &ctx_sentinel);
    EXPECT_EQ(g_call.ints, (std::vector<int64_t>{3, 4}));
    EXPECT_EQ(g_call.ptrs[0], static_cast<const void *>(masks));
}

}  // namespace
