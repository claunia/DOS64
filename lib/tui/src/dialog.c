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
 * @file dialog.c
 * @brief The text-mode user interface: dialogs, their controls, and message boxes.
 *
 * Tab and Shift-Tab move between the controls, and Alt with a control's letter, or the letter alone away from text
 * fields, goes to it: a button is pressed, a check box changes, a radio button is chosen, a label passes the focus to
 * the control after it. Enter presses the focused button, or else the default one; Esc the cancel button.
 *
 * With the mouse, pressing a control gives it the focus: a check box changes, a radio button is chosen, a list's item
 * is selected, and a button is pressed when the button is let go on it. A double click on a list's item presses the
 * default button. A list longer than its box has a scroll bar on its right edge, whose arrows scroll a line, the track
 * a page, and whose thumb can be dragged; the wheel scrolls the list under the pointer.
 */

#include <base/string.h>

#include <tui/tui.h>

/** Bytes of the character at @p at of a field's text: 2 for a double-byte code page's pair, else 1. */
static size_t char_length(const tui_screen *screen, const char *text, size_t at)
{ return tui_lead_byte(screen, (uint8_t)text[at]) && text[at + 1] ? 2 : 1; }

static tui_rect frame_of(const tui_screen *screen, const tui_dialog *d)
{
    tui_rect r = {d->row, d->column, d->rows, d->columns};

    if(r.row < 0) r.row = ((int)screen->rows - r.rows) / 2;
    if(r.column < 0) r.column = ((int)screen->columns - r.columns) / 2;

    return r;
}

static bool focusable(const tui_control *c)
{ return !c->disabled && c->kind != TUI_LABEL && c->kind != TUI_PROGRESS && c->kind != TUI_CANVAS; }

static int button_width(const tui_control *c) { return tui_label_width(c->label) + 4; }

/**
 * Gives control @p index the focus: a field that gets it from the keyboard, @p select, has its whole text selected, so
 * that typing replaces it, as in DOS's and Windows' dialogs; the field that had it keeps none.
 */
static void focus_on(tui_dialog *d, int index, bool select)
{
    if(d->focus >= 0 && d->focus < (int)d->count) d->controls[d->focus].select_all = false;

    d->focus = index;

    if(index >= 0 && index < (int)d->count && d->controls[index].kind == TUI_FIELD)
        d->controls[index].select_all = select && d->controls[index].text && d->controls[index].text[0];
}

/** Whether a list has more items than its box shows, and room for a scroll bar. */
static bool has_scroll_bar(const tui_control *c) { return c->height - 2 >= 3 && (int)c->count > c->height - 2; }

/** Where a list's thumb is on its track. */
static int list_thumb(const tui_control *c)
{
    int track = c->height - 4, last = (int)c->count - (c->height - 2);

    return last > 0 ? c->top * (track - 1) / last : 0;
}

