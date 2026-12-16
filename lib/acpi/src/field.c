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
 * @file field.c
 * @brief Field units over operation regions, index and bank fields, and buffer fields.
 *
 * A field is read and written in units of its access width, aligned to that width within the region: a field that
 * covers only part of a unit has the rest of the unit preserved, or written as ones or zeros, as its update rule
 * says. Region accesses go to the host's read and write callbacks; PCI configuration regions are given the address
 * of the device they are declared in, from its _ADR and the bus of the bridges above it.
 */

#include <base/string.h>

#include "internal.h"

#define MAX_FIELD_BYTES 4096

static uint64_t mask(uint32_t bits) { return bits >= 64 ? ~0ULL : (1ULL << bits) - 1; }

static void put_bits(uint8_t *d, uint32_t at, uint32_t count, uint64_t v)
{
    for(uint32_t i = 0; i < count; i++, at++)
    {
        if(v >> i & 1)
            d[at / 8] |= (uint8_t)(1U << (at % 8));
        else
            d[at / 8] &= (uint8_t)~(1U << (at % 8));
    }
}

static uint64_t get_bits(const uint8_t *s, uint32_t at, uint32_t count)
{
    uint64_t v = 0;

    for(uint32_t i = 0; i < count; i++, at++) v |= (uint64_t)(s[at / 8] >> (at % 8) & 1) << i;

    return v;
}

static aml_node *enclosing_device(aml_node *node)
{
    for(; node; node = node->parent)
        if(aml_node_type(node) == AML_DEVICE) return node;

    return NULL;
}

static bool is_root_bridge(aml_namespace *ns, aml_node *node)
{ return aml_device_matches(ns, node, "PNP0A03") || aml_device_matches(ns, node, "PNP0A08"); }

/** The segment and bus of the PCI bus that @p bridge (a root bridge or a PCI-to-PCI bridge's device) leads to. */
static void bridge_bus(aml_namespace *ns, aml_node *bridge, uint64_t *segment, uint64_t *bus, int depth)
{
    uint64_t address, parent_bus, value;

    *segment = *bus = 0;

    if(!bridge || depth > 8) return;

    if(is_root_bridge(ns, bridge))
    {
        if(aml_find(ns, bridge, "_SEG")) aml_evaluate_integer(ns, bridge, "_SEG", segment);
        if(aml_find(ns, bridge, "_BBN")) aml_evaluate_integer(ns, bridge, "_BBN", bus);

        return;
    }

    if(!aml_find(ns, bridge, "_ADR") || aml_evaluate_integer(ns, bridge, "_ADR", &address) != AML_OK) return;

    bridge_bus(ns, enclosing_device(bridge->parent), segment, &parent_bus, depth + 1);

    // The bridge's secondary bus number.
    if(ns->host.read &&
       ns->host.read(ns->host.context, AML_SPACE_PCI,
                     AML_PCI_ADDRESS(*segment, parent_bus, address >> 16, address & 0xFFFF, 0x19), 8, &value))
        *bus = value & 0xFF;
}

static void locate_pci(aml_namespace *ns, aml_node *region_node, aml_object *region)
{
    aml_node *device  = enclosing_device(region_node->parent);
    uint64_t  address = 0, segment, bus;

    if(device && aml_find(ns, device, "_ADR")) aml_evaluate_integer(ns, device, "_ADR", &address);

    if(device && is_root_bridge(ns, device))
        bridge_bus(ns, device, &segment, &bus, 0);
    else
        bridge_bus(ns, device ? enclosing_device(device->parent) : NULL, &segment, &bus, 0);

    region->region.pci     = AML_PCI_ADDRESS(segment, bus, (address >> 16) & 0x1F, address & 7, 0);
    region->region.located = true;
}

static bool field_bits(aml_namespace *ns, aml_object *field, uint8_t *data, bool write);

static bool field_integer(aml_namespace *ns, aml_node *node, uint64_t *value, bool write)
{
    uint8_t bytes[8];

    node = aml_node_target(node);

    if(!node || !node->object || node->object->type != AML_FIELD_UNIT || node->object->field.bit_length > 64)
        return false;

    for(int i = 0; i < 8; i++) bytes[i] = (uint8_t)(*value >> (8 * i));

    if(!field_bits(ns, node->object, bytes, write)) return false;

    *value = get_bits(bytes, 0, node->object->field.bit_length);

    return true;
}

/** Reads or writes one access unit, @p width bytes at byte @p offset of the field's region. */
static bool unit_access(aml_namespace *ns, aml_object *field, uint64_t offset, uint32_t width, uint64_t *value,
                        bool write)
{
    if(field->field.kind == 2)
    {
        // Index fields: the index register selects the unit, and the data register holds it.
        uint64_t index = offset;

        return field_integer(ns, field->field.selector, &index, true) &&
               field_integer(ns, field->field.region, value, write);
    }

    if(field->field.kind == 1)
    {
        uint64_t bank = field->field.bank;

        if(!field_integer(ns, field->field.selector, &bank, true)) return false;
    }

    aml_node   *node   = aml_node_target(field->field.region);
    aml_object *region = node ? node->object : NULL;

    if(!region || region->type != AML_REGION || offset + width > region->region.length) return false;

    uint64_t address = region->region.offset + offset;

    if(region->region.space == AML_SPACE_PCI)
    {
        if(!region->region.located) locate_pci(ns, node, region);

        address += region->region.pci;
    }

    if(write)
        return ns->host.write && ns->host.write(ns->host.context, region->region.space, address, width * 8, *value);

    *value = 0;

    return ns->host.read && ns->host.read(ns->host.context, region->region.space, address, width * 8, value);
}

