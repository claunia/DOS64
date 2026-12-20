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
 * @brief INSTALLHW.EXE: adds to CONFIG.SYS the drivers the machine's hardware needs, and takes out those it no longer
 * does (D176).
 *
 *     INSTALLHW [/B]
 *
 * The hardware is the PCI functions, the USB devices and ACPI's devices the kernel lists (D174); the drivers are the
 * .SYS files beside INSTALLHW.EXE, in \DOS64, that declare the hardware they drive (D175). A full screen lists, each
 * with a check box, the drivers to add, for the hardware they fit, and the DEVICE lines to take out, of drivers whose
 * hardware is not there; a USB device may only be unplugged, so its drivers are not checked to go. Enter writes
 * CONFIG.SYS, on the drive DOS64 started from, keeping the old one as CONFIG.BAK. /B uses the monochrome colours.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>

#include "installhw.h"

#define ITEMS      (HW_DRIVERS * 2)
#define CONFIG_MAX 65536

typedef enum
{
    ITEM_ADD,
    ITEM_REMOVE,
    ITEM_SET_UP,
} item_kind;

typedef struct
{
    item_kind kind;
    unsigned  driver;
    bool      checked;
    char      hardware[72];
    unsigned  line;  ///< ITEM_REMOVE: CONFIG.SYS's line.
} item;

static struct
{
    char directory[260];  ///< \DOS64, where INSTALLHW.EXE and the drivers are.
    char config[260];
    char backup[260];

    hw_catalog hw;

    char   text[CONFIG_MAX];
    size_t length;

    item     items[ITEMS];
    unsigned item_count;

    tui_screen screen;
    int        cursor;
} s;

/// What there is.

/** The drivers to add, those to take out and those set up already, from the hardware and CONFIG.SYS. */
static void make_items(void)
{
    config_device devices[HW_DRIVERS * 2];
    unsigned      device_count = config_devices(s.text, s.length, devices, HW_DRIVERS * 2);

    for(unsigned d = 0; d < s.hw.driver_count && s.item_count < ITEMS; d++)
    {
        char hardware[72];
        bool there = hw_catalog_fits(&s.hw, d, hardware, sizeof(hardware)), listed = false;

        for(unsigned c = 0; c < device_count && s.item_count < ITEMS; c++)
        {
            if(strcmp(devices[c].driver, s.hw.drivers[d].name)) continue;

            listed = true;

            // A line that names its ISA card's port is the user's: nothing detects the card.
            if(there || devices[c].manual)
            {
                item *it = &s.items[s.item_count++];

                *it = (item){ITEM_SET_UP, d, false, "", devices[c].line};
                snprintf(it->hardware, sizeof(it->hardware), "%s",
                         devices[c].manual ? "its own card, by its port" : hardware);
            }
            else
            {
                item *it = &s.items[s.item_count++];

                *it = (item){ITEM_REMOVE, d, !s.hw.drivers[d].usb, "", devices[c].line};
                snprintf(it->hardware, sizeof(it->hardware), "%s",
                         s.hw.drivers[d].usb ? "no such USB device plugged in now" : "no such hardware");
            }
        }

        if(there && !listed)
        {
            item *it = &s.items[s.item_count++];

            *it = (item){ITEM_ADD, d, true, "", 0};
            snprintf(it->hardware, sizeof(it->hardware), "%s", hardware);
        }
    }
}

/// CONFIG.SYS.

/** CONFIG.SYS's path: the root of the drive DOS64 started from, which COMSPEC's drive is. */
static void locate(const char *program)
{
    const char *slash = strrchr(program, '\\');

    if(slash)
        snprintf(s.directory, sizeof(s.directory), "%.*s", (int)(slash - program), program);
    else
        snprintf(s.directory, sizeof(s.directory), "C:\\DOS64");

    const char *comspec = getenv("COMSPEC");
    char drive = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : s.directory[0];

    snprintf(s.config, sizeof(s.config), "%c:\\CONFIG.SYS", drive);
    snprintf(s.backup, sizeof(s.backup), "%c:\\CONFIG.BAK", drive);
}

static void read_config(void)
{
    FILE *file = fopen(s.config, "rb");

    s.length = file ? fread(s.text, 1, sizeof(s.text) - 1, file) : 0;

    if(file) fclose(file);
}

