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
 * @brief MAXVIEW: DOS64's graphical shell, after DR-DOS 6's ViewMAX (D229).
 *
 * Its desktop shows the drives and folders in two windows; File's Exit leaves it.
 */

#include <stdio.h>
#include <string.h>

#include "commands.h"
#include "gfx.h"
#include "input.h"
#include "screen.h"
#include "ui.h"
#include "view.h"

static ui_item file_items[] = {
    {       "&Open/Run...",     CMD_OPEN,  true},
    {     "&Show contents",     CMD_SHOW,  true},
    {           "Fi&nd...",     CMD_FIND,  true},
    {                 NULL,            0, false},
    {           "&Copy...",     CMD_COPY,  true},
    {         "&Delete...",   CMD_DELETE,  true},
    {    "&Info/Rename...",     CMD_INFO,  true},
    {       "&Password...", CMD_PASSWORD,  true},
    {          "&Undelete", CMD_UNDELETE,  true},
    {                 NULL,            0, false},
    {"&Format diskette...",   CMD_FORMAT,  true},
    {       "E&xit to DOS",     CMD_EXIT,  true},
};

static ui_item options_items[] = {
    {"&Configure application...",       CMD_CONFIGURE,  true},
    {          "&Preferences...",     CMD_PREFERENCES,  true},
    {      "&Global password...", CMD_GLOBAL_PASSWORD,  true},
    {        "C&olor schemes...",         CMD_SCHEMES,  true},
    {        "&Save preferences",            CMD_SAVE,  true},
    {                       NULL,                   0, false},
    {      "&Enter DOS commands",             CMD_DOS,  true},
};

static ui_item view_items[] = {
    {        "&Close",     CMD_CLOSE,  true},
    {       "&Resize",    CMD_RESIZE,  true},
    {      "Re&fresh",   CMD_REFRESH,  true},
    {            NULL,             0, false},
    {    "&Hide tree",      CMD_TREE,  true},
    {            NULL,             0, false},
    { "Show as &text",      CMD_TEXT,  true},
    {"Show as &icons",     CMD_ICONS, false},
    {            NULL,             0, false},
    {   "&Name order",      CMD_NAME,  true},
    {   "T&ype order",      CMD_TYPE,  true},
    {   "&Size order",      CMD_SIZE,  true},
    {   "&Date order",      CMD_DATE,  true},
    {            NULL,             0, false},
    { "&Wildcards...", CMD_WILDCARDS,  true},
};

static ui_item help_items[] = {
    {  "&Menus",   CMD_HELP_MENUS, true},
    {"&Dialogs", CMD_HELP_DIALOGS, true},
    {"&Windows", CMD_HELP_WINDOWS, true},
    {  "&Trees",   CMD_HELP_TREES, true},
};

static ui_item maxview_items[] = {
    {"&Information...", CMD_INFORMATION,  true},
    {             NULL,               0, false},
    {    "&Calculator",  CMD_CALCULATOR,  true},
    {         "C&lock",       CMD_CLOCK,  true},
};

#define ITEMS(a) a, (int)(sizeof(a) / sizeof(a[0]))

static ui_menu menus[] = {
    {   "&File",    ITEMS(file_items)},
    {"&Options", ITEMS(options_items)},
    {   "&View",    ITEMS(view_items)},
    {   "&Help",    ITEMS(help_items)},
    {"&MAXVIEW", ITEMS(maxview_items)},
};

static ui_menubar bar = {menus, 5, 4, SCREEN_WIDTH};

static screen the_screen;

static void present(gfx_rect r) { screen_present(&the_screen, r); }