static void draw_control(tui_screen *screen, const tui_dialog *d, tui_rect frame, const tui_control *c, bool focused)
{
    const tui_theme *t   = screen->theme;
    int              row = frame.row + 1 + c->row, column = frame.column + 1 + c->column;
    uint8_t          normal = d->error ? t->error : t->dialog, hot = d->error ? t->error_hotkey : t->dialog_hotkey;

    switch(c->kind)
    {
        case TUI_LABEL:
            tui_label(screen, row, column, c->label, normal, hot);
            break;
        case TUI_BUTTON:
        {
            uint8_t edge = focused ? t->button_focused : t->button;

            tui_put(screen, row, column, '<', edge);
            tui_put(screen, row, column + 1, ' ', t->button);
            tui_label(screen, row, column + 2, c->label, t->button, c->disabled ? t->button : t->button_hotkey);
            tui_put(screen, row, column + button_width(c) - 2, ' ', t->button);
            tui_put(screen, row, column + button_width(c) - 1, '>', edge);
            break;
        }
        case TUI_FIELD:
        {
            uint8_t attribute = focused ? t->field_focused : t->field;
            size_t  length    = base_strlen(c->text);
            size_t  need      = length >= (size_t)c->width ? length - (size_t)c->width + 1 : 0;
            size_t  skip      = 0;

            // Whole characters off the left: a double-byte code page's pairs are not cut.
            while(skip < need) skip += char_length(screen, c->text, skip);

            if(c->secret)
            {
                tui_fill(screen, (tui_rect){row, column, 1, c->width}, ' ', attribute);

                for(size_t i = skip; i < length; i++) tui_put(screen, row, column + (int)(i - skip), '*', attribute);
            }
            else
                tui_text(screen, row, column, c->width, c->text + skip, attribute, true);

            // Selected text shows in the field's colours swapped, over the text alone.
            if(focused && c->select_all && length > skip)
            {
                uint8_t inverted = (uint8_t)((attribute & 0x07) << 4 | (attribute >> 4 & 0x07));
                int     shown    = (int)(length - skip) < c->width ? (int)(length - skip) : c->width;

                for(int i = 0; i < shown; i++)
                    tui_put(screen, row, column + i,
                            (uint8_t)(screen->cells[row * screen->columns + column + i] & 0xFF), inverted);
            }

            if(focused)
                screen->backend.cursor(screen->backend.context, (unsigned)row, (unsigned)(column + length - skip),
                                       true);

            break;
        }
        case TUI_CHECK:
        case TUI_RADIO:
        {
            bool radio = c->kind == TUI_RADIO;

            tui_put(screen, row, column, radio ? '(' : '[', normal);
            tui_put(screen, row, column + 1, c->checked ? (radio ? 0x07 : 'X') : ' ', normal);
            tui_put(screen, row, column + 2, radio ? ')' : ']', normal);
            tui_put(screen, row, column + 3, ' ', normal);
            tui_label(screen, row, column + 4, c->label, normal, c->disabled ? normal : hot);

            if(focused) screen->backend.cursor(screen->backend.context, (unsigned)row, (unsigned)(column + 1), true);

            break;
        }
        case TUI_LIST:
        {
            tui_rect box = {row, column, c->height, c->width};

            tui_fill(screen, box, ' ', t->list);
            tui_frame(screen, box, t->list, false, NULL, 0);

            int shown = c->height - 2;

            for(int i = 0; i < shown && c->top + i < (int)c->count; i++)
            {
                int     at        = c->top + i;
                uint8_t attribute = at == c->selected ? (focused ? t->list_selected : t->field) : t->list;

                tui_put(screen, row + 1 + i, column + 1, ' ', attribute);

                if(c->checks)
                {
                    tui_put(screen, row + 1 + i, column + 2, '[', attribute);
                    tui_put(screen, row + 1 + i, column + 3, c->checks[at] ? 'X' : ' ', attribute);
                    tui_put(screen, row + 1 + i, column + 4, ']', attribute);
                    tui_put(screen, row + 1 + i, column + 5, ' ', attribute);
                    tui_text(screen, row + 1 + i, column + 6, c->width - 7, c->items[at], attribute, true);
                }
                else
                    tui_text(screen, row + 1 + i, column + 2, c->width - 3, c->items[at], attribute, true);
            }

            // The scroll bar, on the right edge: arrows, and the thumb on the track.
            if(has_scroll_bar(c))
            {
                int right = column + c->width - 1, track = shown - 2, thumb = list_thumb(c);

                tui_put(screen, row + 1, right, 0x18, t->list);
                tui_put(screen, row + shown, right, 0x19, t->list);

                for(int r = 0; r < track; r++)
                    tui_put(screen, row + 2 + r, right, tui_line(screen, r == thumb ? 0xDB : 0xB0), t->list);
            }

            if(c->label) tui_label(screen, row - 1, column, c->label, normal, hot);

            break;
        }
        case TUI_CANVAS:
            if(c->paint) c->paint(screen, row, column, c->width, c->height, c->context);

            break;
        case TUI_PROGRESS:
        {
            uint64_t done = c->maximum ? c->value * (uint64_t)c->width / c->maximum : 0;

            if(done > (uint64_t)c->width) done = (uint64_t)c->width;

            // Code page 437's full block for what is done, a light shade for the rest.
            for(int i = 0; i < c->width; i++)
                tui_put(screen, row, column + i, tui_line(screen, (uint64_t)i < done ? 0xDB : 0xB0),
                        (uint64_t)i < done ? t->progress_done : t->progress);

            break;
        }
    }
}

