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
 * @file chars.c
 * @brief Decoding, folding and collating characters of text files, and reading their lines.
 */

#include <stdlib.h>
#include <string.h>

#include <text/chars.h>

#define READ_CHUNK 65536

uint32_t text_decode(const char *text, size_t length, const nls_codepage *codepage, size_t *used)
{
    uint8_t  byte = (uint8_t)text[0];
    uint32_t character;

    if(byte < 0x80)
    {
        *used = 1;
        return byte;
    }

    size_t n = nls_utf8_decode(text, length, &character);

    if(n)
    {
        *used = n;
        return character;
    }

    *used = 1;

    if(!codepage) codepage = nls_codepage_find(437);

    return codepage ? nls_byte_to_unicode(codepage, byte) : byte;
}

size_t text_char_count(const char *text, size_t length)
{
    size_t count = 0, used;

    for(size_t at = 0; at < length; at += used, count++) text_decode(text + at, length - at, NULL, &used);

    return count;
}

size_t text_skip_chars(const char *text, size_t length, size_t characters)
{
    size_t at = 0, used;

    while(characters-- && at < length)
    {
        text_decode(text + at, length - at, NULL, &used);
        at += used;
    }

    return at;
}

uint32_t text_fold(uint32_t character) { return nls_unicode_upper(character); }

/** The base letters of U+00C0 to U+00FF, upper case, and of U+0100 to U+017F; a blank keeps the character. */
static const char latin1_base[] = "AAAAAAACEEEEIIIIDNOOOOO OUUUUY S";
static const char extended_base[] =
    "AAAAAACCCCCCCCDDDDEEEEEEEEEEGGGGGGGGHHHHIIIIIIIIIIIIJJKKKLLLLLLLLLLNNNNNNNNNOOOOOOOOR"
    "RRRRRSSSSSSSSTTTTTTUUUUUUUUUUUUWWYYYZZZZZZS";

uint32_t text_collate(uint32_t character)
{
    uint32_t folded = text_fold(character);

    // Lower case letters folded above; ß and ÿ fold to themselves or outside Latin-1.
    if(character == 0xDF) return 'S';

    if(character == 0xFF || folded == 0x178) return 'Y';

    if(folded >= 0xC0 && folded <= 0xDF && latin1_base[folded - 0xC0] != ' ')
        return (uint32_t)latin1_base[folded - 0xC0];

    if(folded >= 0x100 && folded <= 0x17F) return (uint32_t)extended_base[folded - 0x100];

    return folded;
}

void text_reader_init(text_reader *reader, text_read_fn read, void *context, bool ctrl_z)
{
    memset(reader, 0, sizeof(*reader));
    reader->read    = read;
    reader->context = context;
    reader->ctrl_z  = ctrl_z;
}

/** Reads more into the buffer, keeping what is not used yet; false at the end or on an error. */
static bool fill(text_reader *reader)
{
    if(reader->ended) return false;

    if(reader->start)
    {
        memmove(reader->buffer, reader->buffer + reader->start, reader->end - reader->start);
        reader->end -= reader->start;
        reader->start = 0;
    }

    if(reader->size - reader->end < READ_CHUNK)
    {
        size_t size   = reader->size ? reader->size * 2 : READ_CHUNK * 2;
        char  *bigger = realloc(reader->buffer, size);

        if(!bigger)
        {
            reader->failed = reader->ended = true;
            return false;
        }

        reader->buffer = bigger;
        reader->size   = size;
    }

    long got = reader->read(reader->context, reader->buffer + reader->end, reader->size - reader->end);

    if(got <= 0)
    {
        reader->failed = got < 0;
        reader->ended  = true;
        return false;
    }

    // A Ctrl-Z ends the text: nothing after it is kept.
    if(reader->ctrl_z)
    {
        char *eof = memchr(reader->buffer + reader->end, TEXT_EOF_CHAR, (size_t)got);

        if(eof)
        {
            got           = eof - (reader->buffer + reader->end);
            reader->ended = true;
        }
    }

    reader->end += (size_t)got;

    return true;
}

bool text_reader_next(text_reader *reader, text_line *line)
{
    size_t scanned = reader->start;

    for(;;)
    {
        char *feed = memchr(reader->buffer + scanned, '\n', reader->end - scanned);

        if(feed)
        {
            size_t length = (size_t)(feed - (reader->buffer + reader->start));

            line->text = reader->buffer + reader->start;

            if(length && line->text[length - 1] == '\r') length--;

            line->length  = length;
            reader->start = (size_t)(feed - reader->buffer) + 1;
            reader->number++;
            return true;
        }

        scanned = reader->end - reader->start;

        bool more = fill(reader);

        scanned += reader->start;

        if(!more)
        {
            if(reader->start == reader->end) return false;

            // The last line, without a line feed.
            size_t length = reader->end - reader->start;

            line->text = reader->buffer + reader->start;

            if(line->text[length - 1] == '\r') length--;

            line->length  = length;
            reader->start = reader->end;
            reader->number++;
            return true;
        }
    }
}

void text_reader_free(text_reader *reader)
{
    free(reader->buffer);
    reader->buffer = NULL;
    reader->size = reader->start = reader->end = 0;
}

bool text_file_split(text_file *file, char *data, size_t size, bool ctrl_z)
{
    memset(file, 0, sizeof(*file));

    if(ctrl_z)
    {
        char *eof = size ? memchr(data, TEXT_EOF_CHAR, size) : NULL;

        if(eof) size = (size_t)(eof - data);
    }

    size_t count = 0;

    for(size_t i = 0; i < size; i++)
        if(data[i] == '\n') count++;

    if(size && data[size - 1] != '\n') count++;

    text_line *lines = malloc((count ? count : 1) * sizeof(text_line));

    if(!lines)
    {
        free(data);
        return false;
    }

    size_t n = 0, start = 0;

    for(size_t i = 0; i <= size && n < count; i++)
    {
        if(i < size && data[i] != '\n') continue;

        size_t length = i - start;

        if(length && data[start + length - 1] == '\r') length--;

        lines[n].text   = data + start;
        lines[n].length = length;
        n++;
        start = i + 1;
    }

    file->data  = data;
    file->size  = size;
    file->lines = lines;
    file->count = count;

    return true;
}

bool text_file_read(text_file *file, text_read_fn read, void *context, bool ctrl_z)
{
    size_t size = 0, capacity = READ_CHUNK;
    char  *data = malloc(capacity);

    memset(file, 0, sizeof(*file));

    if(!data) return false;

    for(;;)
    {
        if(capacity - size < READ_CHUNK)
        {
            char *bigger = realloc(data, capacity * 2);

            if(!bigger)
            {
                free(data);
                return false;
            }

            data = bigger;
            capacity *= 2;
        }

        long got = read(context, data + size, capacity - size);

        if(got < 0)
        {
            free(data);
            return false;
        }

        if(!got) break;

        size += (size_t)got;

        if(ctrl_z && memchr(data + size - (size_t)got, TEXT_EOF_CHAR, (size_t)got)) break;
    }

    return text_file_split(file, data, size, ctrl_z);
}

void text_file_free(text_file *file)
{
    free(file->data);
    free(file->lines);
    memset(file, 0, sizeof(*file));
}