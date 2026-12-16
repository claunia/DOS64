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
 * @file memory_map.c
 * @brief Getting the UEFI memory map and converting it for the kernel.
 */

#include "loader.h"

/// Spare descriptors kept in the buffer, for allocations made between fetching the map and using it.
#define SPARE_DESCRIPTORS 16

EFI_STATUS memory_map_get(efi_memory_map *map)
{
    for(;;)
    {
        map->size = map->capacity;
        EFI_STATUS got =
            BS->GetMemoryMap(&map->size, map->descriptors, &map->key, &map->descriptor_size, &map->descriptor_version);

        if(got != EFI_BUFFER_TOO_SMALL) return got;

        if(map->descriptors) BS->FreePool(map->descriptors);

        // map->size now holds the size needed; allocating may itself add descriptors.
        map->capacity      = map->size + SPARE_DESCRIPTORS * map->descriptor_size;
        map->descriptors   = NULL;
        EFI_STATUS created = BS->AllocatePool(EfiLoaderData, map->capacity, (void **)&map->descriptors);

        if(EFI_ERROR(created))
        {
            map->capacity = 0;
            return created;
        }
    }
}

static uint32_t convert_type(uint32_t type)
{
    switch(type)
    {
        case EfiLoaderCode:
        case EfiLoaderData:
        case EfiBootServicesCode:
        case EfiBootServicesData:
            return DOS64_MEMORY_RECLAIMABLE;
        case EfiConventionalMemory:
            return DOS64_MEMORY_USABLE;
        case EfiRuntimeServicesCode:
            return DOS64_MEMORY_RUNTIME_CODE;
        case EfiRuntimeServicesData:
            return DOS64_MEMORY_RUNTIME_DATA;
        case EfiACPIReclaimMemory:
            return DOS64_MEMORY_ACPI_RECLAIMABLE;
        case EfiACPIMemoryNVS:
            return DOS64_MEMORY_ACPI_NVS;
        case EfiMemoryMappedIO:
        case EfiMemoryMappedIOPortSpace:
            return DOS64_MEMORY_MMIO;
        case EfiUnusableMemory:
            return DOS64_MEMORY_UNUSABLE;
        case EfiPersistentMemory:
            return DOS64_MEMORY_PERSISTENT;
        default:
            // Reserved, PAL code, unaccepted memory and unknown types are all left alone.
            return DOS64_MEMORY_RESERVED;
    }
}

/// The areas the loader allocated for the kernel, all EfiLoaderData to the firmware (D078).
#define AREAS_MAX 8

static struct
{
    uint64_t base, end;
    uint32_t type;
} areas[AREAS_MAX];

static unsigned area_count;

void memory_area_add(uint64_t base, uint64_t pages, uint32_t type)
{
    if(area_count < AREAS_MAX) areas[area_count++] = (typeof(areas[0])){base, base + pages * PAGE_SIZE, type};
}

/** Inserts a region in address order; UEFI maps are usually sorted already, so this is close to linear. */
static void insert(dos64_memory_region *regions, uint32_t *count, uint32_t capacity, dos64_memory_region r)
{
    if(!r.pages || *count == capacity) return;

    uint32_t at = *count;

    while(at > 0 && regions[at - 1].base > r.base)
    {
        regions[at] = regions[at - 1];
        at--;
    }

    regions[at] = r;
    (*count)++;
}

uint32_t memory_map_convert(const efi_memory_map *map, dos64_memory_region *regions, uint32_t capacity)
{
    uint32_t count = 0;
    UINTN    total = MEMORY_DESCRIPTOR_COUNT(map);

    for(UINTN i = 0; i < total; i++)
    {
        const EFI_MEMORY_DESCRIPTOR *d     = MEMORY_DESCRIPTOR(map, i);
        uint64_t                     start = d->PhysicalStart;
        uint64_t                     end   = start + d->NumberOfPages * PAGE_SIZE;
        uint32_t                     type  = convert_type(d->Type);

        // Loader data holding the loader's areas is split around them, each piece with its own type.
        while(d->Type == EfiLoaderData && start < end)
        {
            unsigned first = AREAS_MAX;

            for(unsigned a = 0; a < area_count; a++)
                if(areas[a].end > start && areas[a].base < end &&
                   (first == AREAS_MAX || areas[a].base < areas[first].base))
                    first = a;

            if(first == AREAS_MAX) break;

            uint64_t from = areas[first].base > start ? areas[first].base : start;
            uint64_t to   = areas[first].end < end ? areas[first].end : end;

            insert(regions, &count, capacity,
                   (dos64_memory_region){
                       .base = start, .pages = (from - start) / PAGE_SIZE, .type = type, .attributes = d->Attribute});
            insert(regions, &count, capacity,
                   (dos64_memory_region){.base       = from,
                                         .pages      = (to - from) / PAGE_SIZE,
                                         .type       = areas[first].type,
                                         .attributes = d->Attribute});
            start = to;
        }

        insert(regions, &count, capacity,
               (dos64_memory_region){
                   .base = start, .pages = (end - start) / PAGE_SIZE, .type = type, .attributes = d->Attribute});
    }

    // Merge neighbours of the same type and attributes.
    uint32_t merged = 0;

    for(uint32_t i = 0; i < count; i++)
    {
        dos64_memory_region *last = merged ? &regions[merged - 1] : NULL;

        if(last && last->type == regions[i].type && last->attributes == regions[i].attributes &&
           last->base + last->pages * PAGE_SIZE == regions[i].base)
            last->pages += regions[i].pages;
        else
            regions[merged++] = regions[i];
    }

    return merged;
}