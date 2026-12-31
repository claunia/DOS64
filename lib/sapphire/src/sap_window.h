// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file window.h
 * @brief Sapphire's windows and events: windows with their parts, the desktop, and one wait for every event.
 *
 * The AES's window and event parts (D402), grown from MAXVIEW's ui.c and input.c. These are the components inside
 * SAPPHIRE.EXE, the host. Programs never include this header; they use the bindings in the SDK.
 *
 * A program never draws outside a redraw message: the host sends SAP_EVENT_REDRAW with the rectangle that became
 * visible or invalid, the program draws clipped to it and calls sap_draw_flush().
 */

#ifndef DOS64_SAPPHIRE_WINDOW_H
#define DOS64_SAPPHIRE_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A window. */
    typedef struct sap_window sap_window;

    /** The parts of a window. */
    typedef enum
    {
        SAP_PART_NONE,
        SAP_PART_TITLE,
        SAP_PART_CLOSE,
        SAP_PART_FULL,
        SAP_PART_MINIMIZE,
        SAP_PART_MOVE,
        SAP_PART_SIZE,
        SAP_PART_INFO,
        SAP_PART_UP,
        SAP_PART_DOWN,
        SAP_PART_PAGE_UP,
        SAP_PART_PAGE_DOWN,
        SAP_PART_VSLIDER,
        SAP_PART_LEFT,
        SAP_PART_RIGHT,
        SAP_PART_PAGE_LEFT,
        SAP_PART_PAGE_RIGHT,
        SAP_PART_HSLIDER,
        SAP_PART_CONTENT
    } sap_window_part;

    /** What a scroll bar shows: @p first of @p total lines, @p visible at once. */
    typedef struct
    {
        int total, visible, first;
    } sap_scroll;

    /** Event kinds (D402). */
    typedef enum
    {
        SAP_EVENT_NONE,
        SAP_EVENT_KEY,      ///< A key was pressed or released.
        SAP_EVENT_MOUSE,    ///< A mouse button was pressed or released, or the pointer moved.
        SAP_EVENT_ENTER,    ///< The pointer entered a rectangle.
        SAP_EVENT_LEAVE,    ///< The pointer left a rectangle.
        SAP_EVENT_TIMER,    ///< A timer went off.
        SAP_EVENT_REDRAW,   ///< The rectangle became visible or invalid; the program redraws it.
        SAP_EVENT_TOPPED,   ///< The window was topped.
        SAP_EVENT_CLOSED,   ///< The window was closed.
        SAP_EVENT_MOVED,    ///< The window was moved.
        SAP_EVENT_SIZED,    ///< The window was sized.
        SAP_EVENT_SCROLLED, ///< A scroll bar was moved.
        SAP_EVENT_MENU,     ///< A menu's item was chosen.
        SAP_EVENT_MESSAGE,  ///< A message from another program.
        SAP_EVENT_MENU_OPEN ///< A pull-down menu is opening: the program may bring its items up to date (D528).
    } sap_event_kind;

    /** Key modifiers. */
#define SAP_MOD_SHIFT 0x01
#define SAP_MOD_CTRL  0x02
#define SAP_MOD_ALT   0x04

    /** Mouse buttons. */
