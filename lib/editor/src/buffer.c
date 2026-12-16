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
 * @file buffer.c
 * @brief EDIT's text: lines of UTF-8, undo and redo, search and replace, loading and saving.
 */

#include <stdlib.h>
#include <string.h>

#include <editor/buffer.h>

/** A change: text inserted at from (ending at to), or deleted from from (where it ended at to). */
struct ed_change
{
    ed_change *next;
    bool       insert;
    ed_pos     from, to;
    char      *text;  ///< '\n' between lines.
    size_t     length;
    unsigned   group;  ///< Changes of one group are undone together; 0 for none.
};

// ----- Lines

static bool line_reserve(ed_line *line, size_t length)
{
    if(length <= line->capacity) return true;

    size_t capacity = line->capacity ? line->capacity : 16;

    while(capacity < length) capacity *= 2;

    char *bigger = realloc(line->text, capacity);

    if(!bigger) return false;

    line->text     = bigger;
    line->capacity = capacity;
    return true;
}

static bool line_set(ed_line *line, const char *text, size_t length)
{
    if(!line_reserve(line, length)) return false;

    if(length) memcpy(line->text, text, length);

    line->length = length;
    return true;
}

/** Makes room for @p more lines from @p at, moving the rest down; the new ones are empty. */
static bool lines_open(ed_buffer *b, size_t at, size_t more)
{
    if(b->count + more > b->capacity)
    {
        size_t capacity = b->capacity ? b->capacity : 64;

        while(capacity < b->count + more) capacity *= 2;

        ed_line *bigger = realloc(b->lines, capacity * sizeof(ed_line));

        if(!bigger) return false;

        b->lines    = bigger;
        b->capacity = capacity;
    }

    memmove(b->lines + at + more, b->lines + at, (b->count - at) * sizeof(ed_line));
    memset(b->lines + at, 0, more * sizeof(ed_line));
    b->count += more;
    return true;
}

static void lines_close(ed_buffer *b, size_t at, size_t fewer)
{
    for(size_t i = at; i < at + fewer; i++) free(b->lines[i].text);

    memmove(b->lines + at, b->lines + at + fewer, (b->count - at - fewer) * sizeof(ed_line));
    b->count -= fewer;
}

static void free_changes(ed_change *c)
{
    while(c)
    {
        ed_change *next = c->next;

        free(c->text);
        free(c);
        c = next;
    }
}

bool ed_init(ed_buffer *buffer, const nls_codepage *codepage)
{
    memset(buffer, 0, sizeof(*buffer));
    buffer->eol       = ED_EOL_CRLF;
    buffer->final_eol = true;
    buffer->encoding  = ED_ENCODING_CODEPAGE;
    buffer->codepage  = codepage ? codepage : nls_codepage_find(437);
    return lines_open(buffer, 0, 1);
}

void ed_free(ed_buffer *buffer)
{
    for(size_t i = 0; i < buffer->count; i++) free(buffer->lines[i].text);

    free(buffer->lines);
    free_changes(buffer->undo);
    free_changes(buffer->redo);
    memset(buffer, 0, sizeof(*buffer));
}

// ----- Loading and saving

static bool valid_utf8(const uint8_t *data, size_t size, bool *high)
{
    *high = false;

    for(size_t i = 0; i < size;)
    {
        if(data[i] < 0x80)
        {
            i++;
            continue;
        }

        uint32_t character;
        size_t   n = nls_utf8_decode((const char *)data + i, size - i, &character);

        if(!n) return false;

        *high = true;
        i += n;
    }

    return true;
}

/** Appends a character's UTF-8 to a growing string. */
static bool put_utf8(char **text, size_t *length, size_t *capacity, uint32_t character)
{
    if(*length + 4 > *capacity)
    {
        size_t capacity2 = *capacity ? *capacity * 2 : 4096;
        char  *bigger    = realloc(*text, capacity2);

        if(!bigger) return false;

        *text     = bigger;
        *capacity = capacity2;
    }

    size_t n = nls_utf8_encode(character, *text + *length);

    if(!n) n = nls_utf8_encode(NLS_REPLACEMENT_CHARACTER, *text + *length);

    *length += n;
    return true;
}

