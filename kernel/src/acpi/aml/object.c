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
 * @file object.c
 * @brief AML objects: creation, reference counting, copies and the data type conversions of ACPI section 19.3.5.
 *
 * Objects are shared by counting references. Integers are never changed once made, so they are shared freely;
 * strings, buffers and packages can be changed in place (through Index() and buffer fields), so a Store() into a
 * local variable copies them.
 */

#include <stdarg.h>

#include <base/format.h>
#include <base/string.h>

#include "internal.h"

void *aml_alloc(aml_namespace *ns, size_t size)
{
    void *p = ns->host.allocate ? ns->host.allocate(size ? size : 1) : NULL;

    if(p) base_memset(p, 0, size);

    return p;
}

void aml_free(aml_namespace *ns, void *pointer)
{
    if(pointer && ns->host.free) ns->host.free(pointer);
}

void aml_log(aml_namespace *ns, const char *format, ...)
{
    char    message[160];
    va_list args;

    if(!ns->host.log) return;

    va_start(args, format);
    base_vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    ns->host.log(ns->host.context, message);
}

aml_object *aml_new(aml_namespace *ns, uint8_t type)
{
    aml_object *o = aml_alloc(ns, sizeof(aml_object));

    if(o)
    {
        o->refs = 1;
        o->type = type;
    }

    return o;
}

aml_object *aml_integer(aml_namespace *ns, uint64_t value)
{
    aml_object *o = aml_new(ns, AML_INTEGER);

    if(o) o->integer = value & aml_ones(ns);

    return o;
}

aml_object *aml_new_string(aml_namespace *ns, const char *text, uint32_t length)
{
    aml_object *o = aml_new(ns, AML_STRING);

    if(!o) return NULL;

    o->string.data = aml_alloc(ns, (size_t)length + 1);

    if(!o->string.data)
    {
        aml_free(ns, o);
        return NULL;
    }

    if(text) base_memcpy(o->string.data, text, length);

    o->string.length = length;

    return o;
}

aml_object *aml_string(aml_namespace *ns, const char *text) { return aml_new_string(ns, text, base_strlen(text)); }

aml_object *aml_new_buffer(aml_namespace *ns, const uint8_t *data, uint32_t length)
{
    aml_object *o = aml_new(ns, AML_BUFFER);

    if(!o) return NULL;

    o->buffer.data = aml_alloc(ns, length);

    if(!o->buffer.data)
    {
        aml_free(ns, o);
        return NULL;
    }

    if(data) base_memcpy(o->buffer.data, data, length);

    o->buffer.length = length;

    return o;
}

aml_object *aml_new_package(aml_namespace *ns, uint32_t count)
{
    aml_object *o = aml_new(ns, AML_PACKAGE);

    if(!o) return NULL;

    o->package.items = aml_alloc(ns, (size_t)count * sizeof(aml_object *));

    if(!o->package.items)
    {
        aml_free(ns, o);
        return NULL;
    }

    o->package.count = count;

    return o;
}

aml_object *aml_ref(aml_object *object)
{
    if(object) object->refs++;

    return object;
}

void aml_unref(aml_namespace *ns, aml_object *o)
{
    if(!o || --o->refs) return;

    switch(o->type)
    {
        case AML_STRING:
            aml_free(ns, o->string.data);
            break;
        case AML_BUFFER:
            aml_free(ns, o->buffer.data);
            break;
        case AML_PACKAGE:
            for(uint32_t i = 0; i < o->package.count; i++) aml_unref(ns, o->package.items[i]);

            aml_free(ns, o->package.items);
            break;
        case AML_BUFFER_FIELD:
            aml_unref(ns, o->buffer_field.buffer);
            break;
        case AML_REFERENCE:
            aml_unref(ns, o->reference.container);
            break;
        default:
            break;
    }

    aml_free(ns, o);
}

aml_object *aml_copy(aml_namespace *ns, aml_object *o)
{
    if(!o) return NULL;

    switch(o->type)
    {
        case AML_STRING:
            return aml_new_string(ns, o->string.data, o->string.length);
        case AML_BUFFER:
            return aml_new_buffer(ns, o->buffer.data, o->buffer.length);
        case AML_PACKAGE:
        {
            aml_object *p = aml_new_package(ns, o->package.count);

            for(uint32_t i = 0; p && i < o->package.count; i++)
            {
                if(!o->package.items[i]) continue;

                p->package.items[i] = aml_copy(ns, o->package.items[i]);

                if(!p->package.items[i])
                {
                    aml_unref(ns, p);
                    return NULL;
                }
            }

            return p;
        }
        default:
            return aml_ref(o);
    }
}

