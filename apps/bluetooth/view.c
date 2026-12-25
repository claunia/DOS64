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
 * @file view.c
 * @brief BLUETOOTH's full-screen view, on lib/tui as MIXER's (D388).
 *
 * Three tabs: Devices, those the controller heard, the strongest first, updated twice a second while a scan runs, with
 * their names, kinds, signals, addresses and whether they are paired or connected; Paired, the devices paired with
 * it, whether each is connected and encrypted, and its battery's level; and Controllers, each controller with its name,
 * address, version, kinds, state and maker, the one the other tabs show marked. S scans, Enter pairs the device
 * highlighted in Devices (connects it in Paired, shows the controller in Controllers), C connects, D disconnects, F
 * forgets, O turns the controller on or off. A pairing runs in a window that follows its states: the number to compare,
 * answered with Yes or No; the passkey to type on the device, with a star for each digit it tells; the passkey the
 * device shows, typed in a field. The key bar's keys take a click too. With no controller, the view says so, and shows
 * one as soon as it is plugged in.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <nls/codepage.h>
#include <tui/dos64.h>

#include "view.h"
#include "words.h"

#define CONTROLLERS 8    ///< Controllers shown at most.
#define REFRESH_MS  500  ///< How often the lists are read again.
#define CONNECT_MS  30000
#define NAME_BYTES  (DOS64_BLUETOOTH_NAME_MAX + 1)

enum
{
    TAB_DEVICES,
    TAB_PAIRED,
    TAB_CONTROLLERS,
    TABS
};

static const char *const tab_labels[TABS] = {"&Devices", "&Paired", "&Controllers"};

/** A key of the key bar: what it shows, and the key a click on it stands for. */
typedef struct
{
    const char *text;
    uint16_t    key;
} bar_key;

static const bar_key devices_bar[] = {
    {     "F1=Help", TUI_KEY_F1},
    {      "S=Scan",        'S'},
    {  "Enter=Pair",       '\r'},
    {   "V=Visible",        'V'},
    {"D=Disconnect",        'D'},
    {    "F=Forget",        'F'},
    {    "Esc=Exit",         27}
};
static const bar_key paired_bar[] = {
    {      "F1=Help", TUI_KEY_F1},
    {"Enter=Connect",       '\r'},
    { "D=Disconnect",        'D'},
    {     "F=Forget",        'F'},
    {       "S=Scan",        'S'},
    {    "V=Visible",        'V'},
    {     "Esc=Exit",         27}
};
static const bar_key controllers_bar[] = {
    {   "F1=Help", TUI_KEY_F1},
    {"Enter=Show",       '\r'},
    {  "O=On/Off",        'O'},
    {    "S=Scan",        'S'},
    { "V=Visible",        'V'},
    {  "Esc=Exit",         27}
};

static const tui_column device_columns[] = {
    {   "Name",  0, false},
    {   "Kind",  8, false},
    { "Signal",  8,  true},
    {"Address", 17, false},
    {  "State",  9, false}
};
static const tui_column paired_columns[] = {
    {   "Name",  0, false},
    {   "Kind",  8, false},
    {  "State", 20, false},
    {"Battery",  7,  true},
    {"Address", 17, false}
};
static const tui_column controller_columns[] = {
    {       "",  2,  true},
    {   "Name",  5, false},
    {"Address", 17, false},
    {"Version",  7, false},
    {  "Kinds", 10, false},
    {  "State",  8, false},
    {"Made by",  0, false}
};

static struct
{
    tui_screen screen;
    int        tab;

    dos64_bluetooth_controller controllers[CONTROLLERS];
    unsigned                   controller_count;
    unsigned                   controller;  ///< The one Devices and Paired show, from 0.

    dos64_bluetooth_device devices[BT_LIST_MAX];
    unsigned               total;
    unsigned               items[BT_LIST_MAX];  ///< Devices or Paired: the devices of the tab, in devices[].
    unsigned               count;

    tui_table table;
    int       selected[TABS];  ///< Each tab's row selected.
    uint8_t   address[6];      ///< The device selected in Devices or Paired, which a refresh keeps selected.
    bool      has_address;

    bool    scanning;
    int64_t scan_started;  ///< dos64_ticks() when S started the scan, 0 for one not started here.
    int64_t refreshed;

    int64_t                 visible_left;        ///< Seconds the controller V made visible stays so; 0 when not.
    unsigned                visible_controller;  ///< The controller V made visible.
    dos64_bluetooth_pairing before;  ///< The pairing as it was, kept until the next starts: one apart from it is new.

    const nls_codepage *codepage;
} v;

/// The lists.

static const tui_theme *theme(void) { return v.screen.theme; }

static const dos64_bluetooth_controller *controller(void)
{ return v.controller < v.controller_count ? &v.controllers[v.controller] : NULL; }

static const bar_key *bar_of(int tab, unsigned *count)
{
    if(tab == TAB_DEVICES)
    {
        *count = sizeof(devices_bar) / sizeof(devices_bar[0]);
        return devices_bar;
    }

    if(tab == TAB_PAIRED)
    {
        *count = sizeof(paired_bar) / sizeof(paired_bar[0]);
        return paired_bar;
    }

    *count = sizeof(controllers_bar) / sizeof(controllers_bar[0]);
    return controllers_bar;
}

/** The device under the selection of Devices or Paired, or NULL. */
static const dos64_bluetooth_device *selected_device(void)
{
    if(v.tab == TAB_CONTROLLERS || v.table.selected < 0 || v.table.selected >= (int)v.count) return NULL;

    return &v.devices[v.items[v.table.selected]];
}