void tui_dialog_draw(tui_screen *screen, tui_dialog *d)
{
    const tui_theme *t     = screen->theme;
    tui_rect         frame = frame_of(screen, d);
    uint8_t          body  = d->error ? t->error : t->dialog;

    screen->backend.cursor(screen->backend.context, 0, 0, false);
    tui_fill(screen, frame, ' ', body);
    tui_frame(screen, frame, body, false, d->title, d->error ? t->error : t->dialog_title);
    tui_shadow(screen, frame);

    // The focused control last, so that the cursor stays where it is.
    for(unsigned i = 0; i < d->count; i++)
        if((int)i != d->focus) draw_control(screen, d, frame, &d->controls[i], false);

    if(d->focus >= 0 && d->focus < (int)d->count) draw_control(screen, d, frame, &d->controls[d->focus], true);
}

static tui_rect saved_area(const tui_screen *screen, const tui_dialog *d)
{
    tui_rect frame = frame_of(screen, d);

    return (tui_rect){frame.row, frame.column, frame.rows + 1, frame.columns + 2};
}

uint16_t *tui_dialog_show(tui_screen *screen, tui_dialog *d)
{
    uint16_t *saved = tui_save(screen, saved_area(screen, d));

    tui_dialog_draw(screen, d);
    tui_flush(screen);
    return saved;
}

void tui_dialog_hide(tui_screen *screen, tui_dialog *d, uint16_t *saved)
{
    tui_restore(screen, saved_area(screen, d), saved);
    screen->backend.cursor(screen->backend.context, 0, 0, false);
    tui_flush(screen);
}

static int next_focus(const tui_dialog *d, int from, int step)
{
    int count = (int)d->count;

    for(int n = 0, at = from; n < count; n++)
    {
        at = (at + step + count) % count;

        if(focusable(&d->controls[at])) return at;
    }

    return from;
}

/** Chooses radio button @p index, clearing the others of its group. */
static void choose_radio(tui_dialog *d, int index)
{
    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_RADIO && d->controls[i].group == d->controls[index].group)
            d->controls[i].checked = (int)i == index;
}

/** The radio button of the same group after or before @p index. */
static int step_radio(const tui_dialog *d, int index, int step)
{
    int count = (int)d->count;

    for(int n = 0, at = index; n < count; n++)
    {
        at = (at + step + count) % count;

        const tui_control *c = &d->controls[at];

        if(c->kind == TUI_RADIO && c->group == d->controls[index].group && !c->disabled) return at;
    }

    return index;
}

/**
 * Typing and Backspace in a field. In a double-byte code page a lead byte needs room for its trail byte, and Backspace
 * takes a pair whole; a lead byte left without its trail byte goes when the next key cannot be one.
 */
static void edit_field(const tui_screen *screen, tui_control *c, const tui_event *e)
{
    size_t length = base_strlen(c->text), last = 0;

    for(size_t i = 0; i < length; i += char_length(screen, c->text, i)) last = i;

    bool lone_lead = length && tui_lead_byte(screen, (uint8_t)c->text[last]) && last + 1 == length;

    if(lone_lead && (e->key < 0x40 || e->key >= 0x100))
    {
        c->text[--length] = '\0';

        if(e->key == 8) return;

        for(size_t i = last = 0; i < length; i += char_length(screen, c->text, i)) last = i;
    }

    if(e->key == 8 && length)
        c->text[last] = '\0';
    else if(e->key >= ' ' && e->key < 0x100 && e->key != 127 &&
            length + (tui_lead_byte(screen, (uint8_t)e->key) && !lone_lead ? 2 : 1) < c->size)
    {
        c->text[length]     = (char)e->key;
        c->text[length + 1] = '\0';
    }
}

