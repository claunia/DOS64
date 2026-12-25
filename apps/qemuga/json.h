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
 * @file json.h
 * @brief QEMUGA's JSON: a parser into a tree of values kept in the caller's arrays, and a writer (D401).
 *
 * RFC 8259's JSON, as QMP's messages are. The parser takes one text, an object or any other value, and builds its
 * values in the document's own arrays, with no allocation: a text too deep or too large for them is refused, as a
 * malformed one is. Strings are decoded, \u escapes and their surrogate pairs to UTF-8, and may hold zeros. Numbers
 * keep an int64_t when they are integers in its range, and a double too. The writer appends to a buffer of the
 * caller's, escaping strings, and remembers that it ran out of room instead of writing past it.
 */

#ifndef DOS64_APPS_QEMUGA_JSON_H
#define DOS64_APPS_QEMUGA_JSON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define JSON_DEPTH 32  ///< Arrays and objects inside each other at most.

    typedef enum
    {
        JSON_NULL,
        JSON_FALSE,
        JSON_TRUE,
        JSON_NUMBER,
        JSON_STRING,
        JSON_ARRAY,
        JSON_OBJECT
    } json_type;

    typedef struct json_value
    {
        json_type          type;
        bool               integer;  ///< A number that is an integer in int64_t's range.
        int64_t            number;   ///< Its value, when integer.
        double             real;     ///< A number's value, always.
        const char        *string;   ///< A string's bytes, ended by a zero; an object member's key in key.
        size_t             length;   ///< A string's bytes, without the zero.
        const char        *key;      ///< The member's name, in an object.
        size_t             key_length;
        struct json_value *child;  ///< An array's or object's first element.
        struct json_value *next;   ///< The next element of the array or object holding it.
    } json_value;

    /** Where the parser builds a text's values and strings: the caller's arrays. */
    typedef struct
    {
        json_value *values;
        size_t      value_count, values_used;
        char       *strings;
        size_t      string_size, strings_used;
        const char *error;  ///< Why the last text was refused.
    } json_document;

    void json_document_init(json_document *document, json_value *values, size_t value_count, char *strings,
                            size_t string_size);

    /** Parses @p length bytes of text: its value, or NULL with document->error saying why. */
    const json_value *json_parse(json_document *document, const char *text, size_t length);

    /** An object's member named @p key, or NULL. */
    const json_value *json_member(const json_value *object, const char *key);

    /** Whether a string value is @p text. */
    bool json_is(const json_value *value, const char *text);

    /** What json_writer writes into: the caller's buffer. */
    typedef struct
    {
        char    *buffer;
        size_t   size, length;
        bool     overflow;  ///< Something did not fit: the text is incomplete.
        unsigned depth;
        bool     first[JSON_DEPTH];  ///< Nothing written yet in the array or object at each depth.
        bool     after_key;
    } json_writer;

    void json_writer_init(json_writer *writer, char *buffer, size_t size);
    void json_begin_object(json_writer *writer);
    void json_end_object(json_writer *writer);
    void json_begin_array(json_writer *writer);
    void json_end_array(json_writer *writer);

    /** An object's member's name; its value follows. */
    void json_key(json_writer *writer, const char *key);

    void json_string(json_writer *writer, const char *text);
    void json_string_n(json_writer *writer, const char *text, size_t length);
    void json_integer(json_writer *writer, int64_t value);
    void json_unsigned(json_writer *writer, uint64_t value);
    void json_real(json_writer *writer, double value);
    void json_bool(json_writer *writer, bool value);
    void json_null(json_writer *writer);

    /** @p length bytes as a string of their base64 (RFC 4648), as QEMU's guest agent gives file data. */
    void json_base64(json_writer *writer, const uint8_t *data, size_t length);

    /** A value the parser built, written again. */
    void json_value_write(json_writer *writer, const json_value *value);

    /**
     * Decodes base64 text (RFC 4648, with or without its padding, blanks and line ends passed over) into @p out of
     * @p size bytes: the bytes decoded, or -1 when the text is not base64 or does not fit.
     */
    int64_t json_base64_decode(const char *text, size_t length, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_APPS_QEMUGA_JSON_H