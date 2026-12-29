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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file main.c
 * @brief WINDEMO.APP: a demo of several Sapphire programs at once (D253, D402).
 *
 * Each instance is its own coroutine of SAPPHIRE with a window of its own. The host draws the desktop and
 * the window frames; the program draws only its window's content, when the host asks (SAP_EVENT_REDRAW) or
 * its window changes (moved, sized, topped), in a bitmap off the screen that it then copies to the window
 * (D460), with an uploaded bitmap of one colour in its corner. Pressing S asks for the name of a file to save
 * with the host's selector for saving (D461), and shows it. Two fonts are loaded from Sapphire's files, a text is
 * put down pixel by pixel from its ink, and lines are drawn with styles and widths (D463). Its menu has an item
 * that is ticked and unticked as it is chosen (D468), and one
 * for a dialog with two combo boxes (D490). Only the top window's program gets the keys. Pressing N starts
 * another instance through sap_exec(), which the host runs as a new coroutine without waiting for it; the
 * close box ends the instance, and the host reaps it and asks the rest to redraw what it covered.
 *
 * The instance number comes from the host's clipboard (format text/x-windemo-n), which every program shares:
 * the SDK has no window enumeration, and the clipboard is the one store all the coroutines see (D402).
 */

#include <stdio.h>
#include <string.h>

#include <sapphire/sapphire.h>
#include <sapphire/window.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/theme.h>
#include <sapphire/clipboard.h>
#include <sapphire/selector.h>

/** The most instances that get their own cascade position; further ones stack on the last slots. */
#define WINDEMO_SLOTS 5

/** The commands of the menu's items. */
#define WINDEMO_TICKED 1
#define WINDEMO_CLOSE  2
#define WINDEMO_TEXT   3

/** The lines of the two combo boxes of the Text dialog (D490). */
static const char text_sizes[] = "7\n8\n9\n10\n12\n14\n18\n20\n24\n28\n36\n72";
static const char text_faces[] = "Swiss\nDutch\nSystem";

/** What the Text dialog was left with, shown in the window. */
static char text_choice[96];

/**
 * Runs the Text dialog (D490): a combo box that only chooses, with more lines than its list shows at once, and
 * one that is also typed in. Both keep what they had the time before.
 */
static void text_dialog(sap_handle *h)
{
    static sap_combo size = {.selected = 6};
    static sap_combo face = {.selected = 0, .field = {.text = "Swiss", .length = 5, .cursor = 5, .max = 20}};

    sap_object root       = {.kind = SAP_OBJ_BOX, .w = 260, .h = 120, .text = "Text"};
    sap_object size_label = {.kind = SAP_OBJ_TEXT, .x = 10, .y = 10, .w = 60, .h = 20, .text = "Size:"};
    sap_object size_combo = {.kind = SAP_OBJ_COMBO, .flags = SAP_OBJ_FLAG_SELECTABLE, .x = 90, .y = 10, .w = 70,
                             .h = 20, .text = text_sizes, .value = (uintptr_t)&size};
    sap_object face_label = {.kind = SAP_OBJ_TEXT, .x = 10, .y = 40, .w = 76, .h = 20, .text = "Typeface:"};
    sap_object face_combo = {.kind  = SAP_OBJ_COMBO, .flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE,
                             .x = 90, .y = 40, .w = 140, .h = 20, .text = text_faces, .value = (uintptr_t)&face};
    sap_object ok         = {.kind  = SAP_OBJ_BUTTON,
                             .flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT,
                             .x = SAP_DIALOG_RIGHT(260) - 2 * SAP_BUTTON_MIN_W - SAP_BUTTON_GAP,
                             .y = SAP_DIALOG_BOTTOM(120) - SAP_BUTTON_MIN_H, .w = SAP_BUTTON_MIN_W,
                             .h = SAP_BUTTON_MIN_H, .text = "&OK", .value = 1};
    sap_object cancel     = {.kind = SAP_OBJ_BUTTON, .flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT,
                             .x = SAP_DIALOG_RIGHT(260) - SAP_BUTTON_MIN_W,
                             .y = SAP_DIALOG_BOTTOM(120) - SAP_BUTTON_MIN_H, .w = SAP_BUTTON_MIN_W,
                             .h = SAP_BUTTON_MIN_H, .text = "&Cancel", .value = 0};

    root.child      = &size_label;
    size_label.next = &size_combo;
    size_combo.next = &face_label;
    face_label.next = &face_combo;
    face_combo.next = &ok;
    ok.next         = &cancel;
    root.last       = &cancel;

    sap_combo size_before = size, face_before = face;

    if(sap_dialog_run(h, &root) != 1)
    {
        size = size_before;
        face = face_before;
        return;
    }

    /* The size is one of the lines; the typeface is the text, and a line only when it is one of them. */
    const char *line = text_sizes;

    for(int i = 0; i < size.selected && *line; line++)
        if(*line == '\n') i++;

    snprintf(text_choice, sizeof(text_choice), "Text: %s at %.*s points (line %d)", face.field.text,
             (int)strcspn(line, "\n"), line, face.selected);
}

