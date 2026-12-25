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
 * @brief The start-up logo: its BMP file read, decoded and shown, before anything else the loader does (D271).
 *
 * As MS-DOS 7's, the logo is LOGO.SYS, a BMP picture in the root of the drive DOS64 starts from: it is looked for as
 * DOS64.SYS is, on the loader's volume first, then on the others. The loader shows it itself, through GOP, as soon as
 * it has read LOADER.INI and chosen the graphics mode, before it looks for DOS64.SYS: the kernel finds it on the screen
 * and leaves it there, and nothing reads it again.
 */

#include <base/string.h>

#include "bmp.h"
#include "loader.h"
#include "log.h"

#define WIDTH_PART  3  ///< The logo is at most 2/3 of the screen's width...
#define HEIGHT_PART 2  ///< ...and half its height, shrunk to fit.

/** Reads the logo's file, where DOS64.SYS is looked for; the caller frees it. */
static EFI_STATUS read_logo(EFI_FILE_PROTOCOL *root, const loader_config *config, void **file, UINTN *size)
{
    char   name[sizeof(config->logo)] = "\\LOGO.SYS";
    CHAR16 path[sizeof(config->logo)];
    size_t i = 0;

    if(config->logo[0]) base_strlcpy(name, config->logo, sizeof(name));

    for(; name[i]; i++) path[i] = (CHAR16)(name[i] == '/' ? '\\' : (unsigned char)name[i]);

    path[i] = 0;

    EFI_HANDLE source;
    EFI_STATUS status = file_read(root, path, file, size);

    // Beside DOS64.SYS, wherever it is.
    if(status == EFI_NOT_FOUND) status = volume_read_firmware_file(path, file, size, &source);

    if(status == EFI_NOT_FOUND) status = volume_read_file(name, file, size, &source, NULL);

    return status;
}

void logo_show(EFI_FILE_PROTOCOL *root, const loader_config *config, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop,
               uint32_t *shown_width, uint32_t *shown_height)
{
    *shown_width  = 0;
    *shown_height = 0;

    // Who asked for the log on the screen sees it there, not a logo; a mode the kernel cannot draw in has none.
    if(config->no_logo || (config->flags & DOS64_BOOT_LOG_SCREEN) || !gop || !gop->Mode->FrameBufferBase ||
       gop->Mode->Info->PixelFormat == PixelBltOnly)
        return;

    void      *file;
    UINTN      size;
    uint32_t   width, height;
    EFI_STATUS status = read_logo(root, config, &file, &size);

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

    uint32_t  screen_width = gop->Mode->Info->HorizontalResolution, screen_height = gop->Mode->Info->VerticalResolution;
    uint32_t  tw, th;
    uint32_t *pixels = NULL, *shown = NULL;

    bmp_fit(width, height, screen_width * 2 / WIDTH_PART, screen_height / HEIGHT_PART, &tw, &th);

    status = BS->AllocatePool(LOADER_MEMORY, (UINTN)width * height * sizeof(uint32_t), (void **)&pixels);

    if(!EFI_ERROR(status) && (tw != width || th != height) && tw && th)
        status = BS->AllocatePool(LOADER_MEMORY, (UINTN)tw * th * sizeof(uint32_t), (void **)&shown);

    if(EFI_ERROR(status))
        log_info("no memory for the start-up logo");
    else
    {
        bmp_decode(file, size, pixels);

        if(shown) bmp_shrink(pixels, width, height, shown, tw, th);

        // The firmware's text cursor is not to be drawn over it.
        if(ST->ConOut->EnableCursor) ST->ConOut->EnableCursor(ST->ConOut, false);
        log_logo_shown();

        EFI_GRAPHICS_OUTPUT_BLT_PIXEL black = 0;

        gop->Blt(gop, &black, EfiBltVideoFill, 0, 0, 0, 0, screen_width, screen_height, 0);

        if(tw && th)
            gop->Blt(gop, shown ? shown : pixels, EfiBltBufferToVideo, 0, 0, (screen_width - tw) / 2,
                     (screen_height - th) / 2, tw, th, 0);

        *shown_width  = tw;
        *shown_height = th;
        log_info("start-up logo: %ux%u, shown at %ux%u", width, height, tw, th);
    }

    if(shown) BS->FreePool(shown);
    if(pixels) BS->FreePool(pixels);

    BS->FreePool(file);
}