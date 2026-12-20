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
 * @brief ACCESS, DOS64's keyboard, mouse and sound access aids, after the Trace Center's AccessDOS 1.1: the menus that
 *        set the kernel's aids, ACCESS.INI, and /A and /X, which install the settings saved at start-up (D237).
 *
 *     ACCESS [/A | /X] [/C | /M | /L]
 *
 * The aids themselves are the kernel's: StickyKeys, MouseKeys, ToggleKeys, the Keyboard Response group, SerialKeys,
 * ShowSounds and TimeOut work whether ACCESS has run or not, and the keys that turn them on and off always work.
 * ACCESS shows their settings in a dialog each, with AccessDOS's choices; Install/Run gives them to the kernel, and
 * Save Settings keeps them in ACCESS.INI, beside ACCESS.EXE, for /A and /X. Without /A or /X it starts from the
 * settings the aids have now, as DOS64's aids are always there.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>

#include "settings.h"

#define INSTALL_WAIT 20  ///< Seconds /A waits for Esc or Enter.

enum
{
    CMD_ABOUT = 1,
    CMD_SAVE,
    CMD_INSTALL,
    CMD_QUIT,
    CMD_STICKY = 10,
    CMD_MOUSE,
    CMD_TOGGLE,
    CMD_RESPONSE,
    CMD_SERIAL,
    CMD_SOUNDS,
    CMD_TIMEOUT,
    CMD_HELP = 20,  ///< CMD_HELP + the dialog's command less CMD_STICKY + 1, and CMD_HELP itself for ACCESS.
};

static tui_screen            screen;
static dos64_access_settings working;  ///< The settings the menus change.
static char                  ini_path[300];

// ----- The help, in DOS64's own words

static const char *const help_texts[] = {
    "ACCESS sets the keyboard, mouse and sound aids of DOS64.\n"
    "\n"
    "Choose an aid in the Adjust menu, change its settings with the\n"
    "arrow keys, and press Enter to keep them or Esc to leave them.\n"
    "File's Install/Run gives the settings to the aids; Save\n"
    "Settings keeps them in ACCESS.INI for ACCESS /A and /X.\n"
    "\n"
    "The aids work whether ACCESS has run or not: the keys that\n"
    "turn them on and off always work.",

    "StickyKeys lets Shift, Ctrl and Alt be pressed one after the\n"
    "other key, instead of together. Press one once to latch it\n"
    "for the next key; twice to lock it, and once more to let go.\n"
    "\n"
    "Shift pressed five times turns StickyKeys on and off.",

    "MouseKeys moves the mouse pointer with the numeric keypad:\n"
    "1 to 9 move it, faster as a key is held; / * - choose the\n"
    "left, both or the right button; 5 clicks, + double clicks,\n"
    "0 holds the button down and the period lets it go.\n"
    "\n"
    "Left Alt, left Shift and Num Lock together turn it on and\n"
    "off; while it is on, Num Lock gives the keypad back.",

    "ToggleKeys beeps high when Caps Lock, Num Lock or Scroll\n"
    "Lock turns on, and low when it turns off.\n"
    "\n"
    "Num Lock held for five seconds turns it on and off.",

    "The Keyboard Response group changes how keys are taken:\n"
    "RepeatKeys sets how fast a key held repeats, or stops it;\n"
    "SlowKeys takes a key only once it is held for the time set;\n"
    "BounceKeys leaves out a key pressed again too soon. SlowKeys\n"
    "and BounceKeys cannot both be on.\n"
    "\n"
    "The right Shift held for 8 seconds turns the group on and\n"
    "off; held longer, it sets emergency settings.",

    "SerialKeys types and moves the mouse for a device on a serial\n"
    "port, such as a communication aid, with AccessDOS's commands.\n"
    "Choose the port and the speed the device sends at: 300 baud\n"
    "is the one to start with. Three NULs reset SerialKeys.",

    "ShowSounds shows each sound: a note in the top left corner of\n"
    "the screen, with an arrow for a siren and a dot for a beep,\n"
    "or, instead, the whole screen flashing.",

    "TimeOut turns StickyKeys, MouseKeys, ToggleKeys and the\n"
    "Keyboard Response group off once the keyboard and the mouse\n"
    "have not been used for the time chosen, so that the next one\n"
    "at the computer finds it as usual.",
};

