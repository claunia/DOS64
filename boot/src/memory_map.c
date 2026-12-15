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
        case LOADER_MEMORY_KERNEL:
            return DOS64_MEMORY_KERNEL;
        case LOADER_MEMORY_KERNEL_STACK:
            return DOS64_MEMORY_KERNEL_STACK;
        case LOADER_MEMORY_BOOT_INFO:
            return DOS64_MEMORY_BOOT_INFO;
        case LOADER_MEMORY_PAGE_TABLES:
            return DOS64_MEMORY_PAGE_TABLES;
        default:
            // Reserved, PAL code, unaccepted memory and unknown types are all left alone.
            return DOS64_MEMORY_RESERVED;
    }
}

uint32_t memory_map_convert(const efi_memory_map *map, dos64_memory_region *regions, uint32_t capacity)
{
    uint32_t count = 0;
    UINTN    total = MEMORY_DESCRIPTOR_COUNT(map);

    for(UINTN i = 0; i < total && count < capacity; i++)
    {
        const EFI_MEMORY_DESCRIPTOR *d = MEMORY_DESCRIPTOR(map, i);
        dos64_memory_region          r = {.base       = d->PhysicalStart,
                                          .pages      = d->NumberOfPages,
                                          .type       = convert_type(d->Type),
                                          .attributes = d->Attribute};

        if(!r.pages) continue;

        // Insertion sort: UEFI maps are usually sorted already, so this is close to linear.
        uint32_t at = count;

        while(at > 0 && regions[at - 1].base > r.base)
        {
            regions[at] = regions[at - 1];
            at--;
        }

        regions[at] = r;
        count++;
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