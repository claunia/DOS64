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

#include <bootinfo.h>
#include <efi.h>

/**
 * What the loader allocates for the kernel is EfiLoaderData to the firmware: some firmware mishandles the memory types
 * reserved for OS loaders, from 0x80000000 on, and hangs in ExitBootServices (D078). The loader remembers each area
 * with memory_area_add(), and memory_map_convert() gives it its DOS64 type by address.
 */
#define LOADER_MEMORY EfiLoaderData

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

/** A UEFI memory map in a buffer from AllocatePool. */
typedef struct
{
    EFI_MEMORY_DESCRIPTOR *descriptors;
    UINTN                  size;      ///< Bytes used.
    UINTN                  capacity;  ///< Bytes allocated.
    UINTN                  key;
    UINTN                  descriptor_size;
    uint32_t               descriptor_version;
} efi_memory_map;

/// The descriptor at @p index; descriptors may be larger than EFI_MEMORY_DESCRIPTOR.
#define MEMORY_DESCRIPTOR(map, index) \
    ((EFI_MEMORY_DESCRIPTOR *)((uint8_t *)(map)->descriptors + (index) * (map)->descriptor_size))

/// Number of descriptors in a memory map.
#define MEMORY_DESCRIPTOR_COUNT(map) ((map)->size / (map)->descriptor_size)

/** Settings from \EFI\DOS64\LOADER.INI. */
typedef struct
{
    bool     keep_mode;  ///< resolution=keep: leave the firmware's graphics mode alone.
    uint32_t width;      ///< resolution=WxH, or 0 for the default choice.
    uint32_t height;
    uint32_t flags;       ///< DOS64_BOOT_* for the kernel: log=screen.
    bool     no_runtime;  ///< runtime=off: no SetVirtualAddressMap, and no runtime services for the kernel.
    bool     dump_edid;   ///< edid=dump: every EDID the firmware gives is written to \EFI\DOS64.
    bool     no_logo;     ///< logo=off: no start-up logo.
    char     logo[128];   ///< logo=C:\path: the start-up logo's BMP file, without C:; empty for \LOGO.SYS.
    char     usb_storage_quirks[DOS64_USB_QUIRKS_MAX];  ///< usb-storage.quirks=: for the kernel, which reads it.
} loader_config;

/// Virtual address where the direct map of all physical memory starts.
#define DIRECT_MAP_BASE 0xFFFF800000000000ULL

/** The page tables the kernel starts with. */
typedef struct
{
    uint64_t pml4;         ///< Physical address of the top-level table, for CR3.
    uint64_t mapped;       ///< Bytes of physical address space mapped, from address 0.
    uint64_t table_pages;  ///< Pages allocated for tables.
    uint64_t pages_used;   ///< Pages of tables actually filled.
} page_tables;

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

/** Writes @p size bytes of @p data to the file @p path of @p root, made anew when it is there. */
EFI_STATUS file_write(EFI_FILE_PROTOCOL *root, const CHAR16 *path, const void *data, UINTN size);

/** The mini file system driver of the boot volume (D392): <FS_NAME>.MFS, beside DOS64.SYS. */
typedef struct
{
    char  name[16];  ///< Its file's name, "FAT.MFS".
    void *data;      ///< Its bytes, from AllocatePool.
    UINTN size;
} loader_mini;

/**
 * Looks for a file on the volumes the firmware cannot read, through Block I/O and lib/fs: ISO9660 discs and exFAT
 * partitions. The disk the loader came from goes first. Reads the file as file_read() does; @p source gets the handle
 * whose device path tells the kernel its boot drive, and @p mini, unless NULL, the mini driver of the volume's file
 * system, read from its root: its data NULL when the volume has none.
 * @param path The path on the volume, such as "\\DOS64.SYS".
 */
EFI_STATUS volume_read_file(const char *path, void **data, UINTN *size, EFI_HANDLE *source, loader_mini *mini);

/**
 * Reads the mini driver of a volume the firmware reads, @p handle's, from its root: EXFAT.MFS when its first sector
 * says exFAT, else FAT.MFS. EFI_NOT_FOUND when the volume has none.
 */
EFI_STATUS volume_read_firmware_mini(EFI_HANDLE handle, loader_mini *mini);

/**
 * Reads a file from another volume the firmware reads itself (FAT), those on the loader's disk first, and gives the
 * device it was found on in @p source. EFI_NOT_FOUND when none has it.
 */
EFI_STATUS volume_read_firmware_file(const CHAR16 *path, void **data, UINTN *size, EFI_HANDLE *source);

