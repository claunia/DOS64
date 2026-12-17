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
 * @file namespace.c
 * @brief The ACPI namespace: nodes, paths, predefined objects, devices and their initialization.
 */

#include <base/string.h>

#include "internal.h"

static uint32_t seg(const char name[4])
{
    return (uint32_t)(uint8_t)name[0] | (uint32_t)(uint8_t)name[1] << 8 | (uint32_t)(uint8_t)name[2] << 16 |
           (uint32_t)(uint8_t)name[3] << 24;
}

aml_node *aml_node_child(const aml_node *parent, uint32_t name)
{
    for(aml_node *n = parent->children; n; n = n->next)
        if(n->name == name) return n;

    return NULL;
}

aml_node *aml_node_add(aml_namespace *ns, aml_node *parent, uint32_t name)
{
    aml_node *n = aml_alloc(ns, sizeof(aml_node));

    if(!n) return NULL;

    n->name   = name;
    n->parent = parent;

    if(parent->last_child)
        parent->last_child->next = n;
    else
        parent->children = n;

    parent->last_child = n;

    return n;
}

static void free_tree(aml_namespace *ns, aml_node *node)
{
    for(aml_node *c = node->children, *next; c; c = next)
    {
        next = c->next;
        free_tree(ns, c);
        aml_free(ns, c);
    }

    node->children = node->last_child = NULL;
    aml_unref(ns, node->object);
    node->object = NULL;
}

void aml_node_delete(aml_namespace *ns, aml_node *node)
{
    aml_node *parent = node->parent, *previous = NULL;

    for(aml_node *n = parent->children; n && n != node; n = n->next) previous = n;

    if(previous)
        previous->next = node->next;
    else
        parent->children = node->next;

    if(parent->last_child == node) parent->last_child = previous;

    free_tree(ns, node);
    aml_free(ns, node);
}

aml_node *aml_node_target(aml_node *node)
{
    for(int i = 0; node && node->alias && i < 8; i++) node = node->alias;

    return node;
}

uint8_t aml_node_type(aml_node *node)
{
    node = aml_node_target(node);

    return node && node->object ? node->object->type : AML_UNINITIALIZED;
}

aml_node *aml_root(aml_namespace *ns) { return &ns->root; }

aml_node *aml_find(aml_namespace *ns, aml_node *scope, const char *path)
{
    aml_node *node = scope ? scope : &ns->root;

    if(*path == '\\')
    {
        node = &ns->root;
        path++;
    }

    for(; *path == '^'; path++)
        if(!(node = node->parent)) return NULL;

    while(*path && node)
    {
        // A segment shorter than four characters is padded with underscores.
        char name[4] = {'_', '_', '_', '_'};
        int  length  = 0;

        while(*path && *path != '.')
        {
            if(length < 4) name[length] = *path;

            length++;
            path++;
        }

        if(*path == '.') path++;

        node = aml_node_child(aml_node_target(node), seg(name));
    }

    return aml_node_target(node);
}

void aml_path(const aml_node *node, char *buffer, size_t size)
{
    const aml_node *chain[32];
    size_t          depth = 0, length = 0;

    if(!size) return;

    for(; node && node->parent && depth < 32; node = node->parent) chain[depth++] = node;

    if(length + 1 < size) buffer[length++] = '\\';

    while(depth--)
    {
        for(int i = 0; i < 4 && length + 1 < size; i++) buffer[length++] = (char)(chain[depth]->name >> (8 * i));

        if(depth && length + 1 < size) buffer[length++] = '.';
    }

    buffer[length] = 0;
}

aml_node *aml_next_node(const aml_node *node)
{
    if(node->children) return node->children;

    for(; node; node = node->parent)
        if(node->next) return node->next;

    return NULL;
}

static aml_node *add_object(aml_namespace *ns, const char *name, aml_object *object)
{
    aml_node *n = aml_node_add(ns, &ns->root, seg(name));

    if(n)
        n->object = object;
    else
        aml_unref(ns, object);

    return n;
}

