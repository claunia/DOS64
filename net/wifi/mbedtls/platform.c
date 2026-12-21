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
 * @file platform.c
 * @brief What the kernel's mbedTLS asks of the kernel: its memory, from the kernel's heap, strcmp(), which it calls to
 * look a hash up by name, and strlen(), which the bignums' reading of text calls, which the kernel has no symbols for.
 */

#include <base/string.h>
#include <stddef.h>
#include <stdint.h>

#include "mm/kheap.h"

void  *dos64_wifi_mbedtls_calloc(size_t count, size_t size);
void   dos64_wifi_mbedtls_free(void *block);
int    strcmp(const char *a, const char *b);
size_t strlen(const char *s);

void *dos64_wifi_mbedtls_calloc(size_t count, size_t size)
{
    if(size && count > SIZE_MAX / size) return NULL;

    size_t bytes = count * size;

    return kzalloc(bytes ? bytes : 1);
}

void dos64_wifi_mbedtls_free(void *block)
{
    if(block) kfree(block);
}

int strcmp(const char *a, const char *b) { return base_strcmp(a, b); }

size_t strlen(const char *s) { return base_strlen(s); }