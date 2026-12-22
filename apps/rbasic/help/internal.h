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
 * @file internal.h
 * @brief What the help's files share: the help file in memory, and the format of a topic's body (D333).
 *
 * A body is lines separated by LF, each starting with its kind:
 *
 * - `P` a paragraph, wrapped to the window;
 * - `H` a heading, wrapped, in RBH_C_HEADING;
 * - `B` an item of a list: "  ■ " and the text, wrapped under its start;
 * - `Acol` TAB term TAB text: an argument or an error, "    ■ " and the term, the text from column col, wrapped there;
 * - `L` a line shown as it is, cut at the window's edge;
 * - `I` and a letter: the index's heading of that letter, a box on three rows;
 * - `E` an empty row.
 *
 * Within a line, 01h, the target topic in decimal, 02h, the shown text and 03h are a link; ESC and a byte are the byte
 * less 64, for characters below 32 shown as themselves.
 */

#ifndef RBASIC_HELP_INTERNAL_H
#define RBASIC_HELP_INTERNAL_H

#include "help/help.h"

#define RBH_TOPIC_KEYWORD 1u  ///< A keyword's topic, not a page.
#define RBH_TOPIC_NONAV   2u  ///< A topic without the bar of links at its top.

typedef struct
{
    uint32_t title;
    uint32_t body;
    uint32_t size;
    uint32_t flags;
} rbh_topic;

typedef struct
{
    uint32_t text;
    uint32_t topic;
} rbh_name;

struct rbh_file
{
    uint8_t       *data;
    const uint8_t *text;
    uint32_t       text_size;
    int            topics;
    int            names;
    rbh_topic     *topic;
    rbh_name      *name;
    int            special[3];
};

#endif