static bool write_file(const char *path, const char *text, size_t length)
{
    FILE *file = fopen(path, "wb");

    if(!file) return false;

    bool ok = fwrite(text, 1, length, file) == length;

    return fclose(file) == 0 && ok;
}

/** CONFIG.SYS with the checked lines taken out, the last first so that the others keep their numbers, then added. */
static bool write_config(void)
{
    static char a[CONFIG_MAX + 4096], b[CONFIG_MAX + 4096];
    size_t      length = s.length;

    memcpy(a, s.text, s.length);

    for(int i = (int)s.item_count - 1; i >= 0; i--)
    {
        // The items to take out are in their lines' order for each driver; take the highest line first.
        unsigned best = ITEMS;

        for(unsigned k = 0; k < s.item_count; k++)
            if(s.items[k].kind == ITEM_REMOVE && s.items[k].checked &&
               (best == ITEMS || s.items[k].line > s.items[best].line))
                best = k;

        if(best == ITEMS) break;

        if(!config_remove_line(a, length, s.items[best].line, b, sizeof(b), &length)) return false;

        memcpy(a, b, length);
        s.items[best].checked = false;
        s.items[best].kind    = ITEM_SET_UP;
    }

    for(unsigned i = 0; i < s.item_count; i++)
    {
        char line[300];

        if(s.items[i].kind != ITEM_ADD || !s.items[i].checked) continue;

        snprintf(line, sizeof(line), "DEVICE=%s\\%s", s.directory, s.hw.drivers[s.items[i].driver].name);

        if(!config_add_line(a, length, line, b, sizeof(b), &length)) return false;

        memcpy(a, b, length);
    }

    return (!s.length || write_file(s.backup, s.text, s.length)) && write_file(s.config, a, length);
}

/// The screen.

static tui_rect panel(void) { return (tui_rect){2, 2, (int)s.screen.rows - 4, (int)s.screen.columns - 4}; }

static unsigned changes(void)
{
    unsigned n = 0;

    for(unsigned i = 0; i < s.item_count; i++) n += s.items[i].kind != ITEM_SET_UP && s.items[i].checked;

    return n;
}

static void draw(void)
{
    const tui_theme *t = s.screen.theme;
    tui_rect         p = panel();
    char             text[160];
    int              rows = p.rows - 6, top = s.cursor >= rows ? s.cursor - rows + 1 : 0;

    tui_fill(&s.screen, (tui_rect){0, 0, 1, (int)s.screen.columns}, ' ', t->menu_bar);
    tui_text(&s.screen, 0, 2, (int)s.screen.columns - 4, "INSTALLHW: the drivers this machine's hardware needs",
             t->menu_bar, false);
    tui_fill(&s.screen, (tui_rect){1, 0, (int)s.screen.rows - 2, (int)s.screen.columns}, ' ', t->desktop);
    tui_fill(&s.screen, p, ' ', t->dialog);
    tui_frame(&s.screen, p, t->dialog, false, s.config, t->dialog_title);
    tui_shadow(&s.screen, p);

    if(!s.item_count)
        tui_text(&s.screen, p.row + 2, p.column + 2, p.columns - 4,
                 "No driver in this directory fits the hardware here.", t->dialog, true);

    for(int r = 0; r < rows && top + r < (int)s.item_count; r++)
    {
        const item              *it      = &s.items[top + r];
        static const char *const verbs[] = {"Add", "Take out", "Set up"};

        snprintf(text, sizeof(text), "%s %-9s %-13s %s",
                 it->kind == ITEM_SET_UP ? "   "
                 : it->checked           ? "[X]"
                                         : "[ ]",
                 verbs[it->kind], s.hw.drivers[it->driver].name, it->hardware);
        tui_text(&s.screen, p.row + 1 + r, p.column + 2, p.columns - 4, text,
                 top + r == s.cursor ? t->list_selected : t->dialog, true);
    }

    snprintf(text, sizeof(text), "%u change%s, which take effect when DOS64 starts again.", changes(),
             changes() == 1 ? "" : "s");
    tui_text(&s.screen, p.row + p.rows - 3, p.column + 2, p.columns - 4, text, t->dialog, true);
    tui_text(&s.screen, p.row + p.rows - 2, p.column + 2, p.columns - 4,
             "CONFIG.BAK keeps the old file. Drivers of unplugged USB devices stay.", t->dialog, true);
    s.screen.backend.cursor(s.screen.backend.context, 0, 0, false);
    tui_status(&s.screen, "&F1=Help  Space=Check  Enter=Write CONFIG.SYS  Esc=Quit");
    tui_flush(&s.screen);
}

