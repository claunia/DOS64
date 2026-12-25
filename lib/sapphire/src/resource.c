// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file resource.c
 * @brief Sapphire's resources: the .rsrc trees and .icon sections of D344.
 *
 * The host walks the .rsrc tree in place, copying nothing it only reads (D344). The components live in SAPPHIRE.EXE,
 * the host.
 */

#include <string.h>

#include <sapphire/resource.h>

/* TODO(D402): implement the .rsrc tree walk and .icon section reader of D344. */

struct sap_resource
{
    const void *data;
    size_t      size;
};

sap_resource *sap_resource_find(const void *image_base, sap_resource_type type, int number)
{
    (void)image_base; (void)type; (void)number;
    return NULL;
}

const void *sap_resource_data(const sap_resource *r, size_t *size)
{
    if(!r) return NULL;

    if(size) *size = r->size;

    return r->data;
}

const char *sap_resource_string(const sap_resource *table, int string_id)
{
    (void)table; (void)string_id;
    return NULL;
}

const void *sap_icon_section(const void *image_base, size_t *size)
{
    (void)image_base;
    if(size) *size = 0;
    return NULL;
}

const sap_icon_entry *sap_icon_find(const void *section, size_t section_size, int number, int kind)
{
    if(!section || section_size < sizeof(sap_icon_header)) return NULL;

    const sap_icon_header *header = section;

    if(memcmp(header->signature, "ICON", 4) != 0) return NULL;
    if(header->version != 1) return NULL;

    const sap_icon_entry *entries = (const sap_icon_entry *)((const uint8_t *)section + sizeof(sap_icon_header));
    size_t available = section_size - sizeof(sap_icon_header);
    size_t count = header->count;

    if(count * sizeof(sap_icon_entry) > available) count = available / sizeof(sap_icon_entry);

    for(size_t i = 0; i < count; i++)
        if(entries[i].number == number && (kind == 0 || entries[i].kind == kind)) return &entries[i];

    return NULL;
}
