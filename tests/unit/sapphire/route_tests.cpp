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
 * @file route_tests.cpp
 * @brief The host's input routing decision: route.c's priority order (D253).
 */

#include <gtest/gtest.h>

extern "C"
{
#include "route.h"
}

/* A key, nothing special around: the top window's owner, or the desktop's program. */
TEST(Route, KeyGoesToTopWindowOwner)
{
    EXPECT_EQ(route_rule_for(0, false, false, false, false, true, false), ROUTE_BY_TOP);
}

TEST(Route, KeyWithoutTopOwnerGoesToDesktop)
{
    EXPECT_EQ(route_rule_for(0, false, false, false, false, false, false), ROUTE_BY_DESKTOP);
}

/* The mouse over a window goes to its owner; over the desktop, to the eldest program. */
TEST(Route, MouseGoesToWindowOwner)
{
    EXPECT_EQ(route_rule_for(1, false, false, false, false, false, true), ROUTE_BY_WINDOW);
}

TEST(Route, MouseOnDesktopGoesToEldest)
{
    EXPECT_EQ(route_rule_for(1, false, false, false, false, false, false), ROUTE_BY_DESKTOP);
}

/* The menu bar strip goes to the bar's program, when there is one. */
TEST(Route, MouseInBarStripGoesToBarProgram)
{
    EXPECT_EQ(route_rule_for(1, false, false, true, true, false, false), ROUTE_BY_BAR);
}

TEST(Route, MouseInBarStripWithoutBarFallsThrough)
{
    /* No bar program: the window under the pointer, else the desktop. */
    EXPECT_EQ(route_rule_for(1, false, false, true, false, false, true), ROUTE_BY_WINDOW);
    EXPECT_EQ(route_rule_for(1, false, false, true, false, false, false), ROUTE_BY_DESKTOP);
}

/* A modal dialog captures everything, keys and mouse alike. */
TEST(Route, ModalCapturesEverything)
{
    EXPECT_EQ(route_rule_for(0, true, false, false, false, true, true), ROUTE_BY_MODAL);
    EXPECT_EQ(route_rule_for(1, true, true, true, true, true, true), ROUTE_BY_MODAL);
}

/* An active drag or open menu keeps its program, but a modal dialog outranks it. */
TEST(Route, CaptureKeepsItsProgram)
{
    EXPECT_EQ(route_rule_for(0, false, true, false, false, true, false), ROUTE_BY_CAPTURE);
    EXPECT_EQ(route_rule_for(1, false, true, true, true, false, true), ROUTE_BY_CAPTURE);
    EXPECT_EQ(route_rule_for(1, true, true, false, false, false, false), ROUTE_BY_MODAL);
}

/* The bar strip is only the mouse's: a key never routes by it. */
TEST(Route, KeyIgnoresBarStrip)
{
    EXPECT_EQ(route_rule_for(0, false, false, true, true, true, false), ROUTE_BY_TOP);
}

/* The desktop's program is the eldest one not blocked waiting for another (D253). */
TEST(Route, DesktopPickTakesEldestWhenNoneWaits)
{
    const bool waiting[] = {false, false, false};
    EXPECT_EQ(route_desktop_pick(waiting, 3), 0);
}

TEST(Route, DesktopPickSkipsAProgramBlockedJoiningAnAccessory)
{
    /* MAXVIEW waits for CLOCK: events go past the blocked MAXVIEW to CLOCK. */
    const bool waiting[] = {true, false};
    EXPECT_EQ(route_desktop_pick(waiting, 2), 1);
}

TEST(Route, DesktopPickSkipsAWholeWaitingChain)
{
    const bool waiting[] = {true, true, false, false};
    EXPECT_EQ(route_desktop_pick(waiting, 4), 2);
}

TEST(Route, DesktopPickFailsWhenEveryProgramWaits)
{
    const bool waiting[] = {true, true};
    EXPECT_EQ(route_desktop_pick(waiting, 2), -1);
    EXPECT_EQ(route_desktop_pick(waiting, 0), -1);
    EXPECT_EQ(route_desktop_pick(nullptr, 2), -1);
}