/** Keeps the address of the device selected, so that the selection follows it as the list changes its order. */
static void remember_selection(void)
{
    const dos64_bluetooth_device *d = selected_device();

    v.has_address = d != NULL;

    if(d) memcpy(v.address, d->address, 6);
}

/** Reads the controllers and the chosen one's devices again, and the tab's rows. */
static void refresh(void)
{
    v.controller_count = 0;

    while(v.controller_count < CONTROLLERS)
    {
        dos64_bluetooth_controller *c = &v.controllers[v.controller_count];

        memset(c, 0, sizeof(*c));
        c->size = sizeof(*c);

        if(dos64_bluetooth_controller_info(v.controller_count, c) < 0) break;

        v.controller_count++;
    }

    if(v.controller >= v.controller_count) v.controller = 0;

    int64_t total = v.controller_count ? dos64_bluetooth_devices(v.controller, v.devices, BT_LIST_MAX) : 0;

    v.total    = total < 0 ? 0 : total > BT_LIST_MAX ? BT_LIST_MAX : (unsigned)total;
    v.scanning = v.controller_count && dos64_bluetooth_scanning(v.controller) > 0;

    if(!v.scanning) v.scan_started = 0;

    if(v.tab == TAB_CONTROLLERS)
    {
        v.table.rows = v.controller_count;
        v.count      = 0;
    }
    else
    {
        v.count      = bt_pick(v.devices, v.total, v.tab == TAB_DEVICES ? BT_HEARD : BT_PAIRED, v.items);
        v.table.rows = v.count;

        int row = v.has_address ? bt_find(v.devices, v.items, v.count, v.address) : -1;

        if(row >= 0) v.table.selected = row;
    }

    if(v.table.selected >= (int)v.table.rows) v.table.selected = v.table.rows ? (int)v.table.rows - 1 : 0;

    if(v.table.selected < 0) v.table.selected = 0;

    if(v.tab != TAB_CONTROLLERS) remember_selection();

    // A program that answers the pairings devices start asks how long it stays visible at least every two seconds.
    if(v.visible_left > 0)
    {
        int64_t left = dos64_bluetooth_visible_time(v.visible_controller);

        v.visible_left = left > 0 ? left : 0;
    }

    v.refreshed = dos64_ticks();
}

/** A device's name in the screen's code page: what the code page lacks becomes '?'. */
static void screen_name(const char *utf8, char *out, size_t size)
{
    size_t length = strlen(utf8), n = 0;

    for(size_t i = 0; i < length && n + 1 < size;)
    {
        uint32_t character;
        size_t   used = nls_utf8_decode(utf8 + i, length - i, &character);
        uint8_t  byte = '?';

        if(!used)
            used = 1;
        else if(character < 0x80)
            byte = (uint8_t)character;
        else if(v.codepage && !nls_unicode_to_byte(v.codepage, character, &byte))
            byte = '?';

        out[n++] = (char)(byte < 0x20 ? '?' : byte);
        i += used;
    }

    out[n] = '\0';
}

static const char *device_cell(void *context, unsigned row, unsigned column)
{
    static char                   text[NAME_BYTES * 2];
    const dos64_bluetooth_device *d = &v.devices[v.items[row]];

    (void)context;

    switch(column)
    {
        case 0:
            if(!d->name[0]) return "-";

            screen_name(d->name, text, sizeof(text));
            return text;
        case 1:
            return bt_kind_name(d->kind);
        case 2:
            if(v.tab == TAB_PAIRED) return bt_connection_name(d->flags);

            bt_signal_text(d->signal, text, sizeof(text));
            return text;
        case 3:
            if(v.tab == TAB_PAIRED)
            {
                bt_battery_text(d, text, sizeof(text));
                return text;
            }

            bt_address_text(d->address, text);
            return text;
        default:
            if(v.tab == TAB_PAIRED)
            {
                bt_address_text(d->address, text);
                return text;
            }

            return d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED ? "Connected"
                   : d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED  ? "Paired"
                                                               : "";
    }
}

static const char *controller_cell(void *context, unsigned row, unsigned column)
{
    static char                       text[48];
    const dos64_bluetooth_controller *c = &v.controllers[row];

    (void)context;

    switch(column)
    {
        case 0:
            snprintf(text, sizeof(text), "%s%u", row == v.controller && v.controller_count > 1 ? "*" : "", row + 1);
            return text;
        case 1:
            return c->name;
        case 2:
            bt_address_text(c->address, text);
            return text;
        case 3:
            return c->state == DOS64_BLUETOOTH_ON || c->state == DOS64_BLUETOOTH_OFF ? bt_version_name(c->hci_version)
                                                                                     : "-";
        case 4:
            snprintf(text, sizeof(text), "%s%s%s", c->flags & DOS64_BLUETOOTH_BREDR ? "BR/EDR" : "",
                     (c->flags & DOS64_BLUETOOTH_BREDR) && (c->flags & DOS64_BLUETOOTH_LE) ? ", " : "",
                     c->flags & DOS64_BLUETOOTH_LE ? "LE" : "");
            return text;
        case 5:
            return bt_state_name(c->state);
        default:
        {
            // The maker alone, which fits the column; its USB IDs are under the list.
            const char *made = bt_manufacturer_name(c->manufacturer);

            if(made) return made;

            snprintf(text, sizeof(text), "#%u", c->manufacturer);
            return text;
        }
    }
}

