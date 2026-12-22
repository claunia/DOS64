// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file input.c
 * @brief The keyboard: INKEY$, INPUT$, SLEEP, and INPUT's and LINE INPUT's line editor (D324).
 *
 * The editor is QBasic's: it starts in overwrite mode, Ins toggles insertion, Left, Right, Home and End move,
 * Ctrl+Left and Ctrl+Right go from word to word, Backspace and Del delete, Ctrl+End deletes to the end, Esc empties
 * the line, Tab puts spaces up to the next multiple of 8 characters, a function key types its text, and Enter ends
 * the line. A function key gives its text to INKEY$ and INPUT$ too, a character at a time.
 *
 * Ctrl+Break and Ctrl+C stop the line, as QBasic 1.1 stops it: nothing is read, and what was typed stays on the screen
 * with the cursor after it. INKEY$ and INPUT$ never see Ctrl+Break, and take Ctrl+C as CHR$(3).
 */

#include <string.h>

#include "runtime/format.h"
#include "screen/internal.h"

/** Takes a key from the keyboard: false when none is waiting and wait is false. */
static bool keyboard_key(rbs_console *c, bool wait, int *key)
{
    const rbs_keyboard *k = &c->env.keyboard;
    if(wait && k->wait != NULL)
    {
        *key = k->wait(k->ctx);
        return true;
    }
    if(k->read == NULL) return false;
    return k->read(k->ctx, key);
}

/** Which function key a key is, 0 for F1 to 11 for F12, or -1. */
static int function_key(int key)
{
    if(key >= RBS_KEY_F1 && key <= RBS_KEY_F10) return key - RBS_KEY_F1;
    if(key == RBS_KEY_F11 || key == RBS_KEY_F12) return 10 + key - RBS_KEY_F11;
    return -1;
}

/** The next key, a function key with a text giving it a character at a time: false when none. */
static bool next_key(rbs_console *c, bool wait, int *key)
{
    if(c->pending_pos < c->pending_length)
    {
        *key = c->pending[c->pending_pos++];
        return true;
    }
    for(;;)
    {
        if(!keyboard_key(c, wait, key)) return false;
        int f = function_key(*key);
        if(f < 0 || c->key_length[f] == 0) return true;
        memcpy(c->pending, c->key_text[f], c->key_length[f]);
        c->pending_length = c->key_length[f];
        c->pending_pos    = 1;
        *key              = c->pending[0];
        return true;
    }
}

void rbs_inkey(rbs_console *c, uint8_t key[2], size_t *length)
{
    int k;
    *length = 0;
    do
        if(!next_key(c, false, &k)) return;
    while(k == RBS_KEY_BREAK);
    if(k >= RBS_KEY_EXT)
    {
        key[0]  = 0;
        key[1]  = (uint8_t)(k & 0xFF);
        *length = 2;
        return;
    }
    key[0]  = (uint8_t)k;
    *length = 1;
}

int rbs_input_chars(rbs_console *c, long n, uint8_t *out)
{
    if(n < 1 || n > RB_STRING_MAX) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    for(long i = 0; i < n; i++)
    {
        int k;
        if(!next_key(c, true, &k)) return RB_ERR_INPUT_PAST_END;
        // Ctrl+Break does not end the wait: the program stops after it, once the keys have come (measured)
        if(k == RBS_KEY_BREAK)
        {
            i--;
            continue;
        }
        if(k >= RBS_KEY_EXT)
        {
            /* An extended key is two bytes: the scan code waits for the next one. */
            out[i]            = 0;
            c->pending[0]     = (uint8_t)(k & 0xFF);
            c->pending_length = 1;
            c->pending_pos    = 0;
            continue;
        }
        out[i] = (uint8_t)k;
    }
    return RB_OK;
}

void rbs_sleep(rbs_console *c, bool has_seconds, long seconds)
{
    const rbs_keyboard *k = &c->env.keyboard;
    if(k->sleep == NULL) return;
    k->sleep(k->ctx, has_seconds && seconds > 0 ? seconds * 1000 : -1);
}

/* The line editor */

typedef struct editor
{
    rbs_console *c;
    int          row, col;  ///< Where the line starts.
    size_t       shown;     ///< How many characters are on the screen.
} editor;

