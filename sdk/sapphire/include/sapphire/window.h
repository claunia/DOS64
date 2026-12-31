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
 * The AES's window and event parts (D402). Every call takes the sap_handle first and goes to the host through the
 * function table (D343). A program never draws outside a redraw message: the host sends SAP_EVENT_REDRAW with the
 * rectangle that became visible or invalid, the program draws clipped to it and calls sap_draw_flush().
 *
 * The types (sap_window, sap_event_kind, sap_event) are defined in <sapphire/sapphire.h>, which includes this header.
 */

#ifndef DOS64_SDK_SAPPHIRE_WINDOW_H
#define DOS64_SDK_SAPPHIRE_WINDOW_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Key modifiers. */
#define SAP_MOD_SHIFT 0x01
#define SAP_MOD_CTRL  0x02
#define SAP_MOD_ALT   0x04

    /** Mouse buttons. */
#define SAP_MOUSE_LEFT   0x01
#define SAP_MOUSE_RIGHT  0x02
#define SAP_MOUSE_MIDDLE 0x04

    /** Creates a window. Returns NULL when there is no memory. */
    sap_window *sap_window_create(sap_handle *h, sap_rect r, const char *title);

    /** Destroys a window. */
    void sap_window_destroy(sap_handle *h, sap_window *w);

    /** Shows or hides a window. */
    void sap_window_show(sap_handle *h, sap_window *w, bool show);

    /** Tops a window above the others. */
    void sap_window_top(sap_handle *h, sap_window *w);

    /** Lowers a window under all the others. */
    void sap_window_lower(sap_handle *h, sap_window *w);

    /** Sets whether a window is plain: no frame, title or bars, its content the whole rectangle, so a
     *  program can draw the desktop under the other windows (D402). */
    void sap_window_set_plain(sap_handle *h, sap_window *w, bool plain);

    /** Moves a window to @p x, @p y. */
    void sap_window_move(sap_handle *h, sap_window *w, int x, int y);

    /** Sizes a window to @p width, @p height. */
    void sap_window_size(sap_handle *h, sap_window *w, int width, int height);

    /** Sets a window's title. */
    void sap_window_set_title(sap_handle *h, sap_window *w, const char *title);

    /** Sets the window's information line, under its title bar; NULL or empty for none. */
    void sap_window_set_info(sap_handle *h, sap_window *w, const char *info);

    /** Sets what the window's vertical scroll bar shows; the host draws the slider and sends
     *  SAP_EVENT_SCROLLED when the user drags it. */
    void sap_window_set_vscroll(sap_handle *h, sap_window *w, sap_scroll scroll);

    /** Sets what the window's horizontal scroll bar shows. */
    void sap_window_set_hscroll(sap_handle *h, sap_window *w, sap_scroll scroll);

    /** Toggles the window between its own size and the whole desktop; SAP_EVENT_SIZED follows. */
    void sap_window_zoom(sap_handle *h, sap_window *w);

    /** Where a window shows its contents, in the window's coordinates. */
    sap_rect sap_window_content(sap_handle *h, sap_window *w);

    /** The desktop's rectangle, in Sapphire pixels: below the menu bar strip, what the background covers
     *  and a zoomed window fills (D402). */
    sap_rect sap_desktop_rect(sap_handle *h);

    /** Waits for the next event, up to @p milliseconds; SAP_EVENT_NONE when none came. */
    void sap_event_wait(sap_handle *h, sap_event *e, unsigned milliseconds);

    /** Sets a timer that sends SAP_EVENT_TIMER every @p milliseconds; 0 stops it. */
    void sap_event_timer(sap_handle *h, int timer_id, unsigned milliseconds);

    /** Sends a message to another program's window (D402): the target program receives SAP_EVENT_MESSAGE with
     *  @p data of @p size bytes when it next waits for events, which stay valid until it waits again. */
    void sap_send_message(sap_handle *h, sap_window *target, const void *data, int size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_WINDOW_H
