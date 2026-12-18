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
 * @file serial.c
 * @brief Serial ports described by ACPI: PNP0500 and PNP0501 devices, and their _CRS and _UID.
 *
 * A 16550-compatible port is a PNP0501 device (PNP0500 for an 8250 or 16450) with eight I/O ports and an interrupt in
 * its _CRS. Firmware gives COM1 to COM4 _UID 1 to 4 as a rule, which the kernel uses as their numbers when it can.
 */

#include <base/string.h>

#include "internal.h"

static bool port_resource(void *context, const aml_resource *r)
{
    aml_serial *out = context;

    if(r->type == AML_RESOURCE_IO && !out->base && r->length >= 8)
        out->base = (uint16_t)r->minimum;
    else if((r->type == AML_RESOURCE_IRQ || r->type == AML_RESOURCE_INTERRUPT) && r->count && out->irq == 0xFF)
    {
        out->irq       = (uint8_t)r->numbers[0];
        out->irq_flags = r->flags;
    }

    return true;
}

/** The next PNP0500 or PNP0501 device after @p after, in namespace order. */
static aml_node *next_port(aml_namespace *ns, aml_node *after)
{
    for(aml_node *node = after ? aml_next_node(after) : aml_root(ns); node; node = aml_next_node(node))
        if(aml_node_type(node) == AML_DEVICE &&
           (aml_device_matches(ns, node, "PNP0501") || aml_device_matches(ns, node, "PNP0500")))
            return node;

    return NULL;
}

bool aml_serial_find(aml_namespace *ns, uint32_t index, aml_serial *out)
{
    for(aml_node *node = NULL; (node = next_port(ns, node));)
    {
        aml_object *value;

        if(!(aml_device_status(ns, node) & 1) || index--) continue;

        base_memset(out, 0, sizeof(*out));
        out->node = node;
        out->irq  = 0xFF;

        if(aml_evaluate(ns, node, "_CRS", NULL, 0, &value) == AML_OK)
        {
            if(value && value->type == AML_BUFFER)
                aml_decode_resources(value->buffer.data, value->buffer.length, port_resource, out);

            aml_unref(ns, value);
        }

        uint64_t uid = 0;

        if(aml_find(ns, node, "_UID") && aml_evaluate_integer(ns, node, "_UID", &uid) == AML_OK) out->uid = uid;

        return true;
    }

    return false;
}