/** Lays out and relocates the kernel image read from disk. */
EFI_STATUS kernel_load(const void *file, UINTN size, loaded_kernel *kernel);

/**
 * Gets the current UEFI memory map, growing the buffer when needed. The buffer keeps room for a few more descriptors,
 * so that the map can be fetched again after an allocation without allocating.
 */
EFI_STATUS memory_map_get(efi_memory_map *map);

/**
 * Converts a UEFI memory map to DOS64 regions sorted by address, merging adjacent regions of the same type and
 * attributes.
 * @return The number of regions written, at most @p capacity.
 */
uint32_t memory_map_convert(const efi_memory_map *map, dos64_memory_region *regions, uint32_t capacity);

/** Remembers an area the loader allocated for the kernel, of @p pages pages at @p base, as a dos64_memory_type. */
void memory_area_add(uint64_t base, uint64_t pages, uint32_t type);

/**
 * Allocates the boot information and room for a memory map of @p map_capacity regions after it, and fills in the
 * header, the UEFI revision, the ACPI and SMBIOS tables and the boot device path.
 */
EFI_STATUS info_create(uint32_t map_capacity, dos64_boot_info **info);

/** Sets the device whose path goes to the kernel as the boot volume, when it is not the one the loader came from. */
void info_set_boot_device(EFI_HANDLE device);

/** Records the current mode of the graphics output, or no framebuffer when @p gop is NULL. */
void info_set_framebuffer(dos64_boot_info *info, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop);

/**
 * Copies the EDID of the display @p gop shows on into @p info: the active one its handle has, else the one the monitor
 * gave, as the firmware's GOP installs them; none when it has neither.
 */
void info_set_edid(dos64_boot_info *info, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop);

/**
 * Writes every EDID the firmware gives, on any handle, to \EFI\DOS64 of @p root: EDID<n>A.BIN for the active one of
 * the n-th handle with one, EDID<n>D.BIN for the one its monitor gave, as LOADER.INI's edid=dump asks.
 */
void info_dump_edid(EFI_FILE_PROTOCOL *root);

/**
 * Reads \EFI\DOS64\LOADER.INI from the boot volume, if it exists. Lines are key=value pairs; blank lines, lines
 * starting with ; or # and [section] lines are ignored, and keys are case-insensitive. Unknown keys are logged and
 * ignored.
 */
void config_load(EFI_FILE_PROTOCOL *root, loader_config *config);

/**
 * Picks the graphics mode: the resolution LOADER.INI asks for (or the closest offered), otherwise the firmware's own,
 * which the monitor is known to show. Modes without a framebuffer are never chosen: when the firmware's has none, the
 * closest one that has is.
 */
void gop_select_mode(EFI_GRAPHICS_OUTPUT_PROTOCOL *gop, const loader_config *config);

/**
 * Builds the page tables the kernel starts with:
 *  - the physical address space up to the end of RAM, the framebuffer or runtime services memory, whichever is
 *    highest, rounded up to 1 GiB and at least 4 GiB, identity mapped and mapped again at DIRECT_MAP_BASE, with
 *    2 MiB pages. Device memory and reserved ranges above that are left for the kernel to map;
 *  - the kernel image at its virtual address, with 4 KiB pages.
 * The tables are allocated from the boot services, so this must run before ExitBootServices.
 */
EFI_STATUS paging_build(const efi_memory_map *map, const loaded_kernel *kernel, const dos64_framebuffer *framebuffer,
                        page_tables *tables);

/**
 * Takes the final memory map and leaves the boot services, retrying when the map changed in between. On success the
 * boot services must not be used any more, and @p map holds the map that was current at exit. Each attempt paints a
 * square (log_mark()).
 */
EFI_STATUS exit_boot_services(efi_memory_map *map, const dos64_boot_info *info);

/**
 * Moves the runtime services to their addresses in the direct map. Call after exit_boot_services(), while the
 * firmware's identity mapping is still active.
 * @return The virtual address of the runtime services table, or 0 when the firmware refused.
 */
uint64_t set_virtual_address_map(efi_memory_map *map);

/**
 * Shows the start-up logo, LOADER.INI's or \LOGO.SYS, read where DOS64.SYS is looked for, centred on black in @p gop's
 * mode, first of all, before DOS64.SYS is looked for (D271); none with logo=off, the log on the screen, or a mode
 * without a framebuffer. The size it is shown at goes in @p shown_width and @p shown_height, 0 without one, for the
 * kernel to know the logo is on the screen.
 */
void logo_show(EFI_FILE_PROTOCOL *root, const loader_config *config, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop,
               uint32_t *shown_width, uint32_t *shown_height);

#endif  // DOS64_BOOT_LOADER_H