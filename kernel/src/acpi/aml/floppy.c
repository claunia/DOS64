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
 * @file floppy.c
 * @brief Floppy disk controllers described by ACPI: the PNP0700 device, its _CRS and _FDE, and its drives' _FDI.
 *
 * _FDE ("Floppy Disk Enumerate") is a buffer of five 32-bit values: whether drives 0 to 3 are
 * present (0 no, 1 yes), and whether a tape drive is (0 unknown, 1 yes, 2 no). _FDI ("Floppy Drive Information")
 * is a package with the drive number, its type, its largest cylinder, sector and head numbers, and the eleven bytes
 * of the BIOS diskette parameter table, as INT 13h function 08h reports them. Firmware puts _FDI on a device for each
 * drive, below the controller, or on the controller itself.
 */

#include <base/string.h>

#include "internal.h"

static bool controller_resource(void *context, const aml_resource *r)
{
    aml_floppy *out = context;

    if(r->type == AML_RESOURCE_IO && out->port_count < 4)
    {
        out->ports[out->port_count]          = (uint16_t)r->minimum;
        out->port_lengths[out->port_count++] = (uint16_t)r->length;
    }
    else if((r->type == AML_RESOURCE_IRQ || r->type == AML_RESOURCE_INTERRUPT) && r->count && out->irq == 0xFF)
        out->irq = (uint8_t)r->numbers[0];
    else if(r->type == AML_RESOURCE_DMA && r->count && out->dma == 0xFF)
        out->dma = (uint8_t)r->numbers[0];

    return true;
}

static void drive_information(aml_namespace *ns, aml_node *node, uint64_t fallback, aml_floppy *out)
{
    aml_object *info;
    uint64_t    v[16] = {0};

    if(!aml_find(ns, node, "_FDI") || aml_evaluate(ns, node, "_FDI", NULL, 0, &info) != AML_OK) return;

    if(info && info->type == AML_PACKAGE && info->package.count >= 5)
    {
        for(uint32_t i = 0; i < 16 && i < info->package.count; i++)
            if(!aml_get_integer(ns, info->package.items[i], &v[i])) v[i] = 0;

        uint64_t          number = v[0] < 4 ? v[0] : fallback;
        aml_floppy_drive *d      = number < 4 ? &out->drives[number] : NULL;

        if(d)
        {
            d->has_geometry = true;
            d->type         = (uint8_t)v[1];
            d->max_cylinder = (uint16_t)v[2];
            d->max_sector   = (uint8_t)v[3];
            d->max_head     = (uint8_t)v[4];

            for(uint32_t i = 0; i < 11; i++) d->parameters[i] = (uint8_t)v[5 + i];

            if(!out->has_fde) d->present = d->type != 0;
        }
    }

    aml_unref(ns, info);
}

bool aml_floppy_find(aml_namespace *ns, uint32_t index, aml_floppy *out)
{
    for(aml_node *node = NULL; (node = aml_find_device(ns, "PNP0700", node));)
    {
        aml_object *value;

        if(!(aml_device_status(ns, node) & 1) || index--) continue;

        base_memset(out, 0, sizeof(*out));
        out->node = node;
        out->irq = out->dma = 0xFF;

        if(aml_evaluate(ns, node, "_CRS", NULL, 0, &value) == AML_OK)
        {
            if(value && value->type == AML_BUFFER)
                aml_decode_resources(value->buffer.data, value->buffer.length, controller_resource, out);

            aml_unref(ns, value);
        }

        // The digital output register is at base + 2, and some tables list the ports from there.
        out->base = out->port_count ? (uint16_t)(out->ports[0] & ~7) : 0x3F0;

        if(aml_find(ns, node, "_FDE") && aml_evaluate(ns, node, "_FDE", NULL, 0, &value) == AML_OK)
        {
            if(value && value->type == AML_BUFFER && value->buffer.length >= 16)
            {
                const uint8_t *d = value->buffer.data;

                out->has_fde = true;

                for(int i = 0; i < 4; i++) out->drives[i].present = d[4 * i] == 1;

                out->tape = value->buffer.length >= 20 && d[16] == 1;
            }

            aml_unref(ns, value);
        }

        drive_information(ns, node, 0, out);

        for(aml_node *child = node->children; child; child = child->next)
        {
            uint64_t address = 0;

            if(aml_node_type(child) != AML_DEVICE) continue;

            if(aml_find(ns, child, "_ADR")) aml_evaluate_integer(ns, child, "_ADR", &address);

            drive_information(ns, child, address, out);
        }

        return true;
    }

    return false;
}