/** Sets the table up for the tab shown. */
static void show_tab(int tab)
{
    v.selected[v.tab] = v.table.selected;
    v.tab             = tab;
    v.has_address     = false;

    if(tab == TAB_CONTROLLERS)
        v.table = (tui_table){.columns      = controller_columns,
                              .column_count = sizeof(controller_columns) / sizeof(controller_columns[0]),
                              .cell         = controller_cell,
                              .headings     = true,
                              .selected     = (int)v.controller};
    else
        v.table = (tui_table){.columns      = tab == TAB_DEVICES ? device_columns : paired_columns,
                              .column_count = tab == TAB_DEVICES ? sizeof(device_columns) / sizeof(device_columns[0])
                                                                 : sizeof(paired_columns) / sizeof(paired_columns[0]),
                              .cell         = device_cell,
                              .headings     = true,
                              .selected     = v.selected[tab]};

    v.table.drawn = -1;
    refresh();
}

/// Drawing.

/** The panel the tabs draw in, inside its frame. */
static tui_rect panel(void) { return (tui_rect){2, 1, (int)v.screen.rows - 4, (int)v.screen.columns - 4}; }

static tui_rect table_rect(void)
{
    tui_rect p = panel();

    return (tui_rect){p.row + 3, p.column + 2, p.rows - 7, p.columns - 4};
}

static void draw_tabs(void)
{
    const tui_theme *t      = theme();
    int              column = 2;

    tui_fill(&v.screen, (tui_rect){0, 0, 1, (int)v.screen.columns}, ' ', t->menu_bar);

    for(int i = 0; i < TABS; i++)
    {
        bool selected = i == v.tab;
        int  width    = tui_label_width(tab_labels[i]) + 2;

        tui_fill(&v.screen, (tui_rect){0, column, 1, width}, ' ', selected ? t->menu_selected : t->menu_bar);
        tui_label(&v.screen, 0, column + 1, tab_labels[i], selected ? t->menu_selected : t->menu_bar,
                  selected ? t->menu_selected_hotkey : t->menu_hotkey);
        column += width + 1;
    }

    tui_text(&v.screen, 0, (int)v.screen.columns - 17, 16, "DOS64 Bluetooth", t->menu_bar, false);
}

/** A tab's column on the tab bar, for the mouse: the tab there, or -1. */
static int tab_at(int column)
{
    int at = 2;

    for(int i = 0; i < TABS; i++)
    {
        int width = tui_label_width(tab_labels[i]) + 2;

        if(column >= at && column < at + width) return i;

        at += width + 1;
    }

    return -1;
}

/** The line over the list: the controller shown and what it does. */
static void draw_heading(void)
{
    const dos64_bluetooth_controller *c = controller();
    tui_rect                          p = panel();
    char                              text[128], address[BT_ADDRESS_TEXT];

    if(!c)
        snprintf(text, sizeof(text), "No Bluetooth controller");
    else
    {
        int used;

        bt_address_text(c->address, address);
        used = snprintf(text, sizeof(text), "Controller %u, %s, %s: %s", v.controller + 1, c->name, address,
                        bt_state_name(c->state));

        if(v.scanning && v.scan_started)
            snprintf(text + used, sizeof(text) - (size_t)used, ", scanning (%u s)",
                     (unsigned)((dos64_ticks() - v.scan_started) / 1000));
        else if(v.scanning)
            used += snprintf(text + used, sizeof(text) - (size_t)used, ", scanning");

        if(v.visible_left > 0 && v.visible_controller == v.controller)
            snprintf(text + used, sizeof(text) - (size_t)used, ", visible (%u s)", (unsigned)v.visible_left);
        else if(v.visible_left > 0)
            snprintf(text + used, sizeof(text) - (size_t)used, "; controller %u visible (%u s)",
                     v.visible_controller + 1, (unsigned)v.visible_left);
    }

    tui_text(&v.screen, p.row + 1, p.column + 2, p.columns - 4, text, theme()->dialog, true);
}

