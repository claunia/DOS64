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
 * @file tls.c
 * @brief Thread-local storage support for the test programs and DLLs: the TLS directory the linker points the image at.
 *
 * Laid out as MinGW does it: the linker sorts the .tls$ sections, where the compiler puts TLS variables, between
 * _tls_start in .tls and _tls_end, and the .CRT$XL sections, which hold TLS callbacks, between __xl_a and __xl_z. The
 * kernel copies the template into a block and writes the index to _tls_index.
 */

#include <stdint.h>

typedef void (*tls_callback)(void *module, uint32_t reason, void *reserved);

/** Where the image's TLS template starts and ends. */
__attribute__((section(".tls"), used)) char     _tls_start = 0;
__attribute__((section(".tls$ZZZ"), used)) char _tls_end   = 0;

/** The list of TLS callbacks, ending with a null one. */
__attribute__((section(".CRT$XLA"), used)) const tls_callback __xl_a = 0;
__attribute__((section(".CRT$XLZ"), used)) const tls_callback __xl_z = 0;

/** The index the kernel gives the image. */
uint32_t _tls_index = 0;

/** IMAGE_TLS_DIRECTORY64: the linker makes it the image's TLS directory because of its name. */
__attribute__((section(".rdata$T"), used)) const struct
{
    uint64_t start, end, index, callbacks;
    uint32_t zero_fill, characteristics;
} _tls_used = {(uint64_t)&_tls_start, (uint64_t)&_tls_end, (uint64_t)&_tls_index, (uint64_t)(&__xl_a + 1), 0, 0};