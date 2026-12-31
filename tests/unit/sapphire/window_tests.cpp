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
 * @file window_tests.cpp
 * @brief Unit tests for Sapphire's event queue: key events, mouse presses, releases, moves and double clicks.
 */

#include <vector>

#include <gtest/gtest.h>

#include "sap_window.h"

namespace
{

TEST(SapphireEventQueue, KeyEvents)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_key(q, 0x41, SAP_MOD_SHIFT, 10, 20);
    EXPECT_FALSE(sap_event_queue_empty(q));

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_KEY);
    EXPECT_EQ(e.key, 0x41);
    EXPECT_EQ(e.modifiers, SAP_MOD_SHIFT);
    EXPECT_EQ(e.x, 10);
    EXPECT_EQ(e.y, 20);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, MousePressAndRelease)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.x, 100);
    EXPECT_EQ(e.y, 50);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.buttons, 0);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, DoubleClick)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press soon after, near the first: a double click. */
    sap_event_queue_press(q, 102, 52, SAP_MOUSE_LEFT, 0, 1200);

    sap_event e;
    sap_event_queue_next(q, &e);  /* First press. */
    EXPECT_EQ(e.key, 0);

    sap_event_queue_next(q, &e);  /* Release. */
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);

    sap_event_queue_next(q, &e);  /* Second press: double click. */
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.key, 0x8000);  /* Double-click marker. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, NoDoubleClickWhenFarOrSlow)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press too far away: not a double click. */
    sap_event_queue_press(q, 200, 50, SAP_MOUSE_LEFT, 0, 1200);

    sap_event e;
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_free(q);

    /* Too slow. */
    q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 2000);  /* 1000ms later, over the 400ms threshold. */

    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, DoubleClickThresholdConfigurable)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_double_click(q, 100);  /* 100ms threshold. */

    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1150);  /* 150ms later, over the 100ms threshold. */

    sap_event e;
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 0);  /* Not a double click: too slow for the 100ms threshold. */

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, MouseMove)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event_queue_move(q, 10, 10, 0, 0);
    sap_event_queue_move(q, 20, 20, SAP_MOUSE_LEFT, 0);

    /* Same position: no event. */
    sap_event_queue_move(q, 20, 20, SAP_MOUSE_LEFT, 0);

    sap_event e;
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.x, 10);
    EXPECT_EQ(e.y, 10);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.x, 20);
    EXPECT_EQ(e.y, 20);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);

    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, QueueFullDropsEvents)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* Fill the queue (16 events). */
    for(int i = 0; i < 20; i++) sap_event_queue_key(q, (uint16_t)(0x41 + i), 0, 0, 0);

    /* Only 16 fit. */
    int count = 0;
    sap_event e;

    while(!sap_event_queue_empty(q))
    {
        sap_event_queue_next(q, &e);
        count++;
    }

    EXPECT_EQ(count, 16);

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, EventsGivenOutLeaveRoom)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* A program that always has an event waiting never empties its queue: each it takes makes room for one. */
    sap_event e;

    sap_event_queue_key(q, 0, 0, 0, 0);

    for(int i = 1; i < 100; i++)
    {
        sap_event_queue_key(q, (uint16_t)i, 0, 0, 0);
        sap_event_queue_next(q, &e);
        EXPECT_EQ(e.key, i - 1);
    }

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.key, 99);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, ThirdPressStartsAnotherPair)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    /* First press and release. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Second press: double click. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1200);
    sap_event_queue_release(q, 100, 50, 0, 0);

    /* Third press: starts a new pair, not a triple click. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1400);

    sap_event e;
    sap_event_queue_next(q, &e);  /* First press. */
    EXPECT_EQ(e.key, 0);
    sap_event_queue_next(q, &e);  /* Release. */
    sap_event_queue_next(q, &e);  /* Second press: double click. */
    EXPECT_EQ(e.key, 0x8000);
    sap_event_queue_next(q, &e);  /* Release. */
    sap_event_queue_next(q, &e);  /* Third press: new pair. */
    EXPECT_EQ(e.key, 0);

    sap_event_queue_free(q);
}

/* ----- Window management (D402). */

/** Destroys every window, so that each test starts with a clean z-order. */
struct WindowCleanup
{
    ~WindowCleanup()
    {
        while(sap_window *w = sap_window_first()) sap_window_destroy(w);
        sap_window_set_desktop({0, 0, 0, 0});
    }
};

