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
 * SAP_EVENT_MENU through sap_event_wait (D404). The windows are the host's (D253): it draws their frames, tracks
 * their drags and sends their events, and this program draws only their panes' contents. Sapphire programs are
 * started with sap_exec (D343); everything else — files, settings, DOS programs through COMMAND.COM — uses
 * DOS64's syscalls directly.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/string.h>
#include <dos64.h>
#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/theme.h>

#include "apps.h"
#include "event.h"
#include "commands.h"
#include "configure.h"
#include "ops.h"
#include "password.h"
#include "schemes.h"
#include "settings.h"
#include "surface.h"
#include "ui.h"
#include "view.h"

/* ----- The menu bar as a tree of sap_object's (D344, D402).
 *
 * The root is a box; each menu title is a child box with its text; each title's own child is a box holding the
 * pull-down's items, which are text objects whose value is the command sent on a pick. Separators are boxes with
 * SAP_OBJ_FLAG_SEPARATOR. The host reads this tree in this program's memory (D403). Items and separators leave
 * their height 0: the host gives them the system font's line height (D269). */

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
static sap_object menu_maxview_info, menu_maxview_sep1;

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
}

/** Sets up a separator: a box with the separator flag. */
static void init_separator(sap_object *sep)
{
    memset(sep, 0, sizeof(*sep));

    sep->kind  = SAP_OBJ_BOX;
    sep->flags = SAP_OBJ_FLAG_SEPARATOR;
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

    prev = NULL;
    link_child(&menu_maxview_box, &menu_maxview_info, prev);   prev = &menu_maxview_info;
    link_child(&menu_maxview_box, &menu_maxview_sep1, prev);

    /* Link the titles into the root. */
    prev = NULL;
    link_child(&menu_root, &menu_file_title, prev);     prev = &menu_file_title;
    link_child(&menu_root, &menu_options_title, prev);  prev = &menu_options_title;
    link_child(&menu_root, &menu_view_title, prev);     prev = &menu_view_title;
    link_child(&menu_root, &menu_help_title, prev);     prev = &menu_help_title;
    link_child(&menu_root, &menu_maxview_title, prev);
}

/* ----- The rest of MAXVIEW: desktop, settings, dialogs, command dispatch. */

static surface the_surface;
static sap_handle *the_sap;

/** The system font's line height, queried from the host at startup; text uses the default font (D269). */
int ui_line_h = 16;

static void present(sap_rect r) { surface_present(&the_surface, r); }

static view desktop;

static app_list programs;

/** A Help menu topic: the keys of one part of MAXVIEW, in two columns. */
static void key_help(const char *title, const char *intro, const char *const keys[][2], int count)
{
    enum { MAX = 14, WIDTH = 528 };

    /* The dialog as a tree of sap_object's: a root box, the intro, two columns of text, and an OK button. */
    static sap_object root, intro_obj, key_objs[2 * MAX], ok;
    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = title;
    root.w    = WIDTH;
    root.h    = 42 + count * 16 + 10;

    sap_object *prev = NULL;

    memset(&intro_obj, 0, sizeof(intro_obj));
    intro_obj.kind = SAP_OBJ_TEXT;
    intro_obj.x    = 16;
    intro_obj.y    = 10;
    intro_obj.h    = 16;
    intro_obj.text = intro;
    link_child(&root, &intro_obj, prev);
    prev = &intro_obj;

    for(int i = 0; i < count && i < MAX; i++)
    {
        memset(&key_objs[2 * i], 0, sizeof(key_objs[2 * i]));
        key_objs[2 * i].kind = SAP_OBJ_TEXT;
        key_objs[2 * i].x    = 16;
        key_objs[2 * i].y    = 42 + i * 16;
        key_objs[2 * i].h    = 16;
        key_objs[2 * i].text = keys[i][0];
        link_child(&root, &key_objs[2 * i], prev);
        prev = &key_objs[2 * i];

        memset(&key_objs[2 * i + 1], 0, sizeof(key_objs[2 * i + 1]));
        key_objs[2 * i + 1].kind = SAP_OBJ_TEXT;
        key_objs[2 * i + 1].x    = 208;
        key_objs[2 * i + 1].y    = 42 + i * 16;
        key_objs[2 * i + 1].h    = 16;
        key_objs[2 * i + 1].text = keys[i][1];
        link_child(&root, &key_objs[2 * i + 1], prev);
        prev = &key_objs[2 * i + 1];
    }

    memset(&ok, 0, sizeof(ok));
    ok.kind  = SAP_OBJ_BUTTON;
    ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    ok.text  = "&OK";
    ok.w     = 64;
    ok.h     = 20;
    ok.x     = (WIDTH - 64) / 2;
    ok.y     = root.h - 30;
    ok.value = 0;
    link_child(&root, &ok, prev);

    sap_dialog_run(the_sap, &root);
}

