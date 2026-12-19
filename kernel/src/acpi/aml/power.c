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
 * @file power.c
 * @brief Batteries and AC adapters described by ACPI: the PNP0C0A device's _BIX or _BIF and _BST, and the ACPI0003
 * device's _PSR, from the ACPI specification's power source and power meter devices.
 *
 * _BIF, ACPI 1.0's battery information, is a package of the power unit, the design capacity, the last full charge
 * capacity, the technology, the design voltage, the warning and low capacities, two granularities, and the model,
 * serial number, type and OEM as strings. _BIX, from ACPI 4.0, puts a revision first and the cycle count and sampling
 * figures after the low capacity, and is used when there. _BST is the state, the present rate, the remaining capacity
 * and the present voltage.
 */

#include <base/string.h>

#include "internal.h"

static uint32_t integer_at(aml_namespace *ns, const aml_object *package, uint32_t index)
{
    uint64_t value;

    if(index >= package->package.count || !aml_get_integer(ns, package->package.items[index], &value))
        return AML_BATTERY_UNKNOWN;

    return value > 0xFFFFFFFF ? AML_BATTERY_UNKNOWN : (uint32_t)value;
}

static void string_at(const aml_object *package, uint32_t index, char *out, size_t size)
{
    out[0] = '\0';

    if(index >= package->package.count) return;

    const aml_object *item = package->package.items[index];

    if(item && item->type == AML_STRING)
        base_strlcpy(out, item->string.data, size);
    else if(item && item->type == AML_BUFFER)
    {
        size_t n = item->buffer.length < size - 1 ? item->buffer.length : size - 1;

        base_memcpy(out, item->buffer.data, n);
        out[n] = '\0';
    }
}

/** The battery's fixed information, from _BIX or _BIF. */
static void information(aml_namespace *ns, aml_node *node, aml_battery *out)
{
    aml_object *info = NULL;
    bool        bix  = aml_find(ns, node, "_BIX") && aml_evaluate(ns, node, "_BIX", NULL, 0, &info) == AML_OK && info &&
                       info->type == AML_PACKAGE && info->package.count >= 20;

    if(!bix)
    {
        aml_unref(ns, info);
        info = NULL;

        if(!aml_find(ns, node, "_BIF") || aml_evaluate(ns, node, "_BIF", NULL, 0, &info) != AML_OK || !info ||
           info->type != AML_PACKAGE || info->package.count < 13)
        {
            aml_unref(ns, info);
            return;
        }
    }

    // _BIX's fields are _BIF's after its revision, with the cycle count and four more after the low capacity.
    uint32_t at = bix ? 1 : 0, strings = bix ? 16 : 9;

    out->milliamps       = integer_at(ns, info, at) == 1;
    out->design_capacity = integer_at(ns, info, at + 1);
    out->full_capacity   = integer_at(ns, info, at + 2);
    out->rechargeable    = integer_at(ns, info, at + 3) == 1;
    out->design_voltage  = integer_at(ns, info, at + 4);
    out->warning         = integer_at(ns, info, at + 5);
    out->low             = integer_at(ns, info, at + 6);
    out->cycles          = bix ? integer_at(ns, info, 8) : AML_BATTERY_UNKNOWN;

    string_at(info, strings, out->model, sizeof(out->model));
    string_at(info, strings + 1, out->serial, sizeof(out->serial));
    string_at(info, strings + 2, out->type, sizeof(out->type));
    string_at(info, strings + 3, out->oem, sizeof(out->oem));
    aml_unref(ns, info);
}

bool aml_battery_find(aml_namespace *ns, uint32_t index, aml_battery *out)
{
    for(aml_node *node = NULL; (node = aml_find_device(ns, "PNP0C0A", node));)
    {
        if(index--) continue;

        base_memset(out, 0, sizeof(*out));
        out->node            = node;
        out->design_capacity = out->full_capacity = out->design_voltage = AML_BATTERY_UNKNOWN;
        out->warning = out->low = out->cycles = AML_BATTERY_UNKNOWN;
        out->rate = out->remaining = out->voltage = AML_BATTERY_UNKNOWN;

        // _STA's bit 4 says a battery is in the bay.
        out->present = aml_device_status(ns, node) & 0x10;

        if(!out->present) return true;

        information(ns, node, out);

        aml_object *status;

        if(aml_evaluate(ns, node, "_BST", NULL, 0, &status) == AML_OK)
        {
            if(status && status->type == AML_PACKAGE && status->package.count >= 4)
            {
                out->state     = integer_at(ns, status, 0);
                out->rate      = integer_at(ns, status, 1);
                out->remaining = integer_at(ns, status, 2);
                out->voltage   = integer_at(ns, status, 3);
            }

            aml_unref(ns, status);
        }

        return true;
    }

    return false;
}

int aml_ac_online(aml_namespace *ns)
{
    aml_node *node = aml_find_device(ns, "ACPI0003", NULL);
    uint64_t  online;

    if(!node || aml_evaluate_integer(ns, node, "_PSR", &online) != AML_OK) return -1;

    return online ? 1 : 0;
}