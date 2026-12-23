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
 * @file visible.c
 * @brief BLUETOOTH VISIBLE (D387): the controller made visible for a while, and the pairings devices start shown to
 * the user, who answers them.
 *
 *     BLUETOOTH VISIBLE [seconds | OFF] [/C:n]
 *
 * It waits while the controller is visible, the seconds left on one line, and calls DOS64_SYS_BLUETOOTH_VISIBLE_TIME
 * as it waits, which tells the kernel a user is there to answer: a device that pairs then has its number compared, its
 * passkey shown or typed, as BLUETOOTH PAIR does. A device paired ends it; Esc ends it sooner.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

#include "visible.h"

#define KEY_ESC    0x1B
#define POLL_MS    100
#define NAME_SHOWN 40

/** The next key typed, its character, without waiting: 0 for none. */
static int key(void)
{
    int64_t k = dos64_keyboard_read();

    return k < 0 ? 0 : (int)(k & 0xFF);
}

static void print_device(const dos64_bluetooth_pairing *p)
{
    if(p->name[0])
        printf("%.*s (%02X:%02X:%02X:%02X:%02X:%02X)", NAME_SHOWN, p->name, p->address[0], p->address[1], p->address[2],
               p->address[3], p->address[4], p->address[5]);
    else
        printf("%02X:%02X:%02X:%02X:%02X:%02X", p->address[0], p->address[1], p->address[2], p->address[3],
               p->address[4], p->address[5]);
}

static const char *failure_text(uint8_t failure)
{
    switch(failure)
    {
        case DOS64_BLUETOOTH_FAILURE_CANCELLED:
            return "it was given up";
        case DOS64_BLUETOOTH_FAILURE_REFUSED:
            return "the device refused";
        case DOS64_BLUETOOTH_FAILURE_TIMEOUT:
            return "the device stopped answering";
        case DOS64_BLUETOOTH_FAILURE_AUTHENTICATION:
            return "the numbers or the passkey did not match";
        case DOS64_BLUETOOTH_FAILURE_CONNECTION:
            return "the device went away";
        case DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED:
            return "the device asks for a way of pairing DOS64 does not have";
        default:
            return "the device answered out of turn";
    }
}

static bool active(uint8_t state)
{
    return state != DOS64_BLUETOOTH_PAIRING_NONE && state != DOS64_BLUETOOTH_PAIRING_DONE &&
           state != DOS64_BLUETOOTH_PAIRING_FAILED;
}

/** The pairing's state after the user's @p answer, the controller told a user is there: false when it went away. */
static bool poll(unsigned index, dos64_bluetooth_pairing *p, unsigned answer, uint32_t passkey)
{
    p->size = sizeof(*p);
    dos64_bluetooth_visible_time(index);

    // An answer the pairing no longer takes, as it went on meanwhile, is not given.
    if(answer && dos64_bluetooth_pairing_info(index, p, answer, passkey) >= 0) return true;

    p->size = sizeof(*p);
    return dos64_bluetooth_pairing_info(index, p, DOS64_BLUETOOTH_ANSWER_NONE, 0) >= 0;
}

/** Asks whether the device shows the number: the answer, or 0 when the pairing went on without it. */
static unsigned compare(unsigned index, uint32_t value)
{
    printf("Does the device show %06lu? (Y/N) ", (unsigned long)value);
    fflush(stdout);

    for(;;)
    {
        dos64_bluetooth_pairing p;
        int                     k = toupper(key());

        if(k == 'Y' || k == 'N' || k == KEY_ESC)
        {
            printf("%s\n", k == 'Y' ? "Y" : k == 'N' ? "N" : "");
            return k == 'Y' ? DOS64_BLUETOOTH_ANSWER_YES : DOS64_BLUETOOTH_ANSWER_NO;
        }

        // The device may give up first.
        if(!poll(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) || p.state != DOS64_BLUETOOTH_PAIRING_COMPARE)
        {
            putchar('\n');
            return 0;
        }

        dos64_sleep(50);
    }
}

/** Asks for the passkey the device shows: its answer, or 0 when the pairing went on without it. */
static unsigned enter(unsigned index, uint32_t *passkey)
{
    char typed[7];
    int  length = 0;

    printf("Type the passkey the device shows, then press Enter: ");
    fflush(stdout);

    for(;;)
    {
        dos64_bluetooth_pairing p;
        int                     k = key();

        if(k == KEY_ESC)
        {
            putchar('\n');
            return DOS64_BLUETOOTH_ANSWER_NO;
        }

        if(!poll(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0) || p.state != DOS64_BLUETOOTH_PAIRING_ENTER)
        {
            putchar('\n');
            return 0;
        }

        if(k == '\r' && length)
        {
            typed[length] = '\0';
            *passkey      = (uint32_t)strtoul(typed, NULL, 10);
            putchar('\n');
            return DOS64_BLUETOOTH_ANSWER_PASSKEY;
        }

        if(k == '\b' && length)
        {
            length--;
            printf("\b \b");
        }
        else if(isdigit(k) && length < 6)
        {
            typed[length++] = (char)k;
            putchar(k);
        }
        else if(!k)
            dos64_sleep(50);

        fflush(stdout);
    }
}

