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
 * @file parser.c
 * @brief Reading ANSI escape sequences for the console, as ANSI.SYS read them.
 */

#include <ansi/parser.h>

enum
{
    STATE_TEXT,
    STATE_ESCAPE,
    STATE_SEQUENCE,
};

#define ESC 0x1B

/** ANSI's colour numbers (black, red, green, yellow, blue, magenta, cyan, white) as the PC's. */
static const uint8_t pc_colour[8] = {0, 4, 2, 6, 1, 5, 3, 7};

void ansi_init(ansi_parser *parser)
{
    *parser            = (ansi_parser){0};
    parser->attribute  = 0x07;
    parser->foreground = 0x07;
}

bool ansi_idle(const ansi_parser *parser) { return parser->state == STATE_TEXT && !parser->has_pending; }

static void set(ansi_action *action, ansi_kind kind, int32_t a, int32_t b)
{
    action->kind = kind;
    action->a    = a;
    action->b    = b;
}

/** Parameter @p index as given, 0 when it was left out. */
static uint32_t given(const ansi_parser *parser, uint32_t index)
{ return index < parser->count ? parser->parameters[index] : 0; }

/** Parameter @p index, or 1 when it was left out or 0, as counts and positions take it. */
static uint32_t at_least_one(const ansi_parser *parser, uint32_t index)
{
    uint32_t value = given(parser, index);

    return value ? value : 1;
}

/** The attribute the colours, reverse and conceal make. */
static uint8_t compose(const ansi_parser *parser)
{
    uint8_t foreground = parser->foreground, background = parser->background;

    if(parser->reverse)
    {
        uint8_t colour = foreground & 7;

        foreground = (uint8_t)((foreground & 8) | (background & 7));
        background = (uint8_t)((background & 8) | colour);
    }

    if(parser->conceal) foreground = background & 7;

    return (uint8_t)(background << 4 | foreground);
}

/** Select Graphic Rendition: the colours and attributes of the parameters, from @p attribute, the one in use. */
static uint8_t graphic_rendition(ansi_parser *parser, uint8_t attribute)
{
    // Someone else changed the attribute since: start from it, without reverse or conceal.
    if(attribute != parser->attribute)
    {
        parser->foreground = attribute & 0x0F;
        parser->background = attribute >> 4;
        parser->reverse    = false;
        parser->conceal    = false;
    }

    uint32_t count = parser->count ? parser->count : 1;

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t code = given(parser, i);

        if(code == 0)
        {
            parser->foreground = 0x07;
            parser->background = 0;
            parser->reverse    = false;
            parser->conceal    = false;
        }
        else if(code == 1)
            parser->foreground |= 8;
        else if(code == 2 || code == 22)
            parser->foreground &= 7;
        else if(code == 5 || code == 6)
            parser->background |= 8;
        else if(code == 25)
            parser->background &= 7;
        else if(code == 7)
            parser->reverse = true;
        else if(code == 27)
            parser->reverse = false;
        else if(code == 8)
            parser->conceal = true;
        else if(code == 28)
            parser->conceal = false;
        else if(code >= 30 && code <= 37)
            parser->foreground = (uint8_t)((parser->foreground & 8) | pc_colour[code - 30]);
        else if(code == 39)
            parser->foreground = (uint8_t)((parser->foreground & 8) | 7);
        else if(code >= 40 && code <= 47)
            parser->background = (uint8_t)((parser->background & 8) | pc_colour[code - 40]);
        else if(code == 49)
            parser->background &= 8;
        else if(code >= 90 && code <= 97)
            parser->foreground = (uint8_t)(8 | pc_colour[code - 90]);
        else if(code >= 100 && code <= 107)
            parser->background = (uint8_t)(8 | pc_colour[code - 100]);
        else if(code == 38 || code == 48)
        {
            // 38;5;n and 48;5;n take the 16 colours of the 256; 38;2;r;g;b and 48;2;r;g;b are passed over.
            uint32_t kind = given(parser, i + 1);

            if(kind == 5)
            {
                uint32_t colour = given(parser, i + 2);

                if(colour < 16)
                {
                    uint8_t pc = (uint8_t)((colour & 8) | pc_colour[colour & 7]);

                    if(code == 38)
                        parser->foreground = pc;
                    else
                        parser->background = pc;
                }

                i += 2;
            }
            else if(kind == 2)
                i += 4;
            else
                i += 1;
        }
    }

    parser->attribute = compose(parser);

    return parser->attribute;
}

