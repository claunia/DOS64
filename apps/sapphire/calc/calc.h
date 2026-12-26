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
 * @file calc.h
 * @brief The arithmetic of Sapphire's Calculator accessory: keys in, the value window's text out, as the ViewMAX User
 *        Guide's chapter 6 describes the calculator accessory.
 */

#ifndef SAPPHIRE_CALC_H
#define SAPPHIRE_CALC_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define CALC_DIGITS 12  ///< Digits the value window shows.

    /** The calculator's keys: '0' to '9', '.', '+', '-', '*', '/', '=', '%', and these. */
    enum
    {
        CALC_SIGN   = 's',  ///< +\-: the value's sign changed.
        CALC_EC     = 'e',  ///< Clears the last entry.
        CALC_C      = 'c',  ///< Clears everything but the memory.
        CALC_MC     = 'k',  ///< Clears the memory.
        CALC_MR     = 'r',  ///< Recalls it.
        CALC_MPLUS  = 'p',  ///< Adds the value to it.
        CALC_MMINUS = 'n',  ///< Takes the value from it.
    };

    typedef struct
    {
        double value;  ///< What the value window shows.
        double total;  ///< The result so far.
        double memory;
        char   operation;               ///< The one waiting for its second number, or 0.
        bool   ready;                   ///< A second number was given for it.
        char   entry[CALC_DIGITS + 3];  ///< The number being typed, or "" when none is.
        bool   error;                   ///< Division by zero or overflow, until C.
        char   typed;                   ///< A letter typed that starts a key's name (E, M), or 0.
    } calc;

    void calc_init(calc *c);

    /** Presses key @p key. */
    void calc_key(calc *c, int key);

    /** Takes a character typed, as the guide says keys can be typed (MR as M and R; \ for +\-); false when it is none
     *  of the calculator's. */
    bool calc_typed(calc *c, char ch);

    /** The value window's text: the number, or "Error". */
    void calc_display(const calc *c, char *out, int size);

    /** Something is in the memory: the value window shows an m. */
    bool calc_memory(const calc *c);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_CALC_H