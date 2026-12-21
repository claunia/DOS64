// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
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

#include <string.h>

#include <tui/tui.h>

/** Bytes of the character at @p at of a field's text: 2 for a double-byte code page's pair, else 1. */
static size_t char_length(const tui_screen *screen, const char *text, size_t at)
{ return tui_lead_byte(screen, (uint8_t)text[at]) && (uint8_t)text[at + 1] >= 0x40 ? 2 : 1; }

/** Where the character holding byte @p at of a field's text starts; the text's end past it. */
static size_t char_start(const tui_screen *screen, const char *text, size_t at)
{
    size_t length = strlen(text), i = 0;

    if(at >= length) return length;

    while(i + char_length(screen, text, i) <= at) i += char_length(screen, text, i);

    return i;
}

/** Where the character before byte @p at of a field's text starts, @p at being one's start, or 0. */
static size_t char_before(const tui_screen *screen, const char *text, size_t at)
{
    size_t start = 0;

    for(size_t i = 0; i < at; i += char_length(screen, text, i)) start = i;

    return start;
}

/**
 * Keeps a field's cursor on a character of its text and in sight: the text scrolls by whole characters, showing as
 * much of it as the field holds, with a cell for the cursor after it.
 */
static void fit_field(const tui_screen *screen, tui_control *c)
{
    size_t length = strlen(c->text), width = c->width > 1 ? (size_t)c->width : 1;
    size_t full = length >= width ? length - width + 1 : 0, at = 0;

    c->cursor = char_start(screen, c->text, c->cursor);

    if(c->first > c->cursor) c->first = c->cursor;
    if(c->cursor >= c->first + width) c->first = c->cursor - width + 1;
    if(c->first > full) c->first = full;

    while(at < c->first) at += char_length(screen, c->text, at);

    c->first = at;
}

static tui_rect frame_of(const tui_screen *screen, const tui_dialog *d)
{
    tui_rect r = {d->row, d->column, d->rows, d->columns};

    if(r.row < 0) r.row = ((int)screen->rows - r.rows) / 2;
    if(r.column < 0) r.column = ((int)screen->columns - r.columns) / 2;

    return r;
}

static bool focusable(const tui_control *c)
{ return !c->disabled && c->kind != TUI_LABEL && c->kind != TUI_PROGRESS && c->kind != TUI_CANVAS; }

/** A button's cells: its width, or its label's with "< " and " >". */
static int button_width(const tui_control *c) { return c->width > 0 ? c->width : tui_label_width(c->label) + 4; }

/** Writes a label in at most @p width cells, or whole when @p width is 0. */
static void draw_label(tui_screen *screen, int row, int column, int width, const char *label, uint8_t attribute,
                       uint8_t hot)
{
    char clipped[256];
    int  cells = 0;

    if(width <= 0 || tui_label_width(label) <= width)
    {
        tui_label(screen, row, column, label, attribute, hot);
        return;
    }

    // Whole characters, each with its '&' if it has one, while they fit.
    size_t kept = 0;

    for(const char *p = label; *p;)
    {
        size_t      mark  = *p == '&' && p[1] ? 1 : 0;
        const char *shown = p + mark;
        size_t      bytes = tui_lead_byte(screen, (uint8_t)shown[0]) && (uint8_t)shown[1] >= 0x40 ? 2 : 1;

        if(cells + (int)bytes > width || kept + mark + bytes >= sizeof(clipped)) break;

        memcpy(clipped + kept, p, mark + bytes);
        kept += mark + bytes;
        cells += (int)bytes;
        p += mark + bytes;
    }

    clipped[kept] = '\0';
    tui_label(screen, row, column, clipped, attribute, hot);
}

/**
 * Gives control @p index the focus: a field that gets it from the keyboard, @p select, has its whole text selected, so
 * that typing replaces it, as in DOS's and Windows' dialogs, and its cursor at the end; the field that had it keeps
 * none.
 */