/** The line under the list: the selected device's details, or what to do. */
static void draw_footing(void)
{
    const dos64_bluetooth_controller *c = controller();
    const dos64_bluetooth_device     *d = selected_device();
    tui_rect                          p = panel();
    char                              text[160], name[NAME_BYTES * 2];
    const char                       *hint;

    if(!c)
        hint = "Plug in a USB Bluetooth dongle; some need BTINTEL.SYS or BTRTL.SYS.";
    else if(c->state == DOS64_BLUETOOTH_OFF)
        hint = "The controller is off: O turns it on.";
    else if(c->state == DOS64_BLUETOOTH_STARTING)
        hint = "The controller is starting: some wait for BTINTEL.SYS or BTRTL.SYS.";
    else if(v.visible_left > 0)
        hint = "Visible: pair with this computer from the other device now. V stops it.";
    else if(v.tab == TAB_CONTROLLERS)
        hint = v.controller_count > 1 ? "Enter shows the highlighted controller's devices; * marks the one shown."
                                      : "O turns the controller on or off.";
    else if(v.tab == TAB_DEVICES && !v.count)
        hint = v.scanning ? "Looking for the devices around: they show up as they are heard."
                          : "S finds the devices around; put the one to pair in pairing mode first.";
    else if(v.tab == TAB_PAIRED && !v.count)
        hint = "No device is paired: find it in Devices and press Enter to pair it.";
    else
        hint = NULL;

    if(d && !hint)
    {
        screen_name(d->name[0] ? d->name : "-", name, sizeof(name));
        char battery[48] = "";

        // The battery's level, which a device that went told before it went.
        if(d->flags & DOS64_BLUETOOTH_DEVICE_BATTERY)
            snprintf(battery, sizeof(battery), "; battery at %u%%%s", d->battery,
                     d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED ? "" : " when last connected");

        snprintf(text, sizeof(text), "%s; %s%s%s%s", bt_type_name(d->flags),
                 d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED ? "paired, " : "",
                 d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED || d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED
                     ? bt_connection_name(d->flags)
                     : "not paired",
                 battery, d->flags & DOS64_BLUETOOTH_DEVICE_HEARD && d->age >= 60 ? "; not heard for a minute" : "");
        tui_text(&v.screen, p.row + p.rows - 3, p.column + 2, p.columns - 4, name, theme()->dialog, true);
        tui_text(&v.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4, text, theme()->dialog, true);
        return;
    }

    // The highlighted controller's maker and USB IDs, which its column has no room for.
    if(v.tab == TAB_CONTROLLERS && v.table.selected >= 0 && (unsigned)v.table.selected < v.controller_count)
    {
        const dos64_bluetooth_controller *h    = &v.controllers[v.table.selected];
        const char                       *made = bt_manufacturer_name(h->manufacturer);

        if(made)
            snprintf(text, sizeof(text), "Made by %s; USB %04X:%04X", made, h->vendor, h->product);
        else
            snprintf(text, sizeof(text), "Made by maker #%u; USB %04X:%04X", h->manufacturer, h->vendor, h->product);

        tui_text(&v.screen, p.row + p.rows - 3, p.column + 2, p.columns - 4, text, theme()->dialog, true);
    }

    tui_text(&v.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4, hint ? hint : "", theme()->dialog, true);
}

static void draw(void)
{
    const tui_theme *t = theme();
    tui_rect         p = panel();
    unsigned         keys;
    const bar_key   *bar = bar_of(v.tab, &keys);
    char             status[160];
    size_t           used = 0;

    draw_tabs();
    tui_fill(&v.screen, (tui_rect){1, 0, (int)v.screen.rows - 2, (int)v.screen.columns}, ' ', t->desktop);
    tui_fill(&v.screen, p, ' ', t->dialog);
    tui_frame(&v.screen, p, t->dialog, false, tab_labels[v.tab] + 1, t->dialog_title);
    tui_shadow(&v.screen, p);
    draw_heading();
    tui_table_draw(&v.screen, table_rect(), &v.table, true);
    draw_footing();

    for(unsigned i = 0; i < keys; i++)
        used += (size_t)snprintf(status + used, sizeof(status) - used, "%s%s", i ? "  " : "", bar[i].text);

    tui_cursor(&v.screen, 0, 0, false);
    tui_status(&v.screen, status);
    tui_flush(&v.screen);
}

/// Windows that follow what goes on: pairing, connecting, turning on.

/** A window of lines and buttons that the caller redraws as things change, and whose events it reads. */
typedef struct
{
    tui_dialog  dialog;
    tui_control controls[8];
    uint16_t   *saved;
    int         buttons;  ///< The first button's control.
} live_window;

#define LIVE_COLUMNS 64
#define LIVE_ROWS    10
#define BUTTON_WIDTH 10

static void live_open(live_window *w, const char *title)
{
    memset(w, 0, sizeof(*w));
    w->dialog = (tui_dialog){.title    = title,
                             .row      = ((int)v.screen.rows - LIVE_ROWS) / 2,
                             .column   = ((int)v.screen.columns - LIVE_COLUMNS) / 2,
                             .rows     = LIVE_ROWS,
                             .columns  = LIVE_COLUMNS,
                             .controls = w->controls};
    w->saved  = tui_dialog_show(&v.screen, &w->dialog);
}

/** Sets the window's lines, up to four, and its buttons, labels separated by '|'; the first has the focus. */
static void live_set(live_window *w, const char *const lines[4], const char *buttons)
{
    static char labels[64];
    unsigned    n = 0;

    for(int i = 0; i < 4; i++)
        w->controls[n++] = (tui_control){
            .kind = TUI_LABEL, .row = 1 + i, .column = 2, .width = LIVE_COLUMNS - 6, .label = lines[i] ? lines[i] : ""};

    snprintf(labels, sizeof(labels), "%s", buttons);
    w->buttons = (int)n;

    unsigned count = labels[0] ? 1 : 0;

    for(const char *p = labels; *p; p++) count += *p == '|';

    int   column = (LIVE_COLUMNS - 2 - (int)count * (BUTTON_WIDTH + 2) + 2) / 2;
    char *label  = labels;

    for(unsigned i = 0; i < count; i++)
    {
        char *bar = strchr(label, '|');

        if(bar) *bar = '\0';

        w->controls[n++] = (tui_control){.kind   = TUI_BUTTON,
                                         .row    = LIVE_ROWS - 3,
                                         .column = column + (int)i * (BUTTON_WIDTH + 2),
                                         .width  = BUTTON_WIDTH,
                                         .label  = label,
                                         .id     = (int)i};
        label            = bar ? bar + 1 : label + strlen(label);
    }

    if(w->dialog.focus < w->buttons || w->dialog.focus >= (int)n) w->dialog.focus = count ? w->buttons : 0;

    w->dialog.count = n;
    tui_dialog_draw(&v.screen, &w->dialog);
    tui_flush(&v.screen);
}

static void live_close(live_window *w)
{
    tui_dialog_hide(&v.screen, &w->dialog, w->saved);
    tui_flush(&v.screen);
}