static void help_topic(int command)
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

#define TOPIC(t, i, a) key_help(t, i, a, (int)(sizeof(a) / sizeof(a[0])))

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
static void information(void)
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

    enum { WIDTH = 320, HEIGHT = 12 + 8 * 16 + 12 };

    /* The dialog as a tree of sap_object's (D344, D402): a root box, a text object a line, and an OK button.
     * The host reads the tree in this program's memory (D403) and runs the dialog (D404). */
    static sap_object root, text[8], ok;
    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "MAXVIEW";
    root.w    = WIDTH;
    root.h    = HEIGHT;

    sap_object *prev = NULL;
    for(int i = 0; i < 8; i++)
    {
        int w = 0;
        sap_draw_text_measure(the_sap, NULL, lines[i], strlen(lines[i]), &w, NULL);

        memset(&text[i], 0, sizeof(text[i]));
        text[i].kind = SAP_OBJ_TEXT;
        text[i].x    = (WIDTH - w) / 2;
        text[i].y    = 12 + i * 16;
        text[i].w    = w;
        text[i].h    = 16;
        text[i].text = lines[i];
        link_child(&root, &text[i], prev);
        prev = &text[i];
    }

    memset(&ok, 0, sizeof(ok));
    ok.kind  = SAP_OBJ_BUTTON;
    ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    ok.text  = "&OK";
    ok.w     = 64;
    ok.h     = 20;
    ok.x     = (WIDTH - 64) / 2;
    ok.y     = HEIGHT - 30;
    ok.value = 0;
    link_child(&root, &ok, prev);

    sap_dialog_run(the_sap, &root);
}

/** Runs @p command, or COMMAND.COM itself, in @p folder away from the graphics mode, and comes back to it.
 *  A .APP or .ACC file is a Sapphire program (D343): SAPPHIRE.EXE runs it. Anything else goes to COMMAND.COM. */
static void run(const char *folder, const char *command, bool wait)
{
    (void)wait;

    /* Extracts the program path from the command: the first token, quoted when it has spaces. */
    char program[1024];

    const char *p = command;

    while(*p == ' ') p++;

    if(*p == '"')
    {
        p++;

        const char *end = strchr(p, '"');
        size_t      len = end ? (size_t)(end - p) : strlen(p);

        if(len >= sizeof(program)) len = sizeof(program) - 1;

        memcpy(program, p, len);
        program[len] = 0;
    }
    else
    {
        const char *end = strchr(p, ' ');
        size_t      len = end ? (size_t)(end - p) : strlen(p);

        if(len >= sizeof(program)) len = sizeof(program) - 1;

        memcpy(program, p, len);
        program[len] = 0;
    }

    /* The full path: the program itself when it has a drive or is absolute, in @p folder otherwise. */
    char full[2048];

    if((program[0] && program[1] == ':') || program[0] == '\\')
        snprintf(full, sizeof(full), "%s", program);
    else
        snprintf(full, sizeof(full), "%s\\%s", folder, program);

    /* A Sapphire program (.APP/.ACC) is started by the host as its own coroutine, beside this one
     *  (D343); anything else goes to COMMAND.COM. Sapphire programs take no parameters yet, so the
     *  rest of the command line is left out. */
    const char *ext    = strrchr(full, '.');
    bool        sap    = ext && (!base_strcasecmp(ext, ".APP") || !base_strcasecmp(ext, ".ACC"));
    int64_t     result;

    if(sap)
        result = sap_exec(the_sap, full);
    else
    {
        char cmd[2048 + 8];

        snprintf(cmd, sizeof(cmd), "/C %s", command);
        result = dos64_exec("C:\\COMMAND.COM", cmd, NULL, 0);
    }

    if(result < 0)
    {
        char text[256];

        snprintf(text, sizeof(text), "MAXVIEW cannot run %.60s.\nError %d.", program, (int)result);
        sap_dialog_alert(the_sap, SAP_ICON_STOP, text, "&OK", 0);
    }

    /* A DOS program drew over the screen or changed the video mode, so the folders are read again. A
     *  Sapphire program draws its own windows, and the host repaints what it covered when it ends. */
    if(!sap) view_refresh_all(&desktop);
}

