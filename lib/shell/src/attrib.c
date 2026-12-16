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
 * @file attrib.c
 * @brief ATTRIB's attribute changes and its listing, shared by COMMAND.COM's ATTRIB and the external ATTRIB.EXE.
 */

#include <ctype.h>

#include <shell/attrib.h>

bool shell_attribute_is_change(const char *text) { return (text[0] == '+' || text[0] == '-') && text[1]; }

bool shell_attribute_change_parse(const char *text, shell_attribute_change *change)
{
    if(!shell_attribute_is_change(text)) return false;

    bool plus = *text == '+';

    for(const char *p = text + 1; *p; p++)
    {
        uint8_t bit;

        switch(toupper((unsigned char)*p))
        {
            case 'R':
                bit = SHELL_ATTR_READ_ONLY;
                break;
            case 'H':
                bit = SHELL_ATTR_HIDDEN;
                break;
            case 'S':
                bit = SHELL_ATTR_SYSTEM;
                break;
            case 'A':
                bit = SHELL_ATTR_ARCHIVE;
                break;
            case 'D':
                change->directories = true;
                continue;
            case '_':
                continue;
            case '+':
            case '-':
                plus = *p == '+';
                continue;
            default:
                return false;
        }

        if(plus)
        {
            change->set |= bit;
            change->clear &= (uint8_t)~bit;
        }
        else
        {
            change->clear |= bit;
            change->set &= (uint8_t)~bit;
        }
    }

    return true;
}

uint8_t shell_attribute_apply(const shell_attribute_change *change, uint8_t attributes)
{ return (uint8_t)((attributes | change->set) & ~change->clear); }

void shell_attribute_columns(uint8_t attributes, char out[12])
{
    out[0] = attributes & SHELL_ATTR_ARCHIVE ? 'A' : ' ';
    out[1] = ' ';
    out[2] = ' ';
    out[3] = attributes & SHELL_ATTR_SYSTEM ? 'S' : ' ';
    out[4] = attributes & SHELL_ATTR_HIDDEN ? 'H' : ' ';
    out[5] = attributes & SHELL_ATTR_READ_ONLY ? 'R' : ' ';

    for(int i = 6; i < 11; i++) out[i] = ' ';

    out[11] = '\0';
}