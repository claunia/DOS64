// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file menu.c
 * @brief The text-mode user interface: the menu bar and its pull-down menus.
 *
 * As in MS-DOS 6's EDIT: Alt alone or F10 highlights the bar, with its letters; Alt and a letter, or a letter while the
 * bar is highlighted, opens that menu; the arrows move; Enter or an item's letter chooses; Esc leaves. With the mouse,
 * pressing a title opens its menu, which stays open when the button is let go there; dragging through the menu
 * highlights its items and letting go on one chooses it, as does clicking one; pressing anywhere else leaves.
 */

#include <string.h>

#include <tui/tui.h>

/** Where menu @p index's title starts on the bar. */
static int title_column(const tui_menu_bar *bar, unsigned index)
{
    int column = 1;

    for(unsigned i = 0; i < index; i++) column += tui_label_width(bar->menus[i].label) + 2;

    return column;
}

void tui_menu_bar_draw(tui_screen *screen, const tui_menu_bar *bar, int highlighted, bool letters)
{
    const tui_theme *t = screen->theme;

    tui_fill(screen, (tui_rect){bar->row, 0, 1, (int)screen->columns}, ' ', t->menu_bar);

    for(unsigned i = 0; i < bar->count; i++)
    {
        bool    on     = (int)i == highlighted;
        uint8_t normal = on ? t->menu_selected : t->menu_bar;
        uint8_t hot    = letters ? (on ? t->menu_selected_hotkey : t->menu_hotkey) : normal;
        int     column = title_column(bar, i);

        tui_put(screen, bar->row, column, ' ', normal);
        column += 1 + tui_label(screen, bar->row, column + 1, bar->menus[i].label, normal, hot);
        tui_put(screen, bar->row, column, ' ', normal);
    }
}

/** The menu whose title is at @p column of the bar, or -1. */
static int title_at(const tui_menu_bar *bar, int column)
{
    for(unsigned i = 0; i < bar->count; i++)
        if(column >= title_column(bar, i) && column < title_column(bar, i) + tui_label_width(bar->menus[i].label) + 2)
            return (int)i;

    return -1;
}

static int menu_of_letter(const tui_menu_bar *bar, uint16_t key)
{
    char letter = (char)(key >= 'a' && key <= 'z' ? key - 32 : key);

    for(unsigned i = 0; i < bar->count && key < 0x100; i++)
        if(tui_label_hotkey(bar->menus[i].label) == letter) return (int)i;

    return -1;
}

bool tui_menu_opens(const tui_menu_bar *bar, const tui_event *event)
{
    if(event->kind == TUI_EVENT_MOUSE)
        return event->pressed && event->row == bar->row && title_at(bar, event->column) >= 0;

    if(event->kind != TUI_EVENT_KEY) return false;

    // F10 alone: Shift, Ctrl and Alt with it are the program's keys.
    if(event->key == TUI_KEY_ALT || (event->key == TUI_KEY_F1 + 9 && !event->modifiers)) return true;

    return (event->modifiers & TUI_MOD_ALT) && menu_of_letter(bar, event->key) >= 0;
}

/** Where a menu's box goes, inside its frame: the items, their width with the shortcuts. */
static tui_rect menu_box(const tui_screen *screen, const tui_menu_bar *bar, unsigned index)
{
    const tui_menu *menu  = &bar->menus[index];
    int             width = 0;

    for(unsigned i = 0; i < menu->count; i++)
    {
        int w = tui_label_width(menu->items[i].label) + 4;

        if(menu->items[i].shortcut) w += (int)strlen(menu->items[i].shortcut) + 3;
        if(w > width) width = w;
    }

    tui_rect box = {bar->row + 1, title_column(bar, index), (int)menu->count + 2, width + 2};

    // Kept on the screen, with room for the shadow.
    if(box.column + box.columns + 2 > (int)screen->columns) box.column = (int)screen->columns - box.columns - 2;
    if(box.column < 0) box.column = 0;

    return box;
}

