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
 * @brief MAXVIEW: DOS64's graphical shell, after DR-DOS 6's ViewMAX (D229), as a Sapphire .APP (D343, D403, D404).
 *
 * Its desktop shows the drives and folders in two windows; File's Exit leaves it. The menu bar is a tree of
 * sap_object's (D344, D402) that the host reads in this program's memory (D403) and draws; menu picks arrive as
 * SAP_EVENT_MENU through sap_event_wait (D404). Drawing and other events go through the compatibility layer
 * (sap_compat.h) for now; everything else — files, settings, running programs — uses DOS64's syscalls directly.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <sapphire/sapphire.h>

#include "accessory.h"
#include "apps.h"
#include "commands.h"
#include "configure.h"
#include "ops.h"
#include "password.h"
#include "schemes.h"
#include "settings.h"
#include "sap_compat.h"
#include "ui.h"
#include "view.h"

/* ----- The menu bar as a tree of sap_object's (D344, D402).
 *
 * The root is a box; each menu title is a child box with its text; each title's own child is a box holding the
 * pull-down's items, which are text objects whose value is the command sent on a pick. Separators are boxes with
 * SAP_OBJ_FLAG_SEPARATOR. The host reads this tree in this program's memory (D403). */

#define MENU_ITEM_HEIGHT 16

static sap_object menu_root;
static sap_object menu_file_title, menu_file_box;
static sap_object menu_file_open, menu_file_show, menu_file_find, menu_file_sep1,
       menu_file_copy, menu_file_delete, menu_file_info, menu_file_password,
       menu_file_undelete, menu_file_sep2, menu_file_format, menu_file_exit;
static sap_object menu_options_title, menu_options_box;
static sap_object menu_options_configure, menu_options_sep1, menu_options_preferences,
       menu_options_global_password, menu_options_schemes, menu_options_save,
       menu_options_sep2, menu_options_dos;
static sap_object menu_view_title, menu_view_box;
static sap_object menu_view_close, menu_view_resize, menu_view_refresh, menu_view_sep1,
       menu_view_tree, menu_view_sep2, menu_view_text, menu_view_icons,
       menu_view_sep3, menu_view_name, menu_view_type, menu_view_size,
       menu_view_date, menu_view_sep4, menu_view_wildcards;
static sap_object menu_help_title, menu_help_box;
static sap_object menu_help_menus, menu_help_dialogs, menu_help_windows, menu_help_trees;
static sap_object menu_maxview_title, menu_maxview_box;
static sap_object menu_maxview_info, menu_maxview_sep1, menu_maxview_calc, menu_maxview_clock;

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

/** Sets up a menu title: a selectable box with its text, whose child is its pull-down box. */
static void init_title(sap_object *title, sap_object *pulldown, const char *text)
{
    memset(title, 0, sizeof(*title));
    memset(pulldown, 0, sizeof(*pulldown));

    title->kind  = SAP_OBJ_BOX;
    title->flags = SAP_OBJ_FLAG_SELECTABLE;
    title->text  = text;
    title->w     = 64;
    title->h     = 17;
    title->child = pulldown;
    title->last  = pulldown;

    pulldown->kind = SAP_OBJ_BOX;
}

/** Sets up a menu item: a selectable text object whose value is its command. */
static void init_item(sap_object *item, const char *text, int command)
{
    memset(item, 0, sizeof(*item));

    item->kind  = SAP_OBJ_TEXT;
    item->flags = SAP_OBJ_FLAG_SELECTABLE;
    item->text  = text;
    item->value = (uintptr_t)command;
    item->h     = MENU_ITEM_HEIGHT;
}

/** Sets up a separator: a box with the separator flag. */
static void init_separator(sap_object *sep)
{
    memset(sep, 0, sizeof(*sep));

    sep->kind  = SAP_OBJ_BOX;
    sep->flags = SAP_OBJ_FLAG_SEPARATOR;
    sep->h     = MENU_ITEM_HEIGHT;
}