static void help(int topic) { tui_message(&screen, "ACCESS Help", help_texts[topic], "OK", false); }

// ----- The dialogs: a row for each setting, with its choices

/** A row's choices: their names, and the values they set. */
typedef struct
{
    unsigned           count;
    const char *const *names;
    const uint32_t    *values;
} choice_set;

typedef struct
{
    const char       *label;
    const char       *hint;  ///< What the status line says on the row.
    const choice_set *set;
    void             *field;  ///< In working: a uint8_t, or a uint32_t when wide.
    bool              wide;
} row;

static const char *const yes_no[]      = {"Yes", "No"};
static const uint32_t    yes_no_v[]    = {1, 0};
static const char *const on_off[]      = {"On", "Off"};
static const char *const speeds[]      = {"10", "20", "30", "40", "60", "80", "120", "180", "360"};
static const uint32_t    speeds_v[]    = {10, 20, 30, 40, 60, 80, 120, 180, 360};
static const char *const ramps[]       = {"1", "2", "3", "4"};
static const uint32_t    ramps_v[]     = {1000, 2000, 3000, 4000};
static const char *const rates[]       = {"Off", "1.5", "1.0", "0.75", "0.5", "0.25"};
static const uint32_t    rates_v[]     = {0, 1500, 1000, 750, 500, 250};
static const char *const delays[]      = {"2.0", "1.5", "1.0", "0.75"};
static const uint32_t    delays_v[]    = {2000, 1500, 1000, 750};
static const char *const accepts[]     = {"Off", "0.3", "0.5", "0.7", "1.0", "1.4", "2.0"};
static const uint32_t    accepts_v[]   = {0, 300, 500, 700, 1000, 1400, 2000};
static const char *const debounces[]   = {"Off", "2.0", "1.5", "1.0", "0.75", "0.5"};
static const uint32_t    debounces_v[] = {0, 2000, 1500, 1000, 750, 500};
static const char *const ports[]       = {"COM1", "COM2", "COM3", "COM4"};
static const uint32_t    ports_v[]     = {1, 2, 3, 4};
static const char *const bauds[]       = {"300", "600", "1200", "2400", "4800", "9600"};
static const uint32_t    bauds_v[]     = {300, 600, 1200, 2400, 4800, 9600};
static const char *const minutes[]     = {"5", "10", "15", "30"};
static const uint32_t    minutes_v[]   = {5, 10, 15, 30};

#define SET(names, values) {sizeof(names) / sizeof(names[0]), names, values}

static const choice_set yes_no_set = SET(yes_no, yes_no_v), on_off_set = SET(on_off, yes_no_v),
                        speed_set = SET(speeds, speeds_v), ramp_set = SET(ramps, ramps_v),
                        rate_set = SET(rates, rates_v), delay_set = SET(delays, delays_v),
                        accept_set = SET(accepts, accepts_v), debounce_set = SET(debounces, debounces_v),
                        port_set = SET(ports, ports_v), baud_set = SET(bauds, bauds_v),
                        minute_set = SET(minutes, minutes_v);

static uint32_t row_value(const row *r)
{
    uint32_t v;

    if(!r->wide) return *(const uint8_t *)r->field;

    memcpy(&v, r->field, sizeof(v));
    return v;
}

static void row_set(row *r, uint32_t v)
{
    if(r->wide)
        memcpy(r->field, &v, sizeof(v));
    else
        *(uint8_t *)r->field = (uint8_t)v;
}