#define SAP_MOUSE_LEFT   0x01
#define SAP_MOUSE_RIGHT  0x02
#define SAP_MOUSE_MIDDLE 0x04

    /** An event (D402). */
    typedef struct
    {
        sap_event_kind kind;
        sap_window    *window;    ///< The window it is for, or NULL for the desktop.
        int            x, y;      ///< The pointer's position, in the window's content coordinates.
        uint8_t        buttons;   ///< SAP_MOUSE_* down after the event.
        uint16_t       key;       ///< SAP_EVENT_KEY: the key word.
        uint8_t        modifiers; ///< SAP_MOD_* held.
        sap_rect       rect;      ///< SAP_EVENT_REDRAW: the rectangle to redraw.
        int            command;   ///< SAP_EVENT_MENU: the command number chosen.
        int            timer_id;  ///< SAP_EVENT_TIMER: the timer's identifier.
        void          *data;      ///< SAP_EVENT_MESSAGE: the message's data.
        int            data_size; ///< SAP_EVENT_MESSAGE: its size.
    } sap_event;

    /** Creates a window. Returns NULL when there is no memory. */
    sap_window *sap_window_create(sap_rect r, const char *title);

    /** Destroys a window. */
    void sap_window_destroy(sap_window *w);

    /** Shows or hides a window. */
    void sap_window_show(sap_window *w, bool show);

    /** Tops a window above the others. */
    void sap_window_top(sap_window *w);

    /** Lowers a window under all the others. */
    void sap_window_bottom(sap_window *w);

    /** Sets whether a window is plain: no frame, title or bars, its content the whole rectangle, so a
     *  program can draw the desktop under the other windows (D402). */
    void sap_window_set_plain(sap_window *w, bool plain);

    /** Whether a window is plain. */
    bool sap_window_is_plain(const sap_window *w);

    /** Moves a window to @p x, @p y. */
    void sap_window_move(sap_window *w, int x, int y);

    /** Sizes a window to @p width, @p height. */
    void sap_window_size(sap_window *w, int width, int height);

    /** Sets a window's title. */
    void sap_window_set_title(sap_window *w, const char *title);

    /** The window's title, NULL for none. */
    const char *sap_window_title(const sap_window *w);

    /** Sets a window's information line; NULL for none. */
    void sap_window_set_info(sap_window *w, const char *info);

    /** The window's information line, NULL for none. */
    const char *sap_window_info(const sap_window *w);

    /** Shows or hides a window's close box. */
    void sap_window_set_close(sap_window *w, bool close);

    /** Shows or hides a window's size box. */
    void sap_window_set_size(sap_window *w, bool size);

    /** Shows or hides a window's maximize box, beside the close box (D407). */
    void sap_window_set_full(sap_window *w, bool full);

    /** Shows or hides a window's minimize box, beside the close box (D407). */
    void sap_window_set_min(sap_window *w, bool min);

    /** Sets a window's vertical scroll bar. */
    void sap_window_set_vscroll(sap_window *w, sap_scroll scroll);

    /** Sets a window's horizontal scroll bar. */
    void sap_window_set_hscroll(sap_window *w, sap_scroll scroll);

    /** Where a window shows its contents, in the window's coordinates. */
    sap_rect sap_window_content(const sap_window *w);

    /** The height the information strip needs for the window's line in @p font, wrapped to the window's
     *  width (D420); 0 when there is no line. The host stores it in the window's info_h. */
    int sap_window_info_height(const sap_window *w, const sap_font *font);

    /** Recomputes the window's information strip height for @p font and its current width (D420), storing
     *  it for sap_window_content(). */
    void sap_window_rewrap(sap_window *w, const sap_font *font);

    /** The part of a window at @p x, @p y, in the window's coordinates. */
    sap_window_part sap_window_part_at(const sap_window *w, int x, int y);

    /** The first line a slider dragged to @p start shows. */
    int sap_window_slider_first(int track, sap_scroll s, int start);

    /** Where a scroll bar's slider is in a @p track pixels long, and how long it is. */
    void sap_window_slider(int track, sap_scroll s, int *start, int *length);

    /** The first line a scroll bar shows after one of its parts is clicked: the arrows move one line, the
     *  page parts a page, clamped to what the bar scrolls; any other part leaves it (D402). */
    int sap_scroll_step(sap_scroll s, sap_window_part part);

    /** The part of a vertical scroll bar at @p y — in the same coordinates as @p bar — for what it
     *  scrolls: the up and down arrow boxes, the track's page parts or the slider (D430). */
    sap_window_part sap_vscrollbar_part_at(sap_rect bar, sap_scroll s, int y);

    /* ----- Window drawing and management (D402). */

    /** The layout constants, in Sapphire pixels. */
#define SAP_WIN_BOX    17  ///< Close, size and scroll arrow boxes, and scroll bars' width.
#define SAP_WIN_TITLE  17  ///< The title bar's height.
#define SAP_WIN_BORDER_TL 1  ///< The frame's width on the top and left edges: just the black outline (D435).
#define SAP_WIN_BORDER_BR 3  ///< The frame's width on the bottom and right edges: the outline plus the dark
                             ///< bezel inside it (D435).
