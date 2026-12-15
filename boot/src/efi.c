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
 * @file efi.c
 * @brief Small UEFI helpers.
 */

#include <base/string.h>

#include "loader.h"

bool guid_equal(const EFI_GUID *a, const EFI_GUID *b) { return base_memcmp(a, b, sizeof(EFI_GUID)) == 0; }

const char *efi_status_text(EFI_STATUS status)
{
    switch(status)
    {
        case EFI_SUCCESS:
            return "success";
        case EFI_LOAD_ERROR:
            return "load error";
        case EFI_INVALID_PARAMETER:
            return "invalid parameter";
        case EFI_UNSUPPORTED:
            return "unsupported";
        case EFI_BUFFER_TOO_SMALL:
            return "buffer too small";
        case EFI_DEVICE_ERROR:
            return "device error";
        case EFI_OUT_OF_RESOURCES:
            return "out of resources";
        case EFI_VOLUME_CORRUPTED:
            return "volume corrupted";
        case EFI_NOT_FOUND:
            return "not found";
        default:
            return "error";
    }
}