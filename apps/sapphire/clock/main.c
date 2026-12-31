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
 * @file main.c
 * @brief Sapphire's Clock accessory (CLOCK.ACC): a standalone Sapphire program with the ViewMAX clock's face, alarm
 *        and date setting (D343).
 *
 * The clock draws itself in a Sapphire window with sap_draw_* calls and runs its own event loop with
 * sap_event_wait. SAPPHIRE.EXE loads it at startup and offers it in every program's menu (D343); run alone, it is a
 * normal Sapphire program.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/sapphire.h>
#include <sapphire/theme.h>
#include <sapphire/window.h>

#include "clockface.h"

/* ----- Layout, without the old self-drawn title (D402). */

#define CLOCK_W  240
#define CLOCK_H  98

#define MODE_W   24
#define NOTE_W   24

/* ----- Key codes. */

#define KEY_ESC       0x011B
#define KEY_ENTER     0x1C0D
#define KEY_PAD_ENTER 0xE00D
#define KEY_LEFT      0x4B00
#define KEY_RIGHT     0x4D00
#define KEY_UP        0x4800
#define KEY_DOWN      0x5000
#define KEY_SPACE     0x3920

/* ----- The program's state. */

static sap_handle  *the_sap;
static sap_surface *the_screen;
static sap_window  *the_window;
static sap_rect     window_rect;
static int          line_h = 16;  ///< The system font's line height, queried at startup (D269).
static int          origin_x, origin_y;
static int          screen_w;

static face_time current_time;
static face_time alarm_time = {1980, 1, 1, 0, 0};
static bool      alarm_mode;   ///< Shows the alarm's time: A, not C.
static bool      alarm_on;     ///< The alarm is set.
static int       field;        ///< The setting highlighted, FACE_NONE for none.
static int       typed = -1;   ///< The digit typed that may be followed by another.
static int       shown_minute = -1;
static int       rang_minute  = -1;

/* ----- The menu bar: File/Exit. */

enum { CMD_EXIT = 1 };

static sap_object menu_root, menu_file_title, menu_file_box, menu_file_exit;

static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;
    if(prev) prev->next = obj; else parent->child = obj;
    parent->last = obj;
}

static void build_menu(void)
{
    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = screen_w;
    menu_root.h    = 18;

    memset(&menu_file_title, 0, sizeof(menu_file_title));
    menu_file_title.kind  = SAP_OBJ_BOX;
    menu_file_title.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_title.text  = "&File";
    menu_file_title.w     = 64;
    menu_file_title.h     = 17;
    menu_file_title.child = &menu_file_box;
    menu_file_title.last  = &menu_file_box;

    memset(&menu_file_box, 0, sizeof(menu_file_box));
    menu_file_box.kind = SAP_OBJ_BOX;

    memset(&menu_file_exit, 0, sizeof(menu_file_exit));
    menu_file_exit.kind  = SAP_OBJ_TEXT;
    menu_file_exit.flags = SAP_OBJ_FLAG_SELECTABLE;
    menu_file_exit.text  = "E&xit";
    menu_file_exit.value = CMD_EXIT;
    menu_file_exit.h     = 0;  /* The host gives pull-down items the system font's line height (D269). */

    link_child(&menu_file_box, &menu_file_exit, NULL);
    link_child(&menu_root, &menu_file_title, NULL);
}

/* ----- Time. */

static face_time now(void)
{
    dos64_time t = {0};

    dos64_get_time(&t);
    return (face_time){t.year ? t.year : 1980, t.month ? t.month : 1, t.day ? t.day : 1, t.hour, t.minute};
}

static face_time shown_time(void)
{
    if(alarm_mode) return alarm_time;
    return current_time;
}

/* ----- Drawing. */

/** The window's content in desktop coordinates, and the fixed layout's origin centred in it. */
static bool content_area(sap_rect *content)
{
    sap_rect c = sap_window_content(the_sap, the_window);

    if(c.w <= 0 || c.h <= 0) return false;

    *content = (sap_rect){window_rect.x + c.x, window_rect.y + c.y, c.w, c.h};
    origin_x = content->x + (content->w > CLOCK_W ? (content->w - CLOCK_W) / 2 : 0);
    origin_y = content->y + (content->h > CLOCK_H ? (content->h - CLOCK_H) / 2 : 0);
    return true;
}