/** Builds the menu tree. Called once at start-up; the host reads it in this program's memory. */
static void build_menu_tree(void)
{
    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = SCREEN_WIDTH;
    menu_root.h    = 18;

    /* File menu. */
    init_title(&menu_file_title, &menu_file_box, "&File");
    init_item(&menu_file_open, "&Open/Run...", CMD_OPEN);
    init_item(&menu_file_show, "&Show contents", CMD_SHOW);
    init_item(&menu_file_find, "Fi&nd...", CMD_FIND);
    init_separator(&menu_file_sep1);
    init_item(&menu_file_copy, "&Copy...", CMD_COPY);
    init_item(&menu_file_delete, "&Delete...", CMD_DELETE);
    init_item(&menu_file_info, "&Info/Rename...", CMD_INFO);
    init_item(&menu_file_password, "&Password...", CMD_PASSWORD);
    init_item(&menu_file_undelete, "&Undelete", CMD_UNDELETE);
    init_separator(&menu_file_sep2);
    init_item(&menu_file_format, "&Format diskette...", CMD_FORMAT);
    init_item(&menu_file_exit, "E&xit to DOS", CMD_EXIT);

    sap_object *prev = NULL;
    link_child(&menu_file_box, &menu_file_open, prev);       prev = &menu_file_open;
    link_child(&menu_file_box, &menu_file_show, prev);       prev = &menu_file_show;
    link_child(&menu_file_box, &menu_file_find, prev);       prev = &menu_file_find;
    link_child(&menu_file_box, &menu_file_sep1, prev);       prev = &menu_file_sep1;
    link_child(&menu_file_box, &menu_file_copy, prev);       prev = &menu_file_copy;
    link_child(&menu_file_box, &menu_file_delete, prev);     prev = &menu_file_delete;
    link_child(&menu_file_box, &menu_file_info, prev);       prev = &menu_file_info;
    link_child(&menu_file_box, &menu_file_password, prev);   prev = &menu_file_password;
    link_child(&menu_file_box, &menu_file_undelete, prev);   prev = &menu_file_undelete;
    link_child(&menu_file_box, &menu_file_sep2, prev);       prev = &menu_file_sep2;
    link_child(&menu_file_box, &menu_file_format, prev);     prev = &menu_file_format;
    link_child(&menu_file_box, &menu_file_exit, prev);

    /* Options menu. */
    init_title(&menu_options_title, &menu_options_box, "&Options");
    init_item(&menu_options_configure, "&Configure application...", CMD_CONFIGURE);
    init_separator(&menu_options_sep1);
    init_item(&menu_options_preferences, "&Preferences...", CMD_PREFERENCES);
    init_item(&menu_options_global_password, "&Global password...", CMD_GLOBAL_PASSWORD);
    init_item(&menu_options_schemes, "C&olor schemes...", CMD_SCHEMES);
    init_item(&menu_options_save, "&Save preferences", CMD_SAVE);
    init_separator(&menu_options_sep2);
    init_item(&menu_options_dos, "&Enter DOS commands", CMD_DOS);

    prev = NULL;
    link_child(&menu_options_box, &menu_options_configure, prev);       prev = &menu_options_configure;
    link_child(&menu_options_box, &menu_options_sep1, prev);            prev = &menu_options_sep1;
    link_child(&menu_options_box, &menu_options_preferences, prev);     prev = &menu_options_preferences;
    link_child(&menu_options_box, &menu_options_global_password, prev); prev = &menu_options_global_password;
    link_child(&menu_options_box, &menu_options_schemes, prev);         prev = &menu_options_schemes;
    link_child(&menu_options_box, &menu_options_save, prev);            prev = &menu_options_save;
    link_child(&menu_options_box, &menu_options_sep2, prev);            prev = &menu_options_sep2;
    link_child(&menu_options_box, &menu_options_dos, prev);

    /* View menu. */
    init_title(&menu_view_title, &menu_view_box, "&View");
    init_item(&menu_view_close, "&Close", CMD_CLOSE);
    init_item(&menu_view_resize, "&Resize", CMD_RESIZE);
    init_item(&menu_view_refresh, "Re&fresh", CMD_REFRESH);
    init_separator(&menu_view_sep1);
    init_item(&menu_view_tree, "&Hide tree", CMD_TREE);
    init_separator(&menu_view_sep2);
    init_item(&menu_view_text, "Show as &text", CMD_TEXT);
    init_item(&menu_view_icons, "Show as &icons", CMD_ICONS);
    menu_view_icons.state = SAP_OBJ_STATE_DISABLED;
    init_separator(&menu_view_sep3);
    init_item(&menu_view_name, "&Name order", CMD_NAME);
    init_item(&menu_view_type, "T&ype order", CMD_TYPE);
    init_item(&menu_view_size, "&Size order", CMD_SIZE);
    init_item(&menu_view_date, "&Date order", CMD_DATE);
    init_separator(&menu_view_sep4);
    init_item(&menu_view_wildcards, "&Wildcards...", CMD_WILDCARDS);

    prev = NULL;
    link_child(&menu_view_box, &menu_view_close, prev);     prev = &menu_view_close;
    link_child(&menu_view_box, &menu_view_resize, prev);    prev = &menu_view_resize;
    link_child(&menu_view_box, &menu_view_refresh, prev);   prev = &menu_view_refresh;
    link_child(&menu_view_box, &menu_view_sep1, prev);      prev = &menu_view_sep1;
    link_child(&menu_view_box, &menu_view_tree, prev);      prev = &menu_view_tree;
    link_child(&menu_view_box, &menu_view_sep2, prev);      prev = &menu_view_sep2;
    link_child(&menu_view_box, &menu_view_text, prev);      prev = &menu_view_text;
    link_child(&menu_view_box, &menu_view_icons, prev);     prev = &menu_view_icons;
    link_child(&menu_view_box, &menu_view_sep3, prev);      prev = &menu_view_sep3;
    link_child(&menu_view_box, &menu_view_name, prev);      prev = &menu_view_name;
    link_child(&menu_view_box, &menu_view_type, prev);      prev = &menu_view_type;
    link_child(&menu_view_box, &menu_view_size, prev);      prev = &menu_view_size;
    link_child(&menu_view_box, &menu_view_date, prev);      prev = &menu_view_date;
    link_child(&menu_view_box, &menu_view_sep4, prev);      prev = &menu_view_sep4;
    link_child(&menu_view_box, &menu_view_wildcards, prev);

    /* Help menu. */
    init_title(&menu_help_title, &menu_help_box, "&Help");
    init_item(&menu_help_menus, "&Menus...", CMD_HELP_MENUS);
    init_item(&menu_help_dialogs, "&Dialogs...", CMD_HELP_DIALOGS);
    init_item(&menu_help_windows, "&Windows...", CMD_HELP_WINDOWS);
    init_item(&menu_help_trees, "&Trees...", CMD_HELP_TREES);

    prev = NULL;
    link_child(&menu_help_box, &menu_help_menus, prev);     prev = &menu_help_menus;
    link_child(&menu_help_box, &menu_help_dialogs, prev);   prev = &menu_help_dialogs;
    link_child(&menu_help_box, &menu_help_windows, prev);   prev = &menu_help_windows;
    link_child(&menu_help_box, &menu_help_trees, prev);

    /* MAXVIEW menu. */
    init_title(&menu_maxview_title, &menu_maxview_box, "&MAXVIEW");
    init_item(&menu_maxview_info, "&Information...", CMD_INFORMATION);
    init_separator(&menu_maxview_sep1);
    init_item(&menu_maxview_calc, "C&alculator", CMD_CALCULATOR);
    init_item(&menu_maxview_clock, "&Clock", CMD_CLOCK);

    prev = NULL;
    link_child(&menu_maxview_box, &menu_maxview_info, prev);   prev = &menu_maxview_info;
    link_child(&menu_maxview_box, &menu_maxview_sep1, prev);   prev = &menu_maxview_sep1;
    link_child(&menu_maxview_box, &menu_maxview_calc, prev);   prev = &menu_maxview_calc;
    link_child(&menu_maxview_box, &menu_maxview_clock, prev);

    /* Link the titles into the root. */
    prev = NULL;
    link_child(&menu_root, &menu_file_title, prev);     prev = &menu_file_title;
    link_child(&menu_root, &menu_options_title, prev);  prev = &menu_options_title;
    link_child(&menu_root, &menu_view_title, prev);     prev = &menu_view_title;
    link_child(&menu_root, &menu_help_title, prev);     prev = &menu_help_title;
    link_child(&menu_root, &menu_maxview_title, prev);
}

