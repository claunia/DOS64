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
 * @brief USB mass storage quirks: DOS64's quirks and their names.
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