/** Where field @p f of the time line @p time_r or the date line @p date is drawn, its text centred in its line. */
static sap_rect field_rect(int f, sap_rect time_r, sap_rect date, const char *time_str, const char *date_str,
                           int at[FACE_FIELDS][2])
{
    sap_rect    line = f <= FACE_AMPM ? time_r : date;
    const char *str  = f <= FACE_AMPM ? time_str : date_str;
    int         str_w = 0, col_w = 0;

    sap_draw_text_measure(the_sap, NULL, str, strlen(str), &str_w, NULL);
    sap_draw_text_measure(the_sap, NULL, str, 1, &col_w, NULL);

    int fx = line.x + (line.w - str_w) / 2;

    return (sap_rect){fx + at[f][0] * col_w, line.y + (line.h - line_h) / 2, at[f][1] * col_w, line_h};
}

/** The field of the time or the date drawn at (@p x, @p y), or FACE_NONE. */
static int field_at(int x, int y)
{
    char      time_str[16], date_str[16];
    int       at[FACE_FIELDS][2];
    face_time ft = shown_time();
    sap_rect  content;

    if(!content_area(&content)) return FACE_NONE;

    face_text(&ft, time_str, date_str, at);

    int      content_y = origin_y + 8, content_h = CLOCK_H - 18;
    sap_rect time_r    = {origin_x + 8 + MODE_W + 4, content_y, CLOCK_W - 16 - MODE_W - NOTE_W - 8, 20};
    sap_rect date      = {origin_x + 8, content_y + 26, CLOCK_W - 16, content_h - 30};

    for(int f = 0; f < FACE_FIELDS; f++)
    {
        sap_rect r    = field_rect(f, time_r, date, time_str, date_str, at);
        sap_rect line = f <= FACE_AMPM ? time_r : date;

        /* The whole line's height takes the click, not only the text's. */
        if(x >= r.x && x < r.x + r.w && y >= line.y && y < line.y + line.h) return f;
    }

    return FACE_NONE;
}

static void draw_clock(void)
{
    sap_handle      *h     = the_sap;
    sap_surface     *s     = the_screen;
    const sap_theme *theme = sap_theme_get(h);
    sap_rect         content;
    char             time_str[16], date_str[16];
    int              at[FACE_FIELDS][2];
    face_time        ft = shown_time();

    if(!theme || !content_area(&content)) return;

    face_text(&ft, time_str, date_str, at);

    int cx = origin_x;
    int cy = origin_y;

    sap_draw_set_window(h, the_window);
    sap_draw_fill(h, s, content, theme->paper);

    /* The clock's body; the host draws the window's frame and title. */
    sap_rect body = {cx, cy, CLOCK_W, CLOCK_H};
    sap_draw_fill(h, s, body, theme->face_bg);
    sap_draw_frame(h, s, body, 1, theme->text);

    int content_y = cy + 8;
    int content_h = CLOCK_H - 18;

    /* The mode box: C for the clock, A for the alarm. */
    sap_rect mode = {cx + 8, content_y, MODE_W, 20};
    sap_draw_fill(h, s, mode, theme->paper);
    sap_draw_frame(h, s, mode, 1, theme->text);
    int mw = 0;
    sap_draw_text_measure(h, NULL, alarm_mode ? "A" : "C", 1, &mw, NULL);
    sap_draw_text(h, s, NULL, mode.x + (MODE_W - mw) / 2, mode.y + (20 - line_h) / 2, alarm_mode ? "A" : "C", 1,
                  theme->text, theme->paper);

    /* The time. */
    sap_rect time_r = {cx + 8 + MODE_W + 4, content_y, CLOCK_W - 16 - MODE_W - NOTE_W - 8, 20};
    sap_draw_fill(h, s, time_r, theme->face_fg);
    sap_draw_frame(h, s, time_r, 1, theme->text);
    int tw = 0;
    sap_draw_text_measure(h, NULL, time_str, strlen(time_str), &tw, NULL);
    sap_draw_text(h, s, NULL, time_r.x + (time_r.w - tw) / 2, time_r.y + (20 - line_h) / 2, time_str, strlen(time_str),
                  theme->text, theme->face_fg);

    /* The alarm note: an eighth note, dimmed while the alarm is off. */
    sap_rect note = {cx + CLOCK_W - 8 - NOTE_W, content_y, NOTE_W, 20};
    sap_draw_fill(h, s, note, theme->paper);
    sap_draw_frame(h, s, note, 1, theme->text);
    sap_draw_vline(h, s, note.x + 14, note.y + 3, 12, theme->text);
    sap_draw_pixel(h, s, note.x + 15, note.y + 4, theme->text);
    sap_draw_pixel(h, s, note.x + 16, note.y + 5, theme->text);
    sap_draw_disc(h, s, note.x + 10, note.y + 15, 3, theme->text);

    if(!alarm_on)
        for(int y = note.y + 1; y < note.y + note.h - 1; y++)
            for(int x = note.x + 1; x < note.x + note.w - 1; x++)
                if((x + y) & 1) sap_draw_pixel(h, s, x, y, theme->paper);

    /* The date. */
    sap_rect date = {cx + 8, content_y + 26, CLOCK_W - 16, content_h - 30};
    sap_draw_fill(h, s, date, theme->paper);
    sap_draw_frame(h, s, date, 1, theme->text);
    int dw = 0;
    sap_draw_text_measure(h, NULL, date_str, strlen(date_str), &dw, NULL);
    sap_draw_text(h, s, NULL, date.x + (date.w - dw) / 2, date.y + (date.h - line_h) / 2, date_str, strlen(date_str),
                  theme->text, theme->paper);

    /* The field highlight. */
    if(field != FACE_NONE) sap_draw_invert(h, s, field_rect(field, time_r, date, time_str, date_str, at));

    sap_draw_flush(h, content);
    sap_draw_clear_window(h);
}