static uint32_t access_width(aml_namespace *ns, aml_object *field)
{
    uint32_t    width = 1, first = field->field.bit_offset, last = first + field->field.bit_length - 1;
    aml_node   *node   = field->field.kind == 2 ? NULL : aml_node_target(field->field.region);
    aml_object *region = node ? node->object : NULL;

    switch(field->field.flags & 0x0F)
    {
        case 2:
            width = 2;
            break;
        case 3:
            width = 4;
            break;
        case 4:
            width = 8;
            break;
        case 0:
            // AnyAcc: the narrowest aligned unit that holds the whole field.
            for(width = 1; width < 8 && first / (width * 8) != last / (width * 8); width *= 2);
            break;
        default:
            break;
    }

    (void)ns;

    // I/O ports go up to 32 bits.
    if(width > 4 && region && region->type == AML_REGION && region->region.space == AML_SPACE_IO) width = 4;

    return width;
}

/** Reads the field into @p data, or writes it from @p data, which holds its bits from bit 0. */
static bool field_bits(aml_namespace *ns, aml_object *field, uint8_t *data, bool write)
{
    uint32_t width = access_width(ns, field), unit_bits = width * 8, bits = field->field.bit_length;
    uint64_t position = field->field.bit_offset;

    for(uint32_t done = 0; done < bits;)
    {
        uint64_t unit  = position / unit_bits;
        uint32_t shift = (uint32_t)(position % unit_bits);
        uint32_t take  = unit_bits - shift < bits - done ? unit_bits - shift : bits - done;
        uint64_t raw   = 0;

        if(!write)
        {
            if(!unit_access(ns, field, unit * width, width, &raw, false)) return false;

            put_bits(data, done, take, raw >> shift);
        }
        else
        {
            uint64_t piece = get_bits(data, done, take);
            uint8_t  rule  = (field->field.flags >> 5) & 3;

            if(take < unit_bits)
            {
                if(rule == 0)
                {
                    if(!unit_access(ns, field, unit * width, width, &raw, false)) return false;
                }
                else if(rule == 1)
                    raw = ~0ULL;

                raw = (raw & ~(mask(take) << shift)) | piece << shift;
            }
            else
                raw = piece;

            if(!unit_access(ns, field, unit * width, width, &raw, true)) return false;
        }

        done += take;
        position += take;
    }

    return true;
}

/** An integer, when @p bits fit in one, or a buffer, made from @p data. */
static aml_object *bits_object(aml_namespace *ns, const uint8_t *data, uint32_t bits)
{
    if(bits <= (uint32_t)ns->int_bytes * 8) return aml_integer(ns, get_bits(data, 0, bits));

    return aml_new_buffer(ns, data, (bits + 7) / 8);
}

/** The bits of @p value to write, in a zeroed buffer of @p bytes. */
static uint8_t *value_bits(aml_namespace *ns, aml_object *value, uint32_t bytes)
{
    aml_object *b    = aml_get_buffer(ns, value);
    uint8_t    *data = b ? aml_alloc(ns, bytes) : NULL;

    if(data) base_memcpy(data, b->buffer.data, b->buffer.length < bytes ? b->buffer.length : bytes);

    aml_unref(ns, b);

    return data;
}

bool aml_field_read(aml_namespace *ns, aml_object *field, aml_object **out)
{
    uint32_t bytes = (field->field.bit_length + 7) / 8;
    uint8_t *data;

    *out = NULL;

    if(!bytes || bytes > MAX_FIELD_BYTES || !(data = aml_alloc(ns, bytes))) return false;

    if(field_bits(ns, field, data, false)) *out = bits_object(ns, data, field->field.bit_length);

    aml_free(ns, data);

    return *out != NULL;
}

bool aml_field_write(aml_namespace *ns, aml_object *field, aml_object *value)
{
    uint32_t bytes = (field->field.bit_length + 7) / 8;
    uint8_t *data;
    bool     ok;

    if(!bytes || bytes > MAX_FIELD_BYTES || !(data = value_bits(ns, value, bytes))) return false;

    ok = field_bits(ns, field, data, true);
    aml_free(ns, data);

    return ok;
}

bool aml_buffer_field_read(aml_namespace *ns, aml_object *field, aml_object **out)
{
    aml_object *buffer = field->buffer_field.buffer;
    uint32_t    bits = field->buffer_field.bit_length, bytes = (bits + 7) / 8;
    uint8_t    *data;

    *out = NULL;

    if(field->buffer_field.bit_offset + (uint64_t)bits > (uint64_t)buffer->buffer.length * 8) return false;

    if(!(data = aml_alloc(ns, bytes))) return false;

    for(uint32_t done = 0; done < bits; done += 64)
    {
        uint32_t take = bits - done < 64 ? bits - done : 64;

        put_bits(data, done, take, get_bits(buffer->buffer.data, field->buffer_field.bit_offset + done, take));
    }

    *out = bits_object(ns, data, bits);
    aml_free(ns, data);

    return *out != NULL;
}

bool aml_buffer_field_write(aml_namespace *ns, aml_object *field, aml_object *value)
{
    aml_object *buffer = field->buffer_field.buffer;
    uint32_t    bits = field->buffer_field.bit_length, bytes = (bits + 7) / 8;
    uint8_t    *data;

    if(field->buffer_field.bit_offset + (uint64_t)bits > (uint64_t)buffer->buffer.length * 8) return false;

    if(!(data = value_bits(ns, value, bytes))) return false;

    for(uint32_t done = 0; done < bits; done += 64)
    {
        uint32_t take = bits - done < 64 ? bits - done : 64;

        put_bits(buffer->buffer.data, field->buffer_field.bit_offset + done, take, get_bits(data, done, take));
    }

    aml_free(ns, data);

    return true;
}