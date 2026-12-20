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
 * @file info.c
 * @brief Filling the boot information for the kernel.
 */

#include <base/string.h>

#include "loader.h"
#include "log.h"

static EFI_HANDLE boot_device;

void info_set_boot_device(EFI_HANDLE device) { boot_device = device; }

/** Copies @p device's device path, with its end node, to @p out, of DOS64_BOOT_DEVICE_PATH_MAX bytes: its size, 0 for
 * none. */
static uint32_t copy_device_path(EFI_HANDLE device, uint8_t *out, const char *what)
{
    static const EFI_GUID     device_path_guid = EFI_DEVICE_PATH_PROTOCOL_GUID;
    EFI_DEVICE_PATH_PROTOCOL *path;

    if(EFI_ERROR(BS->HandleProtocol(device, &device_path_guid, (void **)&path)))
    {
        log_info("%s device path: none", what);
        return 0;
    }

    const uint8_t *node = (const uint8_t *)path;
    uint32_t       size = 0;

    for(;;)
    {
        uint16_t length = (uint16_t)(node[size + 2] | node[size + 3] << 8);

        if(length < 4 || size + length > DOS64_BOOT_DEVICE_PATH_MAX)
        {
            log_info("%s device path: too long or malformed, not passed on", what);
            return 0;
        }

        size += length;

        if(node[size - length] == EFI_DEVICE_PATH_END_TYPE) break;
    }

    base_memcpy(out, path, size);
    log_info("%s device path: %u bytes", what, size);
    return size;
}

/** The device paths of the boot volume, DOS64.SYS's, and of the loader's own, LOADER.INI's. */
static void copy_boot_device_path(dos64_boot_info *info)
{
    static const EFI_GUID      loaded_image_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
    EFI_LOADED_IMAGE_PROTOCOL *loaded_image;

    if(EFI_ERROR(BS->HandleProtocol(IMAGE, &loaded_image_guid, (void **)&loaded_image)))
    {
        log_info("boot device path: none");
        return;
    }

    info->boot_device_path_size =
        copy_device_path(boot_device ? boot_device : loaded_image->DeviceHandle, info->boot_device_path, "boot");
    info->loader_device_path_size = copy_device_path(loaded_image->DeviceHandle, info->loader_device_path, "loader");
}

/** Finds the ACPI and SMBIOS entry points among the configuration tables. */
static void find_tables(dos64_boot_info *info)
{
    static const EFI_GUID acpi20  = EFI_ACPI_20_TABLE_GUID;
    static const EFI_GUID acpi10  = EFI_ACPI_10_TABLE_GUID;
    static const EFI_GUID smbios  = EFI_SMBIOS_TABLE_GUID;
    static const EFI_GUID smbios3 = EFI_SMBIOS3_TABLE_GUID;

    for(UINTN i = 0; i < ST->NumberOfTableEntries; i++)
    {
        const EFI_CONFIGURATION_TABLE *t     = &ST->ConfigurationTable[i];
        uint64_t                       table = (uint64_t)t->VendorTable;

        if(guid_equal(&t->VendorGuid, &acpi20))
        {
            info->acpi_rsdp    = table;
            info->acpi_version = 2;
        }
        else if(guid_equal(&t->VendorGuid, &acpi10) && info->acpi_version < 2)
        {
            info->acpi_rsdp    = table;
            info->acpi_version = 1;
        }
        else if(guid_equal(&t->VendorGuid, &smbios))
            info->smbios = table;
        else if(guid_equal(&t->VendorGuid, &smbios3))
            info->smbios3 = table;
    }

    log_info("ACPI %u RSDP at %llx, SMBIOS at %llx, SMBIOS 3 at %llx", info->acpi_version,
             (unsigned long long)info->acpi_rsdp, (unsigned long long)info->smbios, (unsigned long long)info->smbios3);
}

EFI_STATUS info_create(uint32_t map_capacity, dos64_boot_info **out)
{
    uint64_t             bytes = sizeof(dos64_boot_info) + (uint64_t)map_capacity * sizeof(dos64_memory_region);
    EFI_PHYSICAL_ADDRESS physical;
    EFI_STATUS           status = BS->AllocatePages(AllocateAnyPages, LOADER_MEMORY, PAGES(bytes), &physical);

    if(EFI_ERROR(status)) return status;

    memory_area_add(physical, PAGES(bytes), DOS64_MEMORY_BOOT_INFO);

    dos64_boot_info *info = (dos64_boot_info *)physical;

    base_memset(info, 0, PAGES(bytes) * PAGE_SIZE);
    info->magic         = DOS64_BOOTINFO_MAGIC;
    info->version       = DOS64_BOOTINFO_VERSION;
    info->size          = sizeof(dos64_boot_info);
    info->uefi_revision = ST->Hdr.Revision;

    find_tables(info);
    copy_boot_device_path(info);

    *out = info;

    return EFI_SUCCESS;
}

