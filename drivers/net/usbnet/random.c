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
 * @file random.c
 * @brief IPHETH.SYS's random generator for keys and TLS: mbedTLS's CTR_DRBG, seeded from the kernel's generator.
 *
 * Apart from iphone.c, as mbedTLS's headers and the Linux driver interface's do not go together.
 */

#include <stdbool.h>
#include <stddef.h>

#include <dos64/driver.h>
#include <mbedtls/ctr_drbg.h>

static mbedtls_ctr_drbg_context drbg;
static bool                     seeded;

static int kernel_entropy(void *context, unsigned char *out, size_t length)
{
    (void)context;
    dos64k_random(out, length);
    return 0;
}

/** Random bytes, as mbedTLS's generators give them: 0, or an error. Seeded at its first call. */
int iphone_random(void *context, unsigned char *out, size_t length)
{
    (void)context;

    if(!seeded)
    {
        static const unsigned char personal[] = "DOS64 IPHETH.SYS";

        mbedtls_ctr_drbg_init(&drbg);

        int r = mbedtls_ctr_drbg_seed(&drbg, kernel_entropy, NULL, personal, sizeof(personal) - 1);

        if(r) return r;

        seeded = true;
    }

    return mbedtls_ctr_drbg_random(&drbg, out, length);
}