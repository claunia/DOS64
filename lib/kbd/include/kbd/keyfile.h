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
 * @file keyfile.h
 * @brief DOS64's KEYBOARD.SYS: keyboard layouts in Unicode, and building a layout for a code page from one.
 *
 * MS-DOS's KEYBOARD.SYS kept a table of bytes for each code page a layout worked with. DOS64's keeps each layout once,
 * in Unicode, and the kernel turns it into the active code page's bytes when KEYB installs it and again whenever the
 * code page changes; what the code page lacks is left out. tools/nls/gen_keyboard.py generates the file from the
 * FreeDOS layout sources. Every number is little-endian.
 *
 * - A 16-byte header: the magic "DOS64KBD", the format version (uint16_t), the number of names (uint16_t) and the size
 *   of the file (uint32_t).
 * - The names, kbd_file_name each: the keyboard code KEYB takes, such as "GR", with a keyboard id, and the offset of
 *   its layout. A layout may have several names and ids; an id of 0 is the one taken when KEYB is given no /ID.
 * - The layouts: a kbd_file_layout, then its layers (kbd_file_layer each), its dead keys (kbd_file_dead each) and the
 *   pairs of the dead keys (kbd_file_pair each).
 *
 * A layout has one layer, or more for keyboards with several alphabets, such as Russian with Latin and Cyrillic, where
 * the layout's commands choose the layer (usually Alt with a Shift key, as FreeDOS's KEYB has it).
 *
 * A layout with KBD_FILE_EXTENDED in its flags has more after its pairs, for what the .KEY files give beyond four
 * characters a key: a kbd_file_extension, its shift planes (kbd_file_plane each, the conditions of kbd_plane), what
 * each key gives in each plane for each layer (a uint32_t a key and plane, key by key, layer by layer: a character,
 * KBD_FILE_DEAD, KBD_FILE_STRING or KBD_FILE_COMMAND with a number), the scan codes of those (a uint8_t each, in the
 * same order, then zero bytes up to a multiple of 4), what keys do when they are released (kbd_file_release each),
 * then the strings: where each starts (a uint32_t each, and one for the end) and their characters (uint32_t each).
 * The four characters of a key may be strings too.
 *
 * Version 3 added the keys beyond F12, a scan code for each character of a key, more than two layers and keys'
 * releases; older versions are not read, as KEYBOARD.SYS is built with the kernel.
 */

#ifndef DOS64_KBD_KEYFILE_H
#define DOS64_KBD_KEYFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <kbd/layout.h>
#include <nls/codepage.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define KBD_FILE_MAGIC   "DOS64KBD"
#define KBD_FILE_VERSION 3

#define KBD_FILE_ALT_GR   0x0001  ///< kbd_file_layout.flags: the right Alt key is AltGr.
#define KBD_FILE_EXTENDED 0x0002  ///< kbd_file_layout.flags: a kbd_file_extension follows the pairs.

#define KBD_FILE_DEAD      0x80000000U  ///< A kbd_file_key character with this bit is a dead key's number.
#define KBD_FILE_STRING    0x40000000U  ///< A character with this bit is the number of one of the layout's strings.
/**
 * A plane's value with this bit is a command of FreeDOS's KEYB: 0 leaves the key to the BIOS's rules, 120 to 123
 * choose layer 0 to 3 (KBD_COMMAND_LAYER), 160 gives nothing, 161 the decimal character, 180 to 187 turn user flags 1
 * to 8 off and 188 to 195 on.
 */