/** Gives the input the double click speed @p speed, 1 slow to 5 fast. */
static void set_double_click(int speed)
{
    static const unsigned speeds[] = {700, 550, 400, 300, 200};
    event_double_click(speeds[(speed < 1 ? 1 : speed > 5 ? 5 : speed) - 1]);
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

    settings s = {.prefs = desktop.prefs, .click_menus = u->click_menus, .apps = &programs};
    settings_read(text, length, &s);

    desktop.prefs  = s.prefs;
    u->click_menus = s.click_menus;
    set_double_click(s.prefs.double_click);

    if(s.have_windows) view_load_state(&desktop, s.windows);
}

static bool save_settings(ui *u)
{
    settings s = {.prefs = desktop.prefs, .click_menus = u->click_menus, .have_windows = true,
                  .apps = &programs};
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

    /* The dialog as a flat tree of sap_object's (D344, D402): a root box, frame objects for the groups, and the
     * controls as direct children. The host reads the tree in this program's memory (D403), runs the dialog, and
     * changes the objects' state as the user interacts; this program reads the state back after. */
    static sap_object root;
    static sap_object frame_safety, frame_system, frame_speed;
    static sap_object chk_deletes, chk_overwrites, chk_copies, chk_save_exit;
    static sap_object chk_sound, chk_click_menus;
    static sap_object rad_slow, rad_2, rad_3, rad_4, rad_fast;
    static sap_object btn_cancel, btn_ok;

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Set Preferences";
    root.w    = 456;
    root.h    = 190;

    sap_object *prev = NULL;

    /* Safety group. */
    memset(&frame_safety, 0, sizeof(frame_safety));
    frame_safety.kind = SAP_OBJ_FRAME;
    frame_safety.x = 8; frame_safety.y = 6; frame_safety.w = 440; frame_safety.h = 66;
    frame_safety.text = "Safety";
    link_child(&root, &frame_safety, prev); prev = &frame_safety;

    memset(&chk_deletes, 0, sizeof(chk_deletes));
    chk_deletes.kind = SAP_OBJ_CHECK;
    chk_deletes.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_deletes.x = 24; chk_deletes.y = 26; chk_deletes.w = 180; chk_deletes.h = 16;
    chk_deletes.text = "Confirm &deletes";
    if(p.confirm_deletes) chk_deletes.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_deletes, prev); prev = &chk_deletes;

    memset(&chk_overwrites, 0, sizeof(chk_overwrites));
    chk_overwrites.kind = SAP_OBJ_CHECK;
    chk_overwrites.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_overwrites.x = 208; chk_overwrites.y = 26; chk_overwrites.w = 200; chk_overwrites.h = 16;
    chk_overwrites.text = "Confirm &overwrites";
    if(p.confirm_overwrites) chk_overwrites.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_overwrites, prev); prev = &chk_overwrites;

    memset(&chk_copies, 0, sizeof(chk_copies));
    chk_copies.kind = SAP_OBJ_CHECK;
    chk_copies.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_copies.x = 24; chk_copies.y = 48; chk_copies.w = 180; chk_copies.h = 16;
    chk_copies.text = "Confirm &copies";
    if(p.confirm_copies) chk_copies.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_copies, prev); prev = &chk_copies;

    memset(&chk_save_exit, 0, sizeof(chk_save_exit));
    chk_save_exit.kind = SAP_OBJ_CHECK;
    chk_save_exit.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_save_exit.x = 208; chk_save_exit.y = 48; chk_save_exit.w = 220; chk_save_exit.h = 16;
    chk_save_exit.text = "Save configuration on e&xit";
    if(p.save_on_exit) chk_save_exit.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_save_exit, prev); prev = &chk_save_exit;

    /* System group. */
    memset(&frame_system, 0, sizeof(frame_system));
    frame_system.kind = SAP_OBJ_FRAME;
    frame_system.x = 8; frame_system.y = 80; frame_system.w = 440; frame_system.h = 104;
    frame_system.text = "System";
    link_child(&root, &frame_system, prev); prev = &frame_system;

    memset(&chk_sound, 0, sizeof(chk_sound));
    chk_sound.kind = SAP_OBJ_CHECK;
    chk_sound.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_sound.x = 24; chk_sound.y = 100; chk_sound.w = 180; chk_sound.h = 16;
    chk_sound.text = "Sound &effects";
    if(p.sound) chk_sound.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_sound, prev); prev = &chk_sound;

    memset(&chk_click_menus, 0, sizeof(chk_click_menus));
    chk_click_menus.kind = SAP_OBJ_CHECK;
    chk_click_menus.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_click_menus.x = 208; chk_click_menus.y = 100; chk_click_menus.w = 220; chk_click_menus.h = 16;
    chk_click_menus.text = "Click to drop down &menus";
    if(u->click_menus) chk_click_menus.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_click_menus, prev); prev = &chk_click_menus;

    /* Double-click speed group. */
    memset(&frame_speed, 0, sizeof(frame_speed));
    frame_speed.kind = SAP_OBJ_FRAME;
    frame_speed.x = 24; frame_speed.y = 124; frame_speed.w = 408; frame_speed.h = 48;
    frame_speed.text = "Double Click Speed:";
    link_child(&root, &frame_speed, prev); prev = &frame_speed;

    static struct { sap_object *obj; const char *label; int x, w; int speed; } radios[] = {
        {&rad_slow, "S&low", 40,  64, 1},
        {&rad_2,    "&2",    112, 40, 2},
        {&rad_3,    "&3",    184, 40, 3},
        {&rad_4,    "&4",    256, 40, 4},
        {&rad_fast, "F&ast", 328, 64, 5},
    };

    for(int i = 0; i < 5; i++)
    {
        memset(radios[i].obj, 0, sizeof(*radios[i].obj));
        radios[i].obj->kind  = SAP_OBJ_RADIO;
        radios[i].obj->flags = SAP_OBJ_FLAG_SELECTABLE;
        if(i == 0) radios[i].obj->flags |= SAP_OBJ_FLAG_RADIO_GROUP;
        radios[i].obj->x = radios[i].x; radios[i].obj->y = 146;
        radios[i].obj->w = radios[i].w; radios[i].obj->h = 16;
        radios[i].obj->text = radios[i].label;
        if(p.double_click == radios[i].speed) radios[i].obj->state |= SAP_OBJ_STATE_CHECKED;
        link_child(&root, radios[i].obj, prev); prev = radios[i].obj;
    }

    /* Buttons. */
    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w     = 80; btn_cancel.h = 20;
    btn_cancel.x     = 456 - 80 - 80 - 16; btn_cancel.y = 190 - 30;
    btn_cancel.value = 0;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_ok, 0, sizeof(btn_ok));
    btn_ok.kind  = SAP_OBJ_BUTTON;
    btn_ok.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_ok.text  = "&OK";
    btn_ok.w     = 80; btn_ok.h = 20;
    btn_ok.x     = 456 - 80 - 8; btn_ok.y = 190 - 30;
    btn_ok.value = 1;
    link_child(&root, &btn_ok, prev);

    if(sap_dialog_run(the_sap, &root) != 1) return;

    v->prefs.confirm_deletes    = (chk_deletes.state & SAP_OBJ_STATE_CHECKED) != 0;
    v->prefs.confirm_overwrites = (chk_overwrites.state & SAP_OBJ_STATE_CHECKED) != 0;
    v->prefs.confirm_copies     = (chk_copies.state & SAP_OBJ_STATE_CHECKED) != 0;
    v->prefs.save_on_exit       = (chk_save_exit.state & SAP_OBJ_STATE_CHECKED) != 0;
    v->prefs.sound              = (chk_sound.state & SAP_OBJ_STATE_CHECKED) != 0;
    u->click_menus              = (chk_click_menus.state & SAP_OBJ_STATE_CHECKED) != 0;

    if(rad_slow.state & SAP_OBJ_STATE_CHECKED) v->prefs.double_click = 1;
    else if(rad_2.state & SAP_OBJ_STATE_CHECKED) v->prefs.double_click = 2;
    else if(rad_3.state & SAP_OBJ_STATE_CHECKED) v->prefs.double_click = 3;
    else if(rad_4.state & SAP_OBJ_STATE_CHECKED) v->prefs.double_click = 4;
    else if(rad_fast.state & SAP_OBJ_STATE_CHECKED) v->prefs.double_click = 5;

    set_double_click(v->prefs.double_click);
}