static bool osi(aml_namespace *ns, aml_object **args, uint32_t count, aml_object **result)
{
    // The interfaces Windows reports, which is what firmware is tested against; other systems' names are refused.
    static const char *const features[] = {"Module Device",
                                           "Processor Device",
                                           "3.0 Thermal Model",
                                           "3.0 _SCP Extensions",
                                           "Processor Aggregator Device",
                                           "Extended Address Space Descriptor"};
    aml_object              *name       = count ? aml_get_string(ns, args[0], AML_CONVERT_IMPLICIT) : NULL;
    bool                     supported  = false;

    if(!name) return false;

    if(!base_strncmp(name->string.data, "Windows 20", 10)) supported = true;

    for(size_t i = 0; i < sizeof(features) / sizeof(features[0]); i++)
        if(!base_strcmp(name->string.data, features[i])) supported = true;

    aml_unref(ns, name);
    *result = aml_integer(ns, supported ? aml_ones(ns) : 0);

    return *result != NULL;
}

void aml_install_predefined(aml_namespace *ns)
{
    aml_object *method = aml_new(ns, AML_METHOD);

    add_object(ns, "_GPE", NULL);
    add_object(ns, "_PR_", NULL);
    add_object(ns, "_SB_", aml_new(ns, AML_DEVICE));
    add_object(ns, "_SI_", NULL);
    add_object(ns, "_TZ_", NULL);
    add_object(ns, "_GL_", aml_new(ns, AML_MUTEX));
    add_object(ns, "_OS_", aml_string(ns, "Microsoft Windows NT"));
    add_object(ns, "_REV", aml_integer(ns, 2));

    if(method)
    {
        method->method.flags  = 1;
        method->method.native = osi;
    }

    add_object(ns, "_OSI", method);
}

aml_namespace *aml_create(const aml_host *host)
{
    aml_namespace *ns;

    if(!host->allocate || !(ns = host->allocate(sizeof(aml_namespace)))) return NULL;

    base_memset(ns, 0, sizeof(*ns));
    ns->host      = *host;
    ns->int_bytes = 8;
    ns->root.name = seg("\\___");
    aml_install_predefined(ns);

    return ns;
}

void aml_destroy(aml_namespace *ns)
{
    if(!ns) return;

    free_tree(ns, &ns->root);
    aml_free(ns, ns);
}

int aml_evaluate(aml_namespace *ns, aml_node *scope, const char *path, aml_object **args, uint32_t count,
                 aml_object **result)
{
    aml_node *node = aml_find(ns, scope, path);

    *result = NULL;

    return node ? aml_invoke(ns, node, args, count, result) : AML_NOT_FOUND;
}

int aml_evaluate_integer(aml_namespace *ns, aml_node *scope, const char *path, uint64_t *value)
{
    aml_object *result;
    int         status = aml_evaluate(ns, scope, path, NULL, 0, &result);

    if(status == AML_OK && !aml_get_integer(ns, result, value)) status = AML_FAILED;

    aml_unref(ns, result);

    return status;
}

uint32_t aml_device_status(aml_namespace *ns, aml_node *device)
{
    uint64_t status;

    if(aml_evaluate_integer(ns, device, "_STA", &status) != AML_OK) return 0x0F;

    return (uint32_t)status;
}

static bool is_device(aml_node *node)
{
    uint8_t type = aml_node_type(node);

    return type == AML_DEVICE || type == AML_PROCESSOR || type == AML_THERMAL_ZONE || type == AML_POWER_RESOURCE;
}

static uint32_t initialize_children(aml_namespace *ns, aml_node *node, int depth)
{
    uint32_t count = 0;

    if(depth > 32) return 0;

    for(aml_node *child = node->children; child; child = child->next)
    {
        if(child->alias) continue;

        if(!is_device(child))
        {
            // Scopes such as \_PR hold devices too.
            if(aml_node_type(child) == AML_UNINITIALIZED) count += initialize_children(ns, child, depth + 1);

            continue;
        }

        uint32_t status = aml_device_status(ns, child);

        if(status & 1)
        {
            aml_object *result;

            // \_SB's _INI ran before the walk.
            if(child != aml_find(ns, NULL, "\\_SB") && aml_find(ns, child, "_INI"))
            {
                if(aml_evaluate(ns, child, "_INI", NULL, 0, &result) == AML_OK) count++;

                aml_unref(ns, result);
            }
        }

        if(status & 9) count += initialize_children(ns, child, depth + 1);
    }

    return count;
}