#define KBD_FILE_COMMAND   0x20000000U
#define KBD_FILE_CODEPAGES 16
#define KBD_FILE_LAYERS    KBD_LAYERS_MAX
#define KBD_FILE_COLUMNS   (2 + KBD_PLANES_MAX)  ///< Of a key's release: normal, Shift, then each plane.

    typedef struct
    {
        char     name[8];  ///< Upper case, zero bytes after a shorter one.
        uint16_t id;       ///< Keyboard id for /ID:, or 0.
        uint16_t reserved;
        uint32_t layout;  ///< Offset of the kbd_file_layout in the file.
    } kbd_file_name;

    typedef struct
    {
        uint32_t chars[4];  ///< Unicode of normal, Shift, AltGr and Shift+AltGr; 0 for nothing; or KBD_FILE_DEAD | n.
        uint8_t  scans[4];  ///< The scan code of each character, or 0 for the key's; a character 0 with one gives it.
        uint8_t  scan;      ///< The scan code programs see, or 0 for the key's own.
        uint8_t  flags;     ///< KBD_KEY_CAPS
        uint16_t reserved;
    } kbd_file_key;

    typedef struct
    {
        uint16_t     codepages[KBD_FILE_CODEPAGES];  ///< The code pages the layer is for, 0 after the last.
        kbd_file_key keys[KBD_LAYOUT_KEYS];
    } kbd_file_layer;

    typedef struct
    {
        uint32_t character;  ///< What the dead key gives alone.
        uint16_t first;      ///< Its first pair.
        uint16_t count;
    } kbd_file_dead;

    typedef struct
    {
        uint32_t base;
        uint32_t result;
    } kbd_file_pair;

    typedef struct
    {
        char     name[8];  ///< The layout's own keyboard code.
        uint16_t id;       ///< Its usual keyboard id.
        uint16_t flags;    ///< KBD_FILE_ALT_GR
        uint16_t layers;   ///< 1 or 2.
        uint16_t dead_count;
        uint16_t pair_count;
        uint16_t reserved;
        uint32_t size;                           ///< Of the whole record: this, the layers, dead keys and pairs.
        uint16_t codepages[KBD_FILE_CODEPAGES];  ///< Those it was made for, the preferred first, 0 after the last.
    } kbd_file_layout;

    typedef struct
    {
        uint32_t decimal;  ///< What the keypad's decimal key gives with Num Lock, or 0 for '.'.
        uint16_t plane_count;
        uint16_t string_count;
        uint32_t string_chars;  ///< Characters of all the strings.
        uint16_t release_count;
        uint16_t reserved;
    } kbd_file_extension;

    typedef struct
    {
        uint16_t required;   ///< KBD_PLANE_* that must be on.
        uint16_t forbidden;  ///< KBD_PLANE_* that must be off.
        uint8_t  user_required;
        uint8_t  user_forbidden;
        uint16_t reserved;
    } kbd_file_plane;

    /** What releasing a key does in one layer: a value and scan code for normal, Shift and each plane. */
    typedef struct
    {
        uint8_t  key;
        uint8_t  layer;
        uint8_t  scans[KBD_FILE_COLUMNS];
        uint32_t values[KBD_FILE_COLUMNS];  ///< A character, or KBD_FILE_COMMAND with a number (0 for nothing).
    } kbd_file_release;

    typedef enum
    {
        KBD_FILE_OK = 0,
        KBD_FILE_BAD,        ///< Not DOS64's KEYBOARD.SYS, or damaged.
        KBD_FILE_NO_LAYOUT,  ///< No layout has that name.
        KBD_FILE_NO_ID,      ///< The name is there, but not with that keyboard id.
    } kbd_file_status;

    /**
     * Finds the layout KEYB @p name /ID:@p id names; an @p id of 0 takes the name's usual layout. The record found
     * is checked, and stays inside the file.
     */
    kbd_file_status kbd_file_find(const void *file, size_t size, const char *name, uint16_t id,
                                  const kbd_file_layout **layout);

    /** Checks that a layout record of @p size bytes is whole and consistent, as the kernel does before taking one. */
    bool kbd_file_check(const void *record, size_t size);

    /** The layers of a checked layout that work with @p codepage: from 1 to KBD_FILE_LAYERS. */
    unsigned kbd_file_layers(const kbd_file_layout *layout, uint16_t codepage);

    /** Whether the layout was made for @p codepage. */
    bool kbd_file_has_codepage(const kbd_file_layout *layout, uint16_t codepage);

    /**
     * Builds layer @p layer of a checked layout for a code page: characters the code page lacks give nothing, and so
     * do dead keys whose character and combinations it lacks altogether.
     */
    void kbd_file_build(const kbd_file_layout *layout, unsigned layer, const nls_codepage *codepage, kbd_layout *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_KBD_KEYFILE_H