/* ----- Event handling. */

/** Whether MAXVIEW's preferences have sound: its MAXVIEW.INI's Sound key in [Prefs], on unless it says 0 (D234).
 *  Read at each refusal, so a change in MAXVIEW's Preferences counts at once. */
static bool sound_on(void)
{
    FILE *f = fopen("C:\\DOS64\\SAPPHIRE\\MAXVIEW.INI", "rb");

    if(!f) return true;

    char line[256];
    bool prefs = false, on = true;

    while(fgets(line, sizeof(line), f))
    {
        char *p = line;

        while(*p == ' ' || *p == '\t') p++;

        if(*p == '[')
            prefs = !strncmp(p, "[Prefs]", 7);
        else if(prefs && !strncmp(p, "Sound=", 6))
            on = p[6] != '0';
    }

    fclose(f);
    return on;
}

/** A date or a time that does not exist is refused, with a beep when the preferences have sound (D234). */
static void refuse(void)
{
    if(sound_on()) dos64_beep(880, 100);
}

/** Going to the alarm's view: a new alarm is set from 12.00 am (D234), but one that is on shows its own time, which
 *  stays what it rings at. */
static void alarm_view_start(void)
{
    if(alarm_mode && !alarm_on) alarm_time.hour = alarm_time.minute = 0;
}

static void set_field(int f)
{
    field = f;
    typed = -1;
    draw_clock();
}

static void change_field(int delta)
{
    face_time t = shown_time();

    if(face_step(&t, field, delta))
    {
        if(alarm_mode)
            alarm_time = t;
        else
        {
            dos64_time set = {0};
            dos64_get_time(&set);
            set.year   = (uint16_t)t.year;
            set.month  = (uint8_t)t.month;
            set.day    = (uint8_t)t.day;
            set.hour   = (uint8_t)t.hour;
            set.minute = (uint8_t)t.minute;
            dos64_set_time(&set);
            current_time = t;
        }
    }
    else
        refuse();

    draw_clock();
}

static void type_digit(int digit)
{
    face_time t = shown_time();

    if(face_type(&t, field, &typed, digit))
    {
        if(alarm_mode)
            alarm_time = t;
        else
        {
            dos64_time set = {0};
            dos64_get_time(&set);
            set.year   = (uint16_t)t.year;
            set.month  = (uint8_t)t.month;
            set.day    = (uint8_t)t.day;
            set.hour   = (uint8_t)t.hour;
            set.minute = (uint8_t)t.minute;
            dos64_set_time(&set);
            current_time = t;
        }
    }
    else
        refuse();

    draw_clock();
}

/* ----- The main loop. */

