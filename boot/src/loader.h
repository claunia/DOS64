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

/// Memory types the loader allocates with, so the kernel can tell its own memory apart in the memory map.
#define LOADER_MEMORY_KERNEL       ((EFI_MEMORY_TYPE)(EFI_OS_LOADER_MEMORY_TYPE_BASE + 0))
#define LOADER_MEMORY_KERNEL_STACK ((EFI_MEMORY_TYPE)(EFI_OS_LOADER_MEMORY_TYPE_BASE + 1))
#define LOADER_MEMORY_BOOT_INFO    ((EFI_MEMORY_TYPE)(EFI_OS_LOADER_MEMORY_TYPE_BASE + 2))
#define LOADER_MEMORY_PAGE_TABLES  ((EFI_MEMORY_TYPE)(EFI_OS_LOADER_MEMORY_TYPE_BASE + 3))

#define PAGE_SIZE 4096ULL

/// Number of 4 KiB pages needed for @p bytes.
#define PAGES(bytes) (((bytes) + PAGE_SIZE - 1) / PAGE_SIZE)

/** The kernel image, laid out in memory. */
typedef struct
{
    uint64_t physical;  ///< Physical address of the image.
    uint64_t virtual_;  ///< Virtual address the image must be mapped at.
    uint64_t size;      ///< Bytes, a multiple of 4 KiB.
    uint64_t entry;     ///< Virtual address of the entry point.
} loaded_kernel;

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

/** Lays out and relocates the kernel image read from disk. */
EFI_STATUS kernel_load(const void *file, UINTN size, loaded_kernel *kernel);

#endif  // DOS64_BOOT_LOADER_H