/** The choice a row's value is, or the nearest one, for values set another way. */
static unsigned row_choice(const row *r)
{
    uint32_t v    = row_value(r);
    unsigned best = 0;

    for(unsigned i = 0; i < r->set->count; i++)
    {
        uint32_t d = r->set->values[i] > v ? r->set->values[i] - v : v - r->set->values[i];
        uint32_t b = r->set->values[best] > v ? r->set->values[best] - v : v - r->set->values[best];

        if(d < b) best = i;
    }

    return best;
}

static void draw_dialog(const char *title, const row *rows, unsigned n, unsigned current)
{
    const tui_theme *t     = screen.theme;
    int              width = 78, height = (int)n + 9;
    tui_rect         box   = {((int)screen.rows - height) / 2, ((int)screen.columns - width) / 2, height, width};
    int              label = 0;

    for(unsigned i = 0; i < n; i++)
        if((int)strlen(rows[i].label) > label) label = (int)strlen(rows[i].label);

    tui_fill(&screen, box, ' ', t->dialog);
    tui_frame(&screen, box, t->dialog, true, title, t->dialog_title);

    for(unsigned i = 0; i < n; i++)
    {
        int  row = box.row + 2 + (int)i, column = box.column + 7;
        char text[80];

        snprintf(text, sizeof(text), "%s", rows[i].label);

        for(int k = (int)strlen(text); k < label + 1; k++) text[k] = '.', text[k + 1] = 0;

        strcat(text, ":");
        tui_text(&screen, row, column, label + 2, text, i == current ? t->dialog_hotkey : t->dialog, false);

        if(i == current)
        {
            tui_text(&screen, row, box.column + 2, 5, "==>", t->dialog_hotkey, false);
            tui_text(&screen, row, box.column + width - 5, 3, "<==", t->dialog_hotkey, false);
        }

        int      at     = column + label + 3;
        unsigned chosen = row_choice(&rows[i]);

        for(unsigned c = 0; c < rows[i].set->count; c++)
        {
            int length = (int)strlen(rows[i].set->names[c]);

            tui_text(&screen, row, at, length + 2, " ", t->dialog, true);
            tui_text(&screen, row, at + 1, length, rows[i].set->names[c], c == chosen ? t->list_selected : t->dialog,
                     false);
            at += length + 2;
        }
    }

    static const char *const footer[] = {"Press Enter to accept", "Press Esc to cancel", "",
                                         "Press F1 for more information"};

    for(unsigned i = 0; i < 4; i++)
    {
        int length = (int)strlen(footer[i]);

        tui_text(&screen, box.row + (int)n + 3 + (int)i, box.column + (width - length) / 2, length, footer[i],
                 t->dialog, false);
    }

    tui_status(&screen, rows[current].hint);

    // The dialog has no text cursor: the arrows show the line.
    if(screen.backend.cursor) screen.backend.cursor(screen.backend.context, 0, 0, false);
}

