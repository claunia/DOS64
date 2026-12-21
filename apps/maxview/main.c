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

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "accessory.h"
#include "apps.h"
#include "commands.h"
#include "configure.h"
#include "gfx.h"
#include "input.h"
#include "ops.h"
#include "password.h"
#include "schemes.h"
#include "screen.h"
#include "settings.h"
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
    {                       NULL,                   0, false},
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
    {  "&Menus...",   CMD_HELP_MENUS, true},
    {"&Dialogs...", CMD_HELP_DIALOGS, true},
    {"&Windows...", CMD_HELP_WINDOWS, true},
    {  "&Trees...",   CMD_HELP_TREES, true},
};

static ui_item maxview_items[] = {
    {"&Information...", CMD_INFORMATION,  true},
    {             NULL,               0, false},
    {    "C&alculator",  CMD_CALCULATOR,  true},
    {         "&Clock",       CMD_CLOCK,  true},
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

static view desktop;

static scheme_list colour_sets;

static app_list programs;

static accessories extras;

static void overlay(gfx_rect r) { acc_paint(&extras, r); }

/** A Help menu topic: the keys of one part of MAXVIEW, in two columns. */
static void key_help(ui *u, const char *title, const char *intro, const char *const keys[][2], int count)
{
    enum
    {
        MAX   = 14,
        WIDTH = 528
    };

    ui_control c[1 + 2 * MAX + 1];
    int        n = 0;

    c[n++] = (ui_control){UI_TEXT, 16, 10, 0, UI_LINE, intro};

    for(int i = 0; i < count && i < MAX; i++)
    {
        c[n++] = (ui_control){UI_TEXT, 16, 42 + i * UI_LINE, 0, UI_LINE, keys[i][0]};
        c[n++] = (ui_control){UI_TEXT, 208, 42 + i * UI_LINE, 0, UI_LINE, keys[i][1]};
    }

    c[n++] = (ui_control){UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT};

    ui_dialog d = {
        title,
        WIDTH,
        42 + count * UI_LINE + 10,
        c,
        n,
        "The Help menu has the keys of the\nmenus, the dialogs, the windows and\nthe trees; each dialog has its own\n"
        "help too, with F1 or its ? button."};

    ui_dialog_run(u, &d);
}

static void help_topic(ui *u, int command)
{
    static const char *const menus[][2] = {
        {        "Alt+letter",    "drop down the menu of that letter"},
        {                  "",  "(the letter underlined in its name)"},
        {"Alt+letter, letter",      "choose a command from that menu"},
        {                  "",        "(the letter underlined in it)"},
        {        "Up or Down", "highlight the command above or below"},
        {     "Left or Right",         "drop down the menu beside it"},
        {             "Enter",       "choose the command highlighted"},
        {               "Esc",                    "put the menu away"},
        {                "F1",              "drop down the Help menu"},
        {               "F10",           "drop down the MAXVIEW menu"},
    };
    static const char *const dialogs[][2] = {
        {          "Enter",     "take the settings, with the button"},
        {               "",            "that has the thicker border"},
        {            "Esc",                "leave, changing nothing"},
        {    "Tab or Down",                    "go to the next item"},
        {"Shift+Tab or Up",                  "go to the item before"},
        {  "Left or Right",        "the item before or the next one"},
        {          "Space",        "check a box, or choose a button"},
        {     "Alt+letter",     "the item of that underlined letter"},
        {      "Backspace", "delete the character before the cursor"},
        { "Ctrl+Backspace",                     "empty a text field"},
        {             "F1",                  "the dialog's own help"},
    };
    static const char *const windows[][2] = {
        {           "Space",      "select a folder or file, or not"},
        {             "Esc",                       "select nothing"},
        {           "Enter", "open the folder or file in the frame"},
        {      "Arrow keys",             "move the selection frame"},
        {"Tab or Shift+Tab",    "go to the next window, or the one"},
        {                "",              "before, accessories too"},
        {              "F5",       "read the window's folder again"},
        {          "Alt+F4",      "go back to the folder it was in"},
        {          "Alt+F5",    "make the window fill the desktop,"},
        {                "",                "or its own size again"},
        {    "PgUp or PgDn",                 "go up or down a page"},
        {     "Home or End",          "go to the first or the last"},
    };
    static const char *const trees[][2] = {
        {                "+", "show the folders a level below"},
        {            "Alt++",         "show every level below"},
        {       "- or Alt+-",         "hide the folders below"},
        {       "Up or Down",       "move the selection frame"},
        {   "Enter or Space",     "show the folder's contents"},
        {     "PgUp or PgDn",           "go up or down a page"},
        {   "Left or Right,",           "scroll left or right"},
        {"Ctrl+PgUp or PgDn",                               ""},
        {      "Home or End",    "go to the first or the last"},
    };

#define TOPIC(t, i, a) key_help(u, t, i, a, (int)(sizeof(a) / sizeof(a[0])))

    if(command == CMD_HELP_MENUS)
        TOPIC("Help on Menus", "These keys work with the menus:", menus);
    else if(command == CMD_HELP_DIALOGS)
        TOPIC("Help on Dialogs", "These keys work in the dialogs:", dialogs);
    else if(command == CMD_HELP_WINDOWS)
        TOPIC("Help on Windows", "These keys work in a window:", windows);
    else
        TOPIC("Help on Trees", "These keys work in a window's tree:", trees);

#undef TOPIC
}

/** The ViewMAX menu's Information: MAXVIEW's, and DOS64's version. */
static void information(ui *u)
{
    unsigned dos;
    int64_t  version = dos64_version(&dos);
    char     line[48];
    char     lines[8][48] = {"MAXVIEW",
                             "",
                             "DOS64's graphical shell,",
                             "after DR DOS 6's ViewMAX",
                             "",
                             "",
                             "Copyright (c) 2026 Natalia Portillo.",
                             "GPL-3.0-or-later"};

    snprintf(line, sizeof(line), "DOS64 %u.%u.%u", (unsigned)(version >> 16) & 0xFF, (unsigned)(version >> 8) & 0xFF,
             (unsigned)(version & 0xFF));
    snprintf(lines[5], sizeof(lines[5]), "%s", line);

    enum
    {
        WIDTH = 320
    };

    ui_control c[9];

    for(int i = 0; i < 8; i++)
        c[i] = (ui_control){UI_TEXT, (WIDTH - (int)strlen(lines[i]) * 8) / 2, 12 + i * UI_LINE, 0, UI_LINE, lines[i]};

    c[8] = (ui_control){UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT};

    ui_dialog d = {"MAXVIEW", WIDTH, 12 + 8 * UI_LINE + 12, c, 9, NULL};

    ui_dialog_run(u, &d);
}

/** The menus' items that depend on the desktop: the View menu's, and Configure application. */
static void update_menus(void)
{
    view_menus(&desktop, &menus[2]);
    options_items[0].enabled = configure_possible(&desktop);
}

/** Runs @p command, or COMMAND.COM itself, in @p folder away from the graphics mode, and comes back to it. */
static void run(const char *folder, const char *command, bool wait)
{
    screen_close(&the_screen);

    // The program starts on a clear screen, not under what was there before MAXVIEW.
    dos64_rect all = {0, 0, 0xFFFF, 0xFFFF};

    dos64_video_scroll(&all, 0, (uint8_t)dos64_console_attribute(-1));
    dos64_video_set_cursor(0, 0, 0);

    if(folder && folder[0] && folder[1] == ':')
    {
        dos64_set_drive(toupper((unsigned char)folder[0]) - 'A');
        // With the passwords given for it, when it has any (D239).
        dos64_chdir(pw_apply(folder));
    }

    const char *comspec = getenv("COMSPEC");
    char        line[1200];

    line[0] = '\0';

    if(command) snprintf(line, sizeof(line), "/C %s", command);

    if(!comspec || dos64_exec(comspec, line, NULL, 0) < 0)
        printf("MAXVIEW cannot run %s.\n", comspec ? comspec : "COMMAND.COM: COMSPEC is not set");

    if(wait)
    {
        printf("\nPress any key to return to MAXVIEW");
        fflush(stdout);

        if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);
    }

    if(!screen_open(&the_screen))
    {
        printf("MAXVIEW needs a VGA 640x480 display.\n");
        exit(1);
    }

    ui_menubar_draw(desktop.u, &bar, -1);
    view_draw(&desktop);
}

