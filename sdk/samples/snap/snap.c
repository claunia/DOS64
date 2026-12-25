// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file snap.c
 * @brief A TSR that saves the text screen to a file at a hot key, Shift+F12, whatever program runs: SNAP0001.TXT,
 * SNAP0002.TXT and so on, in the directory it was loaded from, each row a line without its trailing blanks.
 *
 * SNAP loads it; SNAP again unloads it, through its multiplex service.
 *
 * A keyboard hook sees each key before programs do, and swallows the hot key; it only notes that the screen is to be
 * saved, and a timer hook saves it at its next tick, so that the keyboard is never kept waiting for a disk.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define SERVICE "SNAP"  ///< The service's name, which a second run looks for.
#define UNLOAD  1       ///< The service's function that unloads the resident copy.
#define HOT_KEY 0x8800  ///< Shift+F12, as the keyboard gives it: scan code 88h, no character.
#define TONE_HZ 400     ///< The beep that says a screen was saved, or a lower one that it was not.

static volatile int requested;  ///< The hot key was pressed: the timer hook saves the screen.
static char         directory[DOS64_DIRECTORY_MAX];
static unsigned     number;  ///< The last file's number.

/** The keyboard hook: each key word, scan code high and character low; returning 1 swallows the key. */
static uint64_t keyboard(void *context, uint64_t word)
{
    (void)context;

    if((uint16_t)word != HOT_KEY) return 0;

    requested = 1;

    return 1;
}

/** Writes the screen's rows as lines of text to the next free SNAPnnnn.TXT. */
static int save(void)
{
    dos64_video_mode mode;

    // A graphics screen has no characters to save.
    if(dos64_video_get_mode(&mode) < 0 || mode.graphics) return -1;

    char    path[DOS64_DIRECTORY_MAX + 16];
    int64_t file = -1;

    // The next number whose file does not exist yet, so that no snapshot is written over.
    while(file < 0 && number < 9999)
    {
        snprintf(path, sizeof(path), "%s\\SNAP%04u.TXT", directory, ++number);

        if(dos64_get_attributes(path) >= 0) continue;

        file = dos64_create(path, 0);

        if(file < 0) return -1;
    }

    if(file < 0) return -1;

    for(unsigned row = 0; row < mode.rows; row++)
    {
        uint16_t cells[256];
        char     text[258];
        unsigned columns = mode.columns < 256 ? mode.columns : 256;

        // Each cell is a character, low, and its colours, high: the characters alone are kept.
        dos64_video_read_cells(row, 0, cells, columns);

        unsigned length = 0;

        for(unsigned column = 0; column < columns; column++)
        {
            text[column] = (char)(cells[column] & 0xFF);

            if(text[column] == 0) text[column] = ' ';

            if(text[column] != ' ') length = column + 1;
        }

        text[length++] = '\r';
        text[length++] = '\n';
        dos64_write(file, text, length);
    }

    dos64_close(file);

    return 0;
}

/** The timer hook, 18.2 times a second: it saves the screen once the hot key asked for it. */
static uint64_t tick(void *context, uint64_t ticks)
{
    (void)context;
    (void)ticks;

    if(!requested) return 0;

    requested = 0;
    dos64_beep(save() == 0 ? TONE_HZ : TONE_HZ / 2, 100);

    return 0;
}

/** The service another program calls: UNLOAD takes the hooks away and frees the resident program. */
static int64_t service(void *context, uint64_t function, uint64_t argument)
{
    (void)context;
    (void)argument;

    return function == UNLOAD ? dos64_release_resident() : -DOS64_E_INVALID_FUNCTION;
}

int main(void)
{
    // A copy already resident answers its service: it is asked to unload.
    int64_t r = dos64_service_call(SERVICE, UNLOAD, 0);

    if(r != -DOS64_E_FILE_NOT_FOUND)
    {
        printf(r >= 0 ? "SNAP unloaded\n" : "SNAP could not be unloaded\n");
        return r >= 0 ? 0 : 1;
    }

    // The files go where SNAP was loaded from, wherever the user is when the key is pressed.
    if(dos64_getcwd(0, directory, sizeof(directory)) < 0) return 1;

    // A directory at a drive's root ends with its backslash, which the file's name brings again.
    size_t length = strlen(directory);

    if(length && directory[length - 1] == '\\') directory[length - 1] = 0;

    if(dos64_hook(DOS64_HOOK_KEYBOARD, keyboard, NULL) < 0 || dos64_hook(DOS64_HOOK_TIMER, tick, NULL) < 0 ||
       dos64_service_add(SERVICE, service, NULL) < 0)
    {
        printf("SNAP could not be loaded\n");
        return 1;
    }

    printf("SNAP loaded: Shift+F12 saves the screen to SNAPnnnn.TXT in %s\\. Run SNAP again to unload it.\n",
           directory);

    dos64_keep_resident(0, 0);
}