TEST(SapphireWindow, CreateDestroy)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({10, 20, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_rect r = sap_window_rect(w);
    EXPECT_EQ(r.x, 10);
    EXPECT_EQ(r.y, 20);
    EXPECT_EQ(r.w, 200);
    EXPECT_EQ(r.h, 100);

    /* New windows are not visible and go on top. */
    EXPECT_FALSE(sap_window_is_visible(w));
    EXPECT_EQ(sap_window_first(), w);

    sap_window_destroy(w);
    EXPECT_EQ(sap_window_first(), nullptr);
}

TEST(SapphireWindow, MoveAndSize)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 100, 80}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_move(w, 50, 60);
    sap_rect r = sap_window_rect(w);
    EXPECT_EQ(r.x, 50);
    EXPECT_EQ(r.y, 60);
    EXPECT_EQ(r.w, 100);
    EXPECT_EQ(r.h, 80);

    sap_window_size(w, 300, 200);
    r = sap_window_rect(w);
    EXPECT_EQ(r.x, 50);
    EXPECT_EQ(r.y, 60);
    EXPECT_EQ(r.w, 300);
    EXPECT_EQ(r.h, 200);
}

TEST(SapphireWindow, TopAndZOrder)
{
    WindowCleanup cleanup;

    sap_window *w1 = sap_window_create({0, 0, 100, 100}, "One");
    sap_window *w2 = sap_window_create({10, 10, 100, 100}, "Two");
    sap_window *w3 = sap_window_create({20, 20, 100, 100}, "Three");

    ASSERT_NE(w1, nullptr);
    ASSERT_NE(w2, nullptr);
    ASSERT_NE(w3, nullptr);

    /* New windows go on top: w3, w2, w1. */
    EXPECT_EQ(sap_window_first(), w3);
    EXPECT_EQ(sap_window_next(w3), w2);
    EXPECT_EQ(sap_window_next(w2), w1);
    EXPECT_EQ(sap_window_next(w1), nullptr);

    /* Topping w1 puts it first. */
    sap_window_top(w1);
    EXPECT_EQ(sap_window_first(), w1);
    EXPECT_EQ(sap_window_next(w1), w3);
    EXPECT_EQ(sap_window_next(w3), w2);

    /* Topping the already-top window changes nothing. */
    sap_window_top(w1);
    EXPECT_EQ(sap_window_first(), w1);
}

TEST(SapphireWindow, BottomAndZOrder)
{
    WindowCleanup cleanup;

    sap_window *w1 = sap_window_create({0, 0, 100, 100}, "One");
    sap_window *w2 = sap_window_create({10, 10, 100, 100}, "Two");
    sap_window *w3 = sap_window_create({20, 20, 100, 100}, "Three");

    /* New windows go on top: w3, w2, w1. Lowering w3 puts it under all: w2, w1, w3. */
    sap_window_bottom(w3);
    EXPECT_EQ(sap_window_first(), w2);
    EXPECT_EQ(sap_window_next(w2), w1);
    EXPECT_EQ(sap_window_next(w1), w3);
    EXPECT_EQ(sap_window_next(w3), nullptr);

    /* Lowering the window already at the bottom changes nothing. */
    sap_window_bottom(w3);
    EXPECT_EQ(sap_window_first(), w2);
    EXPECT_EQ(sap_window_next(w1), w3);

    /* Lowering the top one: w1, w3, w2. */
    sap_window_bottom(w2);
    EXPECT_EQ(sap_window_first(), w1);
    EXPECT_EQ(sap_window_next(w1), w3);
    EXPECT_EQ(sap_window_next(w3), w2);
    EXPECT_EQ(sap_window_next(w2), nullptr);

    /* The only window stays. */
    sap_window_destroy(w2);
    sap_window_destroy(w3);
    sap_window_bottom(w1);
    EXPECT_EQ(sap_window_first(), w1);
    EXPECT_EQ(sap_window_next(w1), nullptr);
}