static void move_list(tui_control *c, int to)
{
    int shown = c->height - 2;

    if(to >= (int)c->count) to = (int)c->count - 1;
    if(to < 0) to = 0;

    c->selected = to;

    if(c->selected < c->top) c->top = c->selected;
    if(c->selected >= c->top + shown) c->top = c->selected - shown + 1;
}

/** What @p e does to the control with the focus; true when it was used. */
/** A character in lower case, for ASCII's letters. */
static char fold(unsigned key) { return (char)(key >= 'A' && key <= 'Z' ? key + 32 : key); }

static bool control_key(const tui_screen *screen, tui_dialog *d, tui_control *c, const tui_event *e)
{
    int shown = c->height - 2;

    switch(c->kind)
    {
        case TUI_FIELD:
            if(e->key == 8 || (e->key >= ' ' && e->key < 0x100 && !(e->modifiers & TUI_MOD_ALT)))
            {
                // The text selected goes: Backspace leaves the field empty, a character takes its place.
                if(c->select_all)
                {
                    c->select_all = false;
                    c->text[0]    = '\0';

                    if(e->key == 8) return true;
                }

                edit_field(screen, c, e);
                return true;
            }

            return false;
        case TUI_CHECK:
            if(e->key != ' ') return false;

            c->checked = !c->checked;
            return true;
        case TUI_RADIO:
            if(e->key == TUI_KEY_UP || e->key == TUI_KEY_LEFT || e->key == TUI_KEY_DOWN || e->key == TUI_KEY_RIGHT)
            {
                int to = step_radio(d, d->focus, e->key == TUI_KEY_UP || e->key == TUI_KEY_LEFT ? -1 : 1);

                d->focus = to;
                choose_radio(d, to);
                return true;
            }

            if(e->key != ' ') return false;

            choose_radio(d, d->focus);
            return true;
        case TUI_LIST:
            switch(e->key)
            {
                case TUI_KEY_UP:
                    move_list(c, c->selected - 1);
                    return true;
                case TUI_KEY_DOWN:
                    move_list(c, c->selected + 1);
                    return true;
                case TUI_KEY_PAGE_UP:
                    move_list(c, c->selected - shown);
                    return true;
                case TUI_KEY_PAGE_DOWN:
                    move_list(c, c->selected + shown);
                    return true;
                case TUI_KEY_HOME:
                    move_list(c, 0);
                    return true;
                case TUI_KEY_END:
                    move_list(c, (int)c->count - 1);
                    return true;
                case ' ':
                    if(!c->checks || !c->count) return false;

                    c->checks[c->selected] = !c->checks[c->selected];
                    return true;
                default:
                {
                    // A letter or digit goes to the next item that starts with it, past blanks and symbols as $P's
                    // $, round to the first; with none, the key is a hotkey.
                    char wanted = fold(e->key);

                    if(e->key >= 0x80 || !((wanted >= 'a' && wanted <= 'z') || (wanted >= '0' && wanted <= '9')))
                        return false;

                    for(unsigned step = 1; step <= c->count; step++)
                    {
                        int         i    = (int)((unsigned)(c->selected + (int)step) % c->count);
                        const char *item = c->items[i];

                        while(*item && !((fold((unsigned char)*item) >= 'a' && fold((unsigned char)*item) <= 'z') ||
                                         (*item >= '0' && *item <= '9')))
                            item++;

                        if(fold((unsigned char)*item) == wanted)
                        {
                            move_list(c, i);
                            return true;
                        }
                    }

                    return false;
                }
            }
        default:
            return false;
    }
}

