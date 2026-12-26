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
 * @file route.h
 * @brief The pure decision of which program a hardware event is for, so the host unit tests can check the
 *        priority order (D253).
 */

#ifndef SAPPHIRE_HOST_ROUTE_H
#define SAPPHIRE_HOST_ROUTE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The rule that decides an event's target program (D253), in priority order. */
    typedef enum
    {
        ROUTE_BY_MODAL,    ///< A modal dialog captures every event.
        ROUTE_BY_CAPTURE,  ///< An active drag or open menu keeps its program.
        ROUTE_BY_TOP,      ///< A key: the top window's owner.
        ROUTE_BY_BAR,      ///< The mouse in the menu bar strip: the bar's program.
        ROUTE_BY_WINDOW,   ///< The mouse over a window: its owner.
        ROUTE_BY_DESKTOP   ///< The eldest program: the desktop's.
    } route_rule;

    /** The rule that decides an event's target, given what is true around it (D253). Pure, so the host unit
     *  tests can check the priority order. @p kind is 0 for a key, 1 for the mouse; @p in_bar_strip and
     *  @p bar_exists describe the menu bar strip under the pointer; @p top_owned and @p window_owned say
     *  whether the top window and the window under the pointer have an owner. */
    route_rule route_rule_for(int kind, bool modal, bool capture, bool in_bar_strip, bool bar_exists,
                              bool top_owned, bool window_owned);

    /** Picks the desktop's program from the registry's waiting flags, the eldest first: the eldest program
     *  not blocked waiting for another, which cannot process events (D253). Returns its index, -1 when
     *  every program waits. Pure, so the host unit tests can check it. */
    int route_desktop_pick(const bool *waiting, int count);

#ifdef __cplusplus
}
#endif

#endif  /* SAPPHIRE_HOST_ROUTE_H */