/** A dialog on the working settings: true when Enter kept the changes; @p check may refuse them, with why. */
static bool choices(const char *title, row *rows, unsigned n, int topic, const char *(*check)(void))
{
    dos64_access_settings before  = working;
    unsigned              current = 0;
    uint16_t             *saved   = tui_save(&screen, (tui_rect){0, 0, (int)screen.rows, (int)screen.columns});

    for(;;)
    {
        tui_event e;

        draw_dialog(title, rows, n, current);

        if(!tui_event_next(&screen, &e, true) || e.kind != TUI_EVENT_KEY) continue;

        unsigned chosen = row_choice(&rows[current]);

        if(e.key == TUI_KEY_UP)
            current = current ? current - 1 : n - 1;
        else if(e.key == TUI_KEY_DOWN)
            current = (current + 1) % n;
        else if(e.key == TUI_KEY_LEFT && chosen > 0)
            row_set(&rows[current], rows[current].set->values[chosen - 1]);
        else if(e.key == TUI_KEY_RIGHT && chosen + 1 < rows[current].set->count)
            row_set(&rows[current], rows[current].set->values[chosen + 1]);
        else if(e.key == TUI_KEY_F1)
            help(topic);
        else if(e.key == 27)
        {
            working = before;
            break;
        }
        else if(e.key == '\r')
        {
            const char *why = check ? check() : NULL;

            if(!why)
            {
                tui_restore(&screen, (tui_rect){0, 0, (int)screen.rows, (int)screen.columns}, saved);
                return true;
            }

            tui_message(&screen, title, why, "OK", true);
        }

        // ShowSounds has the note or the flash, not both.
        if(rows[current].field == &working.show_note && working.show_note) working.show_flash = 0;
        if(rows[current].field == &working.show_flash && working.show_flash) working.show_note = 0;
    }

    tui_restore(&screen, (tui_rect){0, 0, (int)screen.rows, (int)screen.columns}, saved);
    return false;
}

/** A row of a dialog: its label, its hint, its choices and the setting it changes, a flag or a number. */
static row flag(const char *label, const char *hint, const choice_set *set, uint8_t *field)
{ return (row){label, hint, set, field, false}; }

static row number(const char *label, const char *hint, const choice_set *set, uint32_t *field)
{ return (row){label, hint, set, field, true}; }

static const char *slow_or_bounce(void)
{
    return working.slow && working.bounce ? "SlowKeys and BounceKeys cannot both be on:\n"
                                            "set the Acceptance Delay or the Debounce Time to Off."
                                          : NULL;
}

