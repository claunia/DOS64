// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file attr.c
 * @brief What a program asks of an open file number but its data: FILEATTR, IOCTL and IOCTL$, and ERDEV's record.
 *
 * Measured on QBasic 1.1 (D339): FILEATTR(n, 1) gives 1, 2, 4, 8 or 32 for INPUT, OUTPUT, RANDOM, APPEND and BINARY;
 * FILEATTR(n, 2) the handle DOS gave a file or a printer, the lowest free from 5, and 0 for SCRN:, CONS:, KYBD: and
 * COMn:, which QBasic drives itself. IOCTL and IOCTL$ fail with Illegal function call on every file and device QBasic
 * opens, as no driver of them takes control strings.
 */

#include "io/internal.h"

#include <string.h>

#define FIRST_HANDLE 5  ///< DOS's first handle after its five standard ones

/** Whether a file holds a handle of DOS's: a file, or a printer, which QBasic opens through DOS. */
static bool holds_handle(const rbio_file *f) { return f->device == RBIO_DEV_FILE || f->device == RBIO_DEV_LPT; }

void rbio_assign_handle(rbio *io, rbio_file *f)
{
    f->dos_handle = 0;
    if(!holds_handle(f)) return;
    for(uint16_t h = FIRST_HANDLE;; h++)
    {
        bool used = false;
        for(int i = 1; i <= RBIO_FILES_MAX && !used; i++)
            used = io->files[i] != NULL && io->files[i] != f && io->files[i]->dos_handle == h;
        if(!used)
        {
            f->dos_handle = h;
            return;
        }
    }
}

int rbio_fileattr(rbio *io, int number, int attribute, rb_long *out)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    if(err) return err;
    if(attribute == 2)
    {
        *out = f->dos_handle;
        return RB_OK;
    }
    if(attribute != 1) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    switch(f->mode)
    {
        case RBIO_INPUT:
            *out = 1;
            break;
        case RBIO_OUTPUT:
            *out = 2;
            break;
        case RBIO_RANDOM:
            *out = 4;
            break;
        case RBIO_APPEND:
            *out = 8;
            break;
        default:
            *out = 32;
            break;
    }
    return RB_OK;
}

int rbio_ioctl(rbio *io, int number)
{
    rbio_file *f;
    int        err = rbio_get_file(io, number, &f);
    return err ? err : RB_ERR_ILLEGAL_FUNCTION_CALL;
}

void rbio_device_error(rbio *io, int code, const char *name)
{
    io->erdev = code;
    size_t n  = strlen(name);
    if(n >= sizeof io->erdev_name) n = sizeof io->erdev_name - 1;
    memcpy(io->erdev_name, name, n);
    io->erdev_name[n] = 0;
}