bool ed_load(ed_buffer *buffer, const uint8_t *data, size_t size, const nls_codepage *codepage)
{
    ed_encoding encoding = ED_ENCODING_CODEPAGE;
    size_t      start    = 0;
    bool        high;

    if(size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
    {
        encoding = ED_ENCODING_UTF8_BOM;
        start    = 3;
    }
    else if(size >= 2 && data[0] == 0xFF && data[1] == 0xFE)
    {
        encoding = ED_ENCODING_UTF16LE;
        start    = 2;
    }
    else if(size >= 2 && data[0] == 0xFE && data[1] == 0xFF)
    {
        encoding = ED_ENCODING_UTF16BE;
        start    = 2;
    }
    else if(valid_utf8(data, size, &high) && high)
        encoding = ED_ENCODING_UTF8;

    // The text as UTF-8, whatever it was.
    char  *text   = NULL;
    size_t length = 0, capacity = 0;
    bool   ok = true;

    if(!codepage) codepage = nls_codepage_find(437);

    if(encoding == ED_ENCODING_UTF8 || encoding == ED_ENCODING_UTF8_BOM)
    {
        text = malloc(size - start + 1);
        ok   = text != NULL;

        if(ok) memcpy(text, data + start, size - start);

        length = size - start;
    }
    else if(encoding == ED_ENCODING_UTF16LE || encoding == ED_ENCODING_UTF16BE)
    {
        bool little = encoding == ED_ENCODING_UTF16LE;

        for(size_t i = start; ok && i + 1 < size; i += 2)
        {
            uint32_t unit = little ? (uint32_t)(data[i] | data[i + 1] << 8) : (uint32_t)(data[i] << 8 | data[i + 1]);

            if(unit >= 0xD800 && unit < 0xDC00 && i + 3 < size)
            {
                uint32_t low =
                    little ? (uint32_t)(data[i + 2] | data[i + 3] << 8) : (uint32_t)(data[i + 2] << 8 | data[i + 3]);

                if(low >= 0xDC00 && low < 0xE000)
                {
                    unit = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
                    i += 2;
                }
            }

            if(unit >= 0xD800 && unit < 0xE000) unit = NLS_REPLACEMENT_CHARACTER;

            ok = put_utf8(&text, &length, &capacity, unit);
        }
    }
    else
        // A double-byte code page's pairs are one character each, with the registered pairs; a single byte may stand
        // for a letter and its combining marks (D059).
        for(size_t i = 0; ok && i < size;)
        {
            uint32_t character;
            size_t   n = nls_codepage_decode(codepage, NULL, (const char *)data + i, size - i, &character);

            // A lead byte before a byte that cannot follow it, such as a line ending, is a character of its own.
            if(n == 2 && data[i + 1] < 0x40)
            {
                character = NLS_REPLACEMENT_CHARACTER;
                n         = 1;
            }

            if(n == 1 && character == NLS_REPLACEMENT_CHARACTER)
            {
                uint32_t characters[NLS_SEQUENCE_MAX];
                size_t   count = nls_byte_to_characters(codepage, data[i], characters);

                for(size_t k = 0; ok && k < count; k++) ok = put_utf8(&text, &length, &capacity, characters[k]);
            }
            else
                ok = put_utf8(&text, &length, &capacity, character);

            i += n;
        }

    if(!ok)
    {
        free(text);
        return false;
    }

    // DOS's end of file.
    while(length && text[length - 1] == 0x1A) length--;

    // The commonest line ending.
    size_t crlf = 0, lf = 0, cr = 0;

    for(size_t i = 0; i < length; i++)
        if(text[i] == '\r' && i + 1 < length && text[i + 1] == '\n')
        {
            crlf++;
            i++;
        }
        else if(text[i] == '\n')
            lf++;
        else if(text[i] == '\r')
            cr++;

    ed_buffer loaded;

    if(!ed_init(&loaded, codepage))
    {
        free(text);
        return false;
    }

    loaded.encoding  = encoding;
    loaded.eol       = lf > crlf && lf >= cr ? ED_EOL_LF : cr > crlf && cr > lf ? ED_EOL_CR : ED_EOL_CRLF;
    loaded.final_eol = length && (text[length - 1] == '\n' || text[length - 1] == '\r');

    // Any of the three ends a line.
    size_t from = 0, line = 0;

    for(size_t i = 0; ok && i <= length; i++)
    {
        bool end = i == length || text[i] == '\n' || text[i] == '\r';

        if(!end) continue;

        // The last line ending ends the text: no empty line after it.
        if(i == length && loaded.final_eol && from == length) break;

        ok = (line < loaded.count || lines_open(&loaded, loaded.count, 1)) &&
             line_set(&loaded.lines[line], text + from, i - from);
        line++;

        if(i < length && text[i] == '\r' && i + 1 < length && text[i + 1] == '\n') i++;

        from = i + 1;
    }

    free(text);

    if(!ok)
    {
        ed_free(&loaded);
        return false;
    }

    ed_free(buffer);
    *buffer = loaded;
    return true;
}

typedef struct
{
    uint8_t *data;
    size_t   length, capacity;
    bool     ok;
} out_bytes;

static void out_put(out_bytes *o, const void *bytes, size_t n)
{
    if(!o->ok) return;

    if(o->length + n > o->capacity)
    {
        size_t capacity = o->capacity ? o->capacity : 4096;

        while(capacity < o->length + n) capacity *= 2;

        uint8_t *bigger = realloc(o->data, capacity);

        if(!bigger)
        {
            o->ok = false;
            return;
        }

        o->data     = bigger;
        o->capacity = capacity;
    }

    memcpy(o->data + o->length, bytes, n);
    o->length += n;
}

/** One character in the buffer's encoding. */
static void out_char(out_bytes *o, const ed_buffer *b, uint32_t c, size_t *lost)
{
    uint8_t bytes[4];

    switch(b->encoding)
    {
        case ED_ENCODING_CODEPAGE:
        {
            // A byte, or a pair of a double-byte code page.
            size_t n = c < 0x80 ? (bytes[0] = (uint8_t)c, 1) : nls_codepage_encode(b->codepage, NULL, c, (char *)bytes);

            if(!n)
            {
                bytes[0] = NLS_REPLACEMENT_BYTE;
                n        = 1;
                (*lost)++;
            }

            out_put(o, bytes, n);
            break;
        }
        case ED_ENCODING_UTF16LE:
        case ED_ENCODING_UTF16BE:
        {
            uint16_t units[2];
            int      n = 1;

            if(c >= 0x10000)
            {
                units[0] = (uint16_t)(0xD800 + ((c - 0x10000) >> 10));
                units[1] = (uint16_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
                n        = 2;
            }
            else
                units[0] = (uint16_t)c;

            for(int i = 0; i < n; i++)
            {
                bool little = b->encoding == ED_ENCODING_UTF16LE;

                bytes[0] = (uint8_t)(little ? units[i] : units[i] >> 8);
                bytes[1] = (uint8_t)(little ? units[i] >> 8 : units[i]);
                out_put(o, bytes, 2);
            }

            break;
        }
        default:
        {
            char   utf8[4];
            size_t n = nls_utf8_encode(c, utf8);

            out_put(o, utf8, n);
            break;
        }
    }
}

uint8_t *ed_save(const ed_buffer *buffer, size_t *size, size_t *lost)
{
    out_bytes o       = {.ok = true};
    size_t    dropped = 0;

    if(buffer->encoding == ED_ENCODING_UTF8_BOM) out_put(&o, "\xEF\xBB\xBF", 3);
    if(buffer->encoding == ED_ENCODING_UTF16LE) out_put(&o, "\xFF\xFE", 2);
    if(buffer->encoding == ED_ENCODING_UTF16BE) out_put(&o, "\xFE\xFF", 2);

    for(size_t l = 0; l < buffer->count && o.ok; l++)
    {
        const ed_line *line = &buffer->lines[l];

        for(size_t i = 0; i < line->length;)
        {
            uint32_t c;
            size_t   n = nls_utf8_decode(line->text + i, line->length - i, &c);
            char     byte[2];
            size_t   count = 0, used = 0;

            // A letter and the combining marks after it that one byte of the code page stands for (D059).
            if(buffer->encoding == ED_ENCODING_CODEPAGE && n)
                used = nls_codepage_encode_utf8(buffer->codepage, NULL, line->text + i, line->length - i, byte, &count);

            if(used > n && count == 1)
            {
                out_put(&o, byte, 1);
                i += used;
                continue;
            }

            if(!n)
            {
                c = (uint8_t)line->text[i];
                n = 1;
            }

            out_char(&o, buffer, c, &dropped);
            i += n;
        }

        if(l + 1 < buffer->count || buffer->final_eol)
        {
            if(buffer->eol != ED_EOL_LF) out_char(&o, buffer, '\r', &dropped);
            if(buffer->eol != ED_EOL_CR) out_char(&o, buffer, '\n', &dropped);
        }
    }

    if(!o.ok)
    {
        free(o.data);
        return NULL;
    }

    // An empty file is still a buffer to free.
    if(!o.data) o.data = malloc(1);

    *size = o.length;

    if(lost) *lost = dropped;

    return o.data;
}

// ----- Changes, without history

/** Whether text is one character: a byte, or one UTF-8 sequence, such as a typed letter or ideograph. */
static bool one_char(const char *text, size_t length)
{
    uint32_t c;

    return length == 1 || (length && nls_utf8_decode(text, length, &c) == length);
}

/** Inserts text, '\n' between lines; its end goes to @p end. */
static bool raw_insert(ed_buffer *b, ed_pos at, const char *text, size_t length, ed_pos *end)
{
    size_t newlines = 0;

    for(size_t i = 0; i < length; i++) newlines += text[i] == '\n';

    ed_line *line = &b->lines[at.line];

    if(!newlines)
    {
        if(!line_reserve(line, line->length + length)) return false;

        memmove(line->text + at.offset + length, line->text + at.offset, line->length - at.offset);
        memcpy(line->text + at.offset, text, length);
        line->length += length;
        *end = (ed_pos){at.line, at.offset + length};
        return true;
    }

    // The rest of the line goes after the last piece.
    size_t tail_length = line->length - at.offset;
    char  *tail        = malloc(tail_length + 1);

    if(!tail || !lines_open(b, at.line + 1, newlines))
    {
        free(tail);
        return false;
    }

    line = &b->lines[at.line];
    memcpy(tail, line->text + at.offset, tail_length);
    line->length = at.offset;

    const char *piece = text;
    size_t      left  = length;
    bool        ok    = true;

    for(size_t n = 0; n <= newlines; n++)
    {
        const char *nl   = memchr(piece, '\n', left);
        size_t      size = nl ? (size_t)(nl - piece) : left;
        ed_line    *into = &b->lines[at.line + n];

        if(n == 0)
            ok = ok && line_reserve(into, into->length + size) &&
                 (memcpy(into->text + into->length, piece, size), into->length += size, true);
        else
            ok = ok && line_set(into, piece, size);

        if(nl)
        {
            left -= size + 1;
            piece = nl + 1;
        }
    }

    ed_line *last = &b->lines[at.line + newlines];

    *end = (ed_pos){at.line + newlines, last->length};
    ok   = ok && line_reserve(last, last->length + tail_length);

    if(ok)
    {
        memcpy(last->text + last->length, tail, tail_length);
        last->length += tail_length;
    }

    free(tail);
    return ok;
}

static void raw_delete(ed_buffer *b, ed_pos from, ed_pos to)
{
    ed_line *first = &b->lines[from.line];
    ed_line *last  = &b->lines[to.line];

    if(from.line == to.line)
    {
        memmove(first->text + from.offset, first->text + to.offset, first->length - to.offset);
        first->length -= to.offset - from.offset;
        return;
    }

    // The first line keeps its start and takes the last line's end; it has room, as it only grows by what goes.
    size_t tail = last->length - to.offset;

    if(line_reserve(first, from.offset + tail))
    {
        memcpy(first->text + from.offset, b->lines[to.line].text + to.offset, tail);
        first->length = from.offset + tail;
    }

    lines_close(b, from.line + 1, to.line - from.line);
}

char *ed_text(const ed_buffer *buffer, ed_pos from, ed_pos to, size_t *length)
{
    if(ed_pos_compare(from, to) > 0)
    {
        ed_pos swap = from;

        from = to;
        to   = swap;
    }

    size_t size = 0;

    for(size_t l = from.line; l <= to.line; l++)
    {
        size_t start = l == from.line ? from.offset : 0;
        size_t end   = l == to.line ? to.offset : buffer->lines[l].length;

        size += end - start + (l < to.line);
    }

    char *text = malloc(size + 1);

    if(!text) return NULL;

    size_t n = 0;

    for(size_t l = from.line; l <= to.line; l++)
    {
        size_t start = l == from.line ? from.offset : 0;
        size_t end   = l == to.line ? to.offset : buffer->lines[l].length;

        memcpy(text + n, buffer->lines[l].text + start, end - start);
        n += end - start;

        if(l < to.line) text[n++] = '\n';
    }

    text[n] = '\0';

    if(length) *length = n;

    return text;
}

// ----- History

static void forget_oldest(ed_buffer *b)
{
    while(b->undo_bytes > ED_UNDO_LIMIT && b->undo && b->undo->next)
    {
        ed_change **link = &b->undo;

        while((*link)->next) link = &(*link)->next;

        b->undo_bytes -= (*link)->length;
        free((*link)->text);
        free(*link);
        *link = NULL;
        b->depth--;

        // The saved text can no longer be reached by undoing.
        if(b->clean_depth != SIZE_MAX && b->clean_depth > b->depth) b->clean_depth = SIZE_MAX;
    }
}

static bool record(ed_buffer *b, bool insert, ed_pos from, ed_pos to, const char *text, size_t length)
{
    free_changes(b->redo);
    b->redo = NULL;

    // A saved state that was only reachable by redoing is gone.
    if(b->clean_depth != SIZE_MAX && b->clean_depth > b->depth) b->clean_depth = SIZE_MAX;

    ed_change *last = b->undo;

    // Typing and deleting one character after another make one change, until a blank or a line ending.
    if(b->merge && last && !b->group && !last->group && length && memchr(text, '\n', length) == NULL &&
       last->insert == insert && last->length && last->text[last->length - 1] != ' ')
    {
        bool forward_delete = !insert && ed_pos_compare(last->from, from) == 0;
        bool backspace      = !insert && ed_pos_compare(to, last->from) == 0;
        bool typing         = insert && ed_pos_compare(last->to, from) == 0;

        if(typing || forward_delete || backspace)
        {
            char *bigger = realloc(last->text, last->length + length + 1);

            if(!bigger) return false;

            if(backspace)
            {
                memmove(bigger + length, bigger, last->length);
                memcpy(bigger, text, length);
                last->from = from;
            }
            else
                memcpy(bigger + last->length, text, length);

            last->text = bigger;
            last->length += length;
            last->to = insert ? to : last->to;
            b->undo_bytes += length;
            b->modified = true;
            return true;
        }
    }

    ed_change *c = calloc(1, sizeof(ed_change));

    if(!c) return false;

    c->text = malloc(length + 1);

    if(!c->text)
    {
        free(c);
        return false;
    }

    memcpy(c->text, text, length);
    c->insert = insert;
    c->from   = from;
    c->to     = to;
    c->length = length;
    c->group  = b->group;
    c->next   = b->undo;
    b->undo   = c;
    b->undo_bytes += length;
    b->depth++;
    b->modified = true;
    forget_oldest(b);
    return true;
}

bool ed_insert(ed_buffer *buffer, ed_pos at, const char *text, size_t length, ed_pos *end)
{
    ed_pos stop;

    if(!length)
    {
        if(end) *end = at;

        return true;
    }

    if(!raw_insert(buffer, at, text, length, &stop)) return false;

    bool single = one_char(text, length) && text[0] != '\n';

    buffer->merge = buffer->merge && single;
    record(buffer, true, at, stop, text, length);
    buffer->merge = single;

    if(end) *end = stop;

    return true;
}

bool ed_delete(ed_buffer *buffer, ed_pos from, ed_pos to)
{
    if(ed_pos_compare(from, to) > 0)
    {
        ed_pos swap = from;

        from = to;
        to   = swap;
    }

    if(!ed_pos_compare(from, to)) return true;

    size_t length;
    char  *text = ed_text(buffer, from, to, &length);

    if(!text) return false;

    bool single = one_char(text, length) && text[0] != '\n';

    buffer->merge = buffer->merge && single;

    bool ok = record(buffer, false, from, to, text, length);

    free(text);

    if(!ok) return false;

    raw_delete(buffer, from, to);
    buffer->merge = single;
    return true;
}

void ed_group_begin(ed_buffer *buffer)
{
    if(!buffer->group) buffer->group = ++buffer->next_group;

    buffer->merge = false;
}

void ed_group_end(ed_buffer *buffer)
{
    buffer->group = 0;
    buffer->merge = false;
}

void ed_break_merge(ed_buffer *buffer) { buffer->merge = false; }

static void update_modified(ed_buffer *b) { b->modified = b->clean_depth != b->depth; }

bool ed_undo(ed_buffer *buffer, ed_pos *cursor)
{
    ed_change *c = buffer->undo;

    if(!c) return false;

    unsigned group = c->group;

    do
    {
        buffer->undo = c->next;

        if(c->insert)
        {
            raw_delete(buffer, c->from, c->to);
            *cursor = c->from;
        }
        else
        {
            ed_pos end;

            raw_insert(buffer, c->from, c->text, c->length, &end);
            *cursor = end;
        }

        buffer->undo_bytes -= c->length;
        buffer->depth--;
        c->next      = buffer->redo;
        buffer->redo = c;
        c            = buffer->undo;
    } while(group && c && c->group == group);

    buffer->merge = false;
    update_modified(buffer);
    return true;
}

bool ed_redo(ed_buffer *buffer, ed_pos *cursor)
{
    ed_change *c = buffer->redo;

    if(!c) return false;

    unsigned group = c->group;

    do
    {
        buffer->redo = c->next;

        if(c->insert)
        {
            ed_pos end;

            raw_insert(buffer, c->from, c->text, c->length, &end);
            *cursor = end;
        }
        else
        {
            raw_delete(buffer, c->from, c->to);
            *cursor = c->from;
        }

        buffer->undo_bytes += c->length;
        buffer->depth++;
        c->next      = buffer->undo;
        buffer->undo = c;
        c            = buffer->redo;
    } while(group && c && c->group == group);

    buffer->merge = false;
    update_modified(buffer);
    return true;
}

bool ed_can_undo(const ed_buffer *buffer) { return buffer->undo != NULL; }

bool ed_can_redo(const ed_buffer *buffer) { return buffer->redo != NULL; }

void ed_mark_saved(ed_buffer *buffer)
{
    buffer->clean_depth = buffer->depth;
    buffer->modified    = false;
    buffer->merge       = false;
}

// ----- Moving

int ed_pos_compare(ed_pos a, ed_pos b)
{
    if(a.line != b.line) return a.line < b.line ? -1 : 1;
    if(a.offset != b.offset) return a.offset < b.offset ? -1 : 1;

    return 0;
}

size_t ed_next_char(const ed_line *line, size_t offset)
{
    if(offset >= line->length) return line->length;

    offset++;

    while(offset < line->length && ((uint8_t)line->text[offset] & 0xC0) == 0x80) offset++;

    return offset;
}

size_t ed_prev_char(const ed_line *line, size_t offset)
{
    if(!offset) return 0;

    offset--;

    while(offset && ((uint8_t)line->text[offset] & 0xC0) == 0x80) offset--;

    return offset;
}

/** Letters, digits and '_' make words; any character above ASCII is taken for a letter. */
static bool word_char(const ed_line *line, size_t offset)
{
    uint8_t c = (uint8_t)line->text[offset];

    return c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z');
}

ed_pos ed_next_word(const ed_buffer *buffer, ed_pos at)
{
    const ed_line *line = &buffer->lines[at.line];

    // Past the word, then past what is between words; a line's end is a stop.
    if(at.offset >= line->length)
    {
        if(at.line + 1 >= buffer->count) return at;

        at   = (ed_pos){at.line + 1, 0};
        line = &buffer->lines[at.line];

        while(at.offset < line->length && !word_char(line, at.offset)) at.offset++;

        return at;
    }

    while(at.offset < line->length && word_char(line, at.offset)) at.offset = ed_next_char(line, at.offset);
    while(at.offset < line->length && !word_char(line, at.offset)) at.offset = ed_next_char(line, at.offset);

    return at;
}

ed_pos ed_prev_word(const ed_buffer *buffer, ed_pos at)
{
    if(!at.offset)
    {
        if(!at.line) return at;

        at.line--;
        at.offset = buffer->lines[at.line].length;
    }

    const ed_line *line = &buffer->lines[at.line];

    while(at.offset && !word_char(line, ed_prev_char(line, at.offset))) at.offset = ed_prev_char(line, at.offset);
    while(at.offset && word_char(line, ed_prev_char(line, at.offset))) at.offset = ed_prev_char(line, at.offset);

    return at;
}

size_t ed_cells(const nls_codepage *screen, uint32_t character)
{
    char bytes[2];

    if(character < 0x80 || !nls_codepage_is_dbcs(screen)) return 1;

    return nls_codepage_encode(screen, NULL, character, bytes) == 2 ? 2 : 1;
}

/** The cells of the character at @p i, which ends at @p next, from @p column. */
static size_t char_cells(const ed_line *line, size_t i, size_t next, size_t column, unsigned tab,
                         const nls_codepage *screen)
{
    uint32_t c;

    if(line->text[i] == '\t') return tab - column % tab;
    if((uint8_t)line->text[i] < 0x80 || !nls_codepage_is_dbcs(screen)) return 1;
    if(nls_utf8_decode(line->text + i, next - i, &c) != next - i) return 1;

    return ed_cells(screen, c);
}

size_t ed_column(const ed_line *line, size_t offset, unsigned tab, const nls_codepage *screen)
{
    size_t column = 0;

    if(!tab) tab = 8;

    for(size_t i = 0; i < offset && i < line->length;)
    {
        size_t next = ed_next_char(line, i);

        column += char_cells(line, i, next, column, tab, screen);
        i = next;
    }

    return column;
}

size_t ed_offset_at(const ed_line *line, size_t column, unsigned tab, const nls_codepage *screen)
{
    size_t at = 0, i = 0;

    if(!tab) tab = 8;

    while(i < line->length)
    {
        size_t next = at + char_cells(line, i, ed_next_char(line, i), at, tab, screen);

        if(next > column) return i;

        at = next;
        i  = ed_next_char(line, i);
    }

    return i;
}

// ----- Search

/** The character at @p *i, folded when the search ignores case; @p *i moves past it. */
static uint32_t take(const char *text, size_t length, size_t *i, bool fold)
{
    uint32_t c;
    size_t   n = nls_utf8_decode(text + *i, length - *i, &c);

    if(!n)
    {
        c = (uint8_t)text[*i];
        n = 1;
    }

    *i += n;

    if(fold) c = c < 0x80 ? (uint32_t)(c >= 'a' && c <= 'z' ? c - 32 : c) : nls_unicode_upper(c);

    return c;
}

/** Whether @p pattern matches at @p offset of the line; its end goes to @p end. */
static bool match_at(const ed_line *line, size_t offset, const char *pattern, size_t length, unsigned flags,
                     size_t *end)
{
    bool   fold = !(flags & ED_FIND_CASE);
    size_t i = offset, p = 0;

    while(p < length)
    {
        if(i >= line->length) return false;
        if(take(line->text, line->length, &i, fold) != take(pattern, length, &p, fold)) return false;
    }

    if(flags & ED_FIND_WORD)
    {
        if(offset && word_char(line, ed_prev_char(line, offset))) return false;
        if(i < line->length && word_char(line, i)) return false;
    }

    *end = i;
    return true;
}

bool ed_find(const ed_buffer *buffer, const char *pattern, ed_pos from, unsigned flags, ed_pos *start, ed_pos *end)
{
    size_t length = strlen(pattern);
    size_t count  = buffer->count;

    if(!length) return false;

    bool backward = flags & ED_FIND_BACKWARD;

    // Every line once, and the first line again for what lies on its other side when wrapping.
    for(size_t n = 0; n <= count; n++)
    {
        size_t line_number;

        if(backward)
            line_number = (from.line + count - (n % count)) % count;
        else
            line_number = (from.line + n) % count;

        bool wrapped = backward ? n > 0 && line_number > from.line : n > 0 && line_number < from.line;

        if((wrapped || n == count) && !(flags & ED_FIND_WRAP)) return false;

        const ed_line *line = &buffer->lines[line_number];
        size_t         stop;

        if(!backward)
        {
            size_t first = n == 0 ? from.offset : 0;

            for(size_t i = first; i <= line->length && i < line->length + 1; i = ed_next_char(line, i))
            {
                if(n == count && i >= from.offset) break;

                if(match_at(line, i, pattern, length, flags, &stop))
                {
                    *start = (ed_pos){line_number, i};
                    *end   = (ed_pos){line_number, stop};
                    return true;
                }

                if(i >= line->length) break;
            }
        }
        else
        {
            size_t limit = n == 0 ? from.offset : line->length + 1;
            bool   found = false;
            size_t best = 0, best_end = 0;

            for(size_t i = 0; i < line->length && i < limit; i = ed_next_char(line, i))
            {
                if(n == count && i < from.offset) continue;

                if(match_at(line, i, pattern, length, flags, &stop))
                {
                    found    = true;
                    best     = i;
                    best_end = stop;
                }
            }

            if(found)
            {
                *start = (ed_pos){line_number, best};
                *end   = (ed_pos){line_number, best_end};
                return true;
            }
        }
    }

    return false;
}

long ed_replace_all(ed_buffer *buffer, const char *pattern, const char *replacement, unsigned flags)
{
    size_t length = strlen(pattern), with = strlen(replacement);
    long   count = 0;
    ed_pos at    = {0, 0}, start, end;

    if(!length) return 0;

    ed_group_begin(buffer);

    while(ed_find(buffer, pattern, at, flags & (ED_FIND_CASE | ED_FIND_WORD), &start, &end))
    {
        if(!ed_delete(buffer, start, end) || !ed_insert(buffer, start, replacement, with, &at))
        {
            ed_group_end(buffer);
            return -1;
        }

        count++;
    }

    ed_group_end(buffer);
    return count;
}