TEST(SapphireWindow, PlainWindowHasNoFrame)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({10, 20, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    EXPECT_FALSE(sap_window_is_plain(w));

    sap_window_set_plain(w, true);
    EXPECT_TRUE(sap_window_is_plain(w));

    /* Its content is the whole rectangle, with no title bar or borders taken off. */
    sap_rect c = sap_window_content(w);
    EXPECT_EQ(c.x, 0);
    EXPECT_EQ(c.y, 0);
    EXPECT_EQ(c.w, 200);
    EXPECT_EQ(c.h, 100);

    /* Every point inside is content, nothing is a title or a box. */
    EXPECT_EQ(sap_window_part_at(w, 10, 20), SAP_PART_CONTENT);
    EXPECT_EQ(sap_window_part_at(w, 15, 25), SAP_PART_CONTENT);
    EXPECT_EQ(sap_window_part_at(w, 209, 119), SAP_PART_CONTENT);
    EXPECT_EQ(sap_window_part_at(w, 5, 5), SAP_PART_NONE);
    EXPECT_EQ(sap_window_part_at(w, 300, 300), SAP_PART_NONE);

    sap_window_set_plain(w, false);
    EXPECT_FALSE(sap_window_is_plain(w));
}

/* The information strip ends where the content starts: the content's first rows are content. */
TEST(SapphireWindow, TheContentsFirstRowsAreContentUnderTheInformationLine)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({10, 20, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_info(w, "3 files");

    sap_rect c = sap_window_content(w);

    EXPECT_EQ(sap_window_part_at(w, 10 + c.x + 5, 20 + c.y), SAP_PART_CONTENT);
    EXPECT_EQ(sap_window_part_at(w, 10 + c.x + 5, 20 + c.y + 2), SAP_PART_CONTENT);
    EXPECT_EQ(sap_window_part_at(w, 10 + c.x + 5, 20 + c.y - 1), SAP_PART_INFO);
}

TEST(SapphireWindow, ShowHide)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 100, 100}, "Test");
    ASSERT_NE(w, nullptr);

    EXPECT_FALSE(sap_window_is_visible(w));

    sap_window_show(w, true);
    EXPECT_TRUE(sap_window_is_visible(w));

    sap_window_show(w, false);
    EXPECT_FALSE(sap_window_is_visible(w));
}

TEST(SapphireWindow, AtTopmost)
{
    WindowCleanup cleanup;

    sap_window *w1 = sap_window_create({0, 0, 200, 200}, "Bottom");
    sap_window *w2 = sap_window_create({50, 50, 200, 200}, "Top");

    ASSERT_NE(w1, nullptr);
    ASSERT_NE(w2, nullptr);

    sap_window_show(w1, true);
    sap_window_show(w2, true);

    /* w2 is on top and covers (50,50) to (250,250). */
    EXPECT_EQ(sap_window_at(100, 100), w2);

    /* (10,10) is only in w1. */
    EXPECT_EQ(sap_window_at(10, 10), w1);

    /* Outside both. */
    EXPECT_EQ(sap_window_at(500, 500), nullptr);

    /* An invisible window is not hit. */
    sap_window_show(w2, false);
    EXPECT_EQ(sap_window_at(100, 100), w1);
}

TEST(SapphireWindow, Desktop)
{
    WindowCleanup cleanup;

    sap_window_set_desktop({0, 0, 640, 480});

    sap_rect d = sap_window_desktop();
    EXPECT_EQ(d.x, 0);
    EXPECT_EQ(d.y, 0);
    EXPECT_EQ(d.w, 640);
    EXPECT_EQ(d.h, 480);
}

TEST(SapphireWindow, Zoom)
{
    WindowCleanup cleanup;

    sap_window_set_desktop({0, 0, 640, 480});

    sap_window *w = sap_window_create({100, 100, 200, 150}, "Test");
    ASSERT_NE(w, nullptr);

    /* First zoom: fills the desktop. */
    sap_window_zoom(w);
    sap_rect r = sap_window_rect(w);
    EXPECT_EQ(r.x, 0);
    EXPECT_EQ(r.y, 0);
    EXPECT_EQ(r.w, 640);
    EXPECT_EQ(r.h, 480);

    /* Second zoom: back to the original. */
    sap_window_zoom(w);
    r = sap_window_rect(w);
    EXPECT_EQ(r.x, 100);
    EXPECT_EQ(r.y, 100);
    EXPECT_EQ(r.w, 200);
    EXPECT_EQ(r.h, 150);
}

TEST(SapphireWindow, ContentRect)
{
    WindowCleanup cleanup;

    /* No scroll bars, no info line. */
    sap_window *w = sap_window_create({0, 0, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_rect c = sap_window_content(w);

    /* The top/left frame, the title and the gap at the top; the bottom/right frame on the other sides. */
    EXPECT_EQ(c.x, SAP_WIN_BORDER_TL);
    EXPECT_EQ(c.y, SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP);
    EXPECT_EQ(c.w, 200 - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR);
    EXPECT_EQ(c.h, 100 - (SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP) - SAP_WIN_BORDER_BR);
}

TEST(SapphireWindow, ContentRectWithScrollBars)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_vscroll(w, {100, 10, 0});
    sap_window_set_hscroll(w, {100, 10, 0});

    sap_rect c = sap_window_content(w);

    /* The vertical bar takes SAP_WIN_BOX on the right, the horizontal one below. */
    EXPECT_EQ(c.w, 200 - SAP_WIN_BORDER_TL - SAP_WIN_BORDER_BR - SAP_WIN_BOX);
    EXPECT_EQ(c.h, 100 - (SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP) - SAP_WIN_BORDER_BR - SAP_WIN_BOX);
}

TEST(SapphireWindow, ContentRectWithInfo)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_info(w, "Ready");

    sap_rect c = sap_window_content(w);

    /* The info line adds SAP_WIN_BOX + 1 at the top. */
    int expected_y = SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP + SAP_WIN_BOX + 1;
    EXPECT_EQ(c.y, expected_y);
}