static void adjust(int command)
{
    dos64_access_settings *w = &working;

    switch(command)
    {
        case CMD_STICKY:
        {
            row rows[] = {
                flag("StickyKeys On", "Do you want StickyKeys on?", &yes_no_set, &w->sticky),
                flag("Sound when turned on or off", "Sirens when Shift five times turns StickyKeys on or off?",
                     &yes_no_set, &w->sticky_sound_on_off),
                flag("Sound when pressing a modifier", "Beeps when Shift, Ctrl or Alt is latched, locked or let go?",
                     &yes_no_set, &w->sticky_sound_modifier),
                flag("Sound when pressing any key", "A click for every key while StickyKeys is on?", &yes_no_set,
                     &w->sticky_click),
                flag("Turn off when pressing 2 keys at once", "Two keys pressed together turn StickyKeys off?",
                     &yes_no_set, &w->sticky_two_keys_off),
                flag("Lock a modifier pressed twice", "A modifier pressed twice stays down until pressed again?",
                     &yes_no_set, &w->sticky_lock),
            };

            choices("StickyKeys", rows, 6, 1, NULL);
            break;
        }
        case CMD_MOUSE:
        {
            row rows[] = {
                flag("MouseKeys On", "Do you want MouseKeys on?", &yes_no_set, &w->mouse),
                flag("Sound when turned on or off", "Sirens when left Alt, left Shift and Num Lock turn it on or off?",
                     &yes_no_set, &w->mouse_sound),
                number("Top speed (pixels a second)", "How fast the pointer goes once it has sped up", &speed_set,
                       &w->mouse_speed),
                number("Time to top speed (seconds)", "How long a key is held before the pointer is at its top speed",
                       &ramp_set, &w->mouse_ramp),
            };

            choices("MouseKeys", rows, 4, 2, NULL);
            break;
        }
        case CMD_TOGGLE:
        {
            row rows[] = {
                flag("ToggleKeys On", "Do you want ToggleKeys on?", &yes_no_set, &w->toggle),
                flag("Sound when turned on or off", "Sirens when Num Lock held turns ToggleKeys on or off?",
                     &on_off_set, &w->toggle_sound_on_off),
            };

            choices("ToggleKeys", rows, 2, 3, NULL);
            break;
        }
        case CMD_RESPONSE:
        {
            row rows[] = {
                flag("Enable the group", "Do you want the Keyboard Response group on, as set here?", &yes_no_set,
                     &w->response),
                flag("Sound on enable", "Sirens when the right Shift held turns the group on or off?", &on_off_set,
                     &w->response_sound),
                number("Repeat rate (seconds a key)", "RepeatKeys: how often a key held repeats, or Off for never",
                       &rate_set, &w->repeat_rate),
                number("Delay until repeat (seconds)", "RepeatKeys: how long a key is held before it repeats",
                       &delay_set, &w->repeat_delay),
                number("Acceptance delay (seconds)", "SlowKeys: how long a key is held before it is taken, or Off",
                       &accept_set, &w->slow),
                flag("Key click feedback", "SlowKeys: a click when a key is pressed, and when it is taken?",
                     &on_off_set, &w->slow_click),
                number("Debounce time (seconds)", "BounceKeys: how soon after its release a key is taken again, or Off",
                       &debounce_set, &w->bounce),
            };

            choices("Keyboard Response", rows, 7, 4, slow_or_bounce);
            break;
        }
        case CMD_SERIAL:
        {
            row rows[] = {
                flag("SerialKeys On", "Do you want SerialKeys to take its serial port?", &yes_no_set, &w->serial),
                flag("Serial port", "The port the device is plugged into", &port_set, &w->serial_port),
                number("Baud rate", "The speed the device sends at: 300 to start with", &baud_set, &w->serial_baud),
            };

            choices("SerialKeys", rows, 3, 5, NULL);
            break;
        }
        case CMD_SOUNDS:
        {
            row rows[] = {
                flag("Visual note on", "A symbol in the top left corner for each sound?", &yes_no_set, &w->show_note),
                flag("Screen flash on", "The whole screen flashing for each sound, instead?", &yes_no_set,
                     &w->show_flash),
            };

            choices("ShowSounds", rows, 2, 6, NULL);
            break;
        }
        case CMD_TIMEOUT:
        {
            row rows[] = {
                flag("TimeOut On", "Do you want TimeOut to turn the aids off when the computer is left?", &yes_no_set,
                     &w->timeout),
                number("Idle time (minutes)", "How long the keyboard and mouse are left before the aids go off",
                       &minute_set, &w->timeout_minutes),
                flag("Sound when turned off", "A siren when TimeOut turns the aids off?", &on_off_set,
                     &w->timeout_sound),
            };

            choices("TimeOut", rows, 3, 7, NULL);
            break;
        }
        default:
            break;
    }
}

// ----- The settings saved

static void read_saved(dos64_access_settings *s)
{
    dos64_access_get(s, 1);

    FILE *f = fopen(ini_path, "rb");

    if(!f) return;

    static char text[8192];
    size_t      length = fread(text, 1, sizeof(text), f);

    fclose(f);
    access_ini_read(text, length, s);
}

static bool save(void)
{
    static char text[8192];
    size_t      length = access_ini_write(&working, text, sizeof(text));
    FILE       *f      = length ? fopen(ini_path, "wb") : NULL;
    bool        ok     = f && fwrite(text, 1, length, f) == length;

    if(f && fclose(f) != 0) ok = false;

    return ok;
}

// ----- The menus

static tui_menu_item file_items[] = {
    { "&About ACCESS...", NULL,   CMD_ABOUT,                  0},
    {"&Save Settings...", NULL,    CMD_SAVE,                  0},
    {                 "", NULL,           0, TUI_ITEM_SEPARATOR},
    {  "&Install/Run...", NULL, CMD_INSTALL,                  0},
    {  "&Cancel/Quit...", NULL,    CMD_QUIT,                  0},
};