uint32_t aml_initialize(aml_namespace *ns)
{
    aml_object *result;
    uint32_t    count = 0;

    if(aml_find(ns, NULL, "\\_SB._INI") && aml_evaluate(ns, NULL, "\\_SB._INI", NULL, 0, &result) == AML_OK)
    {
        aml_unref(ns, result);
        count++;
    }

    return count + initialize_children(ns, &ns->root, 0);
}

void aml_eisa_id(uint32_t id, char out[8])
{
    static const char hex[] = "0123456789ABCDEF";
    uint32_t          v     = (id >> 24) | ((id >> 8) & 0xFF00) | ((id << 8) & 0xFF0000) | (id << 24);

    out[0] = (char)(0x40 + ((v >> 26) & 0x1F));
    out[1] = (char)(0x40 + ((v >> 21) & 0x1F));
    out[2] = (char)(0x40 + ((v >> 16) & 0x1F));

    for(int i = 0; i < 4; i++) out[3 + i] = hex[(v >> (12 - 4 * i)) & 15];

    out[7] = 0;
}

bool aml_id_string(const aml_object *value, char *buffer, size_t size)
{
    if(!value || !size) return false;

    if(value->type == AML_INTEGER)
    {
        char id[8];

        // Small integers are plain numbers (a _UID); larger ones are compressed EISA IDs.
        if(value->integer <= 0xFFFF)
        {
            char     digits[24];
            uint64_t v = value->integer;
            size_t   n = 0, length = 0;

            do
            {
                digits[n++] = (char)('0' + v % 10);
                v /= 10;
            } while(v);

            while(n && length + 1 < size) buffer[length++] = digits[--n];

            buffer[length] = 0;
            return true;
        }

        aml_eisa_id((uint32_t)value->integer, id);
        base_strlcpy(buffer, id, size);
        return true;
    }

    if(value->type == AML_STRING)
    {
        base_strlcpy(buffer, value->string.data, size);
        return true;
    }

    return false;
}

static bool id_matches(aml_namespace *ns, aml_object *value, const char *id)
{
    char text[24];

    if(value && value->type == AML_INTEGER && value->integer <= 0xFFFF) return false;

    return aml_id_string(value, text, sizeof(text)) && !base_strcmp(text, id);
}

bool aml_device_matches(aml_namespace *ns, aml_node *device, const char *id)
{
    aml_object *value;
    bool        match = false;

    if(aml_find(ns, device, "_HID") && aml_evaluate(ns, device, "_HID", NULL, 0, &value) == AML_OK)
    {
        match = id_matches(ns, value, id);
        aml_unref(ns, value);
    }

    if(!match && aml_find(ns, device, "_CID") && aml_evaluate(ns, device, "_CID", NULL, 0, &value) == AML_OK)
    {
        if(value && value->type == AML_PACKAGE)
        {
            for(uint32_t i = 0; i < value->package.count && !match; i++)
                match = id_matches(ns, value->package.items[i], id);
        }
        else
            match = id_matches(ns, value, id);

        aml_unref(ns, value);
    }

    return match;
}

aml_node *aml_find_device(aml_namespace *ns, const char *id, aml_node *after)
{
    for(aml_node *n = aml_next_node(after ? after : &ns->root); n; n = aml_next_node(n))
        if(!n->alias && aml_node_type(n) == AML_DEVICE && aml_device_matches(ns, n, id)) return n;

    return NULL;
}

bool aml_override_method(aml_namespace *ns, aml_node *scope, const char *path, aml_native native)
{
    aml_node *node = aml_find(ns, scope, path);

    while(node && node->alias) node = node->alias;

    if(!node || !node->object || node->object->type != AML_METHOD) return false;

    node->object->method.native = native;
    return true;
}