static void preferences(ui *u)
{
    ui_control c[] = {
        { UI_GROUP,   8,   6, 440,  66,                      "Safety",              0,          0, 0, NULL},
        { UI_CHECK,  24,  26, 180,  16,            "Confirm &deletes",              1,          0, 0, NULL},
        { UI_CHECK, 224,  26, 200,  16,         "Confirm &overwrites",              1,          0, 0, NULL},
        { UI_CHECK,  24,  48, 180,  16,             "Confirm &copies",              1,          0, 0, NULL},
        { UI_CHECK, 224,  48, 220,  16, "Save configuration on e&xit",              0,          0, 0, NULL},
        { UI_GROUP,   8,  80, 440, 104,                      "System",              0,          0, 0, NULL},
        { UI_CHECK,  24, 100, 180,  16,              "Sound &effects",              1,          0, 0, NULL},
        { UI_CHECK, 224, 100, 220,  16,   "Click to drop down &menus", u->click_menus,          0, 0, NULL},
        { UI_GROUP,  24, 124, 408,  48,         "Double Click Speed:",              0,          0, 0, NULL},
        { UI_RADIO,  40, 146,  64,  16,                       "S&low",              0,          0, 1, NULL},
        { UI_RADIO, 112, 146,  40,  16,                          "&2",              0,          0, 1, NULL},
        { UI_RADIO, 184, 146,  40,  16,                          "&3",              1,          0, 1, NULL},
        { UI_RADIO, 256, 146,  40,  16,                          "&4",              0,          0, 1, NULL},
        { UI_RADIO, 328, 146,  64,  16,                       "F&ast",              0,          0, 1, NULL},
        {UI_BUTTON,   0,   0,   0,   0,                     "&Cancel",              0,          0, 0, NULL},
        {UI_BUTTON,   0,   0,   0,   0,                         "&OK",              0, UI_DEFAULT, 0, NULL},
    };
    ui_dialog d = {"Set Preferences",
                   456,
                   190,
                   c,
                   (int)(sizeof(c) / sizeof(c[0])),
                   "Use this dialog to choose how MAXVIEW\nasks before deleting, copying and\noverwriting, and how "
                   "its menus\nand mouse behave."};

    if(ui_dialog_run(u, &d) == 15) u->click_menus = c[7].value;
}

int main(int argc, char **argv)
{
    for(int i = 1; i < argc; i++)
        if(!strcmp(argv[i], "/?"))
        {
            printf("Starts MAXVIEW, DOS64's graphical shell.\n\nMAXVIEW\n");
            return 0;
        }

    if(!screen_open(&the_screen))
    {
        printf("MAXVIEW needs a VGA 640x480 display.\n");
        return 1;
    }

    ui u = {&the_screen.surface, &the_screen.font, ui_default_theme(), false, present};

    static view desktop;

    view_init(&desktop, &u, &the_screen.small);
    ui_menubar_draw(&u, &bar, -1);
    view_draw(&desktop);

    for(bool running = true; running;)
    {
        event e;
        int   command = 0;

        input_next(&e, 1000);

        if(e.kind == EVENT_KEY)
        {
            char letter = ui_alt_letter(e.key, e.shift);
            int  menu   = letter ? ui_menubar_find(&bar, letter) : -1;

            if(menu >= 0)
            {
                view_menus(&desktop, &menus[2]);
                command = ui_menu_run(&u, &bar, menu, false);
            }
            else
                view_event(&desktop, &e);
        }
        else if(e.kind == EVENT_MOVE || e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE)
        {
            int menu = ui_menubar_at(&bar, e.x, e.y);

            if(menu >= 0 && (!u.click_menus || e.kind == EVENT_PRESS))
            {
                view_menus(&desktop, &menus[2]);
                command = ui_menu_run(&u, &bar, menu, true);
            }
            else if(menu < 0 && e.kind != EVENT_MOVE)
                view_event(&desktop, &e);
        }

        switch(command)
        {
            case CMD_EXIT:
                running = false;
                break;
            case CMD_PREFERENCES:
                preferences(&u);
                break;
            case CMD_CLOSE:
            case CMD_RESIZE:
            case CMD_REFRESH:
            case CMD_TREE:
            case CMD_TEXT:
            case CMD_ICONS:
            case CMD_NAME:
            case CMD_TYPE:
            case CMD_SIZE:
            case CMD_DATE:
            case CMD_WILDCARDS:
                view_command(&desktop, command);
                break;
            case CMD_INFORMATION:
                ui_alert(&u, UI_ICON_READ, "MAXVIEW, DOS64's graphical shell,\nafter DR-DOS 6's ViewMAX.", "&OK", 0);
                break;
            case 0:
                break;
            default:
                ui_alert(&u, UI_ICON_NOTE, "This command is not there yet.", "&OK", 0);
                break;
        }
    }

    screen_close(&the_screen);
    return 0;
}