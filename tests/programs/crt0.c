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
 * @file crt0.c
 * @brief A minimal start-up for the runtime test programs: the DOS64 program header and the entry point.
 */

#include "dos64.h"

__attribute__((section(".dos64"), used)) const dos64_program_header dos64_header = {
    .magic     = {'D', 'O', 'S', '6', '4', 'E', 'X', 'E'},
    .abi_major = DOS64_ABI_MAJOR,
    .abi_minor = DOS64_ABI_MINOR,
};

/** The compiler calls these for copies and initialisations; the SDK's C library will provide them. */
void *memset(void *destination, int value, size_t length)
{
    unsigned char *d = destination;

    while(length--) *d++ = (unsigned char)value;

    return destination;
}

void *memcpy(void *destination, const void *source, size_t length)
{
    unsigned char       *d = destination;
    const unsigned char *s = source;

    while(length--) *d++ = *s++;

    return destination;
}

/** Called at the start of main by the MinGW target, to run static constructors; C test programs have none. */
void __main(void) {}

/** Where the kernel starts the program, with its PIB in RCX. */
_Noreturn void dos64_start(dos64_pib *pib) { dos64_exit(main(pib)); }