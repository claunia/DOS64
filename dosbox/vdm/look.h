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
 * @file look.h
 * @brief What the console shows of the emulated adapter's look in text modes: its font, palette and DAC (D367).
 *
 * A text-mode program that shares the console's screen may load characters of its own, as Norton's utilities do
 * for their mouse pointer and frames, or change the palette and the DAC. Whatever it left as the emulated BIOS set
 * it stays the console's own, so the console keeps its code page's characters and its colours; what it changed
 * goes to the console. These functions work out what the console is to show; text.cpp gives it to the console.
 */

#ifndef DOS64_VDM_LOOK_H
#define DOS64_VDM_LOOK_H

#include <cstddef>
#include <cstdint>

/// Bytes a character takes in the adapter's font memory, whatever its height.
constexpr int VDM_FONT_STRIDE = 32;

/**
 * The font the console is to show: each of the 256 characters is the program's when it differs from the emulated
 * BIOS's in @p rom and its 9-dot @p alternates, and the console's own otherwise.
 *
 * @param emulated        the adapter's font, VDM_FONT_STRIDE bytes a character.
 * @param emulated_height its scan lines a character.
 * @param rom             the BIOS's font of that height, @p emulated_height bytes a character; NULL when it has none,
 *                        so every character is the program's.
 * @param alternates      the BIOS's 9-dot replacements for that font: a character code and its @p emulated_height
 *                        bytes, again and again, up to a code of 0; NULL for none.
 * @param console         the console's own font, @p console_height bytes a character.
 * @param console_height  its scan lines a character.
 * @param out             256 characters of @p console_height bytes: a shorter glyph gets blank lines below, a taller
 *                        one loses its last lines.
 */
void VDM_LookFont(const uint8_t *emulated, int emulated_height, const uint8_t *rom, const uint8_t *alternates,
                  const uint8_t *console, int console_height, uint8_t *out);

/**
 * The 17 attribute registers (16 palette registers and the border) the console is to show: each is the program's
 * when it differs from the emulated BIOS's @p base, and the console's own otherwise.
 */
void VDM_LookPalette(const uint8_t emulated[17], const uint8_t base[17], const uint8_t console[17], uint8_t out[17]);

/**
 * The 256 DAC entries the console is to show, red, green and blue: each is the program's, from 6 to 8 bits a
 * component, when it differs from the emulated BIOS's @p base, also of 6 bits, and the console's own otherwise.
 */
void VDM_LookDac(const uint8_t emulated[256 * 3], const uint8_t base[256 * 3], const uint8_t console[256 * 3],
                 uint8_t out[256 * 3]);

/**
 * Finds the elements, of @p size bytes each, where @p want differs from @p shown.
 *
 * @return false when none does; otherwise the first that does in @p first and how many up to the last in @p count.
 */
bool VDM_LookChanged(const uint8_t *want, const uint8_t *shown, size_t elements, size_t size, size_t &first,
                     size_t &count);

#endif  // DOS64_VDM_LOOK_H