static tui_menu_item adjust_items[] = {
    {       "&StickyKeys...", NULL,   CMD_STICKY,                  0},
    {        "&MouseKeys...", NULL,    CMD_MOUSE,                  0},
    {       "&ToggleKeys...", NULL,   CMD_TOGGLE,                  0},
    {"&Keyboard Response...", NULL, CMD_RESPONSE,                  0},
    {                     "", NULL,            0, TUI_ITEM_SEPARATOR},
    {       "Seria&lKeys...", NULL,   CMD_SERIAL,                  0},
    {                     "", NULL,            0, TUI_ITEM_SEPARATOR},
    {       "S&howSounds...", NULL,   CMD_SOUNDS,                  0},
    {          "Time&Out...", NULL,  CMD_TIMEOUT,                  0},
};

static tui_menu_item help_items[] = {
    {     "&Using ACCESS", NULL,     CMD_HELP,                  0},
    {                  "", NULL,            0, TUI_ITEM_SEPARATOR},
    {       "&StickyKeys", NULL, CMD_HELP + 1,                  0},
    {        "&MouseKeys", NULL, CMD_HELP + 2,                  0},
    {       "&ToggleKeys", NULL, CMD_HELP + 3,                  0},
    {"&Keyboard Response", NULL, CMD_HELP + 4,                  0},
    {       "Seria&lKeys", NULL, CMD_HELP + 5,                  0},
    {       "S&howSounds", NULL, CMD_HELP + 6,                  0},
    {          "Time&Out", NULL, CMD_HELP + 7,                  0},
};

static tui_menu menus[] = {
    {  "&File",   file_items,     sizeof(file_items) / sizeof(file_items[0])},
    {"&Adjust", adjust_items, sizeof(adjust_items) / sizeof(adjust_items[0])},
    {  "&Help",   help_items,     sizeof(help_items) / sizeof(help_items[0])},
};

static tui_menu_bar bar = {menus, 3, 1};

static void draw_desktop(void)
{
    const tui_theme  *t       = screen.theme;
    static const char title[] = "ACCESS";

    tui_fill(&screen, (tui_rect){0, 0, 1, (int)screen.columns}, ' ', t->menu_bar);
    tui_text(&screen, 0, ((int)screen.columns - 6) / 2, 6, title, t->menu_bar, false);
    tui_fill(&screen, (tui_rect){2, 0, (int)screen.rows - 3, (int)screen.columns}, 0xB1, t->desktop);
    tui_menu_bar_draw(&screen, &bar, -1, true);
    tui_status(&screen, "Choose with the arrows and Enter, or a letter  <F1 = Help>");
}

/** The menus, from the Adjust menu: 1 when Install/Run was chosen, 0 for Cancel/Quit. */
static int menus_run(void)
{
    char menu_letter = 'A';

    for(;;)
    {
        tui_event open = {.kind = TUI_EVENT_KEY, .key = (uint16_t)menu_letter, .modifiers = TUI_MOD_ALT};

        draw_desktop();

        int command = tui_menu_run(&screen, &bar, &open);

        menu_letter = command >= CMD_HELP ? 'H' : command >= CMD_STICKY ? 'A' : 'F';

        if(command >= CMD_HELP)
            help(command - CMD_HELP);
        else if(command >= CMD_STICKY)
            adjust(command);
        else if(command == CMD_ABOUT)
            tui_message(&screen, "About ACCESS",
                        "ACCESS, DOS64's keyboard, mouse and sound access aids,\n"
                        "after the Trace Center's AccessDOS 1.1.",
                        "OK", false);
        else if(command == CMD_SAVE)
        {
            if(tui_message(&screen, "Save Settings",
                           "Keep these settings in ACCESS.INI, for ACCESS /A and /X?\n"
                           "SlowKeys and BounceKeys are kept off.",
                           "&Yes|&No", false) == 0 &&
               !save())
                tui_message(&screen, "Save Settings", "ACCESS.INI cannot be written.", "OK", true);
        }
        else if(command == CMD_INSTALL)
        {
            if(tui_message(&screen, "Install/Run", "Give these settings to the aids now?", "&Yes|&No", false) == 0)
                return 1;
        }
        else if(tui_message(&screen, "Cancel/Quit", "Leave ACCESS without changing the aids?", "&Yes|&No", false) == 0)
            return 0;
    }
}