/** Goes to the control with letter @p letter; the id of the button pressed, or -2 when none was. */
static int hotkey(tui_dialog *d, char letter, bool *found)
{
    *found = false;

    for(unsigned i = 0; i < d->count; i++)
    {
        tui_control *c = &d->controls[i];

        if(!c->label || c->disabled || tui_label_hotkey(c->label) != letter) continue;

        *found = true;

        if(c->kind == TUI_LABEL)
        {
            focus_on(d, next_focus(d, (int)i, 1), true);
            return -2;
        }

        focus_on(d, (int)i, true);

        if(c->kind == TUI_BUTTON) return c->id;
        if(c->kind == TUI_CHECK) c->checked = !c->checked;
        if(c->kind == TUI_RADIO) choose_radio(d, (int)i);

        return -2;
    }

    return -2;
}

/** The control at a cell of the screen that the mouse can use, or -1. */
static int control_at(const tui_dialog *d, tui_rect frame, int row, int column)
{
    for(unsigned i = 0; i < d->count; i++)
    {
        const tui_control *m   = &d->controls[i];
        int                top = frame.row + 1 + m->row, left = frame.column + 1 + m->column;
        int                width  = m->kind == TUI_BUTTON                          ? button_width(m)
                                    : m->kind == TUI_CHECK || m->kind == TUI_RADIO ? tui_label_width(m->label) + 4
                                                                                   : m->width;
        int                height = m->kind == TUI_LIST ? m->height : 1;

        if(focusable(m) && row >= top && row < top + height && column >= left && column < left + width) return (int)i;
    }

    return -1;
}

/** Scrolls a list by @p lines without moving its selection. */
static void scroll_list(tui_control *c, int lines)
{
    int last = (int)c->count - (c->height - 2);

    c->top += lines;

    if(c->top > last) c->top = last;
    if(c->top < 0) c->top = 0;
}

/** The id of the default button, or -2 when there is none. */
static int default_id(const tui_dialog *d)
{
    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_BUTTON && d->controls[i].is_default && !d->controls[i].disabled)
            return d->controls[i].id;

    return -2;
}

/**
 * A mouse event on a list, @p row and @p column inside its box: its items are selected, its scroll bar scrolls it.
 * @p dragging becomes the list's index while its thumb is dragged. Returns the default button's id on a double click.
 */
static int list_mouse(tui_dialog *d, tui_rect frame, int index, const tui_event *e, int *dragging)
{
    tui_control *c   = &d->controls[index];
    int          top = frame.row + 1 + c->row, left = frame.column + 1 + c->column, shown = c->height - 2;
    int          line = e->row - top - 1;

    if(*dragging == index)
    {
        int track = shown - 2, last = (int)c->count - shown, at = e->row - top - 2;

        if(track > 1) c->top = (at < 0 ? 0 : at >= track ? track - 1 : at) * last / (track - 1);

        return -2;
    }

    if(has_scroll_bar(c) && e->column == left + c->width - 1)
    {
        if(line < 0 || line >= shown) return -2;

        if(line == 0)
            scroll_list(c, -1);
        else if(line == shown - 1)
            scroll_list(c, 1);
        else if(line - 1 == list_thumb(c) && e->pressed)
            *dragging = index;
        else if(line - 1 != list_thumb(c))
            scroll_list(c, line - 1 < list_thumb(c) ? -shown : shown);

        return -2;
    }

    if(e->repeat || line < 0 || line >= shown || c->top + line >= (int)c->count) return -2;

    move_list(c, c->top + line);

    // A click on an item's check box checks it, or clears it.
    if(c->checks && e->pressed && e->column >= left + 2 && e->column <= left + 4)
    {
        c->checks[c->selected] = !c->checks[c->selected];
        return -2;
    }

    return e->double_click && !c->checks ? default_id(d) : -2;
}

/**
 * What a mouse event does to the dialog, over control @p hit or none (-1). @p armed is the button pressed and not yet
 * let go of, which is pressed when it is let go of over it. Returns a button's id when one was pressed, else -2.
 */