/** The row a character of the line is on, relative to its first. */
static int line_offset(const editor *e, size_t i) { return (int)(((size_t)e->col - 1 + i) / (size_t)e->c->cols); }

static int line_col(const editor *e, size_t i) { return (int)(((size_t)e->col - 1 + i) % (size_t)e->c->cols) + 1; }

/** How many characters the line may hold: all of them, unless it started below the view, where it has its row. */
static size_t line_room(const editor *e)
{
    if(e->row > e->c->view_bottom) return (size_t)(e->c->cols - e->col);
    return RBS_LINE_MAX;
}

/** Scrolls the view until the character at i is on the screen. */
static void show(editor *e, size_t i)
{
    rbs_console *c = e->c;
    if(e->row > c->view_bottom) return;
    while(e->row + line_offset(e, i) > c->view_bottom)
    {
        rbs_scroll(c);
        e->row--;
    }
}

/** Draws the line from character from on, blanks what is left of it before, and puts the cursor at pos. */
static void draw(editor *e, size_t from, size_t pos)
{
    rbs_console *c   = e->c;
    size_t       len = c->line_length;
    show(e, len);
    size_t end = len > e->shown ? len : e->shown;
    for(size_t i = from; i < end; i++)
    {
        int row = e->row + line_offset(e, i);
        if(row > c->rows) break;
        rbs_cell_set(c, row, line_col(e, i), i < len ? c->line[i] : ' ', rbs_text_color(c));
    }
    e->shown   = len;
    RBS_ROW(c) = e->row + line_offset(e, pos);
    RBS_COL(c) = line_col(e, pos);
}

static void remove_at(rbs_console *c, size_t i)
{
    memmove(c->line + i, c->line + i + 1, c->line_length - i - 1);
    c->line_length--;
}

/** Types a character at pos, inserting it or over the one there: false when the line is full. */
static bool type_char(editor *e, size_t *pos, uint8_t ch)
{
    rbs_console *c = e->c;
    if(c->insert || *pos == c->line_length)
    {
        if(c->line_length >= line_room(e)) return false;
        memmove(c->line + *pos + 1, c->line + *pos, c->line_length - *pos);
        c->line_length++;
    }
    c->line[(*pos)++] = ch;
    return true;
}

static bool is_space(uint8_t ch) { return ch == ' '; }

/**
 * Reads a line at the cursor: the editor's keys until Enter. same_line leaves the cursor after the line. False when
 * Ctrl+Break or Ctrl+C stopped it: the cursor stays after the line, on its row, as same_line leaves it.
 */
static bool edit_line(rbs_console *c, bool same_line)
{
    if(RBS_COL(c) > c->cols) rbs_line_feed(c);
    editor e       = {.c = c, .row = RBS_ROW(c), .col = RBS_COL(c)};
    size_t pos     = 0;
    c->line_length = 0;
    c->editing     = true;
    c->insert      = false;
    draw(&e, 0, 0);
    bool broken = false;
    for(;;)
    {
        int key;
        if(!next_key(c, true, &key)) break;
        size_t from = pos;
        if(key == 13) break;
        if(key == RBS_KEY_BREAK || key == 3)
        {
            broken = true;
            break;
        }
        switch(key)
        {
            case 8:
                if(pos == 0) continue;
                remove_at(c, --pos);
                from = pos;
                break;
            case 27:
                c->line_length = 0;
                pos            = 0;
                from           = 0;
                break;
            case 9:
                do
                    if(!type_char(&e, &pos, ' '))
                    {
                        if(c->env.beep != NULL) c->env.beep(c->env.beep_ctx);
                        break;
                    }
                while(pos % 8 != 0);
                break;
            case RBS_KEY_LEFT:
                if(pos > 0) pos--;
                break;
            case RBS_KEY_RIGHT:
                if(pos < c->line_length) pos++;
                break;
            case RBS_KEY_HOME:
                pos = 0;
                break;
            case RBS_KEY_END:
                pos = c->line_length;
                break;
            case RBS_KEY_CTRL_LEFT:
                while(pos > 0 && is_space(c->line[pos - 1])) pos--;
                while(pos > 0 && !is_space(c->line[pos - 1])) pos--;
                break;
            case RBS_KEY_CTRL_RIGHT:
                while(pos < c->line_length && !is_space(c->line[pos])) pos++;
                while(pos < c->line_length && is_space(c->line[pos])) pos++;
                break;
            case RBS_KEY_DELETE:
                if(pos < c->line_length) remove_at(c, pos);
                break;
            case RBS_KEY_CTRL_END:
                c->line_length = pos;
                break;
            case RBS_KEY_INSERT:
                c->insert = !c->insert;
                break;
            default:
                /* Characters are typed; other control keys and extended keys do nothing. */
                if(key >= RBS_KEY_EXT || key < 32) continue;
                if(!type_char(&e, &pos, (uint8_t)key) && c->env.beep != NULL) c->env.beep(c->env.beep_ctx);
                break;
        }
        if(from > pos) from = pos;
        draw(&e, from, pos);
    }
    /* Enter leaves the cursor after the line: past the last column when the line ends there. */
    size_t len = c->line_length;
    if(len > 0 && line_col(&e, len) == 1)
    {
        RBS_ROW(c) = e.row + line_offset(&e, len - 1);
        RBS_COL(c) = c->cols + 1;
    }
    else
    {
        RBS_ROW(c) = e.row + line_offset(&e, len);
        RBS_COL(c) = line_col(&e, len);
    }
    if(RBS_ROW(c) > c->rows) RBS_ROW(c) = c->rows;
    c->editing = false;
    c->insert  = false;
    if(broken) return false;
    if(!same_line) rbs_print_end(c);
    return true;
}

