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
 * @file password.c
 * @brief DR-DOS's password hash, as DR DOS 6 keeps it in FAT12 and FAT16 directory entries (D238).
 */

#include <fs/password.h>

bool fs_drdos_password_field(const char *password, uint8_t field[FS_DRDOS_PASSWORD_LENGTH])
{
    bool something = false;
    int  i         = 0;

    for(; i < FS_DRDOS_PASSWORD_LENGTH && password[i]; i++)
    {
        uint8_t c = (uint8_t)password[i];

        if(c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
        if(c != ' ') something = true;

        field[i] = c;
    }

    for(; i < FS_DRDOS_PASSWORD_LENGTH; i++) field[i] = ' ';

    return something;
}

uint16_t fs_drdos_password_hash(const uint8_t field[FS_DRDOS_PASSWORD_LENGTH])
{
    uint8_t reversed[FS_DRDOS_PASSWORD_LENGTH];
    uint8_t sum = 0;

    for(int i = 0; i < FS_DRDOS_PASSWORD_LENGTH; i++)
    {
        reversed[FS_DRDOS_PASSWORD_LENGTH - 1 - i] = field[i];
        sum                                        = (uint8_t)(sum + field[i]);
    }

    bool blank = true;

    for(int i = 0; i < FS_DRDOS_PASSWORD_LENGTH; i++)
        if(field[i] != 0 && field[i] != ' ') blank = false;

    if(blank && sum == 0) return 0;

    uint16_t hash = 0;

    for(int w = 0; w < FS_DRDOS_PASSWORD_LENGTH / 2; w++)
    {
        uint16_t word  = (uint16_t)((reversed[2 * w] ^ sum) | (reversed[2 * w + 1] ^ sum) << 8);
        unsigned shift = 4 - (unsigned)w;

        hash ^= (uint16_t)(word << shift | word >> (16 - shift));
    }

    return hash ? hash : 1;
}