/** Gives the input the double click speed @p speed, 1 slow to 5 fast. */
static void set_double_click(int speed)
{
    // Slow gives the most time between a double click's two presses.
    static const unsigned speeds[] = {700, 550, 400, 300, 200};

    input_double_click(speeds[(speed < 1 ? 1 : speed > 5 ? 5 : speed) - 1]);
}

static char ini_path[300];

/** MAXVIEW.INI's path: beside MAXVIEW.EXE, as @p program, its argv[0], says. */
static void find_settings(const char *program)
{
    const char *slash = program ? strrchr(program, '\\') : NULL;
    int         n     = slash ? (int)(slash - program + 1) : 0;

    snprintf(ini_path, sizeof(ini_path), "%.*sMAXVIEW.INI", n, program ? program : "");
}

/** Reads MAXVIEW.INI, if there is one, and gives MAXVIEW what it says. */
static void load_settings(ui *u)
{
    FILE *f = fopen(ini_path, "rb");

    if(!f) return;

    static char text[65536];
    size_t      length = fread(text, 1, sizeof(text), f);

    fclose(f);

    settings s = {.prefs = desktop.prefs, .click_menus = u->click_menus, .apps = &programs, .schemes = &colour_sets};

    settings_read(text, length, &s);

    desktop.prefs  = s.prefs;
    u->click_menus = s.click_menus;
    set_double_click(s.prefs.double_click);
    schemes_apply(&colour_sets.sets[colour_sets.current], &u->theme);

    if(s.have_windows) view_load_state(&desktop, s.windows);
}