TEST(SapphireWindow, PartAtTitle)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    /* The title bar is at the top, between the close and size boxes. */
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + SAP_WIN_BOX + 5,
                                  100 + SAP_WIN_BORDER_TL + 5),
              SAP_PART_TITLE);
}

TEST(SapphireWindow, PartAtCloseBox)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_close(w, true);

    /* The close box is at the left of the title bar. */
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + 2, 100 + SAP_WIN_BORDER_TL + 2),
              SAP_PART_CLOSE);
}

TEST(SapphireWindow, PartAtSizeBox)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_size(w, true);

    /* The size box is at the right of the title bar. */
    int wx = 100 + 200 - SAP_WIN_BORDER_BR - SAP_WIN_BOX + 2;
    EXPECT_EQ(sap_window_part_at(w, wx, 100 + SAP_WIN_BORDER_TL + 2), SAP_PART_SIZE);
}

TEST(SapphireWindow, PartAtContent)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_rect c = sap_window_content(w);

    /* The middle of the content area. */
    int cx = 100 + c.x + c.w / 2;
    int cy = 100 + c.y + c.h / 2;
    EXPECT_EQ(sap_window_part_at(w, cx, cy), SAP_PART_CONTENT);
}

TEST(SapphireWindow, PartAtOutside)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    EXPECT_EQ(sap_window_part_at(w, 50, 50), SAP_PART_NONE);
    EXPECT_EQ(sap_window_part_at(w, 500, 500), SAP_PART_NONE);
}

TEST(SapphireWindow, PartAtScrollBarArrows)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 200, 200}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_vscroll(w, {100, 20, 0});

    sap_rect c = sap_window_content(w);

    /* The up arrow is at the top of the vertical scroll bar. */
    int vx = c.x + c.w + SAP_WIN_BOX / 2;
    int vy_up = c.y + SAP_WIN_BOX / 2;
    EXPECT_EQ(sap_window_part_at(w, vx, vy_up), SAP_PART_UP);

    /* The down arrow is at the bottom. */
    int vy_down = c.y + c.h - SAP_WIN_BOX / 2;
    EXPECT_EQ(sap_window_part_at(w, vx, vy_down), SAP_PART_DOWN);
}

TEST(SapphireWindow, ScrollBars)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 200, 200}, "Test");
    ASSERT_NE(w, nullptr);

    /* No scroll bars initially. */
    sap_scroll sc;
    EXPECT_FALSE(sap_window_get_vscroll(w, &sc));
    EXPECT_FALSE(sap_window_get_hscroll(w, &sc));

    sap_window_set_vscroll(w, {100, 20, 5});
    sap_window_set_hscroll(w, {200, 40, 10});

    ASSERT_TRUE(sap_window_get_vscroll(w, &sc));
    EXPECT_EQ(sc.total, 100);
    EXPECT_EQ(sc.visible, 20);
    EXPECT_EQ(sc.first, 5);

    ASSERT_TRUE(sap_window_get_hscroll(w, &sc));
    EXPECT_EQ(sc.total, 200);
    EXPECT_EQ(sc.visible, 40);
    EXPECT_EQ(sc.first, 10);

    /* Set positions. */
    sap_window_set_vscroll_pos(w, 30);
    sap_window_set_hscroll_pos(w, 50);

    ASSERT_TRUE(sap_window_get_vscroll(w, &sc));
    EXPECT_EQ(sc.first, 30);

    ASSERT_TRUE(sap_window_get_hscroll(w, &sc));
    EXPECT_EQ(sc.first, 50);
}

TEST(SapphireWindow, Slider)
{
    /* All lines visible: the slider fills the track. */
    int start, length;
    sap_window_slider(100, {10, 10, 0}, &start, &length);
    EXPECT_EQ(start, 0);
    EXPECT_EQ(length, 100);

    /* Half visible: the slider is half the track. */
    sap_window_slider(100, {100, 50, 0}, &start, &length);
    EXPECT_EQ(start, 0);
    EXPECT_EQ(length, 50);

    /* Scrolled to the middle. */
    sap_window_slider(100, {100, 50, 25}, &start, &length);
    EXPECT_EQ(length, 50);
    EXPECT_EQ(start, 25);  /* Half of the room (50) at half scroll. */

    /* Scrolled to the end. */
    sap_window_slider(100, {100, 50, 50}, &start, &length);
    EXPECT_EQ(start, 50);

    /* The slider has a minimum length of 8. */
    sap_window_slider(100, {1000, 10, 0}, &start, &length);
    EXPECT_GE(length, 8);
}