static tui_rect with_shadow(tui_rect r) { return (tui_rect){r.row, r.column, r.rows + 1, r.columns + 2}; }

static void draw_menu(tui_screen *screen, const tui_menu_bar *bar, unsigned index, int selected)
{
    const tui_theme *t    = screen->theme;
    const tui_menu  *menu = &bar->menus[index];
    tui_rect         box  = menu_box(screen, bar, index);

    tui_fill(screen, box, ' ', t->menu_bar);
    tui_frame(screen, box, t->menu_bar, false, NULL, 0);
    tui_shadow(screen, box);

    for(unsigned i = 0; i < menu->count; i++)
    {
        const tui_menu_item *item = &menu->items[i];
        int                  row  = box.row + 1 + (int)i;

        if(item->flags & TUI_ITEM_SEPARATOR)
        {
            tui_put(screen, row, box.column, tui_line(screen, 0xC3), t->menu_bar);

            for(int c = 1; c < box.columns - 1; c++)
                tui_put(screen, row, box.column + c, tui_line(screen, 0xC4), t->menu_bar);

            tui_put(screen, row, box.column + box.columns - 1, tui_line(screen, 0xB4), t->menu_bar);
            continue;
        }

        bool    on       = (int)i == selected;
        bool    disabled = item->flags & TUI_ITEM_DISABLED;
        uint8_t normal   = on ? t->menu_selected : disabled ? t->menu_disabled : t->menu_bar;
        uint8_t hot      = disabled ? normal : on ? t->menu_selected_hotkey : t->menu_hotkey;

        tui_fill(screen, (tui_rect){row, box.column + 1, 1, box.columns - 2}, ' ', normal);

        // A check mark before checked items, as in MS-DOS's EDIT.
        if(item->flags & TUI_ITEM_CHECKED) tui_put(screen, row, box.column + 1, tui_line(screen, 0xFB), normal);

        tui_label(screen, row, box.column + 2, item->label, normal, hot);

        if(item->shortcut)
            tui_text(screen, row, box.column + box.columns - 2 - (int)strlen(item->shortcut), box.columns,
                     item->shortcut, normal, false);
    }
}

/** The next item from @p from in @p step's direction that is not a separator, or -1 when the menu has none. */
static int step_item(const tui_menu *menu, int from, int step)
{
    int count = (int)menu->count;

    for(int n = 0, at = from; n < count; n++)
    {
        at = (at + step + count) % count;

        if(!(menu->items[at].flags & TUI_ITEM_SEPARATOR)) return at;
    }

    return -1;
}

