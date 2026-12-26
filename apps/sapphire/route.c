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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file route.c
 * @brief The pure decision of which program a hardware event is for (D253).
 */

#include "route.h"

route_rule route_rule_for(int kind, bool modal, bool capture, bool in_bar_strip, bool bar_exists,
                          bool top_owned, bool window_owned)
{
    if(modal) return ROUTE_BY_MODAL;
    if(capture) return ROUTE_BY_CAPTURE;

    if(kind == 0) return top_owned ? ROUTE_BY_TOP : ROUTE_BY_DESKTOP;

    if(in_bar_strip && bar_exists) return ROUTE_BY_BAR;
    if(window_owned) return ROUTE_BY_WINDOW;

    return ROUTE_BY_DESKTOP;
}

int route_desktop_pick(const bool *waiting, int count)
{
    if(!waiting || count <= 0) return -1;

    for(int i = 0; i < count; i++)
        if(!waiting[i]) return i;

    return -1;
}
