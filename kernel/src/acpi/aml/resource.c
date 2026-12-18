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
 * @file resource.c
 * @brief Decoding resource templates (_CRS, _PRS), after ACPI section 6.4.
 */

#include <base/string.h>

#include "internal.h"

static uint64_t le(const uint8_t *p, uint32_t bytes)
{
    uint64_t v = 0;

    for(uint32_t i = 0; i < bytes; i++) v |= (uint64_t)p[i] << (8 * i);

    return v;
}

static void mask_numbers(aml_resource *r, uint32_t mask)
{
    for(uint32_t i = 0; i < 16; i++)
        if(mask >> i & 1) r->numbers[r->count++] = i;
}

/** Word, DWord and QWord address space descriptors: five fields of @p size bytes after three bytes of flags. */
static void address(aml_resource *r, const uint8_t *d, uint32_t size)
{
    r->type        = AML_RESOURCE_ADDRESS;
    r->flags       = d[0];
    r->alignment   = le(d + 3, size);
    r->minimum     = le(d + 3 + size, size);
    r->maximum     = le(d + 3 + 2 * size, size);
    r->translation = le(d + 3 + 3 * size, size);
    r->length      = le(d + 3 + 4 * size, size);
}

bool aml_decode_resources(const uint8_t *p, size_t length, aml_resource_callback callback, void *context)
{
    const uint8_t *end = p + length;

    while(p < end)
    {
        aml_resource   r = {0};
        const uint8_t *d;
        uint32_t       size, tag;

        if(*p & 0x80)
        {
            if(end - p < 3) return false;

            tag  = *p & 0x7F;
            size = (uint32_t)le(p + 1, 2);
            d    = p + 3;
        }
        else
        {
            tag  = (*p >> 3) & 0x0F;
            size = *p & 7;
            d    = p + 1;

            // The end tag.
            if(tag == 0x0F) return true;

            tag |= 0x100;
        }

        if((size_t)(end - d) < size) return false;

        switch(tag)
        {
            case 0x104:  // IRQ
                if(size < 2) break;

                r.type = AML_RESOURCE_IRQ;
                mask_numbers(&r, (uint32_t)le(d, 2));
                r.flags = AML_IRQ_EDGE;

                if(size >= 3)
                    r.flags = (uint8_t)((d[2] & 1 ? AML_IRQ_EDGE : 0) | (d[2] & 8 ? AML_IRQ_ACTIVE_LOW : 0) |
                                        (d[2] & 0x10 ? AML_IRQ_SHARED : 0));
                break;
            case 0x105:  // DMA
                if(size < 2) break;

                r.type = AML_RESOURCE_DMA;
                mask_numbers(&r, d[0]);
                r.flags = d[1];
                break;
            case 0x108:  // I/O ports
                if(size < 7) break;

                r.type      = AML_RESOURCE_IO;
                r.flags     = d[0] & 1;
                r.minimum   = le(d + 1, 2);
                r.maximum   = le(d + 3, 2);
                r.alignment = d[5];
                r.length    = d[6];
                break;
            case 0x109:  // Fixed I/O ports
                if(size < 3) break;

                r.type    = AML_RESOURCE_IO;
                r.minimum = r.maximum = le(d, 2) & 0x3FF;
                r.length              = d[2];
                break;
            case 0x01:  // Memory24, in units of 256 bytes
                if(size < 9) break;

                r.type      = AML_RESOURCE_MEMORY;
                r.flags     = d[0];
                r.minimum   = le(d + 1, 2) << 8;
                r.maximum   = le(d + 3, 2) << 8;
                r.alignment = le(d + 5, 2);
                r.length    = le(d + 7, 2) << 8;
                break;
            case 0x05:  // Memory32
                if(size < 17) break;

                r.type      = AML_RESOURCE_MEMORY;
                r.flags     = d[0];
                r.minimum   = le(d + 1, 4);
                r.maximum   = le(d + 5, 4);
                r.alignment = le(d + 9, 4);
                r.length    = le(d + 13, 4);
                break;
            case 0x06:  // Memory32Fixed
                if(size < 9) break;

                r.type    = AML_RESOURCE_MEMORY;
                r.flags   = d[0];
                r.minimum = le(d + 1, 4);
                r.length  = le(d + 5, 4);
                r.maximum = r.minimum + (r.length ? r.length - 1 : 0);
                break;
            case 0x07:  // DWord address space
                if(size >= 23) address(&r, d, 4);
                break;
            case 0x08:  // Word address space
                if(size >= 13) address(&r, d, 2);
                break;
            case 0x0A:  // QWord address space
                if(size >= 43) address(&r, d, 8);
                break;
            case 0x0B:  // Extended address space: two more bytes before the fields
                if(size < 53) break;

                address(&r, d + 2, 8);
                r.flags = d[0];
                break;
            case 0x09:  // Extended interrupt
            {
                if(size < 2 || size < 2 + 4u * d[1]) break;

                r.type  = AML_RESOURCE_INTERRUPT;
                r.flags = (uint8_t)((d[0] & 2 ? AML_IRQ_EDGE : 0) | (d[0] & 4 ? AML_IRQ_ACTIVE_LOW : 0) |
                                    (d[0] & 8 ? AML_IRQ_SHARED : 0));

                for(uint32_t i = 0; i < d[1] && r.count < 16; i++)
                    r.numbers[r.count++] = (uint32_t)le(d + 2 + 4 * i, 4);

                break;
            }
            default:
                break;
        }

        if(r.type && !callback(context, &r)) return true;

        p = d + size;
    }

    // No end tag: accepted, as some firmware leaves it out.
    return true;
}