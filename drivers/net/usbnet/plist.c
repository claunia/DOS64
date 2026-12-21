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
 * @file plist.c
 * @brief XML property lists: a reader into an arena, and a writer into a buffer.
 */

#include "plist.h"

#define copy(to, from, n) __builtin_memcpy(to, from, n)
#define zero(to, n)       __builtin_memset(to, 0, n)

/// Dictionaries and arrays in each other, at most.
#define MAX_DEPTH 32

// ----- Reading

typedef struct
{
    const char  *at, *end;
    plist_arena *arena;
    int          depth;
} reader;

static void *take(plist_arena *a, size_t n)
{
    n = (n + 7) & ~(size_t)7;

    if(n > a->size - a->used) return NULL;

    void *p = a->base + a->used;

    a->used += n;
    zero(p, n);
    return p;
}

static size_t text_length(const char *s)
{
    size_t n = 0;

    while(s[n]) n++;

    return n;
}

static bool same(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

static bool starts(const reader *r, const char *word)
{
    size_t n = text_length(word);

    if((size_t)(r->end - r->at) < n) return false;

    for(size_t i = 0; i < n; i++)
        if(r->at[i] != word[i]) return false;

    return true;
}

static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static void skip_space(reader *r)
{
    while(r->at < r->end && is_space(*r->at)) r->at++;
}

/** Skips @p word's end, as "?>", "-->" or ">": false when the text ends first. */
static bool skip_past(reader *r, const char *word)
{
    while(r->at < r->end)
    {
        if(starts(r, word))
        {
            r->at += text_length(word);
            return true;
        }

        r->at++;
    }

    return false;
}

/** Skips blanks, the XML declaration, the DOCTYPE and comments. */
static bool skip_misc(reader *r)
{
    for(;;)
    {
        skip_space(r);

        if(starts(r, "<?"))
        {
            if(!skip_past(r, "?>")) return false;
        }
        else if(starts(r, "<!--"))
        {
            if(!skip_past(r, "-->")) return false;
        }
        else if(starts(r, "<!"))
        {
            if(!skip_past(r, ">")) return false;
        }
        else
            return true;
    }
}

/**
 * Reads a tag at r->at: its name in @p name, whether it closes (</x>) and whether it closes itself (<x/>). Attributes
 * are skipped.
 */
static bool read_tag(reader *r, char *name, size_t size, bool *closing, bool *empty)
{
    if(!skip_misc(r) || r->at >= r->end || *r->at != '<') return false;

    r->at++;
    *closing = r->at < r->end && *r->at == '/';

    if(*closing) r->at++;

    size_t n = 0;

    while(r->at < r->end && !is_space(*r->at) && *r->at != '>' && *r->at != '/')
    {
        if(n + 1 >= size) return false;

        name[n++] = *r->at++;
    }

    name[n] = 0;

    // Attributes, as plist's version, are not needed.
    while(r->at < r->end && *r->at != '>' && *r->at != '/') r->at++;

    *empty = r->at < r->end && *r->at == '/';

    if(*empty) r->at++;

    if(r->at >= r->end || *r->at != '>') return false;

    r->at++;
    return n > 0;
}

/** Writes code point @p c in UTF-8 at @p out: the bytes written. */
static size_t utf8(uint32_t c, char *out)
{
    if(c < 0x80)
    {
        out[0] = (char)c;
        return 1;
    }

    if(c < 0x800)
    {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }

    if(c < 0x10000)
    {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }

    out[0] = (char)(0xF0 | c >> 18);
    out[1] = (char)(0x80 | (c >> 12 & 0x3F));
    out[2] = (char)(0x80 | (c >> 6 & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

/**
 * The text up to </@p name>, its entities replaced, in the arena and ended with a NUL; its length in @p length. NULL
 * when the closing tag is not there, or the arena is full.
 */
static char *read_text(reader *r, const char *name, size_t *length)
{
    const char *start = r->at;

    while(r->at < r->end && *r->at != '<') r->at++;

    const char *stop = r->at;

    // The closing tag.
    char close[16];
    bool closing, empty;

    if(!read_tag(r, close, sizeof(close), &closing, &empty) || !closing || !same(close, name)) return NULL;

    char  *out = take(r->arena, (size_t)(stop - start) + 1);
    size_t n   = 0;

    if(!out) return NULL;

    for(const char *p = start; p < stop;)
    {
        if(*p != '&')
        {
            out[n++] = *p++;
            continue;
        }

        const char *semicolon = p;

        while(semicolon < stop && *semicolon != ';') semicolon++;

        if(semicolon >= stop) return NULL;

        size_t      len    = (size_t)(semicolon - p - 1);
        const char *entity = p + 1;
        uint32_t    code   = 0;

        if(len == 2 && entity[0] == 'l' && entity[1] == 't')
            code = '<';
        else if(len == 2 && entity[0] == 'g' && entity[1] == 't')
            code = '>';
        else if(len == 3 && entity[0] == 'a' && entity[1] == 'm' && entity[2] == 'p')
            code = '&';
        else if(len == 4 && entity[0] == 'q' && entity[1] == 'u' && entity[2] == 'o' && entity[3] == 't')
            code = '"';
        else if(len == 4 && entity[0] == 'a' && entity[1] == 'p' && entity[2] == 'o' && entity[3] == 's')
            code = '\'';
        else if(len >= 2 && entity[0] == '#')
        {
            bool hexadecimal = entity[1] == 'x' || entity[1] == 'X';

            for(size_t i = hexadecimal ? 2 : 1; i < len; i++)
            {
                char c = entity[i];
                int  d = c >= '0' && c <= '9'                  ? c - '0'
                         : hexadecimal && c >= 'a' && c <= 'f' ? c - 'a' + 10
                         : hexadecimal && c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                               : -1;

                if(d < 0) return NULL;

                code = code * (hexadecimal ? 16 : 10) + (uint32_t)d;

                if(code > 0x10FFFF) return NULL;
            }
        }
        else
            return NULL;

        // An entity's UTF-8 is never longer than the entity: &#x10000; is 9 characters, its UTF-8 4 bytes.
        n += utf8(code, out + n);
        p = semicolon + 1;
    }

    out[n]  = 0;
    *length = n;
    return out;
}

static int base64_value(char c)
{
    return c >= 'A' && c <= 'Z'   ? c - 'A'
           : c >= 'a' && c <= 'z' ? c - 'a' + 26
           : c >= '0' && c <= '9' ? c - '0' + 52
           : c == '+'             ? 62
           : c == '/'             ? 63
                                  : -1;
}

/** Decodes base64 @p text in place, blanks and padding skipped: the bytes, or -1 when it is not base64. */
static long decode_base64(char *text, size_t length)
{
    uint8_t *out  = (uint8_t *)text;
    size_t   n    = 0;
    uint32_t bits = 0;
    int      have = 0;

    for(size_t i = 0; i < length; i++)
    {
        char c = text[i];

        if(is_space(c) || c == '=') continue;

        int v = base64_value(c);

        if(v < 0) return -1;

        bits = bits << 6 | (uint32_t)v;
        have += 6;

        if(have >= 8)
        {
            have -= 8;
            out[n++] = (uint8_t)(bits >> have);
        }
    }

    return (long)n;
}

static plist_node *read_value(reader *r, const char *name, bool empty);

/** The children of a dictionary or an array, up to its closing tag. */
static bool read_children(reader *r, plist_node *parent, bool dict)
{
    plist_node **last = &parent->first;

    if(++r->depth > MAX_DEPTH) return false;

    for(;;)
    {
        char name[16];
        bool closing, empty;

        if(!read_tag(r, name, sizeof(name), &closing, &empty)) return false;

        if(closing)
        {
            r->depth--;
            return same(name, dict ? "dict" : "array");
        }

        const char *key = NULL;

        if(dict)
        {
            size_t length;

            if(!same(name, "key")) return false;

            key = empty ? "" : read_text(r, "key", &length);

            if(!key || !read_tag(r, name, sizeof(name), &closing, &empty) || closing) return false;
        }

        plist_node *child = read_value(r, name, empty);

        if(!child) return false;

        child->key = key;
        *last      = child;
        last       = &child->next;
    }
}

static plist_node *read_value(reader *r, const char *name, bool empty)
{
    plist_node *node = take(r->arena, sizeof(plist_node));

    if(!node) return NULL;

    if(same(name, "dict") || same(name, "array"))
    {
        node->type = same(name, "dict") ? PLIST_DICT : PLIST_ARRAY;
        return empty || read_children(r, node, node->type == PLIST_DICT) ? node : NULL;
    }

    if(same(name, "true") || same(name, "false"))
    {
        node->type    = PLIST_BOOLEAN;
        node->boolean = same(name, "true");

        if(empty) return node;

        char close[16];
        bool closing, self;

        return read_tag(r, close, sizeof(close), &closing, &self) && closing && same(close, name) ? node : NULL;
    }

    size_t length = 0;
    char  *text   = empty ? take(r->arena, 1) : read_text(r, name, &length);

    if(!text) return NULL;

    node->string = text;
    node->length = length;

    if(same(name, "string"))
        node->type = PLIST_STRING;
    else if(same(name, "real"))
        node->type = PLIST_REAL;
    else if(same(name, "date"))
        node->type = PLIST_DATE;
    else if(same(name, "data"))
    {
        long n = decode_base64(text, length);

        if(n < 0) return NULL;

        node->type   = PLIST_DATA;
        node->data   = (const uint8_t *)text;
        node->length = (size_t)n;
        node->string = NULL;
    }
    else if(same(name, "integer"))
    {
        const char *p = text;
        uint64_t    v = 0;

        while(is_space(*p)) p++;

        bool negative = *p == '-';

        if(negative || *p == '+') p++;

        if(*p < '0' || *p > '9') return NULL;

        while(*p >= '0' && *p <= '9') v = v * 10 + (uint64_t)(*p++ - '0');

        while(is_space(*p)) p++;

        if(*p) return NULL;

        node->type    = PLIST_INTEGER;
        node->integer = negative ? -(int64_t)v : (int64_t)v;
    }
    else
        return NULL;

    return node;
}

plist_node *plist_parse(const char *text, size_t length, plist_arena *arena)
{
    reader r = {text, text + length, arena, 0};
    char   name[16];
    bool   closing, empty;

    if(!read_tag(&r, name, sizeof(name), &closing, &empty) || closing) return NULL;

    bool wrapped = same(name, "plist");

    // <plist version="1.0">, then the value.
    if(wrapped && (empty || !read_tag(&r, name, sizeof(name), &closing, &empty) || closing)) return NULL;

    plist_node *root = read_value(&r, name, empty);

    if(!root) return NULL;

    if(wrapped && (!read_tag(&r, name, sizeof(name), &closing, &empty) || !closing || !same(name, "plist")))
        return NULL;

    return root;
}

const plist_node *plist_get(const plist_node *dict, const char *key)
{
    if(!dict || dict->type != PLIST_DICT) return NULL;

    for(const plist_node *n = dict->first; n; n = n->next)
        if(n->key && same(n->key, key)) return n;

    return NULL;
}

const char *plist_get_string(const plist_node *dict, const char *key)
{
    const plist_node *n = plist_get(dict, key);

    return n && n->type == PLIST_STRING ? n->string : NULL;
}

const uint8_t *plist_get_data(const plist_node *dict, const char *key, size_t *length)
{
    const plist_node *n = plist_get(dict, key);

    if(!n || n->type != PLIST_DATA) return NULL;

    *length = n->length;
    return n->data;
}

bool plist_get_boolean(const plist_node *dict, const char *key, bool otherwise)
{
    const plist_node *n = plist_get(dict, key);

    return n && n->type == PLIST_BOOLEAN ? n->boolean : otherwise;
}

// ----- Writing

static void put(plist_writer *w, const char *text, size_t n)
{
    if(w->overflow || n >= w->size - w->used)
    {
        w->overflow = true;
        return;
    }

    copy(w->buffer + w->used, text, n);
    w->used += n;
    w->buffer[w->used] = 0;
}

static void puts_(plist_writer *w, const char *text) { put(w, text, text_length(text)); }

static void indent(plist_writer *w)
{
    for(int i = 0; i < w->depth; i++) put(w, "\t", 1);
}

/** Writes @p text with &, < and > escaped. */
static void escaped(plist_writer *w, const char *text)
{
    for(; *text; text++)
        if(*text == '&')
            puts_(w, "&amp;");
        else if(*text == '<')
            puts_(w, "&lt;");
        else if(*text == '>')
            puts_(w, "&gt;");
        else
            put(w, text, 1);
}

void plist_begin(plist_writer *w, char *buffer, size_t size)
{
    w->buffer   = buffer;
    w->size     = size;
    w->used     = 0;
    w->depth    = 0;
    w->overflow = size == 0;

    if(size) buffer[0] = 0;

    puts_(w,
          "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
          "<plist version=\"1.0\">\n");
}

/** A value's line: <tag>text</tag>. */
static void element(plist_writer *w, const char *tag, const char *text)
{
    indent(w);
    put(w, "<", 1);
    puts_(w, tag);
    put(w, ">", 1);
    escaped(w, text);
    puts_(w, "</");
    puts_(w, tag);
    puts_(w, ">\n");
}

void plist_dict_begin(plist_writer *w)
{
    indent(w);
    puts_(w, "<dict>\n");
    w->depth++;
}

void plist_dict_end(plist_writer *w)
{
    w->depth--;
    indent(w);
    puts_(w, "</dict>\n");
}

void plist_array_begin(plist_writer *w)
{
    indent(w);
    puts_(w, "<array>\n");
    w->depth++;
}

void plist_array_end(plist_writer *w)
{
    w->depth--;
    indent(w);
    puts_(w, "</array>\n");
}

void plist_key(plist_writer *w, const char *key) { element(w, "key", key); }

void plist_string(plist_writer *w, const char *text) { element(w, "string", text); }

void plist_data(plist_writer *w, const uint8_t *data, size_t length)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    indent(w);
    puts_(w, "<data>");

    for(size_t i = 0; i < length; i += 3)
    {
        uint32_t v    = (uint32_t)data[i] << 16 | (i + 1 < length ? (uint32_t)data[i + 1] << 8 : 0) |
                        (i + 2 < length ? data[i + 2] : 0);
        char     q[4] = {digits[v >> 18], digits[v >> 12 & 63], i + 1 < length ? digits[v >> 6 & 63] : '=',
                         i + 2 < length ? digits[v & 63] : '='};

        put(w, q, 4);
    }

    puts_(w, "</data>\n");
}

void plist_integer(plist_writer *w, int64_t value)
{
    char     text[24], *p = text + sizeof(text) - 1;
    uint64_t v = value < 0 ? (uint64_t)0 - (uint64_t)value : (uint64_t)value;

    *p = 0;

    do *--p = (char)('0' + v % 10);
    while(v /= 10);

    if(value < 0) *--p = '-';

    element(w, "integer", p);
}

void plist_boolean(plist_writer *w, bool value)
{
    indent(w);
    puts_(w, value ? "<true/>\n" : "<false/>\n");
}

void plist_node_write(plist_writer *w, const plist_node *node)
{
    switch(node->type)
    {
        case PLIST_DICT:
            plist_dict_begin(w);

            for(const plist_node *n = node->first; n; n = n->next)
            {
                plist_key(w, n->key ? n->key : "");
                plist_node_write(w, n);
            }

            plist_dict_end(w);
            break;
        case PLIST_ARRAY:
            plist_array_begin(w);

            for(const plist_node *n = node->first; n; n = n->next) plist_node_write(w, n);

            plist_array_end(w);
            break;
        case PLIST_STRING:
            plist_string(w, node->string);
            break;
        case PLIST_DATA:
            plist_data(w, node->data, node->length);
            break;
        case PLIST_INTEGER:
            plist_integer(w, node->integer);
            break;
        case PLIST_BOOLEAN:
            plist_boolean(w, node->boolean);
            break;
        case PLIST_REAL:
            element(w, "real", node->string);
            break;
        case PLIST_DATE:
            element(w, "date", node->string);
            break;
    }
}

size_t plist_end(plist_writer *w)
{
    puts_(w, "</plist>\n");
    return w->overflow ? 0 : w->used;
}