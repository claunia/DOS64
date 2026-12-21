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
 * @file bootmenu.c
 * @brief The CONFIG.SYS start-up menu, as MS-DOS 6 showed it.
 *
 * The items are numbered from 1; a number or the arrow keys move the highlight, and Enter chooses. A MENUDEFAULT with a
 * time chooses its item when the time runs out, unless a key was pressed first. Choosing a SUBMENU shows that menu
 * instead. The menu takes MENUCOLOR's colours and its NUMLOCK.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/syscalls.h>
#include "core/config.h"

#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/bootmenu.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/timer.h"

#define KEY_UP_SCAN    0x48
#define KEY_DOWN_SCAN  0x50
#define KEY_F5_SCAN    0x3F
#define KEY_F8_SCAN    0x42
#define CHOSE_BYPASS   (~0U)
#define FIRST_ITEM_ROW 4

/** Writes @p text, UTF-8, at a row and column in the menu's colours, in the active code page. */
static void put(uint32_t row, uint32_t column, const char *text, uint8_t attribute)
{
    char   shown[128 + 16];
    size_t length = base_strlen(text);

    if(length > 128) length = 128;

    length = con_encode_utf8(text, length, shown);

    for(uint32_t i = 0; i < length && column + i < screen_columns(); i++)
        screen_put(column + i, row, (uint8_t)shown[i], attribute);
}

static void draw(const config_menu *menu, unsigned selected, int seconds_left)
{
    // The menu is to be seen, not the start-up logo (D271).
    screen_logo_hide();

    uint8_t normal  = (uint8_t)(menu->background << 4 | menu->foreground);
    // The highlight swaps the colours; a background takes only 3 bits, as the top one makes text blink.
    uint8_t inverse = (uint8_t)((menu->foreground & 7) << 4 | menu->background);
    char    text[96];

    screen_clear(normal);
    put(1, 2, "DOS64 Startup Menu", normal);
    put(2, 2, "==================", normal);

    for(unsigned i = 0; i < menu->count; i++)
    {
        base_snprintf(text, sizeof(text), "%u. %s", i + 1, menu->items[i].text);
        put(FIRST_ITEM_ROW + i, 4, text, i == selected ? inverse : normal);
    }

    base_snprintf(text, sizeof(text), "Enter a choice: %u", selected + 1);
    put(FIRST_ITEM_ROW + menu->count + 2, 2, text, normal);

    if(seconds_left >= 0)
    {
        base_snprintf(text, sizeof(text), "Time remaining: %02d", seconds_left);
        put(FIRST_ITEM_ROW + menu->count + 2, 50, text, normal);
    }

    screen_set_cursor(18 + (selected + 1 >= 10 ? 1 : 0), FIRST_ITEM_ROW + menu->count + 2);
    screen_flush();
}

/** Shows one menu and returns the index chosen, or CHOSE_BYPASS for F5; F8 sets @p *start to confirm each line. */
static unsigned choose(const config_menu *menu, bool keys, int *start)
{
    unsigned selected = menu->default_item;
    int      timeout  = menu->timeout;
    uint64_t started  = timer_ticks();
    int      shown    = -2;

    for(;;)
    {
        int left = timeout < 0 ? -1 : timeout - (int)((timer_ticks() - started) / 1000);

        if(timeout >= 0 && left <= 0) return selected;

        if(left != shown)
        {
            draw(menu, selected, left);
            shown = left;
        }

        uint16_t word;

        if(!keyboard_read(&word))
        {
            kernel_wait();
            continue;
        }

        // Any key stops the count down.
        timeout = -1;
        shown   = -2;

        uint8_t character = (uint8_t)word, scan = (uint8_t)(word >> 8);

        if(character == '\r') return selected;

        if(keys && scan == KEY_F5_SCAN) return CHOSE_BYPASS;

        if(keys && scan == KEY_F8_SCAN) *start = DOS64_START_CONFIRM;

        if(character >= '1' && character <= '9' && (unsigned)(character - '1') < menu->count)
            selected = (unsigned)(character - '1');
        else if(scan == KEY_UP_SCAN)
            selected = selected ? selected - 1 : menu->count - 1;
        else if(scan == KEY_DOWN_SCAN)
            selected = selected + 1 < menu->count ? selected + 1 : 0;
    }
}

bool bootmenu_choose(const char *text, size_t length, char *chosen, size_t size, bool keys, int *start)
{
    config_menu menu;
    char        block[CONFIG_NAME_MAX] = "MENU";

    if(!config_read_menu(text, length, block, &menu)) return false;

    for(int depth = 0; depth < 8; depth++)
    {
        if(menu.numlock >= 0)
            keyboard_set_locks((keyboard_shift_flags() & (KBD_SCROLL_LOCK | KBD_CAPS_LOCK)) |
                               (menu.numlock ? KBD_NUM_LOCK : 0));

        if(!menu.count)
        {
            klog("config", "the [%s] menu has no items", block);
            break;
        }

        // Told on the log too, so that whoever watches it, as the tests do, knows that the menu waits for a key.
        if(menu.timeout >= 0)
            klog("config", "the [%s] menu shows %u items, choosing %s in %d s", block, menu.count,
                 menu.items[menu.default_item].name, menu.timeout);
        else
            klog("config", "the [%s] menu shows %u items, waiting for a key", block, menu.count);

        unsigned index = choose(&menu, keys, start);

        if(index == CHOSE_BYPASS)
        {
            *start    = DOS64_START_BYPASS;
            chosen[0] = '\0';
            screen_clear(SCREEN_DEFAULT_ATTRIBUTE);
            return true;
        }

        const config_menu_item *item = &menu.items[index];

        if(!item->submenu)
        {
            base_strlcpy(chosen, item->name, size);
            screen_clear(SCREEN_DEFAULT_ATTRIBUTE);
            screen_flush();
            klog("config", "menu item %s", chosen);
            return true;
        }

        base_strlcpy(block, item->name, sizeof(block));

        if(!config_read_menu(text, length, block, &menu)) break;
    }

    // A menu without items, or a SUBMENU naming no block: no item, so only the common lines apply.
    chosen[0] = '\0';
    screen_clear(SCREEN_DEFAULT_ATTRIBUTE);

    return true;
}