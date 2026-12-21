// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file keys.c
 * @brief The keyboard as a game sees it: each key's press and release as it happens, with its scan code, the
 * character it typed and the shift state; the lock lights changed, and the key repeat set.
 *
 * KEYS shows the keys until Esc is pressed twice in a row.
 */

#include <stdio.h>

#include <dos64.h>

#define ESCAPE 0x01  ///< Esc's scan code.

/** The shift keys held and the locks on, from a DOS64_KEY_* state. */
static void show_shifts(uint32_t shifts)
{
    static const struct
    {
        uint32_t    bit;
        const char *name;
    } names[] = {
        { DOS64_KEY_LEFT_SHIFT, "LShift"},
        {DOS64_KEY_RIGHT_SHIFT, "RShift"},
        {  DOS64_KEY_LEFT_CTRL,  "LCtrl"},
        { DOS64_KEY_RIGHT_CTRL,  "RCtrl"},
        {   DOS64_KEY_LEFT_ALT,   "LAlt"},
        {  DOS64_KEY_RIGHT_ALT,   "RAlt"},
        {  DOS64_KEY_CAPS_LOCK,   "Caps"},
        {   DOS64_KEY_NUM_LOCK,    "Num"},
        {DOS64_KEY_SCROLL_LOCK, "Scroll"},
        {     DOS64_KEY_INSERT, "Insert"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(shifts & names[i].bit) printf(" %s", names[i].name);
}

int main(void)
{
    // The lock lights: each lit in turn, then the locks put back as they were.
    int64_t locks = dos64_keyboard_state(-1) & (DOS64_KEY_CAPS_LOCK | DOS64_KEY_NUM_LOCK | DOS64_KEY_SCROLL_LOCK);

    printf("The lock lights, one after another...\n");

    for(int bit = DOS64_KEY_SCROLL_LOCK; bit <= DOS64_KEY_CAPS_LOCK; bit <<= 1)
    {
        dos64_keyboard_state(bit);
        dos64_sleep(300);
    }

    dos64_keyboard_state((int)locks);

    // The fastest repeat, 30 characters a second after a quarter of a second, until the end.
    int64_t typematic = dos64_keyboard_typematic(1, 1);

    // In key event mode, the keyboard gives every press and release, the shift keys' too, with the key's word.
    int64_t mode = dos64_keyboard_raw(DOS64_KEYBOARD_MODE_KEYS);

    printf("Press keys, and Esc twice to end.\n\n");
    printf("Time      Key    Event     Word  Char  Shift state\n");

    int escapes = 0;

    while(escapes < 2)
    {
        dos64_key_event events[16];
        int64_t         count = dos64_keyboard_keys(events, 16, DOS64_KEYBOARD_WAIT);

        for(int64_t i = 0; i < count; i++)
        {
            const dos64_key_event *e         = &events[i];
            unsigned               character = e->word & 0xFF;
            const char            *what      = e->flags & DOS64_KEY_EVENT_RELEASED ? "released"
                                               : e->flags & DOS64_KEY_EVENT_REPEAT ? "repeated"
                                                                                   : "pressed";

            // Keys sent with an E0 prefix, as the arrows and the right Ctrl, have 0x80 added to their code.
            printf("%8llu  %s%02X  %-8s  %04X  %c    ", (unsigned long long)e->time, e->key & 0x80 ? "E0 " : "   ",
                   e->key & 0x7F, what, e->word, character >= 32 && character < 127 ? (int)character : ' ');
            show_shifts(e->shifts);
            printf("\n");

            if(!(e->flags & DOS64_KEY_EVENT_RELEASED)) escapes = e->key == ESCAPE ? escapes + 1 : 0;
        }
    }

    dos64_keyboard_raw((int)mode);
    dos64_keyboard_typematic((unsigned)(typematic & 0xFF), (unsigned)(typematic >> 8 & 0xFF));

    return 0;
}