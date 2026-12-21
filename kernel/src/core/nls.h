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
 * @file nls.h
 * @brief National language support: the country, the code page, and the console fonts that go with it.
 */

#ifndef DOS64_KERNEL_CORE_NLS_H
#define DOS64_KERNEL_CORE_NLS_H

#include <stdbool.h>
#include <stdint.h>

#include <nls/country.h>

/** Registers the national language support syscalls. */
void nls_syscalls_init(void);

/**
 * Sets the country CONFIG.SYS asks for, with @p codepage or the country's own when 0, from @p file or
 * \\DOS64\\COUNTRY.SYS on the boot drive when empty. Without a COUNTRY line (@p given false) a missing file is no
 * error, and the United States with code page 437 stay. Returns false, with the United States kept, when the country or
 * code page cannot be used.
 */
bool nls_startup(uint16_t country, uint16_t codepage, const char *file, bool given);

/**
 * The code page COUNTRY=country,codepage,file chooses: @p codepage, or when 0 the country's own from the country file,
 * without selecting it; the pairs of a double-byte one are registered. 0 when the country file lacks the country.
 */
uint16_t nls_country_codepage(uint16_t country, uint16_t codepage, const char *file);

/** The current country and its tables for the active code page. */
const nls_country *nls_current(void);

/**
 * The country CONFIG.SYS's COUNTRY named, or a program chose since, as its DOS code: 0 when none was, the United
 * States' formats then being only a default. The 802.11 layer's regulatory country (D305).
 */
uint16_t nls_named_country(void);

#endif  // DOS64_KERNEL_CORE_NLS_H