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
 * @file boxes.c
 * @brief Code page 437's line drawing characters, as the lines that meet in them.
 */

#include <shell/boxes.h>

/** Up, down, left and right of 0xB3 to 0xDA. */
static const unsigned char table[40][4] = {
    {1, 1, 0, 0},
    {1, 1, 1, 0},
    {1, 1, 2, 0},
    {2, 2, 1, 0},
    {0, 2, 1, 0},
    {0, 1, 2, 0},
    {2, 2, 2, 0},
    {2, 2, 0, 0},
    {0, 2, 2, 0},
    {2, 0, 2, 0},
    {2, 0, 1, 0},
    {1, 0, 2, 0},
    {0, 1, 1, 0},
    {1, 0, 0, 1},
    {1, 0, 1, 1},
    {0, 1, 1, 1},
    {1, 1, 0, 1},
    {0, 0, 1, 1},
    {1, 1, 1, 1},
    {1, 1, 0, 2},
    {2, 2, 0, 1},
    {2, 0, 0, 2},
    {0, 2, 0, 2},
    {2, 0, 2, 2},
    {0, 2, 2, 2},
    {2, 2, 0, 2},
    {0, 0, 2, 2},
    {2, 2, 2, 2},
    {1, 0, 2, 2},
    {2, 0, 1, 1},
    {0, 1, 2, 2},
    {0, 2, 1, 1},
    {2, 0, 0, 1},
    {1, 0, 0, 2},
    {0, 1, 0, 2},
    {0, 2, 0, 1},
    {2, 2, 1, 1},
    {1, 1, 2, 2},
    {1, 0, 1, 0},
    {0, 1, 0, 1},
};

#define FIRST 0xB3

bool shell_box_arms(unsigned char character, shell_arms *arms)
{
    if(character < FIRST || character >= FIRST + 40) return false;

    const unsigned char *a = table[character - FIRST];

    *arms = (shell_arms){a[0], a[1], a[2], a[3]};
    return true;
}

static unsigned char find(shell_arms arms)
{
    for(int i = 0; i < 40; i++)
        if(table[i][0] == arms.up && table[i][1] == arms.down && table[i][2] == arms.left && table[i][3] == arms.right)
            return (unsigned char)(FIRST + i);

    return 0;
}

static unsigned char heavier(unsigned char a, unsigned char b) { return a > b ? a : b; }

unsigned char shell_box_character(shell_arms arms)
{
    if(!arms.up && !arms.down && !arms.left && !arms.right) return 0;

    unsigned char found = find(arms);

    if(found) return found;

    // Code page 437 has the same weight on both sides of a line: the heavier one goes to both.
    unsigned char vertical = heavier(arms.up, arms.down), horizontal = heavier(arms.left, arms.right);

    shell_arms even = {arms.up ? vertical : 0, arms.down ? vertical : 0, arms.left ? horizontal : 0,
                       arms.right ? horizontal : 0};

    if((found = find(even))) return found;

    // Lines alone, with nothing meeting them, have no half arms.
    if(!even.left && !even.right) return vertical == 2 ? 0xBA : 0xB3;
    if(!even.up && !even.down) return horizontal == 2 ? 0xCD : 0xC4;

    even.up = even.down = (unsigned char)(even.up || even.down ? vertical : 0);

    if((found = find(even))) return found;

    return horizontal == 2 ? 0xCD : 0xC4;
}

unsigned char shell_box_join(unsigned char existing, shell_arms wanted)
{
    shell_arms there;

    if(!shell_box_arms(existing, &there)) return shell_box_character(wanted);

    shell_arms both = {heavier(there.up, wanted.up), heavier(there.down, wanted.down), heavier(there.left, wanted.left),
                       heavier(there.right, wanted.right)};

    // A line drawn over keeps its own weight where it runs.
    if(wanted.up) both.up = wanted.up;
    if(wanted.down) both.down = wanted.down;
    if(wanted.left) both.left = wanted.left;
    if(wanted.right) both.right = wanted.right;

    return shell_box_character(both);
}

unsigned char shell_box_nearest(unsigned char character, bool (*has)(unsigned char character, void *context),
                                void         *context)
{
    if(has(character, context)) return character;

    shell_arms arms;

    if(!shell_box_arms(character, &arms)) return 0;

    for(unsigned char weight = 2; weight >= 1; weight--)
    {
        shell_arms    even  = {arms.up ? weight : 0, arms.down ? weight : 0, arms.left ? weight : 0,
                               arms.right ? weight : 0};
        unsigned char found = shell_box_character(even);

        if(found && has(found, context)) return found;
    }

    return 0;
}