int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    the_sap    = h;
    the_screen = sap_draw_screen(h);

    if(!the_screen)
    {
        sap_exit(h);
        return 1;
    }

    /* The system font's line height; text uses the default font, never an uploaded one (D269). */
    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);

    /* Centre the clock's window on the desktop. The host's frame and title take 20 pixels vertically and two
     * horizontally (D402). */
    sap_rect desktop = sap_desktop_rect(h);

    if(desktop.w <= 0 || desktop.h <= 0) desktop = (sap_rect){0, 0, 640, 480};

    screen_w = desktop.w;
    int w = CLOCK_W + 2, hgt = CLOCK_H + 20;

    if(w > desktop.w) w = desktop.w;
    if(hgt > desktop.h) hgt = desktop.h;

    window_rect = (sap_rect){desktop.x + (desktop.w - w) / 2, desktop.y + (desktop.h - hgt) / 2, w, hgt};
    the_window  = sap_window_create(h, window_rect, "Clock");

    if(!the_window)
    {
        sap_exit(h);
        return 1;
    }

    current_time = now();
    field        = FACE_NONE;
    build_menu();
    sap_menu_bar_set(h, &menu_root);
    sap_window_show(h, the_window, true);

    draw_clock();

    bool mouse_down = false;

    for(bool running = true; running;)
    {
        sap_event e;
        sap_event_wait(h, &e, 1000);

        /* Update the time and check the alarm. */
        face_time t      = now();
        int       minute = t.hour * 60 + t.minute;

        if(minute != shown_minute)
        {
            shown_minute  = minute;
            current_time  = t;
            if(!alarm_mode) draw_clock();
        }

        /* Once in its minute: the guard is cleared when the minute is past, so the alarm rings again the next day,
         * or when the clock is set back before it. */
        if(alarm_on && t.hour == alarm_time.hour && t.minute == alarm_time.minute && rang_minute != minute)
        {
            rang_minute = minute;
            dos64_beep(880, 1000);
        }
        else if(rang_minute != minute)
            rang_minute = -1;

        switch(e.kind)
        {
            case SAP_EVENT_MENU:
                if(e.command == CMD_EXIT) running = false;
                break;

            case SAP_EVENT_KEY:
                if(e.key == KEY_ESC)
                    running = false;
                else if(e.key == KEY_LEFT)
                    set_field((field + FACE_FIELDS) % (FACE_FIELDS + 1));
                else if(e.key == KEY_RIGHT)
                    set_field((field + 1) % (FACE_FIELDS + 1));
                else if((e.key == KEY_UP || e.key == KEY_DOWN) && field != FACE_NONE)
                    change_field(e.key == KEY_UP ? 1 : -1);
                else if(e.key == KEY_ENTER || e.key == KEY_PAD_ENTER)
                {
                    alarm_mode = !alarm_mode;
                    typed      = -1;
                    alarm_view_start();
                    draw_clock();
                }
                else if(e.key == KEY_SPACE)
                {
                    alarm_on = !alarm_on;
                    draw_clock();
                }
                else if((e.key & 0xFF) >= '0' && (e.key & 0xFF) <= '9' && field != FACE_NONE)
                    type_digit((e.key & 0xFF) - '0');
                break;

            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                if(e.window == the_window && down && !mouse_down)
                {
                    sap_rect content;

                    if(content_area(&content) && sap_rect_contains(content, e.x, e.y))
                    {
                        int cx = origin_x;
                        int cy = origin_y + 8;

                        /* Mode box: toggle alarm mode. */
                        if(e.x >= cx + 8 && e.x < cx + 8 + MODE_W && e.y >= cy && e.y < cy + 20)
                        {
                            alarm_mode = !alarm_mode;
                            typed      = -1;
                            alarm_view_start();
                            draw_clock();
                        }
                        /* Note box: toggle alarm. */
                        else if(e.x >= cx + CLOCK_W - 8 - NOTE_W && e.x < cx + CLOCK_W - 8 && e.y >= cy &&
                                e.y < cy + 20)
                        {
                            alarm_on = !alarm_on;
                            draw_clock();
                        }
                        /* A field of the time or the date: it is selected, as Left and Right select it. */
                        else
                        {
                            int f = field_at(e.x, e.y);

                            if(f != FACE_NONE) set_field(f);
                        }
                    }
                }

                mouse_down = down;
                break;
            }

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
            case SAP_EVENT_TOPPED:
                if(e.window == the_window && e.rect.w > 0 && e.rect.h > 0) window_rect = e.rect;

                draw_clock();
                break;

            case SAP_EVENT_REDRAW:
                draw_clock();
                break;

            case SAP_EVENT_CLOSED:
                if(e.window == the_window) running = false;
                break;

            default:
                break;
        }
    }

    sap_window_destroy(h, the_window);
    sap_exit(h);
    return 0;
}