static void focus_on(tui_dialog *d, int index, bool select)
{
    if(d->focus >= 0 && d->focus < (int)d->count) d->controls[d->focus].select_all = false;

    d->focus = index;

    if(index < 0 || index >= (int)d->count || d->controls[index].kind != TUI_FIELD || !d->controls[index].text) return;

    tui_control *c = &d->controls[index];

    c->select_all = select && c->text[0];

    if(select) c->cursor = strlen(c->text);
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
            draw_label(screen, row, column, c->width, c->label, normal, hot);
            break;
        case TUI_BUTTON:
        {
            uint8_t edge  = focused ? t->button_focused : t->button;
            int     width = button_width(c), inside = width - 2, label = tui_label_width(c->label);

            // The label centred between the edges, as "<  OK  >" in a button wider than it.
            tui_put(screen, row, column, '<', edge);
            tui_fill(screen, (tui_rect){row, column + 1, 1, inside}, ' ', t->button);
            draw_label(screen, row, column + 1 + (label < inside ? (inside - label) / 2 : 0), inside, c->label,
                       t->button, c->disabled ? t->button : t->button_hotkey);
            tui_put(screen, row, column + width - 1, '>', edge);
            break;
        }
        case TUI_FIELD:
        {
            uint8_t attribute = focused ? t->field_focused : t->field;
            size_t  length    = strlen(c->text);
            size_t  skip      = c->first <= length ? c->first : length;

            if(c->secret)
            {
                tui_fill(screen, (tui_rect){row, column, 1, c->width}, ' ', attribute);

                for(size_t i = skip; i < length && (int)(i - skip) < c->width; i++)
                    tui_put(screen, row, column + (int)(i - skip), '*', attribute);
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

            if(focused && c->cursor >= skip) tui_cursor(screen, row, column + (int)(c->cursor - skip), true);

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

            if(focused) tui_cursor(screen, row, column + 1, true);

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

    tui_cursor(screen, 0, 0, false);
    tui_fill(screen, frame, ' ', body);
    tui_frame(screen, frame, body, false, d->title, d->error ? t->error : t->dialog_title);
    tui_shadow(screen, frame);

    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_FIELD && d->controls[i].text) fit_field(screen, &d->controls[i]);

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
    tui_cursor(screen, 0, 0, false);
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

/** Whether Insert, held with @p modifiers, toggles overtype: alone, as Shift and Ctrl with it are other keys. */
static bool toggles_overtype(unsigned key, uint8_t modifiers)
{ return key == TUI_KEY_INSERT && !(modifiers & (TUI_MOD_SHIFT | TUI_MOD_CTRL | TUI_MOD_ALT)); }

/**
 * Whether a field with the focus takes @p e before the dialog's own keys: the keys it edits with, without Ctrl or Alt,
 * which are characters, Left, Right, Home, End, Backspace, Del and Insert.
 */
static bool field_edits(const tui_event *e)
{
    unsigned key = e->key;

    if(e->modifiers & (TUI_MOD_CTRL | TUI_MOD_ALT)) return false;

    return (key >= ' ' && key < 0x100) || key == 8 || key == TUI_KEY_LEFT || key == TUI_KEY_RIGHT ||
           key == TUI_KEY_HOME || key == TUI_KEY_END || key == TUI_KEY_DELETE || toggles_overtype(key, e->modifiers);
}

/**
 * Puts a character of @p count bytes, one or a double-byte code page's pair, in a field's text at @p at, or over the
 * character there, a pair whole, while the screen overtypes; at the end of the text it is added either way. Returns
 * where the cursor goes after it, or @p at when the text has no room for it.
 */
static size_t put_character(const tui_screen *screen, tui_control *c, size_t at, const char *bytes, size_t count)
{
    size_t length = strlen(c->text);
    size_t over   = screen->overtype && at < length ? char_length(screen, c->text, at) : 0;

    if(length - over + count >= c->size) return at;

    memmove(c->text + at + count, c->text + at + over, length - at - over + 1);
    memcpy(c->text + at, bytes, count);
    return at + count;
}

/** Whether a field's text has room for a character of @p count bytes at @p at, as put_character() puts it. */
static bool has_room(const tui_screen *screen, const tui_control *c, size_t at, size_t count)
{
    size_t length = strlen(c->text);
    size_t over   = screen->overtype && at < length ? char_length(screen, c->text, at) : 0;

    return length - over + count < c->size;
}

/**
 * A key in a field: the arrows, Home and End move the cursor, Backspace takes the character before it and Del the one
 * at it, Insert toggles the screen's overtype, and a character is put in at it, or over the one there while
 * overtyping. In a double-byte code page a lead byte waits in @p lead for its trail byte, and needs room for both; it
 * goes when the next key cannot be one. True when the field used the key.
 */
static bool field_key(tui_screen *screen, tui_control *c, const tui_event *e, int *lead)
{
    unsigned key     = e->key;
    bool     typed   = key >= ' ' && key < 0x100 && !(e->modifiers & TUI_MOD_ALT);
    bool     moves   = key == TUI_KEY_LEFT || key == TUI_KEY_RIGHT || key == TUI_KEY_HOME || key == TUI_KEY_END;
    bool     erases  = key == 8 || key == TUI_KEY_DELETE;
    int      waiting = *lead;

    *lead = -1;

    // Insert keeps the selection, as it changes no text.
    if(toggles_overtype(key, e->modifiers))
    {
        screen->overtype = !screen->overtype;
        return true;
    }

    if(!typed && !moves && !erases) return false;

    // The text selected goes: Backspace and Del leave the field empty, a character takes its place. A move ends the
    // selection, at its start or its end.
    if(c->select_all)
    {
        c->select_all = false;

        if(moves)
        {
            c->cursor = key == TUI_KEY_LEFT || key == TUI_KEY_HOME ? 0 : strlen(c->text);
            return true;
        }

        if(waiting < 0)
        {
            c->text[0] = '\0';
            c->cursor  = 0;

            if(erases) return true;
        }
    }

    size_t length = strlen(c->text), at = char_start(screen, c->text, c->cursor);

    if(waiting >= 0 && typed && key >= 0x40)
    {
        char pair[2] = {(char)waiting, (char)key};

        c->cursor = put_character(screen, c, at, pair, 2);
        return true;
    }

    switch(key)
    {
        case TUI_KEY_LEFT:
            at = char_before(screen, c->text, at);
            break;
        case TUI_KEY_RIGHT:
            if(at < length) at += char_length(screen, c->text, at);
            break;
        case TUI_KEY_HOME:
            at = 0;
            break;
        case TUI_KEY_END:
            at = length;
            break;
        case 8:
            if(at)
            {
                size_t from = char_before(screen, c->text, at);

                memmove(c->text + from, c->text + at, length - at + 1);
                at = from;
            }
            break;
        case TUI_KEY_DELETE:
            if(at < length)
            {
                size_t n = char_length(screen, c->text, at);

                memmove(c->text + at, c->text + at + n, length - at - n + 1);
            }
            break;
        default:
            if(key == 127) break;

            if(tui_lead_byte(screen, (uint8_t)key))
            {
                if(has_room(screen, c, at, 2)) *lead = (int)key;
            }
            else
            {
                char single = (char)key;

                at = put_character(screen, c, at, &single, 1);
            }
            break;
    }

    c->cursor = at;
    return true;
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

static bool control_key(tui_screen *screen, tui_dialog *d, tui_control *c, const tui_event *e, int *lead)
{
    int shown = c->height - 2;

    switch(c->kind)
    {
        case TUI_FIELD:
            return field_key(screen, c, e, lead);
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

/** Goes to the control with letter @p letter; the button pressed, or -1. */
static int hotkey(tui_dialog *d, char letter)
{
    for(unsigned i = 0; i < d->count; i++)
    {
        tui_control *c = &d->controls[i];

        if(!c->label || c->disabled || tui_label_hotkey(c->label) != letter) continue;

        if(c->kind == TUI_LABEL)
        {
            focus_on(d, next_focus(d, (int)i, 1), true);
            return -1;
        }

        focus_on(d, (int)i, true);

        if(c->kind == TUI_BUTTON) return (int)i;
        if(c->kind == TUI_CHECK) c->checked = !c->checked;
        if(c->kind == TUI_RADIO) choose_radio(d, (int)i);

        return -1;
    }

    return -1;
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

/** The default button, the first if there are several, that is not disabled; -1 when there is none. */
static int default_button(const tui_dialog *d)
{
    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_BUTTON && d->controls[i].is_default && !d->controls[i].disabled) return (int)i;

    return -1;
}

/**
 * A mouse event on a list, @p row and @p column inside its box: its items are selected, its scroll bar scrolls it.
 * @p dragging becomes the list's index while its thumb is dragged. Returns the default button on a double click, else
 * -1.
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

        return -1;
    }

    if(has_scroll_bar(c) && e->column == left + c->width - 1)
    {
        if(line < 0 || line >= shown) return -1;

        if(line == 0)
            scroll_list(c, -1);
        else if(line == shown - 1)
            scroll_list(c, 1);
        else if(line - 1 == list_thumb(c) && e->pressed)
            *dragging = index;
        else if(line - 1 != list_thumb(c))
            scroll_list(c, line - 1 < list_thumb(c) ? -shown : shown);

        return -1;
    }

    if(e->repeat || line < 0 || line >= shown || c->top + line >= (int)c->count) return -1;

    move_list(c, c->top + line);

    // A click on an item's check box checks it, or clears it.
    if(c->checks && e->pressed && e->column >= left + 2 && e->column <= left + 4)
    {
        c->checks[c->selected] = !c->checks[c->selected];
        return -1;
    }

    return e->double_click && !c->checks ? default_button(d) : -1;
}

/**
 * What a mouse event does to the dialog, over control @p hit or none (-1). @p armed is the button pressed and not yet
 * let go of, which is pressed when it is let go of over it. Returns the button pressed, or -1. A click in a field puts
 * its cursor there.
 */
static int mouse(tui_dialog *d, tui_rect frame, int hit, const tui_event *e, int *armed, int *dragging)
{
    tui_control *m = hit >= 0 ? &d->controls[hit] : NULL;

    // The wheel scrolls the list under the pointer, three lines a step.
    if(e->wheel)
    {
        if(m && m->kind == TUI_LIST) scroll_list(m, 3 * e->wheel);

        return -1;
    }

    if(e->released & TUI_MOUSE_LEFT)
    {
        int pressed = *armed >= 0 && hit == *armed ? *armed : -1;

        *armed    = -1;
        *dragging = -1;
        return pressed;
    }

    if(!(e->buttons & TUI_MOUSE_LEFT)) return -1;

    // Held: a list's items and scroll bar follow the pointer; nothing else does.
    if(!(e->pressed & TUI_MOUSE_LEFT))
    {
        if(*dragging >= 0) return list_mouse(d, frame, *dragging, e, dragging);

        if(m && hit == d->focus && m->kind == TUI_LIST) return list_mouse(d, frame, hit, e, dragging);

        return -1;
    }

    if(!m) return -1;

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
        case TUI_FIELD:
            m->cursor = m->first + (size_t)(e->column - (frame.column + 1 + m->column));
            break;
        case TUI_LIST:
            return list_mouse(d, frame, hit, e, dragging);
        default:
            break;
    }

    return -1;
}

/** The cancel button, or -1; @p disabled set when there is one but it is disabled, so that Esc does nothing. */
static int cancel_button(const tui_dialog *d, bool *disabled)
{
    *disabled = false;

    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_BUTTON && d->controls[i].is_cancel)
        {
            if(!d->controls[i].disabled) return (int)i;

            *disabled = true;
        }

    return -1;
}

/** Whether @p e is one of the dialog's own keys: its key with its modifiers, Shift being part of a character. */
static bool own_key(const tui_dialog_key *k, const tui_event *e)
{
    uint8_t held = e->modifiers & (TUI_MOD_SHIFT | TUI_MOD_CTRL | TUI_MOD_ALT);

    if(e->key < 0x100) held &= (uint8_t)~TUI_MOD_SHIFT;

    return k->key == e->key && (k->modifiers & (TUI_MOD_SHIFT | TUI_MOD_CTRL | TUI_MOD_ALT)) == held;
}

int tui_dialog_run(tui_screen *screen, tui_dialog *d)
{
    tui_rect  frame   = frame_of(screen, d);
    uint16_t *saved   = tui_save(screen, saved_area(screen, d));
    int       pressed = -1;  ///< The button pressed, which ends the dialog.
    int       result  = TUI_DIALOG_ESCAPE;
    bool      ended   = false, no_cancel;
    int       armed = -1, dragging = -1;  ///< The button pressed with the mouse, and the list whose thumb is dragged.
    int       lead = -1;                  ///< A double-byte code page's lead byte typed in a field.

    if(d->focus < 0 || d->focus >= (int)d->count || !focusable(&d->controls[d->focus])) d->focus = next_focus(d, -1, 1);

    // Each field's cursor starts at the end of its text.
    for(unsigned i = 0; i < d->count; i++)
        if(d->controls[i].kind == TUI_FIELD && d->controls[i].text)
        {
            d->controls[i].cursor = strlen(d->controls[i].text);
            d->controls[i].first  = 0;
        }

    while(pressed < 0 && !ended)
    {
        tui_event e;

        tui_dialog_draw(screen, d);

        if(!tui_event_next(screen, &e, true))
        {
            pressed = cancel_button(d, &no_cancel);
            break;
        }

        tui_control *c = d->focus >= 0 && d->focus < (int)d->count ? &d->controls[d->focus] : NULL;

        if(e.kind == TUI_EVENT_MOUSE)
        {
            int hit = control_at(d, frame, e.row, e.column);

            lead    = -1;
            pressed = mouse(d, frame, hit, &e, &armed, &dragging);
            continue;
        }

        if(e.kind != TUI_EVENT_KEY) continue;

        // The dialog's own keys come before the controls', but for those a field with the focus edits with.
        bool field_first = c && c->kind == TUI_FIELD && c->text && field_edits(&e);

        for(unsigned i = 0; i < d->key_count && !ended && !field_first; i++)
            if(own_key(&d->keys[i], &e))
            {
                result = d->keys[i].id;
                ended  = true;
            }

        if(ended) break;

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
            // Esc presses the cancel button; with none, it ends the dialog all the same; a disabled one keeps it.
            pressed = cancel_button(d, &no_cancel);
            ended   = !no_cancel;
            continue;
        }

        if(e.key == '\r')
        {
            pressed = c && c->kind == TUI_BUTTON ? d->focus : default_button(d);
            continue;
        }

        if(e.key == ' ' && c && c->kind == TUI_BUTTON)
        {
            pressed = d->focus;
            continue;
        }

        // Alt and a letter always; a letter alone where it is not typed into a field.
        bool alt = e.modifiers & TUI_MOD_ALT;

        if(c && !alt && control_key(screen, d, c, &e, &lead)) continue;

        lead = -1;

        if(e.key < 0x100 && (alt || !c || c->kind != TUI_FIELD))
        {
            char letter = (char)(e.key >= 'a' && e.key <= 'z' ? e.key - 32 : e.key);

            pressed = hotkey(d, letter);
            continue;
        }

        // Arrows move between buttons, as they sit in a row.
        if(c && c->kind == TUI_BUTTON && (e.key == TUI_KEY_LEFT || e.key == TUI_KEY_RIGHT))
            focus_on(d, next_focus(d, d->focus, e.key == TUI_KEY_LEFT ? -1 : 1), true);
    }

    if(pressed >= 0) result = d->controls[pressed].id;

    tui_restore(screen, saved_area(screen, d), saved);
    tui_cursor(screen, 0, 0, false);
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
    int         width = title ? (int)strlen(title) + 4 : 0;

    memset(controls, 0, sizeof(controls));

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

        memcpy(labels[button_count], p, kept);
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