// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file driver.h
 * @brief The interface between DOS64 and its loadable drivers: what the kernel exports, and what a driver provides.
 *
 * A driver is a PE32+ image (.SYS) that DEVICE= in CONFIG.SYS, or DEVLOAD, loads into the kernel. It starts at
 * DriverEntry, runs in ring 0 and imports these functions from DOS64.SYS through the SDK's dos64krnl.lib. Drivers must
 * not use the vector registers (compile with -mgeneral-regs-only), as the kernel keeps programs' in them, and must not
 * call the C library's functions that make syscalls.
 */

#ifndef DOS64_DRIVER_H
#define DOS64_DRIVER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef DOS64_KERNEL_BUILD
#define DOS64_KERNEL_API __declspec(dllexport)
#else
#define DOS64_KERNEL_API __declspec(dllimport)
#endif

/// The driver ABI version, which grows when this interface does.
#define DOS64_DRIVER_ABI 1

    /** What DriverEntry is told. */
    typedef struct
    {
        uint32_t    size;       ///< Of this structure, which may grow.
        uint32_t    abi;        ///< DOS64_DRIVER_ABI of the kernel.
        const char *path;       ///< The driver's file.
        const char *arguments;  ///< What followed the path on the DEVICE= line, or "".
    } dos64_driver_info;

    /** A character device a driver adds. The kernel keeps the pointer: it must stay valid. */
    typedef struct
    {
        const char *name;     ///< Upper case, without a colon, at most 8 characters.
        void       *context;  ///< Given back to each function.

        /** Reads up to @p length bytes: the bytes read, 0 at the end, or a negated DOS64_E_* code. */
        int64_t (*read)(void *context, void *buffer, size_t length);

        /** Writes bytes: the bytes written, or a negated DOS64_E_* code. */
        int64_t (*write)(void *context, const void *buffer, size_t length);

        /** Whether a read would return at once; NULL for always. */
        int (*input_ready)(void *context);
    } dos64_char_device;

    /** A block device a driver adds, which gets a drive letter. The kernel keeps the pointer. */
    typedef struct
    {
        const char *name;  ///< For messages and the drive list, such as "ram1".
        void       *context;
        uint32_t    sector_size;
        uint64_t    sectors;
        uint8_t     removable;
        uint8_t     read_only;

        /** Reads sectors: 0, or a negated DOS64_E_* code. */
        int (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);

        /** Writes sectors: 0, or a negated DOS64_E_* code. */
        int (*write)(void *context, uint64_t sector, uint32_t count, const void *buffer);
    } dos64_block_device;

    /** Writes to the kernel log, as printf does. */
    DOS64_KERNEL_API void dos64k_log(const char *format, ...);

    /** Zeroed kernel memory, or NULL. */
    DOS64_KERNEL_API void *dos64k_alloc(size_t bytes);
    DOS64_KERNEL_API void  dos64k_free(void *block);

    /** Milliseconds since start-up, and a wait. */
    DOS64_KERNEL_API uint64_t dos64k_ticks(void);
    DOS64_KERNEL_API void     dos64k_sleep(uint64_t milliseconds);

    /** Maps device memory, such as a PCI BAR, uncached; NULL when it cannot. */
    DOS64_KERNEL_API void *dos64k_map_device(uint64_t physical, uint64_t bytes);

    /** Adds a character device, found before the built-in ones of the same name. 0 or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_add_char_device(const dos64_char_device *device);

    /** Adds a block device with the next free drive letter: the drive, 0 for A:, or a negated DOS64_E_* code. */
    DOS64_KERNEL_API int dos64k_add_block_device(const dos64_block_device *device);

    /**
     * The driver's entry point: 0 to stay loaded, or a negated DOS64_E_* code to be unloaded, which the driver must
     * then ask for before it adds any device.
     */
    int DriverEntry(const dos64_driver_info *info);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVER_H