TEST(SapphireWindow, SliderFirst)
{
    /* Slider at the start: first line 0. */
    EXPECT_EQ(sap_window_slider_first(100, {100, 50, 0}, 0), 0);

    /* Slider at the end: first line is total - visible. */
    EXPECT_EQ(sap_window_slider_first(100, {100, 50, 0}, 50), 50);

    /* Slider in the middle. */
    EXPECT_EQ(sap_window_slider_first(100, {100, 50, 0}, 25), 25);

    /* All visible: always 0. */
    EXPECT_EQ(sap_window_slider_first(100, {10, 10, 0}, 50), 0);
}

TEST(SapphireWindow, ScrollStep)
{
    /* The arrows move one line. */
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_UP), 24);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_DOWN), 26);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_LEFT), 24);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_RIGHT), 26);

    /* The page parts move a page. */
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_PAGE_UP), 0);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_PAGE_DOWN), 50);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_PAGE_LEFT), 0);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_PAGE_RIGHT), 50);

    /* Clamped at both ends. */
    EXPECT_EQ(sap_scroll_step({100, 50, 0}, SAP_PART_UP), 0);
    EXPECT_EQ(sap_scroll_step({100, 50, 0}, SAP_PART_PAGE_UP), 0);
    EXPECT_EQ(sap_scroll_step({100, 50, 50}, SAP_PART_DOWN), 50);
    EXPECT_EQ(sap_scroll_step({100, 50, 50}, SAP_PART_PAGE_DOWN), 50);

    /* Everything visible: nowhere to scroll. */
    EXPECT_EQ(sap_scroll_step({10, 10, 0}, SAP_PART_DOWN), 0);
    EXPECT_EQ(sap_scroll_step({10, 10, 0}, SAP_PART_PAGE_DOWN), 0);

    /* Parts that are not scroll arrows leave the first line. */
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_VSLIDER), 25);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_HSLIDER), 25);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_TITLE), 25);
    EXPECT_EQ(sap_scroll_step({100, 50, 25}, SAP_PART_NONE), 25);
}

TEST(SapphireWindow, SetTitleInfo)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({0, 0, 200, 100}, "Initial");
    ASSERT_NE(w, nullptr);

    /* These should not crash and should accept NULL. */
    sap_window_set_title(w, "New Title");
    sap_window_set_title(w, nullptr);
    sap_window_set_info(w, "Some info");
    sap_window_set_info(w, nullptr);

    /* The content rect changes when info is set. */
    sap_window_set_info(w, "Info");
    sap_rect with_info = sap_window_content(w);
    sap_window_set_info(w, nullptr);
    sap_rect without_info = sap_window_content(w);
    EXPECT_GT(with_info.y, without_info.y);
}

TEST(SapphireEventQueue, MoveDroppedOnlyAsExactDuplicate)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event e;

    /* A move to a new position is given out. */
    sap_event_queue_move(q, 100, 50, 0, 0);
    EXPECT_FALSE(sap_event_queue_empty(q));
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_MOUSE);
    EXPECT_EQ(e.x, 100);
    EXPECT_TRUE(sap_event_queue_empty(q));

    /* The same move again is an exact duplicate: dropped. */
    sap_event_queue_move(q, 100, 50, 0, 0);
    EXPECT_TRUE(sap_event_queue_empty(q));

    /* The same position with the button down is a transition: given out. */
    sap_event_queue_move(q, 100, 50, SAP_MOUSE_LEFT, 0);
    EXPECT_FALSE(sap_event_queue_empty(q));
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);
    EXPECT_TRUE(sap_event_queue_empty(q));

    /* The button up at the still pointer is the release transition: given out. */
    sap_event_queue_move(q, 100, 50, 0, 0);
    EXPECT_FALSE(sap_event_queue_empty(q));
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.buttons, 0);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, PressAndReleaseUpdateTheLastEvent)
{
    sap_event_queue *q = sap_event_queue_new();
    ASSERT_NE(q, nullptr);

    sap_event e;

    /* A press at a still pointer, then the move the hardware poll brings with the same buttons: duplicate. */
    sap_event_queue_press(q, 100, 50, SAP_MOUSE_LEFT, 0, 1000);
    sap_event_queue_move(q, 100, 50, SAP_MOUSE_LEFT, 0);

    /* The release, then the move with the button up: duplicate of the release. */
    sap_event_queue_release(q, 100, 50, 0, 0);
    sap_event_queue_move(q, 100, 50, 0, 0);

    /* Exactly the press and the release were given out. */
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.buttons, SAP_MOUSE_LEFT);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.buttons, 0);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireWindow, OwnerSetAndRead)
{
    sap_window *w = sap_window_create((sap_rect){10, 10, 100, 80}, "T");
    ASSERT_NE(w, nullptr);

    EXPECT_EQ(sap_window_owner(w), nullptr);

    int marker = 0;
    sap_window_set_owner(w, &marker);
    EXPECT_EQ(sap_window_owner(w), &marker);

    sap_window_set_owner(w, nullptr);
    EXPECT_EQ(sap_window_owner(w), nullptr);

    sap_window_destroy(w);
}