/** Writes MAXVIEW.INI; false when it cannot. */
static bool save_settings(ui *u)
{
    settings s = {.prefs        = desktop.prefs,
                  .click_menus  = u->click_menus,
                  .have_windows = true,
                  .apps         = &programs,
                  .schemes      = &colour_sets};

    view_save_state(&desktop, s.windows);

    static char text[65536];
    size_t      length = settings_write(&s, text, sizeof(text));
    FILE       *f      = length ? fopen(ini_path, "wb") : NULL;

    if(!f) return false;

    bool good = fwrite(text, 1, length, f) == length;

    return fclose(f) == 0 && good;
}

static void preferences(view *v)
{
    ui        *u   = v->u;
    view_prefs p   = v->prefs;
    ui_control c[] = {
        {UI_GROUP, 8, 6, 440, 66, "Safety"},
        {UI_CHECK, 24, 26, 180, 16, "Confirm &deletes", p.confirm_deletes},
        {UI_CHECK, 208, 26, 200, 16, "Confirm &overwrites", p.confirm_overwrites},
        {UI_CHECK, 24, 48, 180, 16, "Confirm &copies", p.confirm_copies},
        {UI_CHECK, 208, 48, 220, 16, "Save configuration on e&xit", p.save_on_exit},
        {UI_GROUP, 8, 80, 440, 104, "System"},
        {UI_CHECK, 24, 100, 180, 16, "Sound &effects", p.sound},
        {UI_CHECK, 208, 100, 220, 16, "Click to drop down &menus", u->click_menus},
        {UI_GROUP, 24, 124, 408, 48, "Double Click Speed:"},
        {UI_RADIO, 40, 146, 64, 16, "S&low", p.double_click == 1, 0, 1},
        {UI_RADIO, 112, 146, 40, 16, "&2", p.double_click == 2, 0, 1},
        {UI_RADIO, 184, 146, 40, 16, "&3", p.double_click == 3, 0, 1},
        {UI_RADIO, 256, 146, 40, 16, "&4", p.double_click == 4, 0, 1},
        {UI_RADIO, 328, 146, 64, 16, "F&ast", p.double_click == 5, 0, 1},
        {UI_BUTTON, 0, 0, 0, 0, "&Cancel"},
        {UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT},
    };
    ui_dialog d = {"Set Preferences",
                   456,
                   190,
                   c,
                   (int)(sizeof(c) / sizeof(c[0])),
                   "Use this dialog to choose how MAXVIEW\nasks before deleting, copying and\noverwriting, and how "
                   "its menus\nand mouse behave."};

    if(ui_dialog_run(u, &d) != 15) return;

    v->prefs.confirm_deletes    = c[1].value;
    v->prefs.confirm_overwrites = c[2].value;
    v->prefs.confirm_copies     = c[3].value;
    v->prefs.save_on_exit       = c[4].value;
    v->prefs.sound              = c[6].value;
    u->click_menus              = c[7].value;

    for(int k = 0; k < 5; k++)
        if(c[9 + k].value) v->prefs.double_click = k + 1;

    set_double_click(v->prefs.double_click);
}