/* ----- The rest of MAXVIEW: desktop, settings, dialogs, command dispatch. */

static gfx_surface the_surface;
static gfx_font    the_font, the_small_font;
static uint8_t     font16_data[256 * 16], font8_data[256 * 8];
static sap_handle *the_sap;

static void present(gfx_rect r) { gfx_present(&the_surface, r); }

static view desktop;

static scheme_list colour_sets;

static app_list programs;

static accessories extras;

static void overlay(gfx_rect r) { acc_paint(&extras, r); }

/** A Help menu topic: the keys of one part of MAXVIEW, in two columns. */
static void key_help(ui *u, const char *title, const char *intro, const char *const keys[][2], int count)
{
    enum { MAX = 14, WIDTH = 528 };

    ui_control c[1 + 2 * MAX + 1];
    int        n = 0;

    c[n++] = (ui_control){UI_TEXT, 16, 10, 0, UI_LINE, intro};

    for(int i = 0; i < count && i < MAX; i++)
    {
        c[n++] = (ui_control){UI_TEXT, 16, 42 + i * UI_LINE, 0, UI_LINE, keys[i][0]};
        c[n++] = (ui_control){UI_TEXT, 208, 42 + i * UI_LINE, 0, UI_LINE, keys[i][1]};
    }

    c[n++] = (ui_control){UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT};

    ui_dialog d = {title, WIDTH, 42 + count * UI_LINE + 10, c, n,
        "The Help menu has the keys of the\nmenus, the dialogs, the windows and\nthe trees; each dialog has its own\n"
        "help too, with F1 or its ? button."};

    ui_dialog_run(u, &d);
}