/** The window's next event, without waiting: the button pressed, -2 for Esc, -1 for none or another key in @p key. */
static int live_event(live_window *w, uint16_t *key)
{
    tui_event e;
    int       buttons = (int)w->dialog.count - w->buttons;

    *key = 0;

    if(!tui_event_next(&v.screen, &e, false)) return -1;

    if(e.kind == TUI_EVENT_MOUSE)
    {
        if(!(e.released & TUI_MOUSE_LEFT)) return -1;

        for(int i = 0; i < buttons; i++)
        {
            const tui_control *c   = &w->controls[w->buttons + i];
            int                row = w->dialog.row + 1 + c->row, column = w->dialog.column + 1 + c->column;

            if(e.row == row && e.column >= column && e.column < column + BUTTON_WIDTH) return i;
        }

        return -1;
    }

    if(e.kind != TUI_EVENT_KEY || buttons <= 0) return -1;

    switch(e.key)
    {
        case 27:
            return -2;
        case '\r':
        case ' ':
            return w->dialog.focus - w->buttons;
        case '\t':
        case TUI_KEY_RIGHT:
        case TUI_KEY_BACKTAB:
        case TUI_KEY_LEFT:
        {
            int way = e.key == '\t' || e.key == TUI_KEY_RIGHT ? 1 : buttons - 1;

            w->dialog.focus = w->buttons + (w->dialog.focus - w->buttons + way) % buttons;
            tui_dialog_draw(&v.screen, &w->dialog);
            tui_flush(&v.screen);
            return -1;
        }
        default:
            *key = e.key < 0x100 && e.key >= 'a' && e.key <= 'z' ? (uint16_t)(e.key - 32) : e.key;
            return -1;
    }
}

/** Asks for the passkey a device shows: false when given up. */
static bool ask_passkey(uint32_t *passkey)
{
    char        typed[8]   = "";
    tui_control controls[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "Type the passkey the device shows:"},
        {.kind = TUI_FIELD, .row = 3, .column = 2, .width = 10, .text = typed, .size = 7},
        {.kind = TUI_BUTTON, .row = 5, .column = 8, .width = 10, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 5, .column = 22, .width = 10, .label = "Cancel", .id = 0, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = "Pair",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 8,
                         .columns  = 44,
                         .controls = controls,
                         .count    = sizeof(controls) / sizeof(controls[0]),
                         .focus    = 1};

    for(;;)
    {
        if(tui_dialog_run(&v.screen, &dialog) != 1) return false;

        char *end;
        long  n = strtol(typed, &end, 10);

        if(typed[0] && !*end && n >= 0 && n <= 999999)
        {
            *passkey = (uint32_t)n;
            return true;
        }

        tui_message(&v.screen, "Pair", "The passkey is six digits.", "OK", true);
    }
}

/** Shows a failed call's reason. */
static void call_failed(const char *title, int64_t r)
{
    const char *text = r == -DOS64_E_NOT_READY       ? "The Bluetooth controller is off: O turns it on."
                       : r == -DOS64_E_WOULD_BLOCK   ? "The controller is connecting another device: try again."
                       : r == -DOS64_E_NO_MORE_FILES ? "The Bluetooth controller went away."
                                                     : "The Bluetooth controller does not answer.";

    tui_message(&v.screen, title, text, "OK", true);
}

/**
 * Follows the pairing on controller @p index in a window titled @p title, about device @p who, asking what it needs,
 * until it ends and the user has seen how: its last state in @p last.
 */