TEST(SapphireWindow, TitleAndInfoSetAndRead)
{
    sap_window *w = sap_window_create((sap_rect){10, 10, 100, 80}, "T");
    ASSERT_NE(w, nullptr);

    EXPECT_STREQ(sap_window_title(w), "T");
    EXPECT_EQ(sap_window_info(w), nullptr);

    sap_window_set_title(w, "Folder");
    sap_window_set_info(w, "3 files");
    EXPECT_STREQ(sap_window_title(w), "Folder");
    EXPECT_STREQ(sap_window_info(w), "3 files");

    sap_window_set_title(w, nullptr);
    sap_window_set_info(w, nullptr);
    EXPECT_EQ(sap_window_title(w), nullptr);
    EXPECT_EQ(sap_window_info(w), nullptr);

    EXPECT_EQ(sap_window_title(nullptr), nullptr);
    EXPECT_EQ(sap_window_info(nullptr), nullptr);

    sap_window_destroy(w);
}

TEST(SapphireWindow, ScrollOfNothingHidesTheBar)
{
    sap_window *w = sap_window_create((sap_rect){10, 10, 100, 80}, "T");
    ASSERT_NE(w, nullptr);

    sap_scroll out;
    EXPECT_FALSE(sap_window_get_vscroll(w, &out));

    sap_window_set_vscroll(w, (sap_scroll){100, 20, 5});
    ASSERT_TRUE(sap_window_get_vscroll(w, &out));
    EXPECT_EQ(out.total, 100);
    EXPECT_EQ(out.first, 5);

    sap_window_set_vscroll(w, (sap_scroll){0, 0, 0});
    EXPECT_FALSE(sap_window_get_vscroll(w, &out));

    sap_window_set_hscroll(w, (sap_scroll){80, 10, 0});
    ASSERT_TRUE(sap_window_get_hscroll(w, &out));
    sap_window_set_hscroll(w, (sap_scroll){0, 0, 0});
    EXPECT_FALSE(sap_window_get_hscroll(w, &out));

    sap_window_destroy(w);
}

TEST(SapphireWindow, OwnerSurvivesNullWindow)
{
    EXPECT_EQ(sap_window_owner(nullptr), nullptr);
    sap_window_set_owner(nullptr, nullptr);  /* No crash. */
}

TEST(SapphireRect, UnionCoversBoth)
{
    sap_rect u = sap_rect_union((sap_rect){10, 10, 20, 20}, (sap_rect){40, 50, 10, 10});
    EXPECT_EQ(u.x, 10);
    EXPECT_EQ(u.y, 10);
    EXPECT_EQ(u.w, 40);
    EXPECT_EQ(u.h, 50);
}

TEST(SapphireRect, UnionOfOverlapping)
{
    sap_rect u = sap_rect_union((sap_rect){0, 0, 100, 100}, (sap_rect){50, 50, 100, 100});
    EXPECT_EQ(u.x, 0);
    EXPECT_EQ(u.y, 0);
    EXPECT_EQ(u.w, 150);
    EXPECT_EQ(u.h, 150);
}

TEST(SapphireRect, UnionOfContained)
{
    sap_rect u = sap_rect_union((sap_rect){0, 0, 100, 100}, (sap_rect){10, 10, 20, 20});
    EXPECT_EQ(u.x, 0);
    EXPECT_EQ(u.y, 0);
    EXPECT_EQ(u.w, 100);
    EXPECT_EQ(u.h, 100);
}

