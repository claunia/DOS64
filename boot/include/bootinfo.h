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
 * @file bootinfo.h
 * @brief Information the loader passes to the kernel.
 *
 * The loader fills one dos64_boot_info and passes its virtual address (in the direct map) to the kernel entry point.
 * The structure is shared by the loader and the kernel, so every field has a fixed size and pointers are stored as
 * 64-bit integers. Addresses are physical unless the field name says virtual.
 *
 * Compatibility: a kernel checks magic, then accepts any version at least the one it was built for. New fields are
 * only ever appended, and size tells how much of the structure the loader filled.
 */

#ifndef DOS64_BOOT_BOOTINFO_H
#define DOS64_BOOT_BOOTINFO_H

#include <stdint.h>

/// "DOS64BI" plus a zero, little endian.
#define DOS64_BOOTINFO_MAGIC   0x0049423436534F44ULL
#define DOS64_BOOTINFO_VERSION 7

/// Maximum size of the copy of the UEFI device path of the boot volume.
#define DOS64_BOOT_DEVICE_PATH_MAX 512

/// Maximum size of the copy of the display's EDID: its base block and up to 7 extensions.
#define DOS64_EDID_MAX 1024

/// Size of the copy of LOADER.INI's usb-storage.quirks=, with its terminating zero.
#define DOS64_USB_QUIRKS_MAX 256

/// dos64_boot_info flags.
#define DOS64_BOOT_LOG_SCREEN    0x01  ///< log=screen or both: the kernel log on screen till its console starts.
#define DOS64_BOOT_LOG_NO_SERIAL 0x02  ///< log=screen or none: COM1 is left to programs (D262).

/** Kinds of physical memory in the memory map. */
typedef enum
{
    DOS64_MEMORY_USABLE = 1,        ///< Free RAM.
    DOS64_MEMORY_RECLAIMABLE,       ///< Firmware boot services and loader memory, free once the kernel is done with it.
    DOS64_MEMORY_RUNTIME_CODE,      ///< UEFI runtime services code. Must stay mapped.
    DOS64_MEMORY_RUNTIME_DATA,      ///< UEFI runtime services data. Must stay mapped.
    DOS64_MEMORY_ACPI_RECLAIMABLE,  ///< ACPI tables, free once the kernel has read them.
    DOS64_MEMORY_ACPI_NVS,          ///< ACPI non-volatile storage. Never usable.
    DOS64_MEMORY_MMIO,              ///< Memory-mapped I/O described by the firmware.
    DOS64_MEMORY_RESERVED,          ///< Reserved by the firmware.
    DOS64_MEMORY_UNUSABLE,          ///< RAM with errors.
    DOS64_MEMORY_PERSISTENT,        ///< Persistent (non-volatile) memory.
    DOS64_MEMORY_KERNEL,            ///< The kernel image.
    DOS64_MEMORY_KERNEL_STACK,      ///< The stack the kernel starts on.
    DOS64_MEMORY_BOOT_INFO,         ///< This structure and the memory map.
    DOS64_MEMORY_PAGE_TABLES,       ///< The page tables built by the loader.
    DOS64_MEMORY_LOGO               ///< Was the start-up logo's pixels; not given since version 7.
} dos64_memory_type;

/** One run of physical pages of the same type. Pages are 4 KiB. */
typedef struct
{
    uint64_t base;   ///< Physical address of the first page.
    uint64_t pages;  ///< Number of 4 KiB pages.
    uint32_t type;   ///< A dos64_memory_type.
    uint32_t reserved;
    uint64_t attributes;  ///< The UEFI memory attributes (cacheability, runtime).
} dos64_memory_region;

/** Pixel layouts of the framebuffer. */
typedef enum
{
    DOS64_FRAMEBUFFER_NONE = 0,  ///< No usable framebuffer.
    DOS64_FRAMEBUFFER_RGBX,      ///< Bytes red, green, blue, reserved.
    DOS64_FRAMEBUFFER_BGRX,      ///< Bytes blue, green, red, reserved.
    DOS64_FRAMEBUFFER_BITMASK    ///< Described by the masks.
} dos64_framebuffer_format;