// ----- Start-up

static int install(const dos64_access_settings *s)
{
    if(dos64_access_set(s) < 0)
    {
        printf("ACCESS: the aids did not take these settings.\n");
        return 1;
    }

    printf("The access aids now have these settings.\n");
    return 0;
}

/** /A: 20 seconds for Esc (nothing) or Enter (the menus, with the defaults); any other key, or none, installs. */
static int ask_install(bool *menus, dos64_access_settings *start)
{
    printf("ACCESS will install your saved settings in %d seconds.\n"
           "  Esc    leaves the aids as they are.\n"
           "  Enter  shows ACCESS's menus, with the default settings.\n"
           "  Any other key installs them at once.\n",
           INSTALL_WAIT);

    int64_t until = dos64_ticks() + INSTALL_WAIT * 1000;

    while(dos64_ticks() < until)
    {
        if(!dos64_console_status())
        {
            dos64_sleep(50);
            continue;
        }

        int64_t c = dos64_console_read(0);

        if(c == 0) dos64_console_read(0);  // An extended key's second half.

        if(c == 27)
        {
            printf("The aids are left as they are.\n");
            return 0;
        }

        if(c == '\r')
        {
            dos64_access_get(start, 1);
            *menus = true;
            return 0;
        }

        break;
    }

    return -1;
}

static void usage(void)
{
    printf("Sets the keyboard, mouse and sound access aids: StickyKeys, MouseKeys,\n"
           "ToggleKeys, the Keyboard Response group, SerialKeys, ShowSounds and TimeOut.\n"
           "\n"
           "ACCESS [/A | /X] [/C | /M | /L]\n"
           "\n"
           "  /A  Installs the settings saved, after 20 seconds to press Esc (not to)\n"
           "      or Enter (to show the menus with the default settings instead).\n"
           "  /X  Installs the settings saved, without the menus or the wait.\n"
           "  /C  A colour display.\n"
           "  /M  A monochrome display.\n"
           "  /L  A laptop's LCD display.\n");
}

int main(int argc, char **argv)
{
    bool auto_install = false, quiet_install = false, mono = false;

    // ACCESS.INI is beside ACCESS.EXE.
    const char *slash = argc > 0 ? strrchr(argv[0], '\\') : NULL;

    snprintf(ini_path, sizeof(ini_path), "%.*sACCESS.INI", slash ? (int)(slash - argv[0] + 1) : 0,
             slash ? argv[0] : "");

    for(int i = 1; i < argc; i++)
    {
        if(!strcmp(argv[i], "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(argv[i], "/A"))
            auto_install = true;
        else if(!dos64_stricmp(argv[i], "/X"))
            quiet_install = true;
        else if(!dos64_stricmp(argv[i], "/M") || !dos64_stricmp(argv[i], "/L"))
            mono = true;
        else if(!dos64_stricmp(argv[i], "/C"))
            mono = false;
        else
        {
            printf("Invalid switch - %s\n", argv[i]);
            return 1;
        }
    }

    dos64_access_settings saved;

    read_saved(&saved);

    if(quiet_install) return install(&saved);

    dos64_access_get(&working, 0);

    if(auto_install)
    {
        bool menus = false;
        int  asked = ask_install(&menus, &working);

        if(asked < 0) return install(&saved);
        if(!menus) return asked;
    }

    if(!tui_dos64_open(&screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("ACCESS: the screen cannot be used.\n");
        return 1;
    }

    int chosen = menus_run();

    tui_dos64_close(&screen);

    if(chosen) return install(&working);

    printf("The aids are left as they are.\n");
    return 0;
}