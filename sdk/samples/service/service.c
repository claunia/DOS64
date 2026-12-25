// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file service.c
 * @brief A TSR that offers a multiplex service, NOTES, which keeps short notes for any program that calls it: the
 * native form of a DOS TSR's INT 2Fh handler. CALLER.EXE, beside it, is a program that calls it.
 *
 * SERVICE loads it, once: a second run finds the service there and says so. CALLER /U unloads it.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "notes.h"

static notes_entry notes[NOTES_MAX];
static unsigned    count;
static int64_t     loaded;  ///< dos64_microseconds() when the TSR loaded.

/**
 * The service: called in this program, on the hook stack, whichever program calls it, with the caller's function
 * and argument. It may make system calls, and returns to the caller what dos64_service_call() returns.
 */
static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;

    switch(function)
    {
        case NOTES_VERSION:
            return 0x0100;
        case NOTES_ADD:
        {
            const char *text = (const char *)(uintptr_t)argument;

            if(!text) return -DOS64_E_INVALID_PARAMETER;

            // When the notes are full, the oldest goes.
            if(count == NOTES_MAX) memmove(notes, notes + 1, sizeof(notes[0]) * --count);

            notes[count].added = (uint32_t)((dos64_microseconds() - loaded) / 1000000);
            snprintf(notes[count].text, sizeof(notes[count].text), "%s", text);

            return ++count;
        }
        case NOTES_COUNT:
            return count;
        case NOTES_GET:
        {
            notes_entry *entry = (notes_entry *)(uintptr_t)argument;

            if(!entry || entry->index >= count) return -DOS64_E_INVALID_PARAMETER;

            *entry = (notes_entry){entry->index, notes[entry->index].added, {0}};
            memcpy(entry->text, notes[entry->index].text, sizeof(entry->text));

            return 0;
        }
        case NOTES_CLEAR:
            count = 0;
            return 0;
        // The service and the program go once this call returns, with their memory.
        case NOTES_UNLOAD:
            return dos64_release_resident();
        default:
            return -DOS64_E_INVALID_FUNCTION;
    }
}

int main(void)
{
    // The installation check: a service that answers is already there.
    int64_t version = dos64_service_call(NOTES_SERVICE, NOTES_VERSION, 0);

    if(version >= 0)
    {
        printf("The NOTES service %lld.%lld is already loaded.\n", (long long)(version >> 8),
               (long long)(version & 0xFF));
        return 1;
    }

    loaded = dos64_microseconds();

    if(dos64_service_add(NOTES_SERVICE, service, NULL) < 0)
    {
        printf("The NOTES service could not be offered.\n");
        return 1;
    }

    printf("The NOTES service is loaded: CALLER text keeps a note, CALLER lists them, CALLER /U unloads it.\n");

    // Ends, staying in memory with the service: its code and its notes.
    dos64_keep_resident(0, 0);
}