/** The linear framebuffer set up through UEFI GOP. Pixels are 32 bits. */
typedef struct
{
    uint64_t base;           ///< Physical address.
    uint64_t size;           ///< Size in bytes.
    uint32_t width;          ///< Visible pixels per line.
    uint32_t height;         ///< Visible lines.
    uint32_t pitch;          ///< Bytes from one line to the next.
    uint32_t format;         ///< A dos64_framebuffer_format.
    uint32_t red_mask;       ///< For DOS64_FRAMEBUFFER_BITMASK.
    uint32_t green_mask;     ///< For DOS64_FRAMEBUFFER_BITMASK.
    uint32_t blue_mask;      ///< For DOS64_FRAMEBUFFER_BITMASK.
    uint32_t reserved_mask;  ///< For DOS64_FRAMEBUFFER_BITMASK.
} dos64_framebuffer;

typedef struct
{
    uint64_t magic;    ///< DOS64_BOOTINFO_MAGIC.
    uint32_t version;  ///< DOS64_BOOTINFO_VERSION of the loader.
    uint32_t size;     ///< sizeof(dos64_boot_info) of the loader.

    uint64_t kernel_physical;  ///< Where the kernel image is in physical memory.
    uint64_t kernel_virtual;   ///< Where the kernel image is mapped.
    uint64_t kernel_size;      ///< Size of the kernel image in memory, a multiple of 4 KiB.
    uint64_t stack_physical;   ///< The initial kernel stack.
    uint64_t stack_size;

    uint64_t direct_map_virtual;  ///< Virtual address where all physical memory is mapped, starting at address 0.
    uint64_t direct_map_size;     ///< Bytes of physical address space in the direct map.
    uint64_t page_tables;         ///< Physical address of the PML4 the kernel starts with.

    uint64_t memory_map_virtual;  ///< Array of dos64_memory_region, sorted by address, in the direct map.
    uint32_t memory_map_count;
    uint32_t flags;  ///< DOS64_BOOT_* settings from LOADER.INI.

    dos64_framebuffer framebuffer;

    uint64_t acpi_rsdp;     ///< RSDP, or 0 when the firmware has no ACPI.
    uint32_t acpi_version;  ///< 1 for an ACPI 1.0 RSDP, 2 for 2.0 or later, 0 for none.
    uint32_t reserved1;
    uint64_t smbios;   ///< 32-bit SMBIOS entry point, or 0.
    uint64_t smbios3;  ///< 64-bit SMBIOS 3 entry point, or 0.

    uint64_t uefi_runtime_services_virtual;  ///< EFI_RUNTIME_SERVICES, after SetVirtualAddressMap.
    uint32_t uefi_revision;                  ///< UEFI revision of the firmware.
    uint32_t reserved2;

    uint32_t boot_device_path_size;                         ///< Bytes used in boot_device_path.
    uint8_t  boot_device_path[DOS64_BOOT_DEVICE_PATH_MAX];  ///< UEFI device path of the boot volume.

    uint32_t edid_size;  ///< Bytes of the display's EDID in edid, 0 when the firmware gave none.
    uint32_t reserved3;
    uint8_t  edid[DOS64_EDID_MAX];  ///< The EDID of the display GOP shows on, as the firmware's GOP gave it.

    // Version 3.
    uint32_t loader_device_path_size;  ///< Bytes used in loader_device_path.
    uint32_t reserved4;
    uint8_t  loader_device_path[DOS64_BOOT_DEVICE_PATH_MAX];  ///< The volume the loader and LOADER.INI are on (D262).

    // Version 4; since version 7 the loader shows the logo itself, before it looks for DOS64.SYS, and gives no pixels.
    uint64_t reserved5;    ///< Was the logo's pixels; 0.
    uint32_t logo_width;   ///< The start-up logo the loader left on the screen, as shown; 0 for none (D271).
    uint32_t logo_height;  ///< Centred on black, in the mode of framebuffer.

    // Version 5.
    char usb_storage_quirks[DOS64_USB_QUIRKS_MAX];  ///< LOADER.INI's usb-storage.quirks=, as written; empty for none.

    // Version 6.
    uint64_t mini_fsd_physical;  ///< The boot volume's mini file system driver, <FS_NAME>.MFS, as read (D392).
    uint64_t mini_fsd_size;      ///< Its bytes, in the loader's memory, which the kernel copies before taking it back.
} dos64_boot_info;

/** The kernel entry point, called with the Microsoft x64 ABI, interrupts disabled and the loader's page tables. */
typedef void (*dos64_kernel_entry)(dos64_boot_info *boot_info) __attribute__((ms_abi));

#endif  // DOS64_BOOT_BOOTINFO_H