/** Follows a pairing a device started until it ends: true when it was paired. */
static bool follow(unsigned index, dos64_bluetooth_pairing *p)
{
    uint8_t shown = DOS64_BLUETOOTH_PAIRING_NONE, keys = 0;

    printf("\n");
    print_device(p);
    printf(" asks to pair (Esc refuses)\n");

    for(;;)
    {
        if(p->state != shown)
        {
            if(shown == DOS64_BLUETOOTH_PAIRING_DISPLAY) putchar('\n');

            shown = p->state;

            switch(p->state)
            {
                case DOS64_BLUETOOTH_PAIRING_COMPARE:
                {
                    unsigned answer = compare(index, p->value);

                    if(!poll(index, p, answer, 0)) return false;

                    continue;
                }
                case DOS64_BLUETOOTH_PAIRING_DISPLAY:
                    printf("On the device, type %06lu, then press Enter: ", (unsigned long)p->value);
                    keys = 0;
                    break;
                case DOS64_BLUETOOTH_PAIRING_ENTER:
                {
                    uint32_t passkey = 0;
                    unsigned answer  = enter(index, &passkey);

                    if(!poll(index, p, answer, passkey)) return false;

                    continue;
                }
                case DOS64_BLUETOOTH_PAIRING_DONE:
                    printf("Paired with ");
                    print_device(p);
                    printf(" (%s%s)\n",
                           p->flags & DOS64_BLUETOOTH_PAIRED_AUTHENTICATED ? "authenticated" : "Just Works",
                           p->flags & DOS64_BLUETOOTH_PAIRED_SECURE ? ", Secure Connections" : "");
                    return true;
                case DOS64_BLUETOOTH_PAIRING_FAILED:
                    printf("Pairing failed: %s", failure_text(p->failure));

                    if(p->reason) printf(" (%02X)", p->reason);

                    printf("\n");
                    return false;
                default:
                    break;
            }

            fflush(stdout);
        }

        // The digits the device's user types, where its keyboard tells them.
        if(p->state == DOS64_BLUETOOTH_PAIRING_DISPLAY && p->keys != keys)
        {
            for(; keys < p->keys; keys++) putchar('*');
            for(; keys > p->keys; keys--) printf("\b \b");

            fflush(stdout);
        }

        unsigned answer = key() == KEY_ESC ? DOS64_BLUETOOTH_ANSWER_NO : DOS64_BLUETOOTH_ANSWER_NONE;

        if(!answer) dos64_sleep(POLL_MS);

        if(!poll(index, p, answer, 0)) return false;
    }
}

/** Whether two pairings' states are the same one, as the kernel keeps the last until the next starts. */
static bool same(const dos64_bluetooth_pairing *a, const dos64_bluetooth_pairing *b)
{
    for(int i = 0; i < 6; i++)
        if(a->address[i] != b->address[i]) return false;

    return a->state == b->state && a->flags == b->flags;
}

int bluetooth_visible(unsigned index, unsigned seconds)
{
    int64_t r = dos64_bluetooth_visible(index, seconds, seconds ? DOS64_BLUETOOTH_PAIR_INTERACTIVE : 0);

    if(r == -DOS64_E_NO_MORE_FILES)
    {
        printf("No such Bluetooth controller\n");
        return 1;
    }

    if(r < 0)
    {
        printf("The Bluetooth controller is off: BLUETOOTH ON turns it on\n");
        return 2;
    }

    if(!seconds)
    {
        printf("The computer is no longer visible\n");
        return 0;
    }

    // The last pairing stays until the next starts: one a device starts from now on is new.
    dos64_bluetooth_pairing before, p;

    poll(index, &before, DOS64_BLUETOOTH_ANSWER_NONE, 0);
    printf("The computer is visible: pair with it from the other device now.\n");

    int64_t left, last = -1;

    while((left = dos64_bluetooth_visible_time(index)) > 0)
    {
        if(left != last)
        {
            printf("\r%lu second%s left (Esc stops) ", (unsigned long)left, left == 1 ? "" : "s");
            fflush(stdout);
            last = left;
        }

        if(key() == KEY_ESC) break;

        if(!poll(index, &p, DOS64_BLUETOOTH_ANSWER_NONE, 0))
        {
            printf("\nThe Bluetooth controller went away\n");
            return 2;
        }

        if((p.flags & DOS64_BLUETOOTH_PAIRED_INCOMING) && !same(&p, &before) &&
           (active(p.state) || p.state == DOS64_BLUETOOTH_PAIRING_DONE || p.state == DOS64_BLUETOOTH_PAIRING_FAILED))
        {
            bool paired = follow(index, &p);

            before = p;
            last   = -1;

            // One device paired is what was asked: the computer stops being visible.
            if(paired) break;
        }

        dos64_sleep(POLL_MS);
    }

    dos64_bluetooth_visible(index, 0, 0);
    printf("\nThe computer is no longer visible\n");
    return 0;
}