static void help_topic(ui *u, int command)
{
    static const char *const menus[][2] = {
        {"Alt+letter", "drop down the menu of that letter"},
        {"", "(the letter underlined in its name)"},
        {"Alt+letter, letter", "choose a command from that menu"},
        {"", "(the letter underlined in it)"},
        {"Up or Down", "highlight the command above or below"},
        {"Left or Right", "drop down the menu beside it"},
        {"Enter", "choose the command highlighted"},
        {"Esc", "put the menu away"},
        {"F1", "drop down the Help menu"},
        {"F10", "drop down the MAXVIEW menu"},
    };
    static const char *const dialogs[][2] = {
        {"Enter", "take the settings, with the button"},
        {"", "that has the thicker border"},
        {"Esc", "leave, changing nothing"},
        {"Tab or Down", "go to the next item"},
        {"Shift+Tab or Up", "go to the item before"},
        {"Left or Right", "the item before or the next one"},
        {"Space", "check a box, or choose a button"},
        {"Alt+letter", "the item of that underlined letter"},
        {"Backspace", "delete the character before the cursor"},
        {"Ctrl+Backspace", "empty a text field"},
        {"F1", "the dialog's own help"},
    };
    static const char *const windows[][2] = {
        {"Space", "select a folder or file, or not"},
        {"Esc", "select nothing"},
        {"Enter", "open the folder or file in the frame"},
        {"Arrow keys", "move the selection frame"},
        {"Tab or Shift+Tab", "go to the next window, or the one"},
        {"", "before, accessories too"},
        {"F5", "read the window's folder again"},
        {"Alt+F4", "go back to the folder it was in"},
        {"Alt+F5", "make the window fill the desktop,"},
        {"", "or its own size again"},
        {"PgUp or PgDn", "go up or down a page"},
        {"Home or End", "go to the first or the last"},
    };
    static const char *const trees[][2] = {
        {"+", "show the folders a level below"},
        {"Alt++", "show every level below"},
        {"- or Alt+-", "hide the folders below"},
        {"Up or Down", "move the selection frame"},
        {"Enter or Space", "show the folder's contents"},
        {"PgUp or PgDn", "go up or down a page"},
        {"Left or Right,", "scroll left or right"},
        {"Ctrl+PgUp or PgDn", ""},
        {"Home or End", "go to the first or the last"},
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
    char     lines[8][48] = {"MAXVIEW", "", "DOS64's graphical shell,",
                             "after DR DOS 6's ViewMAX", "", "",
                             "Copyright (c) 2026 Natalia Portillo.", "GPL-3.0-or-later"};

    snprintf(line, sizeof(line), "DOS64 %u.%u.%u", (unsigned)(version >> 16) & 0xFF,
             (unsigned)(version >> 8) & 0xFF, (unsigned)(version & 0xFF));
    snprintf(lines[5], sizeof(lines[5]), "%s", line);

    enum { WIDTH = 320 };

    ui_control c[9];

    for(int i = 0; i < 8; i++)
        c[i] = (ui_control){UI_TEXT, (WIDTH - (int)strlen(lines[i]) * 8) / 2, 12 + i * UI_LINE, 0, UI_LINE, lines[i]};

    c[8] = (ui_control){UI_BUTTON, 0, 0, 0, 0, "&OK", 0, UI_DEFAULT};

    ui_dialog d = {"MAXVIEW", WIDTH, 12 + 8 * UI_LINE + 12, c, 9, NULL};

    ui_dialog_run(u, &d);
}

/** Runs @p command, or COMMAND.COM itself, in @p folder away from the graphics mode, and comes back to it.
 *  TODO(D403): the host-side support for this is not there yet. */
static void run(const char *folder, const char *command, bool wait)
{
    (void)folder; (void)command; (void)wait;
    ui_alert(desktop.u, UI_ICON_NOTE, "Running DOS programs from MAXVIEW\nis not there yet in the Sapphire\nversion.",
             "&OK", 0);
}

/** Gives the input the double click speed @p speed, 1 slow to 5 fast. */
static void set_double_click(int speed)
{
    static const unsigned speeds[] = {700, 550, 400, 300, 200};
    input_double_click(speeds[(speed < 1 ? 1 : speed > 5 ? 5 : speed) - 1]);
}

static char ini_path[300];

static void find_settings(const char *program)
{
    const char *slash = program ? strrchr(program, '\\') : NULL;
    int         n     = slash ? (int)(slash - program + 1) : 0;
    snprintf(ini_path, sizeof(ini_path), "%.*sMAXVIEW.INI", n, program ? program : "");
}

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

static bool save_settings(ui *u)
{
    settings s = {.prefs = desktop.prefs, .click_menus = u->click_menus, .have_windows = true,
                  .apps = &programs, .schemes = &colour_sets};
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
    ui        *u = v->u;
    view_prefs p = v->prefs;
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
    ui_dialog d = {"Set Preferences", 456, 190, c, (int)(sizeof(c) / sizeof(c[0])),
        "Use this dialog to choose how MAXVIEW\nasks before deleting, copying and\noverwriting, and how its menus\n"
        "and mouse behave."};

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

/** Dispatches a menu command (D404: arrives as SAP_EVENT_MENU's e.command). */
static bool dispatch_command(ui *u, int command)
{
    switch(command)
    {
        case CMD_EXIT:
            if(desktop.prefs.save_on_exit && !save_settings(u))
                return ui_alert(u, UI_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.",
                                "&Cancel|E&xit", 1) != 0;
            return false;

        case CMD_SAVE:
            if(!save_settings(u))
                ui_alert(u, UI_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.", "&OK", 0);
            break;

        case CMD_PREFERENCES:  preferences(&desktop); break;
        case CMD_CONFIGURE:    configure_application(&desktop); break;

        case CMD_SCHEMES:
            if(schemes_dialog(u, &colour_sets))
                view_draw(&desktop);
            break;

        case CMD_OPEN: case CMD_SHOW: case CMD_FIND: case CMD_COPY:
        case CMD_DELETE: case CMD_INFO: case CMD_UNDELETE: case CMD_FORMAT:
        case CMD_DOS: case CMD_PASSWORD: case CMD_GLOBAL_PASSWORD:
            ops_command(&desktop, command);
            break;

        case CMD_CLOSE: case CMD_RESIZE: case CMD_REFRESH: case CMD_TREE:
        case CMD_TEXT: case CMD_ICONS: case CMD_NAME: case CMD_TYPE:
        case CMD_SIZE: case CMD_DATE: case CMD_WILDCARDS:
            view_command(&desktop, command);
            break;

        case CMD_INFORMATION:  information(u); break;
        case CMD_CALCULATOR:   acc_open(&extras, ACC_CALCULATOR); break;
        case CMD_CLOCK:        acc_open(&extras, ACC_CLOCK); break;

        case CMD_HELP_MENUS: case CMD_HELP_DIALOGS:
        case CMD_HELP_WINDOWS: case CMD_HELP_TREES:
            help_topic(u, command);
            break;

        case 0: break;
        default:
            ui_alert(u, UI_ICON_NOTE, "This command is not there yet.", "&OK", 0);
            break;
    }

    return true;
}

/** MAXVIEW's main loop, called from app_entry.c's app_main() with the Sapphire connection (D404). */
int maxview_main(sap_handle *h)
{
    the_sap = h;

    dos64_video_get_font(16, font16_data);
    dos64_video_get_font(8, font8_data);

    the_font       = (gfx_font){16, font16_data, NULL};
    the_small_font = (gfx_font){8, font8_data, NULL};

    if(!gfx_open(&the_surface, h, SCREEN_WIDTH, SCREEN_HEIGHT))
        return 1;

    input_open(h);

    ui u = {&the_surface, &the_font, ui_default_theme(), false, present};

    schemes_defaults(&colour_sets);
    schemes_apply(&colour_sets.sets[colour_sets.current], &u.theme);

    apps_defaults(&programs);
    view_init(&desktop, &u, &the_small_font);
    pw_init(&u);
    desktop.apps = &programs;
    acc_init(&extras, &u, &desktop);
    desktop.overlay = overlay;
    find_settings("C:\\DOS64\\MAXVIEW.APP");
    load_settings(&u);
    desktop.run = run;

    /* Build the menu tree and register it with the host (D404). The host draws the bar and its pull-downs and
     * sends SAP_EVENT_MENU when the user picks an item. */
    build_menu_tree();
    sap_menu_bar_set(h, &menu_root);

    view_draw(&desktop);

    /* The main event loop (D404): one wait for every event, and a switch on its kind. Menu picks arrive as
     * SAP_EVENT_MENU; keys and mouse not consumed by the host's menu tracking arrive as SAP_EVENT_KEY and
     * SAP_EVENT_MOUSE. */
    for(bool running = true; running;)
    {
        sap_event e;
        sap_event_wait(h, &e, 1000);

        acc_tick(&extras);

        switch(e.kind)
        {
            case SAP_EVENT_MENU:
                running = dispatch_command(&u, e.command);
                break;

            case SAP_EVENT_KEY:
            {
                /* Keys not consumed by the host's menu tracking go to the accessories and the desktop. */
                event ev = {.kind = EVENT_KEY, .key = e.key, .shift = e.modifiers, .x = e.x, .y = e.y};
                if(!acc_event(&extras, &ev))
                    view_event(&desktop, &ev);
                break;
            }

            case SAP_EVENT_MOUSE:
            {
                /* Mouse not consumed by the host's menu tracking goes to the accessories and the desktop. */
                event ev = {.kind = EVENT_MOVE, .x = e.x, .y = e.y, .buttons = e.buttons, .shift = e.modifiers};

                /* Translate the button state to MAXVIEW's event kinds. */
                static bool was_down = false;
                bool        now_down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                if(now_down && !was_down)       ev.kind = EVENT_PRESS;
                else if(!now_down && was_down)  ev.kind = EVENT_RELEASE;
                was_down = now_down;

                if(ev.kind != EVENT_MOVE || e.x != 0 || e.y != 0)
                {
                    if(!acc_event(&extras, &ev))
                        view_event(&desktop, &ev);
                }
                break;
            }

            default:
                break;
        }
    }

    gfx_close(&the_surface);
    return 0;
}