TEST(SapphireEventQueue, RedrawCoalescesIntoOne)
{
    sap_event_queue *q = sap_event_queue_new();
    sap_event        e;

    /* Many redraws wait as one, its rectangle the union of all (D253). */
    for(int i = 0; i < 40; i++)
        sap_event_queue_redraw(q, (sap_rect){i * 10, i * 10, 20, 20}, NULL);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_EQ(e.rect.x, 0);
    EXPECT_EQ(e.rect.y, 0);
    EXPECT_EQ(e.rect.w, 39 * 10 + 20);
    EXPECT_EQ(e.rect.h, 39 * 10 + 20);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, RedrawDoesNotDropOtherEvents)
{
    sap_event_queue *q = sap_event_queue_new();
    sap_event        e;

    /* A redraw storm must not fill the queue and drop the events that matter (D253). */
    sap_event_queue_key(q, 0x41, 0, 0, 0);

    for(int i = 0; i < 40; i++)
        sap_event_queue_redraw(q, (sap_rect){0, 0, 100, 100}, NULL);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_KEY);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, RedrawAfterConsumedStartsFresh)
{
    sap_event_queue *q = sap_event_queue_new();
    sap_event        e;

    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, NULL);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);

    /* Once consumed, the next redraw is a new event, not a merge into the taken one. */
    sap_event_queue_redraw(q, (sap_rect){100, 100, 50, 50}, NULL);
    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_EQ(e.rect.x, 100);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, RedrawWaitsForItsWindowOrForAll)
{
    sap_event_queue *q = sap_event_queue_new();
    sap_event        e;
    sap_window      *w1 = (sap_window *)0x1000, *w2 = (sap_window *)0x2000;

    EXPECT_FALSE(sap_event_queue_redraw_waits(q, w1));

    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, w1);
    EXPECT_TRUE(sap_event_queue_redraw_waits(q, w1));
    EXPECT_FALSE(sap_event_queue_redraw_waits(q, w2));

    sap_event_queue_next(q, &e);
    EXPECT_FALSE(sap_event_queue_redraw_waits(q, w1));

    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, NULL);
    EXPECT_TRUE(sap_event_queue_redraw_waits(q, w2));

    sap_event_queue_free(q);
}

TEST(SapphireEventQueue, RedrawNamingAWindowCoalescesOnlyWithTheSameWindow)
{
    sap_event_queue *q = sap_event_queue_new();
    sap_event        e;
    sap_window      *w1 = (sap_window *)0x1000, *w2 = (sap_window *)0x2000;

    /* Repairs name the damaged window; two repairs of different windows wait as two events (D446). */
    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, w1);
    sap_event_queue_redraw(q, (sap_rect){10, 10, 50, 50}, w1);
    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, w2);
    sap_event_queue_redraw(q, (sap_rect){0, 0, 50, 50}, NULL);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_EQ(e.window, w1);
    EXPECT_EQ(e.rect.x, 0);
    EXPECT_EQ(e.rect.w, 60);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_EQ(e.window, w2);

    sap_event_queue_next(q, &e);
    EXPECT_EQ(e.kind, SAP_EVENT_REDRAW);
    EXPECT_EQ(e.window, nullptr);
    EXPECT_TRUE(sap_event_queue_empty(q));

    sap_event_queue_free(q);
}

TEST(SapphireWindow, PartAtFullBox)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_close(w, true);
    sap_window_set_full(w, true);

    /* The maximize box sits beside the close box, one box over (D407). */
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + SAP_WIN_BOX + 2, 100 + SAP_WIN_BORDER_TL + 2),
              SAP_PART_FULL);

    /* Without the box shown, the same spot is the title bar. */
    sap_window_set_full(w, false);
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + SAP_WIN_BOX + 2, 100 + SAP_WIN_BORDER_TL + 2),
              SAP_PART_TITLE);
}

TEST(SapphireWindow, PartAtMinBox)
{
    WindowCleanup cleanup;

    sap_window *w = sap_window_create({100, 100, 200, 100}, "Test");
    ASSERT_NE(w, nullptr);

    sap_window_set_close(w, true);
    sap_window_set_full(w, true);
    sap_window_set_min(w, true);

    /* The minimize box packs after the close and maximize boxes (D407). */
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + 2 * SAP_WIN_BOX + 2, 100 + SAP_WIN_BORDER_TL + 2),
              SAP_PART_MINIMIZE);

    /* The boxes pack only when shown: without the maximize box the minimize box takes its place. */
    sap_window_set_full(w, false);
    EXPECT_EQ(sap_window_part_at(w, 100 + SAP_WIN_BORDER_TL + SAP_WIN_BOX + 2, 100 + SAP_WIN_BORDER_TL + 2),
              SAP_PART_MINIMIZE);
}

