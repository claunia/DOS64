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
 * @file gop.c
 * @brief Choosing the graphics mode.
 */

#include "loader.h"
#include "log.h"

static uint32_t distance(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

void gop_select_mode(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop, const loader_config *config)
{
    // The firmware's mode is one the monitor shows; others it lists may not be (D076). It is kept unless LOADER.INI
    // asks for another, or it has no framebuffer.
    bool usable = gop->Mode->Info->PixelFormat != PixelBltOnly;

    if((config->keep_mode || !config->width) && usable)
    {
        log_info("graphics mode %u: %ux%u, the firmware's", gop->Mode->Mode, gop->Mode->Info->HorizontalResolution,
                 gop->Mode->Info->VerticalResolution);
        return;
    }

    uint32_t want_width  = config->width ? config->width : gop->Mode->Info->HorizontalResolution;
    uint32_t want_height = config->width ? config->height : gop->Mode->Info->VerticalResolution;
    uint32_t best        = gop->Mode->Mode;
    uint32_t best_score  = UINT32_MAX;

    for(uint32_t mode = 0; mode < gop->Mode->MaxMode; mode++)
    {
        EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *info;
        UINTN                                 info_size;

        if(EFI_ERROR(gop->QueryMode(gop, mode, &info_size, &info)) || info->PixelFormat == PixelBltOnly) continue;

        uint32_t score =
            distance(info->HorizontalResolution, want_width) + distance(info->VerticalResolution, want_height);

        if(score < best_score)
        {
            best       = mode;
            best_score = score;
        }

        BS->FreePool(info);
    }

    if(config->width && best_score != 0)
        log_info("graphics mode: %ux%u is not offered, using the closest", config->width, config->height);

    if(best != gop->Mode->Mode && EFI_ERROR(gop->SetMode(gop, best)))
        log_info("graphics mode: cannot switch to mode %u, keeping the current one", best);

    log_info("graphics mode %u: %ux%u", gop->Mode->Mode, gop->Mode->Info->HorizontalResolution,
             gop->Mode->Info->VerticalResolution);
}