static void toggle(void)
{
    if(s.cursor < (int)s.item_count && s.items[s.cursor].kind != ITEM_SET_UP)
        s.items[s.cursor].checked = !s.items[s.cursor].checked;
}

static int run(bool mono)
{
    if(!tui_dos64_open(&s.screen, mono ? &tui_theme_mono : &tui_theme_dos))
    {
        printf("INSTALLHW: the screen cannot be used\n");
        return 1;
    }

    int result = 0;

    for(;;)
    {
        tui_event e;

        draw();

        if(!tui_event_next(&s.screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            tui_rect p    = panel();
            int      rows = p.rows - 6, top = s.cursor >= rows ? s.cursor - rows + 1 : 0, at = e.row - p.row - 1;

            if(e.wheel)
                s.cursor += e.wheel;
            else if(e.pressed && at >= 0 && at < rows && top + at < (int)s.item_count)
            {
                s.cursor = top + at;
                toggle();
            }
        }
        else if(e.kind == TUI_EVENT_KEY)
        {
            if(e.key == 27 || ((e.modifiers & TUI_MOD_ALT) && e.key == 'X')) break;

            switch(e.key)
            {
                case TUI_KEY_UP:
                    s.cursor--;
                    break;
                case TUI_KEY_DOWN:
                    s.cursor++;
                    break;
                case TUI_KEY_HOME:
                    s.cursor = 0;
                    break;
                case TUI_KEY_END:
                    s.cursor = (int)s.item_count - 1;
                    break;
                case ' ':
                    toggle();
                    break;
                case TUI_KEY_F1:
                    tui_message(&s.screen, "INSTALLHW",
                                "The drivers to add fit hardware this machine has; the\n"
                                "DEVICE lines to take out are of drivers whose hardware\n"
                                "is not here. Space checks and unchecks the one chosen.\n"
                                "\n"
                                "Enter writes CONFIG.SYS, the old one kept as CONFIG.BAK.\n"
                                "The drivers load when DOS64 starts again.",
                                "OK", false);
                    break;
                case '\r':
                {
                    char question[120];

                    if(!changes())
                    {
                        tui_message(&s.screen, "INSTALLHW", "Nothing is checked to change.", "OK", false);
                        break;
                    }

                    snprintf(question, sizeof(question), "Write %u change%s to CONFIG.SYS?", changes(),
                             changes() == 1 ? "" : "s");

                    if(tui_message(&s.screen, "INSTALLHW", question, "&Yes|&No", false) != 0) break;

                    if(!write_config())
                    {
                        tui_message(&s.screen, "INSTALLHW", "CONFIG.SYS cannot be written.", "OK", true);
                        result = 1;
                        break;
                    }

                    tui_message(&s.screen, "INSTALLHW",
                                "CONFIG.SYS is written. The drivers load when DOS64\nstarts again.", "OK", false);
                    tui_dos64_close(&s.screen);
                    return 0;
                }
            }

            if(s.cursor >= (int)s.item_count) s.cursor = (int)s.item_count - 1;

            if(s.cursor < 0) s.cursor = 0;
        }
    }

    tui_dos64_close(&s.screen);
    return result;
}

int main(int argc, char **argv)
{
    bool mono = false;

    for(int i = 1; i < argc; i++)
    {
        if(!dos64_stricmp(argv[i], "/B"))
            mono = true;
        else
        {
            if(strcmp(argv[i], "/?")) printf("Invalid switch - %s\n\n", argv[i]);

            printf("Adds to CONFIG.SYS the drivers the machine's hardware needs, and takes out\n"
                   "those it does not.\n\n"
                   "INSTALLHW [/B]\n\n"
                   "  /B  Uses the colours of a monochrome screen.\n");
            return strcmp(argv[i], "/?") ? 1 : 0;
        }
    }

    locate(argc ? argv[0] : "");
    hw_catalog_read(&s.hw, s.directory);
    read_config();
    make_items();
    return run(mono);
}