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
 * @file kernel.c
 * @brief Laying out the kernel image.
 *
 * The kernel is a PE32+ image with the native subsystem, linked at its virtual address in the higher half. The loader
 * lays it out in physical pages of its own memory type and applies the base relocations for that virtual address, so
 * it runs once mapped there. The relocation pass also validates the relocation directory.
 */

#include <pe/pe.h>

#include "loader.h"
#include "log.h"

/// Lowest address of the higher half, where the kernel must be linked.
#define HIGHER_HALF 0xFFFF800000000000ULL

EFI_STATUS kernel_load(const void *file, UINTN size, loaded_kernel *kernel)
{
    pe_image  image;
    pe_status pe;

    pe = pe_parse(&image, file, size);

    if(pe != PE_OK)
    {
        log_error("DOS64.SYS is not a valid kernel: %s", pe_status_text(pe));
        return EFI_LOAD_ERROR;
    }

    if(image.subsystem != PE_SUBSYSTEM_NATIVE || image.entry_rva == 0 || image.image_base < HIGHER_HALF ||
       image.image_base % PAGE_SIZE)
    {
        log_error("DOS64.SYS is not a kernel image (subsystem %u, base %llx, entry %x)", image.subsystem,
                  (unsigned long long)image.image_base, image.entry_rva);
        return EFI_LOAD_ERROR;
    }

    uint64_t             pages = PAGES(image.image_size);
    EFI_PHYSICAL_ADDRESS physical;
    EFI_STATUS           status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY, pages, &physical);

    if(EFI_ERROR(status))
    {
        log_error("no memory for the kernel (%llu pages)", (unsigned long long)pages);
        return status;
    }

    memory_area_add(physical, pages, DOS64_MEMORY_KERNEL);

    pe = pe_load(&image, (void *)physical, pages * PAGE_SIZE);

    if(pe == PE_OK) pe = pe_relocate(&image, (void *)physical, image.image_base);

    if(pe != PE_OK)
    {
        log_error("cannot lay out DOS64.SYS: %s", pe_status_text(pe));
        BS->FreePages(physical, pages);
        return EFI_LOAD_ERROR;
    }

    kernel->physical = physical;
    kernel->virtual_ = image.image_base;
    kernel->size     = pages * PAGE_SIZE;
    kernel->entry    = image.image_base + image.entry_rva;

    log_info("kernel laid out at %llx, %llu KiB, to run at %llx", (unsigned long long)kernel->physical,
             (unsigned long long)(kernel->size / 1024), (unsigned long long)kernel->virtual_);

    return EFI_SUCCESS;
}