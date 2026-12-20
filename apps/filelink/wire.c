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
 * @file wire.c
 * @brief The payloads of FILELINK's frames, laid out as DR DOS 6's FILELINK lays them out (D245).
 */

#include "wire.h"

#include <string.h>

/// Where the fields are in the payloads.
#define REQUEST_SWITCHES 0x81
#define REQUEST_DATE     0x83
#define PATH_PATH        0x02
#define PATH_NAME        0x46
#define ENTRY_ATTRIBUTES 0x15  ///< The first 0x15 bytes are DOS's own part of the find data, which nobody reads.
#define ENTRY_TIME       0x16
#define ENTRY_DATE       0x18
#define ENTRY_SIZE       0x1A
#define ENTRY_NAME       0x1E
#define ENTRY_DIRECTORY  0x2D
#define ERROR_CODE       0x02
#define ERROR_MESSAGE    0x04
#define ERROR_NAME       0x06

static void put_number(uint8_t *out, size_t at, uint32_t value, size_t bytes)
{
    for(size_t i = 0; i < bytes; i++) out[at + i] = (uint8_t)(value >> 8 * i);
}

/** A string in a field of @p field bytes, cut to leave room for its NUL. */
static void put_string(uint8_t *out, size_t at, size_t field, const char *text)
{
    const char *end    = memchr(text, '\0', field - 1);
    size_t      length = end ? (size_t)(end - text) : field - 1;

    memcpy(out + at, text, length);
}

uint32_t fl_get_number(const uint8_t *data, size_t length, size_t at, size_t bytes)
{
    uint32_t value = 0;

    for(size_t i = 0; i < bytes && at + i < length; i++) value |= (uint32_t)data[at + i] << 8 * i;

    return value;
}

void fl_get_string(const uint8_t *data, size_t length, size_t at, size_t field, char *out, size_t size)
{
    size_t n = 0;

    for(; n + 1 < size && n < field && at + n < length && data[at + n]; n++) out[n] = (char)data[at + n];

    out[n] = '\0';
}

static const char signature[6] = "DOS64";

void fl_put_hello(const fl_hello *hello, uint8_t out[FL_HELLO_SIZE])
{
    memset(out, 0, FL_HELLO_SIZE);
    memcpy(out, signature, sizeof(signature));
    put_number(out, sizeof(signature), hello->version, 2);
    put_number(out, sizeof(signature) + 2, hello->features, 4);
}

bool fl_get_hello(const uint8_t *data, size_t length, fl_hello *hello)
{
    if(length < FL_HELLO_SIZE || memcmp(data, signature, sizeof(signature))) return false;

    hello->version  = (uint16_t)fl_get_number(data, length, sizeof(signature), 2);
    hello->features = fl_get_number(data, length, sizeof(signature) + 2, 4);
    return true;
}

void fl_put_request(const fl_request *request, uint8_t out[FL_REQUEST_SIZE])
{
    memset(out, 0, FL_REQUEST_SIZE);
    put_string(out, 0, REQUEST_SWITCHES, request->path);
    put_number(out, REQUEST_SWITCHES, request->switches, 2);
    put_number(out, REQUEST_DATE, request->date, 2);
}

void fl_get_request(const uint8_t *data, size_t length, fl_request *request)
{
    fl_get_string(data, length, 0, REQUEST_SWITCHES, request->path, sizeof(request->path));
    request->switches = (uint16_t)fl_get_number(data, length, REQUEST_SWITCHES, 2);
    request->date     = (uint16_t)fl_get_number(data, length, REQUEST_DATE, 2);
}

void fl_put_path(const fl_path *path, uint8_t out[FL_PATH_SIZE])
{
    memset(out, 0, FL_PATH_SIZE);
    put_number(out, 0, path->number, 2);
    put_string(out, PATH_PATH, PATH_NAME - PATH_PATH, path->path);
    put_string(out, PATH_NAME, FL_PATH_SIZE - PATH_NAME, path->name);
}

void fl_get_path(const uint8_t *data, size_t length, fl_path *path)
{
    path->number = (uint16_t)fl_get_number(data, length, 0, 2);
    fl_get_string(data, length, PATH_PATH, PATH_NAME - PATH_PATH, path->path, sizeof(path->path));
    fl_get_string(data, length, PATH_NAME, FL_PATH_SIZE - PATH_NAME, path->name, sizeof(path->name));
}

void fl_put_entry(const fl_entry *entry, uint8_t out[FL_ENTRY_SIZE])
{
    memset(out, 0, FL_ENTRY_SIZE);
    out[ENTRY_ATTRIBUTES] = entry->attributes;
    put_number(out, ENTRY_TIME, entry->time, 2);
    put_number(out, ENTRY_DATE, entry->date, 2);
    put_number(out, ENTRY_SIZE, entry->size, 4);
    put_string(out, ENTRY_NAME, ENTRY_DIRECTORY - 2 - ENTRY_NAME, entry->name);
    put_string(out, ENTRY_DIRECTORY, FL_ENTRY_SIZE - ENTRY_DIRECTORY, entry->directory);
}

void fl_get_entry(const uint8_t *data, size_t length, fl_entry *entry)
{
    entry->attributes = (uint8_t)fl_get_number(data, length, ENTRY_ATTRIBUTES, 1);
    entry->time       = (uint16_t)fl_get_number(data, length, ENTRY_TIME, 2);
    entry->date       = (uint16_t)fl_get_number(data, length, ENTRY_DATE, 2);
    entry->size       = fl_get_number(data, length, ENTRY_SIZE, 4);
    fl_get_string(data, length, ENTRY_NAME, ENTRY_DIRECTORY - 2 - ENTRY_NAME, entry->name, sizeof(entry->name));
    fl_get_string(data, length, ENTRY_DIRECTORY, FL_ENTRY_SIZE - ENTRY_DIRECTORY, entry->directory,
                  sizeof(entry->directory));
}

void fl_put_error(const fl_error *error, uint8_t out[FL_ERROR_SIZE])
{
    memset(out, 0, FL_ERROR_SIZE);
    put_number(out, 0, error->kind, 2);
    put_number(out, ERROR_CODE, (uint16_t)error->code, 2);
    put_number(out, ERROR_MESSAGE, error->message, 2);
    put_string(out, ERROR_NAME, FL_ERROR_SIZE - ERROR_NAME, error->name);
}

void fl_get_error(const uint8_t *data, size_t length, fl_error *error)
{
    error->kind    = (uint16_t)fl_get_number(data, length, 0, 2);
    error->code    = (int16_t)fl_get_number(data, length, ERROR_CODE, 2);
    error->message = (uint16_t)fl_get_number(data, length, ERROR_MESSAGE, 2);
    fl_get_string(data, length, ERROR_NAME, FL_ERROR_SIZE - ERROR_NAME, error->name, sizeof(error->name));
}