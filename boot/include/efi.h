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
 * @file efi.h
 * @brief Minimal UEFI type and table definitions used by the DOS64 loader.
 *
 * Written from the UEFI 2.10 specification. Only what the loader uses is defined. Tables and protocols list every
 * member up to the last one used, so that offsets match the specification; members the loader does not call are
 * declared as plain pointers.
 */

#ifndef DOS64_BOOT_EFI_H
#define DOS64_BOOT_EFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define EFIAPI __attribute__((ms_abi))

typedef uint64_t UINTN;
typedef int64_t  INTN;
typedef uint16_t CHAR16;
typedef void    *EFI_HANDLE;
typedef void    *EFI_EVENT;
typedef UINTN    EFI_STATUS;

#define EFI_ERROR_BIT   (1ULL << 63)
#define EFI_ERROR(s)    (((s) & EFI_ERROR_BIT) != 0)
#define EFI_SUCCESS     0
#define EFI_LOAD_ERROR  (EFI_ERROR_BIT | 1)
#define EFI_UNSUPPORTED (EFI_ERROR_BIT | 3)
#define EFI_NOT_FOUND   (EFI_ERROR_BIT | 14)

typedef struct
{
    uint64_t Signature;
    uint32_t Revision;
    uint32_t HeaderSize;
    uint32_t CRC32;
    uint32_t Reserved;
} EFI_TABLE_HEADER;

typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL
{
    EFI_STATUS(EFIAPI *Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, bool ExtendedVerification);
    EFI_STATUS(EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This, const CHAR16 *String);
    void *TestString;
    void *QueryMode;
    void *SetMode;
    void *SetAttribute;
    EFI_STATUS(EFIAPI *ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
    void *SetCursorPosition;
    void *EnableCursor;
    void *Mode;
};

typedef struct
{
    EFI_TABLE_HEADER Hdr;
    void            *RaiseTPL;
    void            *RestoreTPL;
    void            *AllocatePages;
    void            *FreePages;
    void            *GetMemoryMap;
    void            *AllocatePool;
    void            *FreePool;
    void            *CreateEvent;
    void            *SetTimer;
    void            *WaitForEvent;
    void            *SignalEvent;
    void            *CloseEvent;
    void            *CheckEvent;
    void            *InstallProtocolInterface;
    void            *ReinstallProtocolInterface;
    void            *UninstallProtocolInterface;
    void            *HandleProtocol;
    void            *Reserved;
    void            *RegisterProtocolNotify;
    void            *LocateHandle;
    void            *LocateDevicePath;
    void            *InstallConfigurationTable;
    void            *LoadImage;
    void            *StartImage;
    void            *Exit;
    void            *UnloadImage;
    void            *ExitBootServices;
    void            *GetNextMonotonicCount;
    EFI_STATUS(EFIAPI *Stall)(UINTN Microseconds);
    EFI_STATUS(EFIAPI *SetWatchdogTimer)(UINTN Timeout, uint64_t WatchdogCode, UINTN DataSize,
                                         const CHAR16 *WatchdogData);
} EFI_BOOT_SERVICES;

typedef enum
{
    EfiResetCold,
    EfiResetWarm,
    EfiResetShutdown,
    EfiResetPlatformSpecific
} EFI_RESET_TYPE;

typedef struct
{
    EFI_TABLE_HEADER Hdr;
    void            *GetTime;
    void            *SetTime;
    void            *GetWakeupTime;
    void            *SetWakeupTime;
    void            *SetVirtualAddressMap;
    void            *ConvertPointer;
    void            *GetVariable;
    void            *GetNextVariableName;
    void            *SetVariable;
    void            *GetNextHighMonotonicCount;
    void(EFIAPI *ResetSystem)(EFI_RESET_TYPE ResetType, EFI_STATUS ResetStatus, UINTN DataSize, const void *ResetData);
} EFI_RUNTIME_SERVICES;

typedef struct
{
    EFI_TABLE_HEADER                 Hdr;
    CHAR16                          *FirmwareVendor;
    uint32_t                         FirmwareRevision;
    EFI_HANDLE                       ConsoleInHandle;
    void                            *ConIn;
    EFI_HANDLE                       ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE                       StandardErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES            *RuntimeServices;
    EFI_BOOT_SERVICES               *BootServices;
    UINTN                            NumberOfTableEntries;
    void                            *ConfigurationTable;
} EFI_SYSTEM_TABLE;

#endif  // DOS64_BOOT_EFI_H