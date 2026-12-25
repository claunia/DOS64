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
 * @file json.c
 * @brief QEMUGA's JSON: a parser into a tree of values kept in the caller's arrays, and a writer (D401).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json.h"

// ----- The parser

typedef struct
{
    json_document *doc;
    const char    *at, *end;
    unsigned       depth;
} parser;

static json_value *parse_value(parser *p);

static void skip_blanks(parser *p)
{
    while(p->at < p->end && (*p->at == ' ' || *p->at == '\t' || *p->at == '\n' || *p->at == '\r')) p->at++;
}

static json_value *fail(parser *p, const char *why)
{
    if(!p->doc->error) p->doc->error = why;

    return NULL;
}

static json_value *new_value(parser *p, json_type type)
{
    if(p->doc->values_used >= p->doc->value_count) return fail(p, "too many values");

    json_value *v = &p->doc->values[p->doc->values_used++];

    memset(v, 0, sizeof(*v));
    v->type = type;
    return v;
}

static bool put_byte(parser *p, char c)
{
    if(p->doc->strings_used >= p->doc->string_size)
    {
        fail(p, "strings too long");
        return false;
    }

    p->doc->strings[p->doc->strings_used++] = c;
    return true;
}

/** Puts code point @p c in UTF-8. */
static bool put_utf8(parser *p, uint32_t c)
{
    if(c < 0x80) return put_byte(p, (char)c);

    if(c < 0x800) return put_byte(p, (char)(0xC0 | c >> 6)) && put_byte(p, (char)(0x80 | (c & 0x3F)));

    if(c < 0x10000)
        return put_byte(p, (char)(0xE0 | c >> 12)) && put_byte(p, (char)(0x80 | (c >> 6 & 0x3F))) &&
               put_byte(p, (char)(0x80 | (c & 0x3F)));

    return put_byte(p, (char)(0xF0 | c >> 18)) && put_byte(p, (char)(0x80 | (c >> 12 & 0x3F))) &&
           put_byte(p, (char)(0x80 | (c >> 6 & 0x3F))) && put_byte(p, (char)(0x80 | (c & 0x3F)));
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';

    if(c >= 'a' && c <= 'f') return c - 'a' + 10;

    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

/** Four hexadecimal digits after \u: their value, or -1. */
static int32_t hex4(parser *p)
{
    if(p->end - p->at < 4) return -1;

    int32_t value = 0;

    for(int i = 0; i < 4; i++)
    {
        int d = hex_digit(p->at[i]);

        if(d < 0) return -1;

        value = value << 4 | d;
    }

    p->at += 4;
    return value;
}

/** A string from its opening quote, decoded into the document's strings: its start, or NULL. */
static const char *parse_string(parser *p, size_t *length)
{
    size_t start = p->doc->strings_used;

    p->at++;

    for(;;)
    {
        if(p->at >= p->end)
        {
            fail(p, "unterminated string");
            return NULL;
        }

        unsigned char c = (unsigned char)*p->at++;

        if(c == '"') break;

        if(c < 0x20)
        {
            fail(p, "control character in a string");
            return NULL;
        }

        if(c != '\\')
        {
            if(!put_byte(p, (char)c)) return NULL;

            continue;
        }

        if(p->at >= p->end)
        {
            fail(p, "unterminated string");
            return NULL;
        }

        char     e = *p->at++;
        uint32_t code;

        switch(e)
        {
            case '"':
            case '\\':
            case '/':
                code = (uint32_t)e;
                break;
            case 'b':
                code = '\b';
                break;
            case 'f':
                code = '\f';
                break;
            case 'n':
                code = '\n';
                break;
            case 'r':
                code = '\r';
                break;
            case 't':
                code = '\t';
                break;
            case 'u':
            {
                int32_t high = hex4(p);

                if(high < 0)
                {
                    fail(p, "invalid \\u escape");
                    return NULL;
                }

                code = (uint32_t)high;

                // A high surrogate takes the low one after it; one alone is kept as U+FFFD.
                if(high >= 0xD800 && high <= 0xDBFF && p->end - p->at >= 6 && p->at[0] == '\\' && p->at[1] == 'u')
                {
                    const char *back = p->at;

                    p->at += 2;

                    int32_t low = hex4(p);

                    if(low >= 0xDC00 && low <= 0xDFFF)
                        code = 0x10000 + (((uint32_t)high - 0xD800) << 10) + ((uint32_t)low - 0xDC00);
                    else
                    {
                        p->at = back;
                        code  = 0xFFFD;
                    }
                }
                else if(high >= 0xD800 && high <= 0xDFFF)
                    code = 0xFFFD;

                break;
            }
            default:
                fail(p, "invalid escape in a string");
                return NULL;
        }

        if(!put_utf8(p, code)) return NULL;
    }

    *length = p->doc->strings_used - start;

    if(!put_byte(p, '\0')) return NULL;

    return p->doc->strings + start;
}

static json_value *parse_number(parser *p)
{
    const char *start = p->at;

    if(p->at < p->end && *p->at == '-') p->at++;

    if(p->at >= p->end || *p->at < '0' || *p->at > '9') return fail(p, "invalid number");

    if(*p->at == '0')
        p->at++;
    else
        while(p->at < p->end && *p->at >= '0' && *p->at <= '9') p->at++;

    bool integer = true;

    if(p->at < p->end && *p->at == '.')
    {
        integer = false;
        p->at++;

        if(p->at >= p->end || *p->at < '0' || *p->at > '9') return fail(p, "invalid number");

        while(p->at < p->end && *p->at >= '0' && *p->at <= '9') p->at++;
    }

    if(p->at < p->end && (*p->at == 'e' || *p->at == 'E'))
    {
        integer = false;
        p->at++;

        if(p->at < p->end && (*p->at == '+' || *p->at == '-')) p->at++;

        if(p->at >= p->end || *p->at < '0' || *p->at > '9') return fail(p, "invalid number");

        while(p->at < p->end && *p->at >= '0' && *p->at <= '9') p->at++;
    }

    char   copy[64];
    size_t n = (size_t)(p->at - start);

    if(n >= sizeof(copy)) return fail(p, "number too long");

    memcpy(copy, start, n);
    copy[n] = '\0';

    json_value *v = new_value(p, JSON_NUMBER);

    if(!v) return NULL;

    v->real = strtod(copy, NULL);

    if(integer)
    {
        // In int64_t's range, by its digits, as a double would round it.
        bool     negative = copy[0] == '-';
        uint64_t value = 0, limit = negative ? (uint64_t)INT64_MAX + 1 : (uint64_t)INT64_MAX;

        v->integer = true;

        for(const char *d = copy + negative; *d; d++)
        {
            uint64_t digit = (uint64_t)(*d - '0');

            if(value > (limit - digit) / 10)
            {
                v->integer = false;
                break;
            }

            value = value * 10 + digit;
        }

        if(v->integer) v->number = negative ? (int64_t)(0 - value) : (int64_t)value;
    }

    return v;
}

static bool literal(parser *p, const char *word)
{
    size_t n = strlen(word);

    if((size_t)(p->end - p->at) < n || memcmp(p->at, word, n)) return false;

    p->at += n;
    return true;
}

/** An array or an object, from its opening bracket. */
static json_value *parse_container(parser *p, bool object)
{
    if(++p->depth > JSON_DEPTH) return fail(p, "nested too deep");

    json_value *v = new_value(p, object ? JSON_OBJECT : JSON_ARRAY);

    if(!v) return NULL;

    json_value **last  = &v->child;
    char         close = object ? '}' : ']';

    p->at++;
    skip_blanks(p);

    if(p->at < p->end && *p->at == close)
    {
        p->at++;
        p->depth--;
        return v;
    }

    for(;;)
    {
        const char *key        = NULL;
        size_t      key_length = 0;

        skip_blanks(p);

        if(object)
        {
            if(p->at >= p->end || *p->at != '"') return fail(p, "expected a member's name");

            if(!(key = parse_string(p, &key_length))) return NULL;

            skip_blanks(p);

            if(p->at >= p->end || *p->at != ':') return fail(p, "expected ':'");

            p->at++;
        }

        json_value *element = parse_value(p);

        if(!element) return NULL;

        element->key        = key;
        element->key_length = key_length;
        *last               = element;
        last                = &element->next;

        skip_blanks(p);

        if(p->at < p->end && *p->at == ',')
        {
            p->at++;
            continue;
        }

        if(p->at < p->end && *p->at == close)
        {
            p->at++;
            p->depth--;
            return v;
        }

        return fail(p, object ? "expected ',' or '}'" : "expected ',' or ']'");
    }
}

static json_value *parse_value(parser *p)
{
    skip_blanks(p);

    if(p->at >= p->end) return fail(p, "unexpected end of input");

    switch(*p->at)
    {
        case '{':
            return parse_container(p, true);
        case '[':
            return parse_container(p, false);
        case '"':
        {
            size_t      length;
            const char *s = parse_string(p, &length);

            if(!s) return NULL;

            json_value *v = new_value(p, JSON_STRING);

            if(v)
            {
                v->string = s;
                v->length = length;
            }

            return v;
        }
        case 't':
            return literal(p, "true") ? new_value(p, JSON_TRUE) : fail(p, "invalid literal");
        case 'f':
            return literal(p, "false") ? new_value(p, JSON_FALSE) : fail(p, "invalid literal");
        case 'n':
            return literal(p, "null") ? new_value(p, JSON_NULL) : fail(p, "invalid literal");
        default:
            return parse_number(p);
    }
}

void json_document_init(json_document *document, json_value *values, size_t value_count, char *strings,
                        size_t string_size)
{
    document->values       = values;
    document->value_count  = value_count;
    document->values_used  = 0;
    document->strings      = strings;
    document->string_size  = string_size;
    document->strings_used = 0;
    document->error        = NULL;
}

const json_value *json_parse(json_document *document, const char *text, size_t length)
{
    parser p = {document, text, text + length, 0};

    document->values_used  = 0;
    document->strings_used = 0;
    document->error        = NULL;

    json_value *v = parse_value(&p);

    if(!v) return NULL;

    skip_blanks(&p);

    if(p.at != p.end) return fail(&p, "text after the value");

    return v;
}

const json_value *json_member(const json_value *object, const char *key)
{
    if(!object || object->type != JSON_OBJECT) return NULL;

    size_t n = strlen(key);

    for(const json_value *m = object->child; m; m = m->next)
        if(m->key_length == n && !memcmp(m->key, key, n)) return m;

    return NULL;
}

bool json_is(const json_value *value, const char *text)
{
    return value && value->type == JSON_STRING && value->length == strlen(text) &&
           !memcmp(value->string, text, value->length);
}

// ----- The writer

static void put(json_writer *w, const char *text, size_t length)
{
    if(w->overflow || length > w->size - w->length)
    {
        w->overflow = true;
        return;
    }

    memcpy(w->buffer + w->length, text, length);
    w->length += length;
}

static void put_char(json_writer *w, char c) { put(w, &c, 1); }

/** The comma before a value, unless it is the first of its array or the value of a key. */
static void before_value(json_writer *w)
{
    if(w->after_key)
    {
        w->after_key = false;
        return;
    }

    if(w->depth)
    {
        if(!w->first[w->depth - 1]) put_char(w, ',');

        w->first[w->depth - 1] = false;
    }
}

void json_writer_init(json_writer *writer, char *buffer, size_t size)
{
    memset(writer, 0, sizeof(*writer));
    writer->buffer = buffer;
    writer->size   = size;
}

static void begin(json_writer *w, char c)
{
    before_value(w);
    put_char(w, c);

    if(w->depth < JSON_DEPTH)
        w->first[w->depth++] = true;
    else
        w->overflow = true;
}

static void end(json_writer *w, char c)
{
    if(w->depth) w->depth--;

    put_char(w, c);
}

void json_begin_object(json_writer *writer) { begin(writer, '{'); }

void json_end_object(json_writer *writer) { end(writer, '}'); }

void json_begin_array(json_writer *writer) { begin(writer, '['); }

void json_end_array(json_writer *writer) { end(writer, ']'); }

static void put_string(json_writer *w, const char *text, size_t length)
{
    static const char hex[] = "0123456789abcdef";

    put_char(w, '"');

    for(size_t i = 0; i < length; i++)
    {
        unsigned char c = (unsigned char)text[i];

        switch(c)
        {
            case '"':
                put(w, "\\\"", 2);
                break;
            case '\\':
                put(w, "\\\\", 2);
                break;
            case '\n':
                put(w, "\\n", 2);
                break;
            case '\r':
                put(w, "\\r", 2);
                break;
            case '\t':
                put(w, "\\t", 2);
                break;
            default:
                if(c < 0x20 || c == 0x7F)
                {
                    char escape[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};

                    put(w, escape, 6);
                }
                else
                    put_char(w, (char)c);
        }
    }

    put_char(w, '"');
}

void json_key(json_writer *writer, const char *key)
{
    before_value(writer);
    put_string(writer, key, strlen(key));
    put_char(writer, ':');
    writer->after_key = true;
}

void json_string(json_writer *writer, const char *text) { json_string_n(writer, text, strlen(text)); }

void json_string_n(json_writer *writer, const char *text, size_t length)
{
    before_value(writer);
    put_string(writer, text, length);
}

void json_integer(json_writer *writer, int64_t value)
{
    char text[24];

    before_value(writer);
    put(writer, text, (size_t)snprintf(text, sizeof(text), "%lld", (long long)value));
}

void json_unsigned(json_writer *writer, uint64_t value)
{
    char text[24];

    before_value(writer);
    put(writer, text, (size_t)snprintf(text, sizeof(text), "%llu", (unsigned long long)value));
}

void json_real(json_writer *writer, double value)
{
    char text[32];

    before_value(writer);
    put(writer, text, (size_t)snprintf(text, sizeof(text), "%.6f", value));
}

void json_bool(json_writer *writer, bool value)
{
    before_value(writer);
    put(writer, value ? "true" : "false", value ? 4 : 5);
}

void json_null(json_writer *writer)
{
    before_value(writer);
    put(writer, "null", 4);
}

static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

void json_base64(json_writer *writer, const uint8_t *data, size_t length)
{
    before_value(writer);
    put_char(writer, '"');

    for(size_t i = 0; i < length; i += 3)
    {
        uint32_t group = (uint32_t)data[i] << 16;
        size_t   n     = length - i < 3 ? length - i : 3;

        if(n > 1) group |= (uint32_t)data[i + 1] << 8;

        if(n > 2) group |= data[i + 2];

        char out[4] = {alphabet[group >> 18], alphabet[group >> 12 & 63], n > 1 ? alphabet[group >> 6 & 63] : '=',
                       n > 2 ? alphabet[group & 63] : '='};

        put(writer, out, 4);
    }

    put_char(writer, '"');
}

void json_value_write(json_writer *writer, const json_value *value)
{
    switch(value->type)
    {
        case JSON_NULL:
            json_null(writer);
            break;
        case JSON_FALSE:
            json_bool(writer, false);
            break;
        case JSON_TRUE:
            json_bool(writer, true);
            break;
        case JSON_NUMBER:
            if(value->integer)
                json_integer(writer, value->number);
            else
            {
                char text[32];

                before_value(writer);
                put(writer, text, (size_t)snprintf(text, sizeof(text), "%.17g", value->real));
            }

            break;
        case JSON_STRING:
            json_string_n(writer, value->string, value->length);
            break;
        case JSON_ARRAY:
        case JSON_OBJECT:
            begin(writer, value->type == JSON_OBJECT ? '{' : '[');

            for(const json_value *e = value->child; e; e = e->next)
            {
                if(value->type == JSON_OBJECT)
                {
                    before_value(writer);
                    put_string(writer, e->key, e->key_length);
                    put_char(writer, ':');
                    writer->after_key = true;
                }

                json_value_write(writer, e);
            }

            end(writer, value->type == JSON_OBJECT ? '}' : ']');
            break;
    }
}

int64_t json_base64_decode(const char *text, size_t length, uint8_t *out, size_t size)
{
    uint32_t group = 0;
    unsigned bits = 0, pad = 0;
    size_t   n = 0;

    for(size_t i = 0; i < length; i++)
    {
        char c = text[i];
        int  v;

        if(c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;

        if(c == '=')
        {
            pad++;
            continue;
        }

        // Nothing but padding after padding.
        if(pad) return -1;

        if(c >= 'A' && c <= 'Z')
            v = c - 'A';
        else if(c >= 'a' && c <= 'z')
            v = c - 'a' + 26;
        else if(c >= '0' && c <= '9')
            v = c - '0' + 52;
        else if(c == '+' || c == '-')
            v = 62;
        else if(c == '/' || c == '_')
            v = 63;
        else
            return -1;

        group = group << 6 | (uint32_t)v;
        bits += 6;

        if(bits >= 8)
        {
            bits -= 8;

            if(n >= size) return -1;

            out[n++] = (uint8_t)(group >> bits);
        }
    }

    // A lone sixth of a group, or too much padding, is not base64.
    if(bits >= 6 || pad > 2) return -1;

    return (int64_t)n;
}