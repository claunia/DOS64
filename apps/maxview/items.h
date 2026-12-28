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
 * @file items.h
 * @brief What a MAXVIEW window shows: its items, their kinds, ViewMAX's orders and wildcards, and its information line.
 */

#ifndef MAXVIEW_ITEMS_H
#define MAXVIEW_ITEMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ITEM_NAME 256  ///< Bytes of a name, UTF-8.

    typedef enum
    {
        ITEM_NEW_FOLDER,  ///< Always first in a folder's window: opening it makes a folder.
        ITEM_FOLDER,
        ITEM_APPLICATION,  ///< .EXE, .COM, .BAT, .BTM, .APP and .ACC files.
        ITEM_DOCUMENT,
        ITEM_DRIVE,
    } item_kind;

    /// A drive's kind, as its icon shows it.
    typedef enum
    {
        DRIVE_DISKETTE,
        DRIVE_HARD_DISK,
        DRIVE_CDROM,
        DRIVE_NETWORK,
        DRIVE_RAM,
    } drive_kind;

    typedef struct
    {
        item_kind  kind;
        char       name[ITEM_NAME];
        char       shown[ITEM_NAME];  ///< As it is shown, in the screen's code page; items_add() makes it the name.
        uint64_t   size;
        uint32_t   when;  ///< (year - 1980) << 25 | month << 21 | day << 16 | hour << 11 | minute << 5, as it sorts.
        uint8_t    attributes;  ///< DOS's: 01h read-only, 02h hidden, 04h system, 10h directory, 20h archive.
        uint8_t    drive;       ///< A drive's: 1 for A:.
        drive_kind drive_type;
        bool       selected;
    } item;

    typedef struct
    {
        item *items;
        int   count, capacity;
    } item_list;

    typedef enum
    {
        ORDER_NAME,
        ORDER_TYPE,
        ORDER_SIZE,
        ORDER_DATE,
    } item_order;

    void  items_clear(item_list *l);
    void  items_free(item_list *l);
    item *items_add(item_list *l, item_kind kind, const char *name);

    /** The kind of a file of these attributes and name. */
    item_kind items_kind_of(const char *name, uint8_t attributes);

    /** The type of a name: what follows its last dot, or "". */
    const char *items_type(const char *name);

    /** Writes @p name to @p out, of @p chars + 1 bytes at least, cut to @p chars characters with ~ at its end when it
     *  is longer. Returns its length; with no room, 0 characters, it is empty. */
    size_t items_cut(const char *name, size_t chars, char *out);

    /** Whether @p name is a Sapphire program: a .APP or .ACC file, which SAPPHIRE runs as its own coroutine,
     *  beside the caller, instead of COMMAND.COM running it (D343). */
    bool items_sapphire_program(const char *name);

    /** Whether @p name is a Sapphire accessory: a .ACC file, which runs modal, waited for, as the
     *  accessory shortcuts run it (D253). */
    bool items_sapphire_accessory(const char *name);

    /**
     * Whether @p name, UTF-8, matches the DOS wildcard @p pattern, as the kernel's searches match (lib/fs's
     * fs_wildcard_match()): by characters rather than bytes, whatever their case in any script; *.* matches all, and
     * FOO.* matches FOO.
     */
    bool items_match(const char *pattern, const char *name);

    /**
     * Sorts as ViewMAX's View menu does: New Folder first, the folders by name, then the files by name, by type and
     * name, by size, the largest first, or by date, the newest first.
     */
    void items_sort(item_list *l, item_order order);

    /** @p value with a comma every three digits, as 6,323,154. */
    void items_thousands(uint64_t value, char *out, size_t size);

    /** The information line of a window: "4 folder(s).  297,595 bytes in 49 file(s)", and " sorted by ..." when
     *  @p order_too. */
    void items_info(const item_list *l, item_order order, bool order_too, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_ITEMS_H