TEST(SapphireWindow, IconifyRestore)
{
    WindowCleanup cleanup;

    sap_window_set_desktop({0, 0, 640, 480});

    sap_window *w = sap_window_create({100, 100, 200, 150}, "Test");
    ASSERT_NE(w, nullptr);
    sap_window_show(w, true);

    sap_window_iconify(w, {600, 440, 32, 32});

    EXPECT_TRUE(sap_window_is_iconified(w));
    EXPECT_TRUE(sap_window_is_visible(w));  /* The icon is a visible window in the z-order (D407). */

    sap_rect r = sap_window_rect(w);
    EXPECT_EQ(r.x, 600);
    EXPECT_EQ(r.y, 440);
    EXPECT_EQ(r.w, 32);
    EXPECT_EQ(r.h, 32);

    /* An icon has no content: the program cannot draw over it. */
    sap_rect c = sap_window_content(w);
    EXPECT_EQ(c.w, 0);
    EXPECT_EQ(c.h, 0);

    /* A press anywhere on the icon works its minimize box. */
    EXPECT_EQ(sap_window_part_at(w, 610, 450), SAP_PART_MINIMIZE);

    /* Zoom does nothing while iconified. */
    sap_window_zoom(w);
    r = sap_window_rect(w);
    EXPECT_EQ(r.w, 32);
    EXPECT_EQ(r.h, 32);

    sap_window_restore(w);

    EXPECT_FALSE(sap_window_is_iconified(w));
    r = sap_window_rect(w);
    EXPECT_EQ(r.x, 100);
    EXPECT_EQ(r.y, 100);
    EXPECT_EQ(r.w, 200);
    EXPECT_EQ(r.h, 150);

    /* Content comes back. */
    c = sap_window_content(w);
    EXPECT_GT(c.w, 0);
    EXPECT_GT(c.h, 0);
}

TEST(SapphireWindow, IconifyKeepsZOrder)
{
    WindowCleanup cleanup;

    sap_window *a = sap_window_create({0, 0, 100, 100}, "A");
    sap_window *b = sap_window_create({10, 10, 100, 100}, "B");
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    sap_window_show(a, true);
    sap_window_show(b, true);

    /* b was created last, so it is on top; iconifying it must not change that (D407). */
    sap_window_iconify(b, {600, 440, 32, 32});
    EXPECT_EQ(sap_window_first(), b);

    /* The icon is found under the pointer like any window. */
    EXPECT_EQ(sap_window_at(610, 450), b);
}

TEST(SapphireWindow, IconSlotRect)
{
    /* Slot 0 sits in the bottom-right corner, the next slots to its left along the bottom edge (D407). */
    sap_rect desk = {0, 0, 640, 400};
    sap_rect s0   = sap_icon_slot_rect(desk, 0, 32, 4, 4);
    EXPECT_EQ(s0.x, 640 - 4 - 32);
    EXPECT_EQ(s0.y, 400 - 4 - 32);
    EXPECT_EQ(s0.w, 32);
    EXPECT_EQ(s0.h, 32);

    sap_rect s1 = sap_icon_slot_rect(desk, 1, 32, 4, 4);
    EXPECT_EQ(s1.x, s0.x - 36);
    EXPECT_EQ(s1.y, s0.y);

    /* A row holds (640 - 8 + 4) / 36 = 17 icons; slot 17 wraps up into the next row. */
    sap_rect s17 = sap_icon_slot_rect(desk, 17, 32, 4, 4);
    EXPECT_EQ(s17.x, s0.x);
    EXPECT_EQ(s17.y, s0.y - 36);
}

TEST(SapphireWindow, InfoStripHeightWrapsToTheWindowWidth)
{
    /* A fixed 8x8 font: every character an 8-pixel cell. */
    std::vector<uint8_t> glyphs(256 * 8, 0);
    sap_bitmap_font      bitmap{8, glyphs.data()};
    sap_font             font{SAP_FONT_BITMAP, 8, &bitmap, nullptr};

    sap_window *w = sap_window_create((sap_rect){0, 0, 100, 100}, "t");
    ASSERT_NE(w, nullptr);

    /* No line: no strip. */
    EXPECT_EQ(sap_window_info_height(w, &font), 0);

    /* One short line: the strip's own height. */
    sap_window_set_info(w, "abc");
    EXPECT_EQ(sap_window_info_height(w, &font), SAP_WIN_BOX);

    /* The inner width is 100 - 1 - 3 borders - 4 margins = 92 pixels, eleven characters: two lines. */
    sap_window_set_info(w, "aaaa aaaa aaaa");
    EXPECT_EQ(sap_window_info_height(w, &font), 2 * 8 + (SAP_WIN_BOX - 8));

    /* The content area starts below the wrapped strip, once the host has stored its height. */
    sap_window_rewrap(w, &font);
    sap_rect c = sap_window_content(w);
    EXPECT_EQ(c.y, SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP + 2 * 8 + (SAP_WIN_BOX - 8) + 1);

    /* Clearing the line gives the content its height back. */
    sap_window_set_info(w, NULL);
    sap_window_rewrap(w, &font);
    EXPECT_EQ(sap_window_content(w).y, SAP_WIN_BORDER_TL + SAP_WIN_TITLE + SAP_WIN_GAP);

    sap_window_destroy(w);
}

}  // namespace