static void follow_pairing(unsigned index, const char *title, const char *who, dos64_bluetooth_pairing *last)
{
    live_window w;
    int         shown = -1, keys = -1;
    bool        answered = false;  ///< The passkey was asked for, in the state that asks for it now.
    char        line2[96], line3[96];

    live_open(&w, title);

    for(;;)
    {
        dos64_bluetooth_pairing p = {.size = sizeof(p)};
        uint16_t                key;

        // A pairing a device starts goes on only while a user is seen to be there.
        if(v.visible_left > 0) dos64_bluetooth_visible_time(v.visible_controller);

        if(dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) < 0)
        {
            live_close(&w);
            tui_message(&v.screen, title, "The Bluetooth controller went away.", "OK", true);
            last->state = DOS64_BLUETOOTH_PAIRING_FAILED;
            return;
        }

        *last = p;

        bool ended = p.state == DOS64_BLUETOOTH_PAIRING_DONE || p.state == DOS64_BLUETOOTH_PAIRING_FAILED;

        if(p.state != DOS64_BLUETOOTH_PAIRING_ENTER) answered = false;

        if(p.state != shown || (p.state == DOS64_BLUETOOTH_PAIRING_DISPLAY && p.keys != keys))
        {
            const char *lines[4] = {who, NULL, NULL, NULL};
            const char *buttons  = "Cancel";

            shown = p.state;
            keys  = p.keys;

            switch(p.state)
            {
                case DOS64_BLUETOOTH_PAIRING_COMPARE:
                    snprintf(line2, sizeof(line2), "Does the device show %06lu?", (unsigned long)p.value);
                    lines[2] = line2;
                    lines[3] = "If it does, accept on the device too.";
                    buttons  = "&Yes|&No";
                    break;
                case DOS64_BLUETOOTH_PAIRING_DISPLAY:
                    snprintf(line2, sizeof(line2), "On the device's keyboard, type %06lu, then Enter.",
                             (unsigned long)p.value);
                    snprintf(line3, sizeof(line3), "%.*s", p.keys > 6 ? 6 : p.keys, "******");
                    lines[2] = line2;
                    lines[3] = line3;
                    break;
                case DOS64_BLUETOOTH_PAIRING_ENTER:
                    lines[2] = "The device shows a passkey.";
                    break;
                case DOS64_BLUETOOTH_PAIRING_DONE:
                    snprintf(line3, sizeof(line3), "(%s%s)",
                             p.flags & DOS64_BLUETOOTH_PAIRED_AUTHENTICATED ? "authenticated" : "Just Works",
                             p.flags & DOS64_BLUETOOTH_PAIRED_SECURE ? ", Secure Connections" : "");
                    lines[2] = "Paired.";
                    lines[3] = line3;
                    buttons  = "OK";
                    break;
                case DOS64_BLUETOOTH_PAIRING_FAILED:
                    snprintf(line2, sizeof(line2), "Pairing failed: %s.", bt_failure_text(p.failure));
                    lines[2] = line2;

                    if(p.reason)
                    {
                        snprintf(line3, sizeof(line3), "(code %02X)", p.reason);
                        lines[3] = line3;
                    }

                    buttons = "OK";
                    break;
                case DOS64_BLUETOOTH_PAIRING_WORKING:
                    lines[2] = "Pairing...";
                    break;
                default:
                    lines[2] = p.flags & DOS64_BLUETOOTH_PAIRED_INCOMING ? "Asks to pair." : "Connecting...";
                    break;
            }

            live_set(&w, lines, buttons);
        }

        // The passkey the device shows is typed in a dialog of its own, once for each time it is asked for.
        if(p.state == DOS64_BLUETOOTH_PAIRING_ENTER && !answered)
        {
            uint32_t passkey;
            bool     typed = ask_passkey(&passkey);

            answered = true;
            dos64_bluetooth_pairing_info(index, &p, typed ? DOS64_BLUETOOTH_ANSWER_PASSKEY : DOS64_BLUETOOTH_ANSWER_NO,
                                         typed ? passkey : 0);
            shown = -1;
            continue;
        }

        int pressed = live_event(&w, &key);

        if(ended && (pressed != -1 || key))
            break;
        else if(p.state == DOS64_BLUETOOTH_PAIRING_COMPARE &&
                (pressed >= 0 || pressed == -2 || key == 'Y' || key == 'N'))
        {
            bool yes = pressed == 0 || key == 'Y';

            dos64_bluetooth_pairing_info(index, &p, yes ? DOS64_BLUETOOTH_ANSWER_YES : DOS64_BLUETOOTH_ANSWER_NO, 0);
        }
        else if(!ended && (pressed == 0 || pressed == -2))
            dos64_bluetooth_pairing_info(index, &p, DOS64_BLUETOOTH_ANSWER_NO, 0);

        dos64_sleep(50);
    }

    live_close(&w);
    refresh();
}

/** A device's name and address, for a window's first line. */
static void device_line(const char *utf8_name, const uint8_t address[6], char *out, size_t size)
{
    char name[NAME_BYTES * 2], text[BT_ADDRESS_TEXT];

    bt_address_text(address, text);
    screen_name(utf8_name, name, sizeof(name));
    snprintf(out, size, "%s%s%s", name, name[0] ? ", " : "", text);
}

/** Pairs the device selected, in a window that follows the pairing and asks what it needs. */
static void pair(const dos64_bluetooth_device *d)
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};
    dos64_bluetooth_pairing last;
    char                    who[NAME_BYTES * 2 + 24];

    memcpy(device.address, d->address, 6);
    device_line(d->name, d->address, who, sizeof(who));

    int64_t r = dos64_bluetooth_pair(v.controller, &device, DOS64_BLUETOOTH_PAIR_INTERACTIVE);

    if(r == -DOS64_E_ACCESS_DENIED)
    {
        tui_message(&v.screen, "Pair", "Another device is being paired.", "OK", true);
        return;
    }

    if(r == -DOS64_E_NOT_SUPPORTED)
    {
        tui_message(&v.screen, "Pair", "The controller does not speak the device's kind of Bluetooth.", "OK", true);
        return;
    }

    if(r < 0)
    {
        call_failed("Pair", r);
        return;
    }

    follow_pairing(v.controller, "Pair", who, &last);
}

/** Connects the device selected, waiting in a window until it is connected and encrypted. */
static void connect_device(const dos64_bluetooth_device *d)
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};
    uint8_t                 address[6];
    char                    name[NAME_BYTES * 2], text[NAME_BYTES * 2 + 32];

    memcpy(address, d->address, 6);
    memcpy(device.address, address, 6);
    screen_name(d->name[0] ? d->name : "", name, sizeof(name));

    if(!name[0]) bt_address_text(address, name);

    int64_t r = dos64_bluetooth_connect(v.controller, &device);

    if(r == -DOS64_E_FILE_NOT_FOUND)
    {
        tui_message(&v.screen, "Connect", "The device is not paired, or was not heard: S finds it.", "OK", true);
        return;
    }

    if(r == -DOS64_E_ALREADY_ASSIGNED) return;

    if(r < 0)
    {
        call_failed("Connect", r);
        return;
    }

    live_window w;
    int64_t     start    = dos64_ticks();
    uint16_t    flags    = 0;
    const char *lines[4] = {text, NULL, "Esc stops waiting.", NULL};

    snprintf(text, sizeof(text), "Connecting to %s...", name);
    live_open(&w, "Connect");
    live_set(&w, lines, "Cancel");

    while(dos64_ticks() - start < CONNECT_MS)
    {
        uint16_t key;
        int      pressed = live_event(&w, &key);

        if(pressed == 0 || pressed == -2) break;

        refresh();
        flags = 0;

        for(unsigned i = 0; i < v.total; i++)
            if(!memcmp(v.devices[i].address, address, 6)) flags = v.devices[i].flags;

        if((flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) && (flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED)) break;

        dos64_sleep(100);
    }

    live_close(&w);

    if((flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) && !(flags & DOS64_BLUETOOTH_DEVICE_ENCRYPTED))
        tui_message(&v.screen, "Connect", "Connected, but not encrypted: the device may have lost its keys.", "OK",
                    true);
    else if(!(flags & DOS64_BLUETOOTH_DEVICE_CONNECTED) && dos64_ticks() - start >= CONNECT_MS)
        tui_message(&v.screen, "Connect", "The device did not answer.", "OK", true);
}

