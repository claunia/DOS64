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
 * @file tuidemo.c
 * @brief TUIDEMO: shows lib/tui's menus, dialogs, message boxes and progress window, for the runtime tests.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>

enum
{
    CMD_OPEN = 1,
    CMD_PROGRESS,
    CMD_EXIT,
    CMD_MONO,
    CMD_ABOUT
};

static tui_menu_item file_items[] = {
    { "&Open...", "F3",     CMD_OPEN,                  0},
    {"&Progress", NULL, CMD_PROGRESS,                  0},
    {   "&Print", NULL,            0,  TUI_ITEM_DISABLED},
    {         "", NULL,            0, TUI_ITEM_SEPARATOR},
    {    "E&xit", NULL,     CMD_EXIT,                  0},
};

static tui_menu_item options_items[] = {
    {"&Monochrome", NULL, CMD_MONO, 0},
};

static tui_menu_item help_items[] = {
    {"&About...", NULL, CMD_ABOUT, 0},
};

static tui_menu menus[] = {
    {   "&File",    file_items, 5},
    {"&Options", options_items, 1},
    {   "&Help",    help_items, 1}
};

static void desktop(tui_screen *screen, tui_menu_bar *bar, const char *last)
{
    tui_fill(screen, (tui_rect){1, 0, (int)screen->rows - 2, (int)screen->columns}, tui_line(screen, 0xB1),
             screen->theme->desktop);
    tui_menu_bar_draw(screen, bar, -1, false);
    tui_status(screen, "<Alt> or <F10> Menus  <F3> Open  <Esc> Exit");
    tui_text(screen, 2, 2, 60, last, screen->theme->menu_bar, false);
}

static void open_dialog(tui_screen *screen, char *last, size_t size)
{
    static const char *const files[]    = {"AUTOEXEC.BAT", "COMMAND.COM", "CONFIG.SYS",        "DOS64.SYS",
                                           "README.TXT",   "TUIDEMO.EXE", "LONG FILE NAME.TXT"};
    char                     name[64]   = "*.TXT";
    tui_control              controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "File &Name:"},
        {.kind = TUI_FIELD, .row = 1, .column = 14, .width = 30, .text = name, .size = sizeof(name)},
        {.kind   = TUI_LIST,
         .row    = 4,
         .column = 2,
         .width  = 24,
         .height = 7,
         .label  = "&Files:",
         .items  = files,
         .count  = 7},
        {.kind = TUI_CHECK, .row = 4, .column = 29, .label = "&Read only"},
        {.kind = TUI_RADIO, .row = 6, .column = 29, .label = "&Text", .checked = true, .group = 1},
        {.kind = TUI_RADIO, .row = 7, .column = 29, .label = "&Binary", .group = 1},
        {.kind = TUI_BUTTON, .row = 12, .column = 8, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 12, .column = 20, .label = "Cancel", .id = 2, .is_cancel = true},
        {.kind = TUI_BUTTON, .row = 12, .column = 34, .label = "&Help", .id = 3},
    };
    tui_dialog dialog = {.title    = "Open",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 16,
                         .columns  = 50,
                         .controls = controls,
                         .count    = 9,
                         .focus    = 1};

    int pressed = tui_dialog_run(screen, &dialog);

    snprintf(last, size, "Open: button %d, name \"%s\", file %s, %s, %s", pressed, name, files[controls[2].selected],
             controls[3].checked ? "read only" : "writable", controls[4].checked ? "text" : "binary");
}

static void progress(tui_screen *screen)
{
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Checking the disk..."},
        {.kind = TUI_PROGRESS, .row = 3, .column = 2, .width = 36, .maximum = 40},
    };
    tui_dialog dialog = {.title    = "Progress",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 7,
                         .columns  = 42,
                         .controls = controls,
                         .count    = 2,
                         .focus    = -1};
    uint16_t  *saved  = tui_dialog_show(screen, &dialog);

    for(uint64_t i = 0; i <= 40; i++)
    {
        tui_event e;

        controls[1].value = i;
        tui_dialog_draw(screen, &dialog);
        tui_flush(screen);

        if(tui_event_next(screen, &e, false) && e.kind == TUI_EVENT_KEY && e.key == 27) break;

        dos64_sleep(25);
    }

    tui_dialog_hide(screen, &dialog, saved);
}

int main(void)
{
    tui_screen   screen;
    tui_menu_bar bar       = {menus, 3, 0};
    char         last[160] = "Use the menus: Alt or F10.";
    bool         mono      = false;

    if(!tui_dos64_open(&screen, NULL))
    {
        printf("TUIDEMO: the screen cannot be used\n");
        return 1;
    }

    for(bool done = false; !done;)
    {
        tui_event e;

        options_items[0].flags = mono ? TUI_ITEM_CHECKED : 0;
        desktop(&screen, &bar, last);

        if(!tui_event_next(&screen, &e, true)) break;

        int command = 0;

        if(tui_menu_opens(&bar, &e))
            command = tui_menu_run(&screen, &bar, &e);
        else if(e.kind == TUI_EVENT_KEY && e.key == TUI_KEY_F1 + 2)
            command = CMD_OPEN;
        else if(e.kind == TUI_EVENT_KEY && e.key == 27)
            command = CMD_EXIT;

        switch(command)
        {
            case CMD_OPEN:
                open_dialog(&screen, last, sizeof(last));
                break;
            case CMD_PROGRESS:
                progress(&screen);
                snprintf(last, sizeof(last), "Progress done.");
                break;
            case CMD_MONO:
                mono         = !mono;
                screen.theme = mono ? &tui_theme_mono : &tui_theme_dos;
                break;
            case CMD_ABOUT:
                tui_message(&screen, "About", "TUIDEMO\nlib/tui's menus & dialogs", "OK", false);
                break;
            case CMD_EXIT:
                done = tui_message(&screen, "Exit", "Leave TUIDEMO?", "&Yes|&No", false) == 0;
                break;
            default:
                break;
        }
    }

    tui_dos64_close(&screen);
    printf("TUIDEMO: %s\n", last);
    return 0;
}