static int mouse(tui_dialog *d, tui_rect frame, int hit, const tui_event *e, int *armed, int *dragging)
{
    tui_control *m = hit >= 0 ? &d->controls[hit] : NULL;

    // The wheel scrolls the list under the pointer, three lines a step.
    if(e->wheel)
    {
        if(m && m->kind == TUI_LIST) scroll_list(m, 3 * e->wheel);

        return -2;
    }

    if(e->released & TUI_MOUSE_LEFT)
    {
        int pressed = *armed >= 0 && hit == *armed ? d->controls[*armed].id : -2;

        *armed    = -1;
        *dragging = -1;
        return pressed;
    }

    if(!(e->buttons & TUI_MOUSE_LEFT)) return -2;

    // Held: a list's items and scroll bar follow the pointer; nothing else does.
    if(!(e->pressed & TUI_MOUSE_LEFT))
    {
        if(*dragging >= 0) return list_mouse(d, frame, *dragging, e, dragging);

        if(m && hit == d->focus && m->kind == TUI_LIST) return list_mouse(d, frame, hit, e, dragging);

        return -2;
    }

    if(!m) return -2;

    focus_on(d, hit, false);

    switch(m->kind)
    {
        case TUI_BUTTON:
            *armed = hit;
            break;
        case TUI_CHECK:
            m->checked = !m->checked;
            break;
        case TUI_RADIO:
            choose_radio(d, hit);
            break;
        case TUI_LIST:
            return list_mouse(d, frame, hit, e, dragging);
        default:
            break;
    }

    return -2;
}

static int cancel_id(const tui_dialog *d)
{
    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_BUTTON && d->controls[i].is_cancel) return d->controls[i].id;

    return -1;
}

int tui_dialog_run(tui_screen *screen, tui_dialog *d)
{
    tui_rect  frame  = frame_of(screen, d);
    uint16_t *saved  = tui_save(screen, saved_area(screen, d));
    int       result = -2;
    int       armed = -1, dragging = -1;  ///< The button pressed with the mouse, and the list whose thumb is dragged.

    if(d->focus < 0 || d->focus >= (int)d->count || !focusable(&d->controls[d->focus])) d->focus = next_focus(d, -1, 1);

    while(result == -2)
    {
        tui_event e;

        tui_dialog_draw(screen, d);

        if(!tui_event_next(screen, &e, true))
        {
            result = cancel_id(d);
            break;
        }

        tui_control *c = d->focus >= 0 && d->focus < (int)d->count ? &d->controls[d->focus] : NULL;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            int hit = control_at(d, frame, e.row, e.column);

            result = mouse(d, frame, hit, &e, &armed, &dragging);
            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        // The dialog's own keys come before the controls'.
        bool own = false;

        for(unsigned i = 0; i < d->key_count && !own; i++)
            if(d->keys[i].key == e.key)
            {
                result = d->keys[i].id;
                own    = true;
            }

        if(own) break;

        if(e.key == '\t')
        {
            focus_on(d, next_focus(d, d->focus, 1), true);
            continue;
        }

        if(e.key == TUI_KEY_BACKTAB)
        {
            focus_on(d, next_focus(d, d->focus, -1), true);
            continue;
        }

        if(e.key == 27)
        {
            result = cancel_id(d);
            break;
        }

        if(e.key == '\r')
        {
            if(c && c->kind == TUI_BUTTON)
            {
                result = c->id;
                continue;
            }

            for(unsigned i = 0; i < d->count; i++)
                if(d->controls[i].kind == TUI_BUTTON && d->controls[i].is_default && !d->controls[i].disabled)
                    result = d->controls[i].id;

            continue;
        }

        if(e.key == ' ' && c && c->kind == TUI_BUTTON)
        {
            result = c->id;
            continue;
        }

        // Alt and a letter always; a letter alone where it is not typed into a field.
        bool alt = e.modifiers & TUI_MOD_ALT;

        if(c && !alt && control_key(screen, d, c, &e)) continue;

        if(e.key < 0x100 && (alt || !c || c->kind != TUI_FIELD))
        {
            bool found;
            char letter = (char)(e.key >= 'a' && e.key <= 'z' ? e.key - 32 : e.key);
            int  id     = hotkey(d, letter, &found);

            if(found && id != -2) result = id;

            continue;
        }

        // Arrows move between buttons, as they sit in a row.
        if(c && c->kind == TUI_BUTTON && (e.key == TUI_KEY_LEFT || e.key == TUI_KEY_RIGHT))
            focus_on(d, next_focus(d, d->focus, e.key == TUI_KEY_LEFT ? -1 : 1), true);
    }

    tui_restore(screen, saved_area(screen, d), saved);
    screen->backend.cursor(screen->backend.context, 0, 0, false);
    tui_flush(screen);
    return result;
}

