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
 * @file system.c
 * @brief The system syscalls that reach the firmware: UEFI variables, restarting and turning off.
 *
 * UEFI runtime services keep working after the loader leaves the boot services, so the variables with the runtime
 * attribute stay readable and writable: boot entries, boot order and those of DOS64's own tools. Names are UTF-8 for
 * programs and UTF-16 for the firmware; the data goes through kernel buffers.
 */

#include <base/string.h>
#include <nls/codepage.h>

#include <efi.h>

#include "arch/cpu.h"
#include "core/kernel.h"
#include "core/power.h"
#include "core/syscall.h"
#include "mm/kheap.h"
#include "proc/syscalls.h"

#define NAME_UNITS 256    ///< UTF-16 units of a variable name, its end included.
#define DATA_MAX   65536  ///< Bytes of a variable's data.

static EFI_RUNTIME_SERVICES *runtime(void) { return (EFI_RUNTIME_SERVICES *)boot_info->uefi_runtime_services_virtual; }

static int64_t efi_error(EFI_STATUS status)
{
    switch(status)
    {
        case EFI_SUCCESS:
            return 0;
        case EFI_NOT_FOUND:
            return SYSCALL_ERROR(DOS64_E_FILE_NOT_FOUND);
        case EFI_BUFFER_TOO_SMALL:
            return SYSCALL_ERROR(DOS64_E_BUFFER_TOO_SMALL);
        case EFI_WRITE_PROTECTED:
            return SYSCALL_ERROR(DOS64_E_WRITE_PROTECT);
        case EFI_SECURITY_VIOLATION:
            return SYSCALL_ERROR(DOS64_E_ACCESS_DENIED);
        case EFI_OUT_OF_RESOURCES:
            return SYSCALL_ERROR(DOS64_E_DISK_FULL);
        case EFI_INVALID_PARAMETER:
            return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);
        case EFI_UNSUPPORTED:
            return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);
        default:
            return SYSCALL_ERROR(DOS64_E_GENERAL_FAILURE);
    }
}

/** Copies a UTF-8 variable name from the program and converts it to UTF-16 with its end. */
static int64_t name_in(const char *from, CHAR16 *units)
{
    char    name[NAME_UNITS * 3];
    int64_t status = user_string(name, from, sizeof(name));

    if(status < 0) return status;

    size_t count = nls_utf8_to_utf16(name, (uint16_t *)units, NAME_UNITS - 1);

    if(count == (size_t)-1 || !count) return SYSCALL_ERROR(DOS64_E_INVALID_NAME);

    units[count] = 0;

    return 0;
}

static int64_t sys_get_variable(syscall_frame *frame)
{
    CHAR16   name[NAME_UNITS];
    EFI_GUID guid;
    uint32_t attributes = 0;
    void    *buffer     = (void *)SYSCALL_ARG2(frame);
    UINTN    size       = SYSCALL_ARG3(frame) < DATA_MAX ? SYSCALL_ARG3(frame) : DATA_MAX;
    int64_t  status     = name_in((const char *)SYSCALL_ARG0(frame), name);

    if(status == 0) status = user_read(&guid, (const void *)SYSCALL_ARG1(frame), sizeof(guid));

    if(status == 0 && !user_access(buffer, size, true)) status = SYSCALL_ERROR(DOS64_E_BAD_POINTER);

    if(status < 0) return status;

    if(!runtime()) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    uint8_t *data = kmalloc(size ? size : 1);

    if(!data) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS result = runtime()->GetVariable(name, &guid, &attributes, &size, data);

    cpu_restore_flags(flags);

    if(result == EFI_SUCCESS) base_memcpy(buffer, data, size);

    kfree(data);

    // RDX: the attributes, or the size needed when the buffer is too small.
    frame->rdx = result == EFI_BUFFER_TOO_SMALL ? size : attributes;

    return result == EFI_SUCCESS ? (int64_t)size : efi_error(result);
}

static int64_t sys_set_variable(syscall_frame *frame)
{
    CHAR16   name[NAME_UNITS];
    EFI_GUID guid;
    size_t   size   = SYSCALL_ARG4(frame);
    int64_t  status = name_in((const char *)SYSCALL_ARG0(frame), name);

    if(status == 0) status = user_read(&guid, (const void *)SYSCALL_ARG1(frame), sizeof(guid));

    if(status < 0) return status;

    if(size > DATA_MAX) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

    if(!runtime()) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    uint8_t *data = kmalloc(size ? size : 1);

    if(!data) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if((status = user_read(data, (const void *)SYSCALL_ARG3(frame), size)) == 0)
    {
        uint64_t flags = cpu_save_flags_and_disable();

        status = efi_error(runtime()->SetVariable(name, &guid, (uint32_t)SYSCALL_ARG2(frame), size, data));
        cpu_restore_flags(flags);
    }

    kfree(data);

    return status;
}

static int64_t sys_next_variable(syscall_frame *frame)
{
    char    *out  = (char *)SYSCALL_ARG0(frame);
    size_t   size = SYSCALL_ARG1(frame);
    CHAR16   name[NAME_UNITS];
    EFI_GUID guid;
    int64_t  status = user_read(&guid, (const void *)SYSCALL_ARG2(frame), sizeof(guid));

    if(status < 0) return status;

    // An empty name starts from the first variable.
    char first;

    if((status = user_read(&first, out, 1)) < 0) return status;

    if(first)
    {
        if((status = name_in(out, name)) < 0) return status;
    }
    else
        name[0] = 0;

    if(!runtime()) return SYSCALL_ERROR(DOS64_E_NOT_SUPPORTED);

    UINTN      bytes  = sizeof(name);
    uint64_t   flags  = cpu_save_flags_and_disable();
    EFI_STATUS result = runtime()->GetNextVariableName(&bytes, name, &guid);

    cpu_restore_flags(flags);

    if(result == EFI_NOT_FOUND) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    if(result != EFI_SUCCESS) return efi_error(result);

    char   text[NAME_UNITS * 3];
    size_t units = 0;

    while(units < NAME_UNITS && name[units]) units++;

    if(nls_utf16_to_utf8((const uint16_t *)name, units, text, sizeof(text)) == (size_t)-1)
        return SYSCALL_ERROR(DOS64_E_INVALID_NAME);

    if((status = user_put_string(out, size, text)) < 0) return status;

    return user_write((void *)SYSCALL_ARG2(frame), &guid, sizeof(guid)) < 0 ? SYSCALL_ERROR(DOS64_E_BAD_POINTER)
                                                                            : status;
}

static int64_t sys_reboot(syscall_frame *frame)
{
    (void)frame;
    power_reboot();
}

static int64_t sys_power_off(syscall_frame *frame)
{
    (void)frame;
    power_off();
}

void system_syscalls_init(void)
{
    syscall_register(DOS64_SYS_UEFI_GET_VARIABLE, sys_get_variable);
    syscall_register(DOS64_SYS_UEFI_SET_VARIABLE, sys_set_variable);
    syscall_register(DOS64_SYS_UEFI_NEXT_VARIABLE, sys_next_variable);
    syscall_register(DOS64_SYS_REBOOT, sys_reboot);
    syscall_register(DOS64_SYS_POWER_OFF, sys_power_off);
}