aml_object *aml_value(aml_namespace *ns, aml_object *o)
{
    aml_object *out = NULL;

    if(!o) return NULL;

    switch(o->type)
    {
        case AML_FIELD_UNIT:
            return aml_field_read(ns, o, &out) ? out : NULL;
        case AML_BUFFER_FIELD:
            return aml_buffer_field_read(ns, o, &out) ? out : NULL;
        case AML_REFERENCE:
        {
            aml_object *c = o->reference.container;

            if(o->reference.node)
            {
                aml_node *node = aml_node_target(o->reference.node);

                if(!node->object) return NULL;

                return aml_value(ns, node->object);
            }

            if(!c) return NULL;

            switch(c->type)
            {
                case AML_PACKAGE:
                    if(o->reference.index >= c->package.count || !c->package.items[o->reference.index]) return NULL;

                    return aml_value(ns, c->package.items[o->reference.index]);
                case AML_BUFFER:
                    return o->reference.index < c->buffer.length ? aml_integer(ns, c->buffer.data[o->reference.index])
                                                                 : NULL;
                case AML_STRING:
                    return o->reference.index < c->string.length
                               ? aml_integer(ns, (uint8_t)c->string.data[o->reference.index])
                               : NULL;
                default:
                    return NULL;
            }
        }
        default:
            return aml_ref(o);
    }
}

static int hex_digit(char c)
{
    if(c >= '0' && c <= '9') return c - '0';
    if(c >= 'a' && c <= 'f') return c - 'a' + 10;
    if(c >= 'A' && c <= 'F') return c - 'A' + 10;

    return -1;
}

uint64_t aml_parse_integer(const char *s, bool explicit_conversion)
{
    uint64_t value = 0;
    unsigned base  = 16;

    while(*s == ' ' || *s == '\t') s++;

    if(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    else if(explicit_conversion)
        base = 10;

    for(int d; (d = hex_digit(*s)) >= 0 && (unsigned)d < base; s++) value = value * base + (unsigned)d;

    return value;
}

bool aml_to_integer(aml_namespace *ns, const aml_object *o, uint64_t *value)
{
    if(!o) return false;

    switch(o->type)
    {
        case AML_INTEGER:
            *value = o->integer;
            return true;
        case AML_STRING:
            *value = aml_parse_integer(o->string.data, false) & aml_ones(ns);
            return true;
        case AML_BUFFER:
        {
            uint64_t v = 0;

            for(uint32_t i = 0; i < o->buffer.length && i < ns->int_bytes; i++)
                v |= (uint64_t)o->buffer.data[i] << (8 * i);

            *value = v;
            return true;
        }
        default:
            return false;
    }
}

bool aml_get_integer(aml_namespace *ns, aml_object *o, uint64_t *value)
{
    aml_object *v = aml_value(ns, o);
    bool        ok;

    if(!v) return false;

    ok = aml_to_integer(ns, v, value);
    aml_unref(ns, v);

    return ok;
}

aml_object *aml_get_buffer(aml_namespace *ns, aml_object *o)
{
    aml_object *v = aml_value(ns, o), *out = NULL;

    if(!v) return NULL;

    switch(v->type)
    {
        case AML_BUFFER:
            return v;
        case AML_INTEGER:
        {
            uint8_t bytes[8];

            for(int i = 0; i < 8; i++) bytes[i] = (uint8_t)(v->integer >> (8 * i));

            out = aml_new_buffer(ns, bytes, ns->int_bytes);
            break;
        }
        case AML_STRING:
            // The terminating zero goes into the buffer too, except for an empty string.
            out = aml_new_buffer(ns, (const uint8_t *)v->string.data, v->string.length ? v->string.length + 1 : 0);
            break;
        default:
            break;
    }

    aml_unref(ns, v);

    return out;
}

/** Appends @p value in decimal or in @p digits hex digits to @p text, which has room for at least 21 more. */
static uint32_t put_number(char *text, uint64_t value, bool decimal, int digits)
{
    char     reversed[24];
    uint32_t n = 0, length = 0;

    do
    {
        unsigned d    = decimal ? (unsigned)(value % 10) : (unsigned)(value & 15);
        reversed[n++] = (char)(d < 10 ? '0' + d : 'A' + d - 10);
        value         = decimal ? value / 10 : value >> 4;
    } while((value || (int)n < digits) && n < sizeof(reversed));

    while(n) text[length++] = reversed[--n];

    return length;
}

aml_object *aml_get_string(aml_namespace *ns, aml_object *o, int mode)
{
    aml_object *v = aml_value(ns, o), *out = NULL;

    if(!v) return NULL;

    switch(v->type)
    {
        case AML_STRING:
            return v;
        case AML_INTEGER:
        {
            char     text[24];
            uint32_t length = mode == AML_CONVERT_DECIMAL ? put_number(text, v->integer, true, 1)
                                                          : put_number(text, v->integer, false, ns->int_bytes * 2);

            out = aml_new_string(ns, text, length);
            break;
        }
        case AML_BUFFER:
        {
            // At most "0xNN," or "255," per byte.
            out = aml_new_string(ns, NULL, v->buffer.length * 5);

            if(!out) break;

            uint32_t length = 0;

            for(uint32_t i = 0; i < v->buffer.length; i++)
            {
                if(i) out->string.data[length++] = mode == AML_CONVERT_IMPLICIT ? ' ' : ',';

                if(mode == AML_CONVERT_HEX)
                {
                    out->string.data[length++] = '0';
                    out->string.data[length++] = 'x';
                }

                length += put_number(out->string.data + length, v->buffer.data[i], mode == AML_CONVERT_DECIMAL,
                                     mode == AML_CONVERT_DECIMAL ? 1 : 2);
            }

            out->string.data[length] = 0;
            out->string.length       = length;
            break;
        }
        default:
            break;
    }

    aml_unref(ns, v);

    return out;
}