// ----- Message boxes

#define MESSAGE_LINES   16
#define MESSAGE_BUTTONS 4

int tui_message(tui_screen *screen, const char *title, const char *text, const char *buttons, bool error)
{
    tui_control controls[MESSAGE_LINES + MESSAGE_BUTTONS];
    char        lines[MESSAGE_LINES][160], labels[MESSAGE_BUTTONS][24];
    unsigned    line_count = 0, button_count = 0;
    int         width = title ? (int)base_strlen(title) + 4 : 0;

    base_memset(controls, 0, sizeof(controls));

    for(const char *p = text; *p && line_count < MESSAGE_LINES;)
    {
        size_t n = 0;

        while(p[n] && p[n] != '\n') n++;

        // Each ampersand doubled: the text is shown as it is, with no letters to press.
        size_t kept = 0, shown = 0;

        for(size_t i = 0; i < n && kept + 3 < sizeof(lines[0]) && shown < 76; i++, shown++)
        {
            // A pair of a double-byte code page whole or not at all.
            if(tui_lead_byte(screen, (uint8_t)p[i]) && i + 1 < n)
            {
                if(shown + 2 > 76 || kept + 4 >= sizeof(lines[0])) break;

                lines[line_count][kept++] = p[i++];
                shown++;
            }

            if(p[i] == '&') lines[line_count][kept++] = '&';

            lines[line_count][kept++] = p[i];
        }

        lines[line_count][kept] = '\0';

        if((int)shown > width) width = (int)shown;

        line_count++;
        p += n + (p[n] == '\n');
    }

    for(const char *p = buttons; *p && button_count < MESSAGE_BUTTONS;)
    {
        size_t n = 0;

        while(p[n] && p[n] != '|') n++;

        size_t kept = n < sizeof(labels[0]) - 1 ? n : sizeof(labels[0]) - 1;

        base_memcpy(labels[button_count], p, kept);
        labels[button_count++][kept] = '\0';
        p += n + (p[n] == '|');
    }

    // The buttons in a row, two blanks apart, centred under the text.
    int row_width = 0;

    for(unsigned i = 0; i < button_count; i++) row_width += tui_label_width(labels[i]) + 4 + (i ? 2 : 0);

    if(row_width > width) width = row_width;

    int      inner = width + 4;
    unsigned count = 0;

    for(unsigned i = 0; i < line_count; i++)
    {
        int length = tui_label_width(lines[i]);

        controls[count++] =
            (tui_control){.kind = TUI_LABEL, .row = (int)i + 1, .column = (inner - length) / 2, .label = lines[i]};
    }

    for(int i = 0, column = (inner - row_width) / 2; i < (int)button_count; i++)
    {
        controls[count++] = (tui_control){.kind       = TUI_BUTTON,
                                          .row        = (int)line_count + 2,
                                          .column     = column,
                                          .label      = labels[i],
                                          .id         = i,
                                          .is_default = i == 0,
                                          .is_cancel  = i == (int)button_count - 1};
        column += tui_label_width(labels[i]) + 6;
    }

    tui_dialog dialog = {.title    = title,
                         .row      = -1,
                         .column   = -1,
                         .rows     = (int)line_count + 5,
                         .columns  = inner + 2,
                         .controls = controls,
                         .count    = count,
                         .focus    = (int)line_count,
                         .error    = error};

    return tui_dialog_run(screen, &dialog);
}