/** A diamond of 16 by 16 pixels, of one colour: the mask is the diamond, the image its outline. */
static const uint8_t diamond_mask[32] = {0x01, 0x80, 0x03, 0xC0, 0x07, 0xE0, 0x0F, 0xF0, 0x1F, 0xF8, 0x3F,
                                         0xFC, 0x7F, 0xFE, 0xFF, 0xFF, 0xFF, 0xFF, 0x7F, 0xFE, 0x3F, 0xFC,
                                         0x1F, 0xF8, 0x0F, 0xF0, 0x07, 0xE0, 0x03, 0xC0, 0x01, 0x80};
static const uint8_t diamond_image[32] = {0x01, 0x80, 0x02, 0x40, 0x04, 0x20, 0x08, 0x10, 0x10, 0x08, 0x20,
                                          0x04, 0x40, 0x02, 0x80, 0x01, 0x80, 0x01, 0x40, 0x02, 0x20, 0x04,
                                          0x10, 0x08, 0x08, 0x10, 0x04, 0x20, 0x02, 0x40, 0x01, 0x80};

/** The content, drawn off the screen (D460): a bitmap of the content's size, made again when that changes. */
static sap_bitmap *page;
static int         page_w, page_h;

/** The diamond, uploaded once (D402). */
static sap_bitmap *diamond;

/** Two of Sapphire's fonts, loaded once from their files (D463): a bitmap font and a TrueType one. NULL when
 *  a file is missing, which draws in the host's font. */
static sap_font *swiss, *arimo;

/** Draws @p text at @p x, @p y of @p paper pixel by pixel from its ink, as a program does that puts text in a
 *  picture of its own (D463): rasterized into memory, each pixel with half its ink or more is plotted. */
static void draw_ink(sap_handle *h, sap_surface *paper, sap_font *font, int x, int y, const char *text,
                     sap_colour colour)
{
    static uint8_t ink[160 * 40];
    sap_text_attr  attr = {.effects = SAP_TEXT_ITALIC | SAP_TEXT_UNDERLINED};
    int            w = 0, height = 0;

    sap_draw_text_measure_ex(h, font, text, strlen(text), &w, &height, &attr);

    if(w > 160) w = 160;
    if(height > 40) height = 40;

    if(w < 1 || height < 1 || !sap_font_render(h, font, text, strlen(text), &attr, ink, w, height)) return;

    for(int py = 0; py < height; py++)
        for(int px = 0; px < w; px++)
            if(ink[py * w + px] >= 128) sap_draw_pixel(h, paper, x + px, y + py, colour);
}

/** Draws the window's content: the host has painted the desktop and the frame, this is the program's part.
 *  It is drawn in a bitmap off the screen, in the bitmap's own coordinates, and copied to the window in one go
 *  (D460); the copy goes in desktop coordinates, clipped to the content area by sap_draw_set_window (D402). */
