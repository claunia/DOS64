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
 * @file look.cpp
 * @brief What the console shows of the emulated adapter's font, palette and DAC in text modes (D367).
 */

#include "look.h"

#include <algorithm>
#include <cstring>

namespace
{

/** Whether a character of the adapter's font is the BIOS's, plain or with its 9-dot replacement. */
bool bios_glyph(int character, const uint8_t *glyph, int height, const uint8_t *rom, const uint8_t *alternates)
{
    if(std::memcmp(glyph, rom + static_cast<size_t>(character) * height, static_cast<size_t>(height)) == 0) return true;

    if(!alternates) return false;

    for(const uint8_t *entry = alternates; *entry; entry += 1 + height)
        if(*entry == character) return std::memcmp(glyph, entry + 1, static_cast<size_t>(height)) == 0;

    return false;
}

}  // namespace

void VDM_LookFont(const uint8_t *emulated, int emulated_height, const uint8_t *rom, const uint8_t *alternates,
                  const uint8_t *console, int console_height, uint8_t *out)
{
    const int lines = std::min(emulated_height, console_height);

    for(int character = 0; character < 256; character++)
    {
        const uint8_t *glyph = emulated + static_cast<size_t>(character) * VDM_FONT_STRIDE;
        uint8_t       *to    = out + static_cast<size_t>(character) * console_height;

        if(rom && bios_glyph(character, glyph, emulated_height, rom, alternates))
        {
            std::memcpy(to, console + static_cast<size_t>(character) * console_height,
                        static_cast<size_t>(console_height));
            continue;
        }

        std::memcpy(to, glyph, static_cast<size_t>(lines));
        std::memset(to + lines, 0, static_cast<size_t>(console_height - lines));
    }
}

void VDM_LookPalette(const uint8_t emulated[17], const uint8_t base[17], const uint8_t console[17], uint8_t out[17])
{
    for(int i = 0; i < 17; i++) out[i] = emulated[i] == base[i] ? console[i] : emulated[i];
}

void VDM_LookDac(const uint8_t emulated[256 * 3], const uint8_t base[256 * 3], const uint8_t console[256 * 3],
                 uint8_t out[256 * 3])
{
    for(int i = 0; i < 256 * 3; i += 3)
    {
        if(std::memcmp(emulated + i, base + i, 3) == 0)
        {
            std::memcpy(out + i, console + i, 3);
            continue;
        }

        for(int component = 0; component < 3; component++)
        {
            const uint8_t six = emulated[i + component] & 0x3F;

            out[i + component] = static_cast<uint8_t>(six << 2 | six >> 4);
        }
    }
}

bool VDM_LookChanged(const uint8_t *want, const uint8_t *shown, size_t elements, size_t size, size_t &first,
                     size_t &count)
{
    size_t start = elements, last = 0;

    for(size_t i = 0; i < elements; i++)
    {
        if(std::memcmp(want + i * size, shown + i * size, size) == 0) continue;

        if(start == elements) start = i;

        last = i;
    }

    if(start == elements) return false;

    first = start;
    count = last - start + 1;
    return true;
}