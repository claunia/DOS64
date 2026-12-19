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
 * @file edid.h
 * @brief A display's EDID, as VESA's EDID 1.x base block describes it: who made the display, its name, size and
 * preferred mode.
 */

#ifndef DOS64_SYSINFO_EDID_H
#define DOS64_SYSINFO_EDID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What an EDID's base block says. */
    typedef struct
    {
        char     maker[4];  ///< The three letters of the maker's PNP ID.
        uint16_t product;
        uint32_t serial;      ///< 0 when it gives none.
        unsigned week, year;  ///< When it was made; week 0 when not given.
        bool     model_year;  ///< year is the model's year, not when it was made.
        unsigned version, revision;
        bool     digital;                    ///< A digital input, rather than analogue.
        unsigned width_cm, height_cm;        ///< 0 when not given, as a projector's.
        char     name[14], serial_text[14];  ///< Its descriptors' name and serial number, "" when none.
        unsigned width, height;              ///< The preferred mode, its first detailed timing; 0 when none.
        unsigned clock_khz;                  ///< Its pixel clock.
        unsigned refresh_centihz;            ///< Its refresh rate, in hundredths of a hertz.
        unsigned extensions;                 ///< The blocks after the base one.
        bool     checksum_ok;                ///< The base block's bytes add up to 0, as they must.
    } edid_info;

    /** Reads the base block of @p size bytes of @p edid; false when it is not an EDID. */
    bool edid_parse(const uint8_t *edid, size_t size, edid_info *info);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_EDID_H