/** Dispatches a menu command (D404: arrives as SAP_EVENT_MENU's e.command). */
static bool dispatch_command(ui *u, int command)
{
    switch(command)
    {
        case CMD_EXIT:
            if(desktop.prefs.save_on_exit && !save_settings(u))
                return sap_dialog_alert(the_sap, SAP_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.",
                                "&Cancel|E&xit", 1) != 0;
            return false;

        case CMD_SAVE:
            if(!save_settings(u))
                sap_dialog_alert(the_sap, SAP_ICON_STOP, "MAXVIEW cannot save its preferences\nin MAXVIEW.INI.", "&OK", 0);
            break;

        case CMD_PREFERENCES:  preferences(&desktop); break;
        case CMD_CONFIGURE:    configure_application(&desktop); break;

        case CMD_SCHEMES:
            if(schemes_dialog(the_sap))
            {
                /* The system theme changed under us: MAXVIEW draws with it now. */
                u->theme = ui_theme_from_system(sap_theme_get(the_sap));
                view_draw(&desktop);
            }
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

        case CMD_INFORMATION:  information(); break;

        case CMD_HELP_MENUS: case CMD_HELP_DIALOGS:
        case CMD_HELP_WINDOWS: case CMD_HELP_TREES:
            help_topic(command);
            break;

        case 0: break;
        default:
            sap_dialog_alert(the_sap, SAP_ICON_NOTE, "This command is not there yet.", "&OK", 0);
            break;
    }

    return true;
}

