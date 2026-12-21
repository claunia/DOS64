// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tsrclock.c
 * @brief A TSR, a terminate-and-stay-resident program: it stays in memory after it ends, and shows the time in the top
 * right corner of the text screen from a timer hook, whatever program runs. It offers a multiplex service, which a
 * second run calls to unload it.
 *
 * TSRCLOCK loads it; TSRCLOCK again unloads it.
 */

#include <stdio.h>

#include <dos64.h>

#define SERVICE "TSRCLOCK"  ///< The service's name, which a second run looks for.
#define UNLOAD  1           ///< The service's function that unloads the resident copy.
#define COLOUR  0x70        ///< Black on grey.

static int last_second = -1;

/**
 * Runs at each timer tick, 18.2 times a second, in this program, whichever program the user runs. It may make system
 * calls, but is kept short: it draws only when the second changed, and only on a text screen.
 */
static uint64_t tick(void *context, uint64_t ticks)
{
    (void)context;
    (void)ticks;

    dos64_time       now;
    dos64_video_mode mode;

    dos64_get_time(&now);

    if(now.second == last_second || dos64_video_get_mode(&mode) < 0 || mode.graphics) return 0;

    last_second = now.second;

    // "HH:MM:SS" as cells of character and colour, written without moving the cursor.
    char     text[8] = {(char)('0' + now.hour / 10),   (char)('0' + now.hour % 10),   ':',
                        (char)('0' + now.minute / 10), (char)('0' + now.minute % 10), ':',
                        (char)('0' + now.second / 10), (char)('0' + now.second % 10)};
    uint16_t cells[10];

    cells[0] = cells[9] = COLOUR << 8 | ' ';

    for(int i = 0; i < 8; i++) cells[i + 1] = (uint16_t)(COLOUR << 8 | (uint8_t)text[i]);

    dos64_video_write_cells(0, mode.columns - 10, cells, 10);

    return 0;
}

/** The service another program calls: UNLOAD takes the hook away and frees the resident program. */
static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    if(function != UNLOAD) return -DOS64_E_INVALID_FUNCTION;

    // The corner cleared, so that no stopped clock stays on the screen.
    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) >= 0 && !mode.graphics)
    {
        uint16_t blank[10];

        for(int i = 0; i < 10; i++) blank[i] = 0x07 << 8 | ' ';

        dos64_video_write_cells(0, mode.columns - 10, blank, 10);
    }

    return dos64_release_resident();
}

int main(void)
{
    // A copy already resident answers its service: it is asked to unload, as TSRs' uninstallers did.
    int64_t r = dos64_service_call(SERVICE, UNLOAD, 0);

    if(r != -DOS64_E_FILE_NOT_FOUND)
    {
        printf(r >= 0 ? "TSRCLOCK unloaded\n" : "TSRCLOCK could not be unloaded\n");
        return r >= 0 ? 0 : 1;
    }

    if(dos64_hook(DOS64_HOOK_TIMER, tick, NULL) < 0 || dos64_service_add(SERVICE, service, NULL) < 0)
    {
        printf("TSRCLOCK could not be loaded\n");
        return 1;
    }

    printf("TSRCLOCK loaded: the time is in the top right corner. Run TSRCLOCK again to unload it.\n");

    // Ends, keeping the whole program in memory, with its hook and its service.
    dos64_keep_resident(0, 0);
}