int tui_menu_run(tui_screen *screen, const tui_menu_bar *bar, const tui_event *event)
{
    if(!bar->count) return 0;

    int       current = 0, selected = -1;
    bool      open   = false;
    uint16_t *saved  = NULL;
    tui_rect  area   = {0};
    int       result = 0;
    tui_event e      = *event;
    bool      have   = true;
    bool      held   = false;  ///< A button pressed in the menus, whose release chooses or leaves.

    // Alt and a letter opens that menu at once; the mouse opens the one it is on.
    if(e.kind == TUI_EVENT_KEY && (e.modifiers & TUI_MOD_ALT) && menu_of_letter(bar, e.key) >= 0)
    {
        current = menu_of_letter(bar, e.key);
        open    = true;
        have    = false;
    }
    else if(e.kind == TUI_EVENT_MOUSE)
    {
        if(e.row == bar->row && title_at(bar, e.column) >= 0)
        {
            current = title_at(bar, e.column);
            open    = true;
            held    = (e.pressed & TUI_MOUSE_LEFT) != 0;
        }

        have = false;
    }
    else
        have = false;

    for(bool done = false; !done;)
    {
        if(saved)
        {
            tui_restore(screen, area, saved);
            saved = NULL;
        }

        tui_menu_bar_draw(screen, bar, current, !open);

        if(open)
        {
            const tui_menu *menu = &bar->menus[current];

            // A menu with nothing to choose has no item selected, -1.
            if(selected < 0 || (menu->items[selected].flags & TUI_ITEM_SEPARATOR)) selected = step_item(menu, -1, 1);

            area  = with_shadow(menu_box(screen, bar, (unsigned)current));
            saved = tui_save(screen, area);
            draw_menu(screen, bar, (unsigned)current, selected);
        }

        if(!have && !tui_event_next(screen, &e, true)) break;

        have = false;

        const tui_menu *menu  = &bar->menus[current];
        int             count = (int)bar->count;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            tui_rect box   = menu_box(screen, bar, (unsigned)current);
            int      title = e.row == bar->row ? title_at(bar, e.column) : -1;
            int      item  = open && e.row > box.row && e.row < box.row + box.rows - 1 && e.column > box.column &&
                                     e.column < box.column + box.columns - 1
                                 ? e.row - box.row - 1
                                 : -1;

            if(e.wheel || e.repeat) continue;

            // A press, or a drag: the title or the item under the pointer is highlighted.
            if(e.pressed || (e.buttons && !e.released))
            {
                if(e.pressed) held = true;

                if(title >= 0 && (title != current || !open))
                {
                    current  = title;
                    selected = -1;
                    open     = true;
                }
                else if(item >= 0 && !(menu->items[item].flags & TUI_ITEM_SEPARATOR))
                    selected = item;
                else if(title < 0 && item < 0 && e.pressed)
                    done = true;
            }
            else if(e.released && held)
            {
                // Let go on an item chooses it; on a title, the menu stays open; elsewhere, after a drag, it closes.
                // A release whose press the menus did not see, as the one that opened them from a status bar, is not
                // theirs.
                held = false;

                if(item >= 0)
                {
                    if(!(menu->items[item].flags & (TUI_ITEM_DISABLED | TUI_ITEM_SEPARATOR)))
                    {
                        result = menu->items[item].command;
                        done   = true;
                    }
                }
                else if(title < 0)
                    done = true;
            }

            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        switch(e.key)
        {
            case 27:
            case TUI_KEY_ALT:
                done = true;
                break;
            case TUI_KEY_F1 + 9:
                done = !e.modifiers;
                break;
            case TUI_KEY_LEFT:
                current  = (current + count - 1) % count;
                selected = -1;
                break;
            case TUI_KEY_RIGHT:
                current  = (current + 1) % count;
                selected = -1;
                break;
            case TUI_KEY_DOWN:
                if(!open)
                    open = true;
                else
                    selected = step_item(menu, selected, 1);
                break;
            case TUI_KEY_UP:
                if(open) selected = step_item(menu, selected, -1);
                break;
            case TUI_KEY_HOME:
                if(open) selected = step_item(menu, -1, 1);
                break;
            case TUI_KEY_END:
                if(open) selected = step_item(menu, 0, -1);
                break;
            case '\r':
                if(!open)
                    open = true;
                else if(selected >= 0 && !(menu->items[selected].flags & TUI_ITEM_DISABLED))
                {
                    result = menu->items[selected].command;
                    done   = true;
                }
                break;
            default:
            {
                // A letter: a menu's on the bar, an item's in an open menu.
                char letter = (char)(e.key >= 'a' && e.key <= 'z' ? e.key - 32 : e.key);

                if(!open || (e.modifiers & TUI_MOD_ALT))
                {
                    int m = menu_of_letter(bar, e.key);

                    if(m >= 0)
                    {
                        current  = m;
                        selected = -1;
                        open     = true;
                    }

                    break;
                }

                for(unsigned i = 0; i < menu->count && e.key < 0x100; i++)
                    if(tui_label_hotkey(menu->items[i].label) == letter &&
                       !(menu->items[i].flags & (TUI_ITEM_DISABLED | TUI_ITEM_SEPARATOR)))
                    {
                        result = menu->items[i].command;
                        done   = true;
                        break;
                    }

                break;
            }
        }
    }

    if(saved) tui_restore(screen, area, saved);

    tui_menu_bar_draw(screen, bar, -1, false);
    tui_flush(screen);
    return result;
}