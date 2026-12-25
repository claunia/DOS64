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
 * @brief Sapphire's windows and events, as programs see them.
 *
 * The AES's window and event parts (D402). Every call takes the sap_handle first and goes to the host over the
 * pipe. A program never draws outside a redraw message: the host sends SAP_EVENT_REDRAW with the rectangle that
 * became visible or invalid, the program draws clipped to it and calls sap_draw_flush().
 */

#ifndef DOS64_SDK_SAPPHIRE_WINDOW_H
#define DOS64_SDK_SAPPHIRE_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/draw.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The connection to the host, which sap_init() gives and sap_exit() takes back. */
    typedef struct sap_handle sap_handle;

    /** A window. Opaque to programs; the host owns it. */
    typedef struct sap_window sap_window;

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
        SAP_EVENT_MESSAGE   ///< A message from another program.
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
    sap_window *sap_window_create(sap_handle *h, sap_rect r, const char *title);

    /** Destroys a window. */
    void sap_window_destroy(sap_handle *h, sap_window *w);

    /** Shows or hides a window. */
    void sap_window_show(sap_handle *h, sap_window *w, bool show);

    /** Tops a window above the others. */
    void sap_window_top(sap_handle *h, sap_window *w);

    /** Moves a window to @p x, @p y. */
    void sap_window_move(sap_handle *h, sap_window *w, int x, int y);

    /** Sizes a window to @p width, @p height. */
    void sap_window_size(sap_handle *h, sap_window *w, int width, int height);

    /** Sets a window's title. */
    void sap_window_set_title(sap_handle *h, sap_window *w, const char *title);

    /** Where a window shows its contents, in the window's coordinates. */
    sap_rect sap_window_content(sap_handle *h, sap_window *w);

    /** Waits for the next event, up to @p milliseconds; SAP_EVENT_NONE when none came. */
    void sap_event_wait(sap_handle *h, sap_event *e, unsigned milliseconds);

    /** Sets a timer that sends SAP_EVENT_TIMER every @p milliseconds; 0 stops it. */
    void sap_event_timer(sap_handle *h, int timer_id, unsigned milliseconds);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_WINDOW_H