static void disconnect(const dos64_bluetooth_device *d)
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};

    memcpy(device.address, d->address, 6);

    int64_t r = dos64_bluetooth_disconnect(v.controller, &device);

    if(r == -DOS64_E_NOT_CONNECTED)
        tui_message(&v.screen, "Disconnect", "The device is not connected.", "OK", true);
    else if(r < 0)
        call_failed("Disconnect", r);

    refresh();
}

static void forget(const dos64_bluetooth_device *d)
{
    dos64_bluetooth_address device = {.type = DOS64_BLUETOOTH_ADDRESS_ANY};
    char                    name[NAME_BYTES * 2], text[NAME_BYTES * 2 + 96];

    if(!(d->flags & DOS64_BLUETOOTH_DEVICE_PAIRED))
    {
        tui_message(&v.screen, "Forget", "The device is not paired.", "OK", true);
        return;
    }

    screen_name(d->name[0] ? d->name : "", name, sizeof(name));

    if(!name[0]) bt_address_text(d->address, name);

    snprintf(text, sizeof(text), "Forget %s?\nIts keys are deleted, and it must be paired again.", name);

    if(tui_message(&v.screen, "Forget", text, "&Yes|&No", false) != 0) return;

    memcpy(device.address, d->address, 6);

    int64_t r = dos64_bluetooth_forget(v.controller, &device);

    if(r < 0 && r != -DOS64_E_FILE_NOT_FOUND) call_failed("Forget", r);

    refresh();
}

/** Says there is no controller to act on, when there is none: true then. */
static bool no_controller(const char *title)
{
    if(controller()) return false;

    tui_message(&v.screen, title, "There is no Bluetooth controller.", "OK", true);
    return true;
}

/** Turns the controller shown on or off, asking first before turning it off. */
static void power(void)
{
    const dos64_bluetooth_controller *c = controller();
    bool                              on;
    char                              text[96];

    if(no_controller("Bluetooth")) return;

    on = c->state != DOS64_BLUETOOTH_ON;

    if(!on)
    {
        snprintf(text, sizeof(text), "Turn %s off?\nIts devices are disconnected, and nothing finds it.", c->name);

        if(tui_message(&v.screen, "Bluetooth", text, "&Yes|&No", false) != 0) return;
    }

    live_window w;
    const char *lines[4] = {on ? "Turning the controller on..." : "Turning the controller off...", NULL, NULL, NULL};

    live_open(&w, "Bluetooth");
    live_set(&w, lines, "");

    int64_t r = dos64_bluetooth_power(v.controller, on);

    live_close(&w);

    if(r < 0) call_failed("Bluetooth", r);

    refresh();
}

static void scan(void)
{
    if(no_controller("Scan")) return;

    int64_t r = dos64_bluetooth_scan(v.controller, 0);

    if(r < 0)
    {
        call_failed("Scan", r);
        return;
    }

    if(!v.scanning) v.scan_started = dos64_ticks();

    if(v.tab != TAB_DEVICES) show_tab(TAB_DEVICES);

    refresh();
}

/** Whether two pairings' states are the same one, as the kernel keeps the last until the next starts. */
static bool same_pairing(const dos64_bluetooth_pairing *a, const dos64_bluetooth_pairing *b)
{ return !memcmp(a->address, b->address, 6) && a->state == b->state && a->flags == b->flags; }

/** Makes the controller shown visible, or stops the one V made visible. */
static void visible(void)
{
    if(v.visible_left > 0)
    {
        dos64_bluetooth_visible(v.visible_controller, 0, 0);
        v.visible_left = 0;
        return;
    }

    if(no_controller("Visible")) return;

    int64_t r =
        dos64_bluetooth_visible(v.controller, DOS64_BLUETOOTH_VISIBLE_SECONDS, DOS64_BLUETOOTH_PAIR_INTERACTIVE);

    if(r < 0)
    {
        call_failed("Visible", r);
        return;
    }

    // The last pairing stays until the next starts: one a device starts from now on is new.
    v.visible_controller = v.controller;
    v.before             = (dos64_bluetooth_pairing){.size = sizeof(v.before)};
    dos64_bluetooth_pairing_info(v.controller, &v.before, DOS64_BLUETOOTH_ANSWER_NONE, 0);

    int64_t left   = dos64_bluetooth_visible_time(v.controller);
    v.visible_left = left > 0 ? left : DOS64_BLUETOOTH_VISIBLE_SECONDS;
}

