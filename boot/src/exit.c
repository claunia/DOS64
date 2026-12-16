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
 * @file exit.c
 * @brief Leaving the UEFI boot services.
 */

#include "loader.h"
#include "log.h"

/// ExitBootServices fails when the map changed since it was fetched, as firmware timers may do; retries make it.
#define EXIT_ATTEMPTS 32

EFI_STATUS exit_boot_services(efi_memory_map *map, const dos64_boot_info *info)
{
    EFI_STATUS status = EFI_INVALID_PARAMETER;

    // Nothing between GetMemoryMap and ExitBootServices may allocate memory, so only the serial log is used here.
    for(int attempt = 0; attempt < EXIT_ATTEMPTS; attempt++)
    {
        status = memory_map_get(map);

        if(EFI_ERROR(status)) break;

        // A square for each attempt: memory, not the console, so the map stays as it is.
        log_mark(info, 1, (unsigned)attempt);
        status = BS->ExitBootServices(IMAGE, map->key);

        if(status != EFI_INVALID_PARAMETER) break;
    }

    if(EFI_ERROR(status)) return status;

    BS = NULL;
    log_boot_services_exited();

    return EFI_SUCCESS;
}

uint64_t set_virtual_address_map(efi_memory_map *map)
{
    UINTN runtime = 0;

    for(UINTN i = 0; i < MEMORY_DESCRIPTOR_COUNT(map); i++)
    {
        EFI_MEMORY_DESCRIPTOR *d = MEMORY_DESCRIPTOR(map, i);

        if(d->Attribute & EFI_MEMORY_RUNTIME)
        {
            d->VirtualStart = d->PhysicalStart + DIRECT_MAP_BASE;
            runtime++;
        }
    }

    EFI_STATUS status = ST->RuntimeServices->SetVirtualAddressMap(map->size, map->descriptor_size,
                                                                  map->descriptor_version, map->descriptors);

    if(EFI_ERROR(status))
    {
        log_info("SetVirtualAddressMap failed (%s), runtime services will not be used", efi_status_text(status));
        return 0;
    }

    // The firmware converted the pointers in the system table to the new addresses.
    log_info("runtime services moved to the direct map, %llu regions", (unsigned long long)runtime);

    return (uint64_t)ST->RuntimeServices;
}