/** MAXVIEW's main loop, called from app_entry.c's app_main() with the Sapphire connection (D404). */
int maxview_main(sap_handle *h)
{
    the_sap = h;

    /* The system font's line height; all text uses the default font, never an uploaded one (D269). */
    sap_draw_text_measure(h, NULL, "", 0, NULL, &ui_line_h);

    if(!surface_open(&the_surface, h, SCREEN_WIDTH, SCREEN_HEIGHT))
        return 1;

    event_init();

    ui u = {&the_surface, ui_theme_from_system(sap_theme_get(h)), false, present};

    apps_defaults(&programs);
    view_init(&desktop, &u);
    pw_init(&u);
    desktop.apps = &programs;
    find_settings("C:\\DOS64\\SAPPHIRE\\MAXVIEW.APP");
    load_settings(&u);
    desktop.run = run;

    /* The host's windows for the desktop's two, with the saved state loaded (D253). */
    view_windows_open(&desktop);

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

        switch(e.kind)
        {
            case SAP_EVENT_MENU:
                running = dispatch_command(&u, e.command);
                break;

            case SAP_EVENT_KEY:
            case SAP_EVENT_MOUSE:
            {
                /* Keys and mouse not consumed by the host's menu tracking and window manager go to the
                 * desktop, translated with the same button tracking the modal loops use (D404). */
                event ev;
                event_translate(&e, &ev);

                if(ev.kind != EVENT_NONE) view_event(&desktop, &ev);
                break;
            }

            case SAP_EVENT_MOVED:
            case SAP_EVENT_SIZED:
            case SAP_EVENT_TOPPED:
            case SAP_EVENT_CLOSED:
            case SAP_EVENT_SCROLLED:
                /* The host's window manager moved, sized, topped, closed or scrolled one of the desktop's
                 * windows (D253). */
                view_window_event(&desktop, &e);
                break;

            case SAP_EVENT_REDRAW:
                /* The host asks for a redraw when something drew over the screen: an accessory ran and
                 * ended (D402). */
                view_draw(&desktop);
                break;

            default:
                break;
        }
    }

    surface_close(&the_surface);
    return 0;
}
