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
 * @file accessory.h
 * @brief MAXVIEW's accessories, the Calculator and the Clock: windows of their own over the desktop's, as the ViewMAX
 *        User Guide's chapter 6 describes them.
 */

#ifndef MAXVIEW_ACCESSORY_H
#define MAXVIEW_ACCESSORY_H

#include "calc.h"
#include "view.h"

enum
{
    ACC_CALCULATOR,
    ACC_CLOCK,
    ACC_COUNT
};

typedef struct
{
    ui      *u;
    view    *v;
    bool     open[ACC_COUNT];
    gfx_rect r[ACC_COUNT];
    int      front;   ///< The accessory over the windows, or -1: the others are behind them.
    bool     active;  ///< The front one has the keyboard; the windows do otherwise.
    calc     calc;
} accessories;

void acc_init(accessories *a, ui *u, view *v);

/** Shows accessory @p kind, in front and active. */
void acc_open(accessories *a, int kind);

/** Draws the accessories that show in @p r: those behind the windows where the desktop is, the front one over all. */
void acc_paint(accessories *a, gfx_rect r);

/** Handles a key or the mouse for the accessories; false when it is the windows'. */
bool acc_event(accessories *a, const event *e);

#endif  // MAXVIEW_ACCESSORY_H