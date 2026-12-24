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
 * @file logo.c
 * @brief The start-up logo: its BMP file read and decoded for the kernel to show (D271).
 *
 * As MS-DOS 7's, the logo is LOGO.SYS, a BMP picture in the root of the drive DOS64 starts from: it is looked for as
 * DOS64.SYS is, on the loader's volume first, then on the others.
 */

#include <base/string.h>

#include "bmp.h"
#include "loader.h"
#include "log.h"

void logo_load(EFI_FILE_PROTOCOL *root, const loader_config *config, dos64_boot_info *info)
{
    // Who asked for the log on the screen sees it there, not a logo.
    if(config->no_logo || (config->flags & DOS64_BOOT_LOG_SCREEN) || !info->framebuffer.base) return;

    char   name[sizeof(config->logo)] = "\\LOGO.SYS";
    CHAR16 path[sizeof(config->logo)];
    size_t i = 0;

    if(config->logo[0]) base_strlcpy(name, config->logo, sizeof(name));

    for(; name[i]; i++) path[i] = (CHAR16)(name[i] == '/' ? '\\' : (unsigned char)name[i]);

    path[i] = 0;

    void      *file;
    UINTN      size;
    EFI_HANDLE source;
    EFI_STATUS status = file_read(root, path, &file, &size);
    uint32_t   width, height;

    // Beside DOS64.SYS, wherever it is.
    if(status == EFI_NOT_FOUND) status = volume_read_firmware_file(path, &file, &size, &source);

    if(status == EFI_NOT_FOUND) status = volume_read_file(name, &file, &size, &source, NULL);

    if(EFI_ERROR(status))
    {
        log_info("no start-up logo: %s", efi_status_text(status));
        return;
    }

    if(!bmp_size(file, size, &width, &height))
    {
        log_info("the start-up logo is no BMP DOS64 reads");
        BS->FreePool(file);
        return;
    }

    uint64_t             bytes = (uint64_t)width * height * sizeof(uint32_t);
    EFI_PHYSICAL_ADDRESS pixels;

    status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY, PAGES(bytes), &pixels);

    if(!EFI_ERROR(status))
    {
        bmp_decode(file, size, (uint32_t *)pixels);
        memory_area_add(pixels, PAGES(bytes), DOS64_MEMORY_LOGO);
        info->logo_physical = pixels;
        info->logo_width    = width;
        info->logo_height   = height;
        log_info("start-up logo: %ux%u", width, height);
    }

    BS->FreePool(file);
}