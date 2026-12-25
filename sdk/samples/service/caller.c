// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file caller.c
 * @brief A program that calls the NOTES multiplex service, which SERVICE.EXE offers while resident: it finds it,
 * keeps a note in it, lists the notes it keeps, clears them, or unloads it.
 *
 * CALLER [text] keeps text as a note, then lists them; CALLER /C clears them; CALLER /U unloads SERVICE.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#include "notes.h"

int main(int argc, char **argv)
{
    // A service that is not offered answers DOS64_E_FILE_NOT_FOUND.
    int64_t version = dos64_service_call(NOTES_SERVICE, NOTES_VERSION, 0);

    if(version < 0)
    {
        printf("The NOTES service is not loaded: run SERVICE first.\n");
        return 1;
    }

    printf("NOTES service %lld.%lld\n", (long long)(version >> 8), (long long)(version & 0xFF));

    if(argc > 1 && !dos64_stricmp(argv[1], "/U"))
    {
        int64_t r = dos64_service_call(NOTES_SERVICE, NOTES_UNLOAD, 0);

        printf(r >= 0 ? "SERVICE unloaded\n" : "SERVICE could not be unloaded\n");
        return r < 0;
    }

    if(argc > 1 && !dos64_stricmp(argv[1], "/C"))
    {
        dos64_service_call(NOTES_SERVICE, NOTES_CLEAR, 0);
        printf("Notes cleared\n");
        return 0;
    }

    // The arguments, joined again by blanks, are the note; the service copies it, so it may be on the stack.
    if(argc > 1)
    {
        char text[NOTES_LENGTH] = "";

        for(int i = 1; i < argc; i++)
        {
            if(i > 1) strncat(text, " ", sizeof(text) - strlen(text) - 1);

            strncat(text, argv[i], sizeof(text) - strlen(text) - 1);
        }

        dos64_service_call(NOTES_SERVICE, NOTES_ADD, (uint64_t)(uintptr_t)text);
    }

    int64_t count = dos64_service_call(NOTES_SERVICE, NOTES_COUNT, 0);

    printf("%lld note%s\n", (long long)count, count == 1 ? "" : "s");

    for(uint32_t i = 0; i < (uint64_t)count; i++)
    {
        notes_entry entry = {.index = i};

        if(dos64_service_call(NOTES_SERVICE, NOTES_GET, (uint64_t)(uintptr_t)&entry) >= 0)
            printf("%2u. %s (at %u s)\n", i + 1, entry.text, entry.added);
    }

    return 0;
}