#define SAP_WIN_GAP      3  ///< The painted rows between the title bar and the information strip or the
                             ///< content (D435).

    /** The window at @p x, @p y in desktop coordinates, the topmost first; NULL for the desktop. */
    sap_window *sap_window_at(int x, int y);

    /** A window's rectangle, in desktop coordinates. */
    sap_rect sap_window_rect(const sap_window *w);

    /** The smallest rectangle covering both (D253). */
    sap_rect sap_rect_union(sap_rect a, sap_rect b);

    /** The program that owns the window, set by the host with sap_window_set_owner(); the components never read
     *  it, the host routes the window's events by it (D253). */
    void  sap_window_set_owner(sap_window *w, void *owner);
    void *sap_window_owner(const sap_window *w);

    /** Whether a window is visible. */
    bool sap_window_is_visible(const sap_window *w);

    /** Toggles a window between its own size and the whole desktop (D402). Does nothing while the window is
     *  iconified. */
    void sap_window_zoom(sap_window *w);

    /** Hides a window into its icon at @p icon, saving its rectangle (D407). The window stays visible and in
     *  the z-order, so the host's routing, owner checks and covering treat the icon as the window; its content
     *  is empty, so the program cannot draw over it. The host draws the icon itself. */
    void sap_window_iconify(sap_window *w, sap_rect icon);

    /** Brings an iconified window back to the rectangle it had before sap_window_iconify() (D407). */
    void sap_window_restore(sap_window *w);

    /** Whether a window is iconified (D407). */
    bool sap_window_is_iconified(const sap_window *w);

    /** The rectangle of the icon of slot @p slot at the desktop's bottom-right corner (D407): slot 0 in the
     *  corner, the next slots to its left along the bottom edge, wrapping up into rows above when a row is
     *  full. @p size is the icon's side, @p gap the space between icons, @p margin the space to the edges. */
    sap_rect sap_icon_slot_rect(sap_rect desk, int slot, int size, int gap, int margin);

    /** A window's vertical scroll state; false when it has no vertical scroll bar. */
    bool sap_window_get_vscroll(const sap_window *w, sap_scroll *out);

    /** A window's horizontal scroll state; false when it has no horizontal scroll bar. */
    bool sap_window_get_hscroll(const sap_window *w, sap_scroll *out);

    /** Sets a window's vertical scroll position (the first visible line). */
    void sap_window_set_vscroll_pos(sap_window *w, int first);

    /** Sets a window's horizontal scroll position (the first visible column). */
    void sap_window_set_hscroll_pos(sap_window *w, int first);

    /** The first window in the z-order (the top one), or NULL. */
    sap_window *sap_window_first(void);

    /** The next window below @p w in the z-order, or NULL. */
    sap_window *sap_window_next(const sap_window *w);

    /** The desktop's rectangle, which the host sets. */
    void sap_window_set_desktop(sap_rect r);

    /** The desktop's rectangle. */
    sap_rect sap_window_desktop(void);

    // ----- Event queue (portable: double-click detection, press/release tracking)

    /** The event queue: presses, releases, double clicks and moves, given out one at a time. The host backend
     *  feeds it from the hardware; the components take from it. Grown from MAXVIEW's input.c (D402). */
    typedef struct sap_event_queue sap_event_queue;

    /** Creates an event queue. Returns NULL when there is no memory. */
    sap_event_queue *sap_event_queue_new(void);

    /** Frees an event queue. */
    void sap_event_queue_free(sap_event_queue *q);

    /** Sets how soon a second press must come to make a double click, in milliseconds. */
    void sap_event_queue_double_click(sap_event_queue *q, unsigned milliseconds);

    /** Feeds a key event. */
    void sap_event_queue_key(sap_event_queue *q, uint16_t key, uint8_t modifiers, int x, int y);

    /** Feeds a mouse button press at @p x, @p y, with @p buttons down after it and @p now the time in milliseconds.
     *  A press soon after the last one near it becomes a double click. */
    void sap_event_queue_press(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers, int64_t now);

    /** Feeds a mouse button release at @p x, @p y. */
    void sap_event_queue_release(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers);

    /** Feeds a mouse move to @p x, @p y, with @p buttons down. */
    void sap_event_queue_move(sap_event_queue *q, int x, int y, uint8_t buttons, uint8_t modifiers);

    /** Takes the next event from the queue; SAP_EVENT_NONE when empty. */
    void sap_event_queue_next(sap_event_queue *q, sap_event *e);

    /** Whether the queue has events waiting. */
    bool sap_event_queue_empty(const sap_event_queue *q);

    /** Pushes a full event onto the queue, for the kinds the typed feeds do not cover (menu picks, redraws,
     *  timers, window messages). Dropped when the queue is full. */
    void sap_event_queue_push(sap_event_queue *q, const sap_event *e);

    /** Asks for a redraw of @p r, coalescing with a redraw already waiting: one pending redraw a queue,
     *  its rectangle the union of all, so repaints cannot fill the queue and drop other events (D253).
     *  @p w names the window to redraw, or NULL for the program's whole surface: a redraw that names a
     *  window coalesces only with one that names the same window (D446). */
    void sap_event_queue_redraw(sap_event_queue *q, sap_rect r, sap_window *w);

    /** Whether a redraw of @p w waits: one that names it, or one of the program's whole surface (D450). */
    bool sap_event_queue_redraw_waits(const sap_event_queue *q, const sap_window *w);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_WINDOW_H
