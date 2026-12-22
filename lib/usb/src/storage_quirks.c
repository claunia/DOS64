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
 * @file storage_quirks.c
 * @brief USB mass storage quirks: DOS64's quirks, their names, and reading the user's own from LOADER.INI.
 */

#include <base/string.h>
#include <usb/storage_quirks.h>

/// The quirks' names, by their bits.
static const char *const quirk_names[] = {"NO_UAS",         "IGNORE",        "SINGLE_LUN",       "NO_REPORT_LUNS",
                                          "SLOW",           "CBW_32",        "ANY_TAG",          "NO_RESIDUE",
                                          "CAPACITY_COUNT", "CAPACITY_ODD",  "CAPACITY_OK",      "NO_CAPACITY_16",
                                          "CAPACITY_16",    "NO_MODE_SENSE", "FIRST_READ",       "NO_INQUIRY",
                                          "SYNC_WRITES",    "WRITE_CACHE",   "SENSE_AFTER_SYNC", "SENSE_ANY",
                                          "SENSE_18",       "MAX_64",        "MAX_240",          "MAX_PAGE",
                                          "NO_LOCK",        "NO_FUA",        "NO_ATA_PASS",      "NO_REPORT_OPCODES",
                                          "NO_WRITE_SAME",  "NO_DISC_INFO",  "OVERRIDE"};

#define QUIRK_NAMES (sizeof(quirk_names) / sizeof(quirk_names[0]))

void usb_quirk_names(uint32_t flags, char *buffer, size_t size)
{
    if(!size) return;

    buffer[0] = 0;

    for(unsigned bit = 0; bit < QUIRK_NAMES; bit++)
    {
        if(!(flags & 1u << bit)) continue;

        size_t used = base_strlen(buffer);

        // A name that does not fit is left out whole.
        if(used + (used ? 2 : 0) + base_strlen(quirk_names[bit]) >= size) return;

        if(used) base_strlcat(buffer, ", ", size);

        base_strlcat(buffer, quirk_names[bit], size);
    }

    if(!buffer[0]) base_strlcpy(buffer, "none", size);
}

uint32_t usb_quirk_named(const char *name, size_t length)
{
    for(unsigned bit = 0; bit < QUIRK_NAMES; bit++)
        if(base_strlen(quirk_names[bit]) == length && !base_strncasecmp(name, quirk_names[bit], length))
            return 1u << bit;

    return 0;
}

uint32_t usb_quirk_letter(char letter)
{
    // Linux's letters for its usb-storage.quirks=, as its kernel parameters' documentation gives them to the user,
    // each the DOS64 quirk its quirk became in the table (tools/usb/mkquirks.py).
    static const uint32_t letters[26] = {
        ['a' - 'a'] = USB_QUIRK_SENSE_ANY,      ['b' - 'a'] = USB_QUIRK_SENSE_18,
        ['c' - 'a'] = USB_QUIRK_CAPACITY_COUNT, ['d' - 'a'] = USB_QUIRK_NO_DISC_INFO,
        ['e' - 'a'] = USB_QUIRK_NO_CAPACITY_16, ['f' - 'a'] = USB_QUIRK_NO_REPORT_OPCODES,
        ['g' - 'a'] = USB_QUIRK_MAX_240,        ['h' - 'a'] = USB_QUIRK_CAPACITY_ODD,
        ['i' - 'a'] = USB_QUIRK_IGNORE,         ['j' - 'a'] = USB_QUIRK_NO_REPORT_LUNS,
        ['k' - 'a'] = USB_QUIRK_NO_WRITE_SAME,  ['l' - 'a'] = USB_QUIRK_NO_LOCK,
        ['m' - 'a'] = USB_QUIRK_MAX_64,         ['n' - 'a'] = USB_QUIRK_FIRST_READ,
        ['o' - 'a'] = USB_QUIRK_CAPACITY_OK,    ['p' - 'a'] = USB_QUIRK_WRITE_CACHE,
        ['r' - 'a'] = USB_QUIRK_NO_RESIDUE,     ['s' - 'a'] = USB_QUIRK_SINGLE_LUN,
        ['t' - 'a'] = USB_QUIRK_NO_ATA_PASS,    ['u' - 'a'] = USB_QUIRK_NO_UAS,
        ['w' - 'a'] = USB_QUIRK_NO_MODE_SENSE,  ['y' - 'a'] = USB_QUIRK_SYNC_WRITES,
    };
    char lower = letter >= 'A' && letter <= 'Z' ? (char)(letter - 'A' + 'a') : letter;

    return lower >= 'a' && lower <= 'z' ? letters[lower - 'a'] : 0;
}

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

