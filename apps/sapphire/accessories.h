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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file accessories.h
 * @brief The accessories SAPPHIRE finds at start-up and offers in every program's menu (D402).
 *
 * Pure logic, with no lib/sapphire types and no syscalls, so the host unit tests exercise it
 * (D343). accessories_scan.c holds the directory scan, which needs dos64_find_*, and is left out
 * of the host tests. SAPPHIRE scans its directory once, as it starts; every program's menu bar
 * then gains an "Accessories" title whose items run the .ACC files found, and F11/F12 keep
 * running CLOCK.ACC and CALC.ACC (D343).
 */

#ifndef DOS64_SAPPHIRE_ACCESSORIES_H
#define DOS64_SAPPHIRE_ACCESSORIES_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define ACCESSORIES_MAX 16        ///< The most accessories offered at once.
#define ACCESSORY_NAME_MAX 64     ///< An accessory file name's longest length, with the terminator.

/** The accessories found: their file names, in directory order. */
typedef struct
{
    char names[ACCESSORIES_MAX][ACCESSORY_NAME_MAX];
    int  count;
} accessories_list;

/** Empties @p list. */
void accessories_clear(accessories_list *list);

/**
 * Adds @p name to @p list, copying it. Returns false when the list is full or the name does not
 * fit ACCESSORY_NAME_MAX; the caller filters with accessory_file_ok() first.
 */
bool accessories_add(accessories_list *list, const char *name);

/** Whether @p name is an accessory's file name: ends in ".ACC", without case, with a name before it. */
bool accessory_name_is(const char *name);

/**
 * Whether a directory entry is an accessory to offer: accessory_file_ok() rejects directories,
 * hidden, system and volume entries and the "." and ".." names, and keeps the rest to
 * accessory_name_is(). @p attributes are the entry's DOS attributes (DOS64_ATTR_*).
 */
bool accessory_file_ok(const char *name, unsigned attributes);

/**
 * Scans @p dir for .ACC files into @p list, replacing its contents. Returns the number found, 0
 * when the directory cannot be read or holds none. Needs dos64_find_* (accessories_scan.c), so the
 * host unit tests leave it out.
 */
int accessories_scan(const char *dir, accessories_list *list);

/* The accessories SAPPHIRE found as it started, one list for every program it runs (D402). main.c
 * fills it once; host.c offers it in every program's menu. */
extern accessories_list host_accessories;

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_ACCESSORIES_H */
