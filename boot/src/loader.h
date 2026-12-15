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
 * @file loader.h
 * @brief Shared state and functions of the loader modules.
 */

#ifndef DOS64_BOOT_LOADER_H
#define DOS64_BOOT_LOADER_H

#include <efi.h>

extern EFI_SYSTEM_TABLE  *ST;     ///< The UEFI system table.
extern EFI_BOOT_SERVICES *BS;     ///< The UEFI boot services, until ExitBootServices.
extern EFI_HANDLE         IMAGE;  ///< The loader's own image handle.

/** Returns a short description of a UEFI status code, for logging. */
const char *efi_status_text(EFI_STATUS status);

/** True when two GUIDs are equal. */
bool guid_equal(const EFI_GUID *a, const EFI_GUID *b);

/** Opens the root directory of the volume the loader was started from. */
EFI_STATUS file_open_boot_volume(EFI_FILE_PROTOCOL **root);

/**
 * Reads a whole file into a buffer from AllocatePool. Free it with BS->FreePool().
 * @return EFI_NOT_FOUND when the file does not exist.
 */
EFI_STATUS file_read(EFI_FILE_PROTOCOL *root, const CHAR16 *path, void **data, UINTN *size);

#endif  // DOS64_BOOT_LOADER_H