/** Splits the line into the values INPUT reads: 0, RBRT_REDO, or Overflow. */
static int split(rbs_console *c, size_t count, const rb_type *types, rbs_input_value *values)
{
    const uint8_t *s   = c->line;
    size_t         len = c->line_length;
    size_t         i   = 0;
    for(size_t v = 0; v < count; v++)
    {
        while(i < len && s[i] == ' ') i++;
        size_t start, end;
        bool   is_string = types[v] == RB_STRING || types[v] == RB_FIXED_STRING;
        if(is_string && i < len && s[i] == '"')
        {
            start = ++i;
            while(i < len && s[i] != '"') i++;
            end = i;
            if(i < len) i++;
            while(i < len && s[i] == ' ') i++;
            if(i < len && s[i] != ',') return RBRT_REDO;
        }
        else
        {
            start = i;
            while(i < len && s[i] != ',') i++;
            end = i;
            while(end > start && s[end - 1] == ' ') end--;
        }
        if(is_string)
        {
            values[v].text   = s + start;
            values[v].length = end - start;
        }
        else if(end == start)
            rbrt_convert(rbrt_integer(0), types[v], &values[v].number);
        else
        {
            int err = rbrt_input_number(s + start, end - start, types[v], &values[v].number);
            if(err) return err;
        }
        if(v + 1 < count)
        {
            if(i >= len) return RBRT_REDO;
            i++;
        }
        else if(i < len)
            return RBRT_REDO;
    }
    return RB_OK;
}

static void write_text(rbs_console *c, const char *text) { rbs_write(c, (const uint8_t *)text, strlen(text)); }

int rbs_input(rbs_console *c, const uint8_t *prompt, size_t prompt_length, bool question, bool same_line, size_t count,
              const rb_type *types, rbs_input_value *values)
{
    if(count == 0 || count > RBS_FIELDS_MAX) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    for(;;)
    {
        if(prompt != NULL) rbs_write(c, prompt, prompt_length);
        if(question) write_text(c, "? ");
        if(!edit_line(c, same_line)) return RBS_BREAK;
        int err = split(c, count, types, values);
        if(err == RB_OK) return RB_OK;
        if(err != RBRT_REDO && err != RB_ERR_OVERFLOW) return err;
        /* A blank line, then what was wrong, and the prompt again. */
        rbs_line_feed(c);
        if(err == RB_ERR_OVERFLOW) write_text(c, "Overflow\r");
        write_text(c, "Redo from start\r");
    }
}

int rbs_line_input(rbs_console *c, const uint8_t *prompt, size_t prompt_length, bool same_line, const uint8_t **text,
                   size_t *length)
{
    if(prompt != NULL) rbs_write(c, prompt, prompt_length);
    if(!edit_line(c, same_line)) return RBS_BREAK;
    *text   = c->line;
    *length = c->line_length;
    return RB_OK;
}