static void draw_content(sap_handle *h, sap_window *win, sap_rect wr, int instance, int keys, uint16_t last_key,
                         const char *save_as)
{
    sap_surface   *s     = sap_draw_screen(h);
    const sap_theme *theme = sap_theme_get(h);
    sap_rect       c     = sap_window_content(h, win);

    if(!s || !theme || c.w <= 0 || c.h <= 0) return;

    if(!page || page_w != c.w || page_h != c.h)
    {
        sap_draw_bitmap_free(h, page);
        page   = sap_draw_bitmap_new(h, c.w, c.h);
        page_w = c.w;
        page_h = c.h;
    }

    sap_surface *paper = sap_draw_bitmap_surface(h, page);

    if(!paper) return;

    sap_draw_fill(h, paper, (sap_rect){0, 0, c.w, c.h}, theme->paper);

    char line[64];
    int  y = 10;

    snprintf(line, sizeof(line), "Instance %d of WINDEMO", instance);
    sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 20;

    snprintf(line, sizeof(line), "Keys pressed here: %d", keys);
    sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 20;

    if(last_key)
    {
        snprintf(line, sizeof(line), "Last key: %04Xh", last_key);
        sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
        y += 20;
    }

    snprintf(line, sizeof(line), "Press N for a new instance");
    sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 20;

    snprintf(line, sizeof(line), "Press S to name a file to save");
    sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 20;

    if(save_as[0])
    {
        snprintf(line, sizeof(line), "Save as: %.50s", save_as);
        sap_draw_text(h, paper, NULL, 10, y, line, strlen(line), theme->text, theme->paper);
        y += 20;
    }

    if(text_choice[0]) sap_draw_text(h, paper, NULL, 10, y, text_choice, strlen(text_choice), theme->text, theme->paper);

    y += 20;

    /* The fonts loaded from files, text put down from its ink, and lines with a style and a width (D463). */
    snprintf(line, sizeof(line), "Swiss 18 from SWISS18.SBF");
    sap_draw_text(h, paper, swiss, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 26;

    snprintf(line, sizeof(line), "Arimo Bold from ARIMOB.TTF");
    sap_draw_text(h, paper, arimo, 10, y, line, strlen(line), theme->text, theme->paper);
    y += 28;

    draw_ink(h, paper, swiss, 10, y, "Ink in memory", SAP_BLUE);
    y += 30;

    sap_draw_line_styled(h, paper, 10, y, 150, y, SAP_RED, SAP_LINE_SOLID, 5);
    sap_draw_line_styled(h, paper, 10, y + 10, 150, y + 10, SAP_BLUE, SAP_LINE_DASHED, 3);
    sap_draw_line_styled(h, paper, 160, y - 4, 200, y + 14, SAP_GREEN, SAP_LINE_DASHDOT, 2);

    /* The diamond in two colours, and again with no background, in the bottom right corner. */
    sap_draw_bitmap_draw(h, paper, diamond, c.w - 48, c.h - 24, SAP_RED, SAP_YELLOW);
    sap_draw_bitmap_draw(h, paper, diamond, c.w - 24, c.h - 24, SAP_BLUE, (sap_colour){0, 0, 0, 0});

    sap_rect content = {wr.x + c.x, wr.y + c.y, c.w, c.h};

    sap_draw_set_window(h, win);
    sap_draw_copy(h, s, content.x, content.y, paper, (sap_rect){0, 0, c.w, c.h});
    sap_draw_flush(h, content);
    sap_draw_clear_window(h);
}

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls with the host's function table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1; /* No host: sap_init returns NULL (D343). */

    /* The instance number: how many instances the clipboard says there have been, plus this one. The
     * clipboard is the host's one store, shared by every coroutine (D402). */
    int  instance = 1;
    char byte     = 0;

    if(sap_clipboard_get(h, "text/x-windemo-n", &byte, 1) == 1 && byte >= '0' && byte <= '9')
        instance = byte - '0' + 1;

    if(instance > 9) instance = 9;

    char next = (char)('0' + instance);

    sap_clipboard_offer(h, "text/x-windemo-n", &next, 1);

    /* The window, cascaded by instance so the instances do not sit exactly on one another. */
    int slot = (instance - 1) % WINDEMO_SLOTS;

    char title[32];
    snprintf(title, sizeof(title), "Windemo %d", instance);

    sap_rect wr = {60 + 48 * slot, 50 + 36 * slot, 320, 300};

    sap_window *win = sap_window_create(h, wr, title);

    if(!win)
    {
        sap_exit(h);
        return 1;
    }

    sap_window_show(h, win, true);

    /* The menu bar, built here without a resource: an item that is ticked and unticked as it is chosen, one
     * ticked and dimmed, and one to close (D468). */
    sap_object bar    = {.kind = SAP_OBJ_BOX};
    sap_object demo   = {.kind = SAP_OBJ_BOX, .flags = SAP_OBJ_FLAG_SELECTABLE, .text = "&Demo"};
    sap_object menu   = {.kind = SAP_OBJ_BOX};
    sap_object ticked = {.kind  = SAP_OBJ_TEXT, .flags = SAP_OBJ_FLAG_SELECTABLE, .text = "&Ticked",
                         .state = SAP_OBJ_STATE_CHECKED, .value = WINDEMO_TICKED};
    sap_object dimmed = {.kind  = SAP_OBJ_TEXT, .flags = SAP_OBJ_FLAG_SELECTABLE, .text = "Ticked and &dimmed",
                         .state = SAP_OBJ_STATE_CHECKED | SAP_OBJ_STATE_DISABLED};
    sap_object text   = {.kind = SAP_OBJ_TEXT, .flags = SAP_OBJ_FLAG_SELECTABLE, .text = "Te&xt...",
                         .value = WINDEMO_TEXT};
    sap_object close  = {.kind = SAP_OBJ_TEXT, .flags = SAP_OBJ_FLAG_SELECTABLE, .text = "&Close",
                         .value = WINDEMO_CLOSE};

    bar.child = bar.last = &demo;
    demo.child = demo.last = &menu;
    menu.child  = &ticked;
    ticked.next = &dimmed;
    dimmed.next = &text;
    text.next   = &close;
    menu.last   = &close;

    sap_menu_bar_set(h, &bar);

    swiss   = sap_font_load(h, "SWISS18.SBF", 0);
    arimo   = sap_font_load(h, "ARIMOB.TTF", 20);
    diamond = sap_draw_bitmap_upload(h, &(sap_1bit_bitmap){16, 16, diamond_mask, diamond_image});

    int      keys      = 0;
    uint16_t last_key  = 0;
    bool     running   = true;
    bool     redraw    = true;
    char     save_as[260] = "";

    while(running)
    {
        if(redraw)
        {
            draw_content(h, win, wr, instance, keys, last_key, save_as);
            redraw = false;
        }

        sap_event e;
        sap_event_wait(h, &e, 100);

        switch(e.kind)
        {
            case SAP_EVENT_KEY:
                /* Only the top window's program gets the keys (D253). */
                keys++;
                last_key = e.key;

                if((e.key & 0xFF) == 'N' || (e.key & 0xFF) == 'n')
                    /* Starts another instance as its own coroutine, without waiting for it (D253). */
                    sap_exec(h, "WINDEMO.APP");

                if((e.key & 0xFF) == 'S' || (e.key & 0xFF) == 's')
                {
                    /* The selector for saving gives the name of a file that need not exist yet (D461); nothing
                     * is written, the name is only shown. */
                    if(!sap_file_selector_save(h, "Save Windemo's Notes", "C:\\", "*.TXT", save_as, sizeof(save_as)))
                        snprintf(save_as, sizeof(save_as), "(cancelled)");
                }

                redraw = true;
                break;

            case SAP_EVENT_MENU:
                /* The host only draws the tick: the program turns it on and off (D468). */
                if(e.command == WINDEMO_TICKED) ticked.state ^= SAP_OBJ_STATE_CHECKED;
                if(e.command == WINDEMO_CLOSE) running = false;

                if(e.command == WINDEMO_TEXT)
                {
                    text_dialog(h);
                    redraw = true;
                }
                break;

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
            case SAP_EVENT_TOPPED:
                /* The event carries the window's rectangle, so the program knows where it is (D253). */
                if(e.window == win && e.rect.w > 0 && e.rect.h > 0) wr = e.rect;

                redraw = true;
                break;

            case SAP_EVENT_REDRAW:
                /* The host repainted the desktop and the frames; the content is the program's (D402). */
                redraw = true;
                break;

            case SAP_EVENT_CLOSED:
                if(e.window == win) running = false;
                break;

            default:
                break;
        }
    }

    sap_draw_bitmap_free(h, page);
    sap_draw_bitmap_free(h, diamond);
    sap_font_free(h, swiss);
    sap_font_free(h, arimo);
    sap_window_destroy(h, win);
    sap_exit(h);
    return 0;
}