void info_set_framebuffer(dos64_boot_info *info, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop)
{
    dos64_framebuffer *fb = &info->framebuffer;

    base_memset(fb, 0, sizeof(*fb));

    if(!gop) return;

    const EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *mode = gop->Mode->Info;

    switch(mode->PixelFormat)
    {
        case PixelRedGreenBlueReserved8BitPerColor:
            fb->format = DOS64_FRAMEBUFFER_RGBX;
            break;
        case PixelBlueGreenRedReserved8BitPerColor:
            fb->format = DOS64_FRAMEBUFFER_BGRX;
            break;
        case PixelBitMask:
            fb->format        = DOS64_FRAMEBUFFER_BITMASK;
            fb->red_mask      = mode->PixelInformation.RedMask;
            fb->green_mask    = mode->PixelInformation.GreenMask;
            fb->blue_mask     = mode->PixelInformation.BlueMask;
            fb->reserved_mask = mode->PixelInformation.ReservedMask;
            break;
        default:
            // Blt-only modes have no framebuffer the kernel could draw into.
            return;
    }

    fb->base   = gop->Mode->FrameBufferBase;
    fb->size   = gop->Mode->FrameBufferSize;
    fb->width  = mode->HorizontalResolution;
    fb->height = mode->VerticalResolution;
    fb->pitch  = mode->PixelsPerScanLine * 4;

    log_info("framebuffer %ux%u, pitch %u, format %u, at %llx", fb->width, fb->height, fb->pitch, fb->format,
             (unsigned long long)fb->base);
}

void info_set_edid(dos64_boot_info *info, EFI_GRAPHICS_OUTPUT_PROTOCOL *gop)
{
    static const EFI_GUID    gop_guid = EFI_GRAPHICS_OUTPUT_PROTOCOL_GUID;
    static const EFI_GUID    guids[]  = {EFI_EDID_ACTIVE_PROTOCOL_GUID, EFI_EDID_DISCOVERED_PROTOCOL_GUID};
    EFI_HANDLE              *handles  = NULL;
    UINTN                    count    = 0;
    const char              *found    = NULL;
    static const char *const names[]  = {"active", "discovered"};

    info->edid_size = 0;

    if(!gop || EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &gop_guid, NULL, &count, &handles))) return;

    // The EDID protocols are on the handle of the GOP DOS64 draws on.
    for(UINTN i = 0; i < count && !found; i++)
    {
        void *interface;

        if(EFI_ERROR(BS->HandleProtocol(handles[i], &gop_guid, &interface)) || interface != gop) continue;

        for(int k = 0; k < 2 && !found; k++)
        {
            EFI_EDID_PROTOCOL *edid;

            if(EFI_ERROR(BS->HandleProtocol(handles[i], &guids[k], (void **)&edid)) || !edid->SizeOfEdid || !edid->Edid)
                continue;

            uint32_t size = edid->SizeOfEdid < DOS64_EDID_MAX ? edid->SizeOfEdid : DOS64_EDID_MAX;

            base_memcpy(info->edid, edid->Edid, size);
            info->edid_size = size;
            found           = names[k];
        }
    }

    BS->FreePool(handles);

    if(found)
        log_info("EDID: %u bytes, the %s one", info->edid_size, found);
    else
        log_info("EDID: the firmware gives none");
}

void info_dump_edid(EFI_FILE_PROTOCOL *root)
{
    static const EFI_GUID guids[2] = {EFI_EDID_ACTIVE_PROTOCOL_GUID, EFI_EDID_DISCOVERED_PROTOCOL_GUID};
    static const CHAR16   kinds[2] = {u'A', u'D'};
    unsigned              written  = 0;

    for(int k = 0; k < 2; k++)
    {
        EFI_HANDLE *handles = NULL;
        UINTN       count   = 0;

        if(EFI_ERROR(BS->LocateHandleBuffer(ByProtocol, &guids[k], NULL, &count, &handles))) continue;

        for(UINTN i = 0; i < count && i < 10; i++)
        {
            EFI_EDID_PROTOCOL *edid;
            CHAR16             path[] = u"\\EFI\\DOS64\\EDID0A.BIN";

            if(EFI_ERROR(BS->HandleProtocol(handles[i], &guids[k], (void **)&edid))) continue;

            path[15] = (CHAR16)(u'0' + i);
            path[16] = kinds[k];

            if(!edid->SizeOfEdid || !edid->Edid)
            {
                log_info("EDID: handle %u has an empty %s one", (unsigned)i, k ? "discovered" : "active");
                continue;
            }

            EFI_STATUS status = file_write(root, path, edid->Edid, edid->SizeOfEdid);

            if(EFI_ERROR(status))
            {
                log_info("EDID: cannot write EDID%u%c.BIN: %s", (unsigned)i, k ? 'D' : 'A', efi_status_text(status));
                continue;
            }

            written++;
            log_info("EDID: handle %u, %s, %u bytes, in \\EFI\\DOS64\\EDID%u%c.BIN", (unsigned)i,
                     k ? "discovered" : "active", edid->SizeOfEdid, (unsigned)i, k ? 'D' : 'A');
        }

        BS->FreePool(handles);
    }

    if(!written) log_info("EDID: nothing to write, the firmware gives no EDID");
}