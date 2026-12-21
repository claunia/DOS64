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
 * @file plist.h
 * @brief XML property lists, as lockdown's messages and the pairing records are written: reading and writing.
 *
 * A property list is read into nodes taken from an arena the caller gives, so that nothing is allocated: a dictionary
 * or an array keeps its children in a list, a string is unescaped and ended with a NUL, and data is decoded from
 * base64. The writer puts the same values into a buffer, with the XML declaration and Apple's DOCTYPE, indented by
 * tabs as Apple writes them. Real numbers are kept as their text, and dates as strings.
 */

#ifndef DOS64_PLIST_H
#define DOS64_PLIST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        PLIST_DICT,
        PLIST_ARRAY,
        PLIST_STRING,
        PLIST_DATA,
        PLIST_INTEGER,
        PLIST_BOOLEAN,
        PLIST_REAL,  ///< Its text, in string.
        PLIST_DATE,  ///< Its text, in string.
    } plist_type;

    typedef struct plist_node plist_node;

    struct plist_node
    {
        plist_type     type;
        const char    *key;    ///< In a dictionary: its key; else NULL.
        plist_node    *next;   ///< The next of the dictionary's or array's children.
        plist_node    *first;  ///< A dictionary's or an array's first child.
        const char    *string;
        const uint8_t *data;
        size_t         length;  ///< Of a string or data, in bytes.
        int64_t        integer;
        bool           boolean;
    };

    /** Where the nodes and their text go. */
    typedef struct
    {
        uint8_t *base;
        size_t   size, used;
    } plist_arena;

    /**
     * Reads the property list in @p length bytes of @p text: its root, or NULL when the text is not one, or when the
     * arena is too small.
     */
    plist_node *plist_parse(const char *text, size_t length, plist_arena *arena);

    /** The value of @p key in the dictionary @p dict, or NULL. */
    const plist_node *plist_get(const plist_node *dict, const char *key);

    /** The string of @p key in @p dict, or NULL when it is not one. */
    const char *plist_get_string(const plist_node *dict, const char *key);

    /** The data of @p key in @p dict, its length in @p length: NULL when it is not data. */
    const uint8_t *plist_get_data(const plist_node *dict, const char *key, size_t *length);

    /** The boolean of @p key in @p dict, or @p otherwise when it has none. */
    bool plist_get_boolean(const plist_node *dict, const char *key, bool otherwise);

    /** Writing a property list into a buffer. */
    typedef struct
    {
        char  *buffer;
        size_t size, used;
        int    depth;
        bool   overflow;  ///< The buffer was too small: what was written is cut.
    } plist_writer;

    /** Starts a property list in @p buffer: the XML declaration, the DOCTYPE and <plist>. */
    void plist_begin(plist_writer *w, char *buffer, size_t size);

    void plist_dict_begin(plist_writer *w);
    void plist_dict_end(plist_writer *w);
    void plist_array_begin(plist_writer *w);
    void plist_array_end(plist_writer *w);
    void plist_key(plist_writer *w, const char *key);
    void plist_string(plist_writer *w, const char *text);
    void plist_data(plist_writer *w, const uint8_t *data, size_t length);
    void plist_integer(plist_writer *w, int64_t value);
    void plist_boolean(plist_writer *w, bool value);

    /**
     * Writes a node and its children as the value of the key or array it goes in: a copy of what another list said.
     */
    void plist_node_write(plist_writer *w, const plist_node *node);

    /** Ends the property list: its length, without the NUL that ends it, or 0 when the buffer was too small. */
    size_t plist_end(plist_writer *w);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PLIST_H