/** Carries out the sequence its final byte @p final ends. */
static void dispatch(ansi_parser *parser, uint8_t final, uint8_t attribute, ansi_action *action)
{
    set(action, ANSI_NONE, 0, 0);

    if(parser->private_mark)
    {
        // ESC[=n h and l, and ESC[?n h and l: modes, 7 among them line wrapping.
        if(parser->private_mark == '=' || parser->private_mark == '?')
        {
            if(final == 'h') set(action, ANSI_SET_MODE, (int32_t)given(parser, 0), 0);
            if(final == 'l') set(action, ANSI_RESET_MODE, (int32_t)given(parser, 0), 0);
        }

        return;
    }

    int32_t n = (int32_t)at_least_one(parser, 0);

    switch(final)
    {
        case 'H':
        case 'f':
            set(action, ANSI_CURSOR_TO, (int32_t)at_least_one(parser, 1) - 1, n - 1);
            break;
        case 'A':
            set(action, ANSI_CURSOR_BY, 0, -n);
            break;
        case 'B':
            set(action, ANSI_CURSOR_BY, 0, n);
            break;
        case 'C':
            set(action, ANSI_CURSOR_BY, n, 0);
            break;
        case 'D':
            set(action, ANSI_CURSOR_BY, -n, 0);
            break;
        case 's':
            set(action, ANSI_SAVE_CURSOR, 0, 0);
            break;
        case 'u':
            set(action, ANSI_RESTORE_CURSOR, 0, 0);
            break;
        case 'J':
            if(given(parser, 0) <= 2) set(action, ANSI_ERASE_DISPLAY, (int32_t)given(parser, 0), 0);
            break;
        case 'K':
            if(given(parser, 0) <= 2) set(action, ANSI_ERASE_LINE, (int32_t)given(parser, 0), 0);
            break;
        case 'm':
            set(action, ANSI_ATTRIBUTE, graphic_rendition(parser, attribute), 0);
            break;
        case 'n':
            if(given(parser, 0) == 6) set(action, ANSI_REPORT_CURSOR, 0, 0);
            break;
        default:
            break;  // 'p', key reassignment, and the rest: read and dropped.
    }
}

bool ansi_feed(ansi_parser *parser, uint8_t byte, uint8_t attribute, ansi_action *action)
{
    set(action, ANSI_NONE, 0, 0);

    switch(parser->state)
    {
        case STATE_TEXT:
            if(byte == ESC)
                parser->state = STATE_ESCAPE;
            else
                set(action, ANSI_SHOW, byte, 0);

            return false;

        case STATE_ESCAPE:
            if(byte == '[')
            {
                parser->state        = STATE_SEQUENCE;
                parser->private_mark = 0;
                parser->count        = 0;
                parser->digits       = false;
                parser->in_string    = false;

                for(uint32_t i = 0; i < ANSI_MAX_PARAMETERS; i++) parser->parameters[i] = 0;

                return false;
            }

            // A lone ESC shows, and so does what follows it, unless that starts another sequence.
            set(action, ANSI_SHOW, ESC, 0);

            if(byte == ESC) return false;

            parser->state       = STATE_TEXT;
            parser->pending     = byte;
            parser->has_pending = true;

            return true;

        default:
            break;
    }

    // In a sequence.
    if(parser->in_string)
    {
        if(byte == '"') parser->in_string = false;

        return false;
    }

    if(byte >= '0' && byte <= '9')
    {
        if(parser->count == 0) parser->count = 1;

        uint32_t value = parser->parameters[parser->count - 1] * 10u + (uint32_t)(byte - '0');

        parser->parameters[parser->count - 1] = (uint16_t)(value > 0xFFFF ? 0xFFFF : value);
        parser->digits                        = true;
    }
    else if(byte == ';')
    {
        if(parser->count == 0) parser->count = 1;

        if(parser->count < ANSI_MAX_PARAMETERS) parser->count++;

        parser->digits = false;
    }
    else if(byte == '"')
        parser->in_string = true;
    else if(byte >= 0x3C && byte <= 0x3F)
    {
        if(parser->count == 0 && !parser->digits) parser->private_mark = byte;
    }
    else if(byte >= 0x20 && byte <= 0x2F)
    {
        // Intermediate bytes: nothing that ANSI.SYS took has them.
    }
    else if(byte >= 0x40 && byte <= 0x7E)
    {
        parser->state = STATE_TEXT;
        dispatch(parser, byte, attribute, action);
    }
    else if(byte == ESC)
        parser->state = STATE_ESCAPE;  // The sequence breaks off for another.
    else if(byte < 0x20)
        set(action, ANSI_SHOW, byte, 0);  // Control characters still act in the middle of a sequence.
    else
        parser->state = STATE_TEXT;  // Not a sequence after all: it is dropped.

    return false;
}

void ansi_pending(ansi_parser *parser, ansi_action *action)
{
    if(parser->has_pending)
    {
        parser->has_pending = false;

        // The byte after a lone ESC may itself start a sequence.
        if(parser->pending == ESC)
        {
            parser->state = STATE_ESCAPE;
            set(action, ANSI_NONE, 0, 0);
        }
        else
            set(action, ANSI_SHOW, parser->pending, 0);
    }
    else
        set(action, ANSI_NONE, 0, 0);
}