/** A pairing a device started while the computer is visible: followed in the pairing window, as Enter's. */
static void take_incoming(void)
{
    dos64_bluetooth_pairing p = {.size = sizeof(p)};
    char                    who[NAME_BYTES * 2 + 24];

    if(v.visible_left <= 0 ||
       dos64_bluetooth_pairing_info(v.visible_controller, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) < 0)
        return;

    if(!(p.flags & DOS64_BLUETOOTH_PAIRED_INCOMING) || p.state == DOS64_BLUETOOTH_PAIRING_NONE ||
       same_pairing(&p, &v.before))
        return;

    device_line(p.name, p.address, who, sizeof(who));
    follow_pairing(v.visible_controller, "Pairing request", who, &v.before);

    // One device paired is what was asked: the computer stops being visible.
    if(v.before.state == DOS64_BLUETOOTH_PAIRING_DONE)
    {
        dos64_bluetooth_visible(v.visible_controller, 0, 0);
        v.visible_left = 0;
    }

    refresh();
}

static void help(void)
{
    tui_message(&v.screen, "BLUETOOTH",
                "Alt with a tab's letter, Tab, or a click shows a tab.\n"
                "\n"
                "S scans: the devices around show up in Devices as they\n"
                "are heard. Put a device in pairing mode before.\n"
                "Enter in Devices pairs the device highlighted; a window\n"
                "shows the number to compare, or the passkey to type.\n"
                "Enter in Paired, or C, connects it; D disconnects it;\n"
                "F forgets it and its keys. A double click is Enter.\n"
                "\n"
                "V makes the computer visible for two minutes, so that a\n"
                "phone finds it and pairs with it; V again stops it.\n"
                "O turns the controller on or off. With more than one,\n"
                "Enter in Controllers chooses the one the tabs show.\n"
                "\n"
                "BLUETOOTH /? shows the commands batch files use.",
                "OK", false);
}

/** The key's action on the tab shown. False when it is Esc: the view ends. */
static bool act(uint16_t key)
{
    const dos64_bluetooth_device *d = selected_device();

    switch(key)
    {
        case 27:
            return false;
        case TUI_KEY_F1:
            help();
            return true;
        case 's':
        case 'S':
            scan();
            return true;
        case 'o':
        case 'O':
            power();
            return true;
        case 'v':
        case 'V':
            visible();
            return true;
        case '\t':
        case TUI_KEY_BACKTAB:
            show_tab((v.tab + (key == '\t' ? 1 : TABS - 1)) % TABS);
            return true;
    }

    if(v.tab == TAB_CONTROLLERS)
    {
        if(key == '\r' && v.table.selected >= 0 && v.table.selected < (int)v.controller_count)
        {
            v.controller = (unsigned)v.table.selected;
            show_tab(TAB_DEVICES);
        }

        return true;
    }

    if(!d) return true;

    switch(key)
    {
        case '\r':
            if(v.tab == TAB_DEVICES)
                pair(d);
            else if(d->flags & DOS64_BLUETOOTH_DEVICE_CONNECTED)
                disconnect(d);
            else
                connect_device(d);

            break;
        case 'c':
        case 'C':
            connect_device(d);
            break;
        case 'd':
        case 'D':
            disconnect(d);
            break;
        case 'f':
        case 'F':
            forget(d);
            break;
    }

    return true;
}

int bluetooth_view(unsigned first)
{
    if(!tui_dos64_open(&v.screen, &tui_theme_dos))
    {
        printf("BLUETOOTH: the screen cannot be used\n");
        return 1;
    }

    int64_t number = dos64_syscall(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    v.codepage   = nls_codepage_find(number > 0 ? (uint16_t)number : 437);
    v.tab        = TAB_DEVICES;
    v.controller = first;
    show_tab(TAB_DEVICES);

    for(bool running = true; running;)
    {
        tui_event e   = {0};
        bool      got = false;

        if(dos64_ticks() - v.refreshed >= REFRESH_MS) refresh();

        take_incoming();
        draw();

        // Nothing typed: the lists are read again twice a second, the scan's time with them.
        for(int i = 0; i < REFRESH_MS / 50 && !(got = tui_event_next(&v.screen, &e, false)); i++) dos64_sleep(50);

        if(!got) continue;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            unsigned       keys;
            const bar_key *bar = bar_of(v.tab, &keys);

            if(e.pressed && e.row == 0 && tab_at(e.column) >= 0)
                show_tab(tab_at(e.column));
            else if(e.pressed && e.row == v.screen.rows - 1)
            {
                const char *texts[8];

                for(unsigned i = 0; i < keys; i++) texts[i] = bar[i].text;

                int item = bt_bar_item(texts, keys, 1, e.column);

                if(item >= 0) running = act(bar[item].key);
            }
            else if(tui_table_event(&v.table, table_rect(), &e, true))
            {
                if(v.tab != TAB_CONTROLLERS) remember_selection();

                if(e.double_click && e.row > table_rect().row && e.row - table_rect().row - 1 < (int)v.table.rows)
                    running = act('\r');
            }

            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        if(e.modifiers & TUI_MOD_ALT)
        {
            for(int i = 0; i < TABS; i++)
                if(e.key == (uint16_t)tui_label_hotkey(tab_labels[i])) show_tab(i);

            if(e.key == 'X') running = false;

            continue;
        }

        if(tui_table_event(&v.table, table_rect(), &e, true))
        {
            if(v.tab != TAB_CONTROLLERS) remember_selection();

            continue;
        }

        running = act(e.key);
    }

    // Leaving the view ends what V started: no one is left to answer a device's pairing.
    if(v.visible_left > 0) dos64_bluetooth_visible(v.visible_controller, 0, 0);

    tui_dos64_close(&v.screen);
    return 0;
}