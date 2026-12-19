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
 * @file file.c
 * @brief Reading files through the UEFI Simple File System protocol.
 */

#include <base/string.h>

#include "loader.h"

EFI_STATUS file_open_boot_volume(EFI_FILE_PROTOCOL **root)
{
    static const EFI_GUID            loaded_image_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
    static const EFI_GUID            file_system_guid  = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
    EFI_LOADED_IMAGE_PROTOCOL       *loaded_image;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *file_system;
    EFI_STATUS                       status;

    status = BS->HandleProtocol(IMAGE, &loaded_image_guid, (void **)&loaded_image);

    if(EFI_ERROR(status)) return status;

    status = BS->HandleProtocol(loaded_image->DeviceHandle, &file_system_guid, (void **)&file_system);

    if(EFI_ERROR(status)) return status;

    return file_system->OpenVolume(file_system, root);
}

EFI_STATUS file_read(EFI_FILE_PROTOCOL *root, const CHAR16 *path, void **data, UINTN *size)
{
    static const EFI_GUID file_info_guid = EFI_FILE_INFO_GUID;
    EFI_FILE_PROTOCOL    *file;
    EFI_STATUS            status;

    *data = NULL;
    *size = 0;

    status = root->Open(root, &file, path, EFI_FILE_MODE_READ, 0);

    if(EFI_ERROR(status)) return status;

    // The file information ends with the variable-length file name.
    uint8_t info_buffer[sizeof(EFI_FILE_INFO) + 256 * sizeof(CHAR16)];
    UINTN   info_size = sizeof(info_buffer);

    status = file->GetInfo(file, &file_info_guid, &info_size, info_buffer);

    if(!EFI_ERROR(status))
    {
        UINTN file_size = ((EFI_FILE_INFO *)info_buffer)->FileSize;

        status = BS->AllocatePool(EfiLoaderData, file_size ? file_size : 1, data);

        if(!EFI_ERROR(status))
        {
            UINTN read = file_size;

            status = file->Read(file, &read, *data);

            if(!EFI_ERROR(status) && read != file_size) status = EFI_VOLUME_CORRUPTED;

            if(EFI_ERROR(status))
            {
                BS->FreePool(*data);
                *data = NULL;
            }
            else
                *size = file_size;
        }
    }

    file->Close(file);

    return status;
}

EFI_STATUS file_write(EFI_FILE_PROTOCOL *root, const CHAR16 *path, const void *data, UINTN size)
{
    EFI_FILE_PROTOCOL *file;

    // A file there already goes first, as opening it would keep what is past the new data.
    if(!EFI_ERROR(root->Open(root, &file, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) file->Delete(file);

    EFI_STATUS status =
        root->Open(root, &file, path, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);

    if(EFI_ERROR(status)) return status;

    UINTN written = size;

    status = file->Write(file, &written, data);

    if(!EFI_ERROR(status) && written != size) status = EFI_VOLUME_FULL;

    EFI_STATUS closed = file->Close(file);

    return EFI_ERROR(status) ? status : closed;
}