int main(int argc, char **argv)
{
    for(int i = 1; i < argc; i++)
        if(!strcmp(argv[i], "/?"))
        {
            printf("Starts MAXVIEW, DOS64's graphical shell, after DR DOS 6's ViewMAX.\n\nMAXVIEW\n\n"
                   "It needs a VGA display. Its settings are in MAXVIEW.INI, beside MAXVIEW.EXE.\n");
            return 0;
        }

    if(!screen_open(&the_screen))
    {
        printf("MAXVIEW needs a VGA 640x480 display.\n");
        return 1;
    }

    ui u = {&the_screen.surface, &the_screen.font, ui_default_theme(), false, present};

    schemes_defaults(&colour_sets);
    schemes_apply(&colour_sets.sets[colour_sets.current], &u.theme);

    apps_defaults(&programs);
    view_init(&desktop, &u, &the_screen.small);
    pw_init(&u);
    desktop.apps = &programs;
    acc_init(&extras, &u, &desktop);
    desktop.overlay = overlay;
    find_settings(argc > 0 ? argv[0] : NULL);
    load_settings(&u);
    desktop.run = run;
    ui_menubar_draw(&u, &bar, -1);
    view_draw(&desktop);

    for(bool running = true; running;)
    {
        event e;
        int   command = 0;

        input_next(&e, 1000);
        acc_tick(&extras);

        if(e.kind == EVENT_KEY)
        {
            char letter = ui_alt_letter(e.key, e.shift);
            int  menu   = letter ? ui_menubar_find(&bar, letter) : -1;

            // F1 drops down the Help menu, F10 the MAXVIEW one.
            if(e.key == 0x3B00) menu = 3;
            if(e.key == 0x4400) menu = 4;

            if(menu >= 0)
            {
                update_menus();
                command = ui_menu_run(&u, &bar, menu, false);
            }
            else if(!acc_event(&extras, &e))
                view_event(&desktop, &e);
        }
        else if(e.kind == EVENT_MOVE || e.kind == EVENT_PRESS || e.kind == EVENT_DOUBLE)
        {
            int menu = ui_menubar_at(&bar, e.x, e.y);

            if(menu >= 0 && (!u.click_menus || e.kind == EVENT_PRESS))
            {
                update_menus();
                command = ui_menu_run(&u, &bar, menu, true);
            }
            else if(menu < 0 && e.kind != EVENT_MOVE && !acc_event(&extras, &e))
                view_event(&desktop, &e);
        }

        switch(command)
        {
            case CMD_EXIT:
                running = false;

                if(desktop.prefs.save_on_exit && !save_settings(&u))
                    running = ui_alert(&u, UI_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.",
                                       "&Cancel|E&xit", 1) == 0;
                break;
            case CMD_SAVE:
                if(!save_settings(&u))
                    ui_alert(&u, UI_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.", "&OK", 0);
                break;
            case CMD_PREFERENCES:
                preferences(&desktop);
                break;
            case CMD_CONFIGURE:
                configure_application(&desktop);
                break;
            case CMD_SCHEMES:
                if(schemes_dialog(&u, &colour_sets))
                {
                    ui_menubar_draw(&u, &bar, -1);
                    view_draw(&desktop);
                }
                break;
            case CMD_OPEN:
            case CMD_SHOW:
            case CMD_FIND:
            case CMD_COPY:
            case CMD_DELETE:
            case CMD_INFO:
            case CMD_UNDELETE:
            case CMD_FORMAT:
            case CMD_DOS:
            case CMD_PASSWORD:
            case CMD_GLOBAL_PASSWORD:
                ops_command(&desktop, command);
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
                information(&u);
                break;
            case CMD_CALCULATOR:
                acc_open(&extras, ACC_CALCULATOR);
                break;
            case CMD_CLOCK:
                acc_open(&extras, ACC_CLOCK);
                break;
            case CMD_HELP_MENUS:
            case CMD_HELP_DIALOGS:
            case CMD_HELP_WINDOWS:
            case CMD_HELP_TREES:
                help_topic(&u, command);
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