/** Takes the blanks off both ends of [*start, *end). */
static void trim(const char **start, const char **end)
{
    while(*start < *end && is_blank(**start)) (*start)++;
    while(*end > *start && is_blank((*end)[-1])) (*end)--;
}

/** Reads 1 to 4 hexadecimal digits, the whole of [start, end). */
static bool hex16(const char *start, const char *end, uint16_t *value)
{
    trim(&start, &end);

    if(start == end || end - start > 4) return false;

    *value = 0;

    for(const char *p = start; p < end; p++)
    {
        char    c = *p;
        uint8_t digit;

        if(c >= '0' && c <= '9')
            digit = (uint8_t)(c - '0');
        else if((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
            digit = (uint8_t)((c | 0x20) - 'a' + 10);
        else
            return false;

        *value = (uint16_t)(*value << 4 | digit);
    }

    return true;
}

/** Says what was wrong with a device left out, when nothing was said yet. */
static void complain(char *error, size_t size, const char *what, const char *start, const char *end)
{
    if(!error || !size || error[0]) return;

    size_t length = (size_t)(end - start);

    base_strlcpy(error, what, size);
    base_strlcat(error, ": ", size);

    size_t used = base_strlen(error);

    if(length > size - used - 1) length = size - used - 1;

    base_memcpy(error + used, start, length);
    error[used + length] = 0;
}

/** Reads a device's quirks, [start, end): Linux's letters and DOS64's names separated by +. */
static bool read_quirks(const char *start, const char *end, usb_quirk_user *entry, char *error, size_t size)
{
    trim(&start, &end);

    entry->add   = start < end && *start == '+';
    entry->flags = 0;

    if(entry->add) start++;

    while(start < end)
    {
        const char *part = start;

        while(start < end && *start != '+') start++;

        const char *part_end = start;

        if(start < end) start++;

        trim(&part, &part_end);

        if(part == part_end)
        {
            complain(error, size, "a quirk is missing between two +", part, part_end);
            return false;
        }

        // A name first, then letters: SLOW is the quirk, not s, l, o and w.
        uint32_t named = usb_quirk_named(part, (size_t)(part_end - part));

        if(named)
        {
            entry->flags |= named;
            continue;
        }

        for(const char *p = part; p < part_end; p++)
        {
            uint32_t lettered = usb_quirk_letter(*p);

            if(!lettered)
            {
                complain(error, size, "no quirk is named so, nor has those letters", part, part_end);
                return false;
            }

            entry->flags |= lettered;
        }
    }

    return true;
}

size_t usb_quirk_parse(const char *text, usb_quirk_user *entries, size_t most, char *error, size_t error_size)
{
    size_t count = 0;

    if(error && error_size) error[0] = 0;

    if(!text) return 0;

    const char *p = text;

    while(*p)
    {
        const char *start = p;

        while(*p && *p != ',') p++;

        const char *end = p;

        if(*p) p++;

        trim(&start, &end);

        // An empty device, as a comma at the end leaves, is no device.
        if(start == end) continue;

        const char *colon1 = start, *colon2;

        while(colon1 < end && *colon1 != ':') colon1++;

        for(colon2 = colon1 < end ? colon1 + 1 : end; colon2 < end && *colon2 != ':'; colon2++) {}

        usb_quirk_user entry;

        if(colon2 >= end)
        {
            complain(error, error_size, "not VID:PID:QUIRKS", start, end);
            continue;
        }

        if(!hex16(start, colon1, &entry.vendor) || !hex16(colon1 + 1, colon2, &entry.product))
        {
            complain(error, error_size, "the vendor and product are 4 hexadecimal digits each", start, end);
            continue;
        }

        if(!read_quirks(colon2 + 1, end, &entry, error, error_size)) continue;

        if(count == most)
        {
            complain(error, error_size, "too many devices", start, end);
            continue;
        }

        entries[count++] = entry;
    }

    return count;
}