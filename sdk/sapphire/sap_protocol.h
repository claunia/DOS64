// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sap_protocol.h
 * @brief The message protocol between Sapphire's bindings (in the program) and the host (SAPPHIRE.EXE).
 *
 * A program carries only the bindings (D343); every call marshals into a request message on the request pipe, and
 * the answer comes back on the response pipe. Both sides are coroutines of one process (D253), so the pipes are
 * dos64_pipe's, in-process. The host reads requests, carries them out with the components of lib/sapphire, and
 * writes answers.
 *
 * Every message starts with a function identifier and a payload size; the payload follows. Answers start with the
 * result (0 for success, a negated error, or a handle) and a payload size. All integers are little-endian.
 *
 * This header is shared by the bindings (sdk/sapphire/sapphire.c) and the host (apps/sapphire/host.c); it is not
 * installed for programs.
 */

#ifndef DOS64_SAPPHIRE_PROTOCOL_H
#define DOS64_SAPPHIRE_PROTOCOL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The function identifiers, one for each call the bindings can make. */
    typedef enum
    {
        SAP_MSG_INIT = 1,          ///< sap_init: connect to the host.
        SAP_MSG_EXIT,              ///< sap_exit: disconnect.
        /* Drawing (draw.h) */
        SAP_MSG_DRAW_SCREEN,       ///< The screen surface's dimensions and format.
        SAP_MSG_DRAW_PIXEL,
        SAP_MSG_DRAW_FILL,
        SAP_MSG_DRAW_HLINE,
        SAP_MSG_DRAW_VLINE,
        SAP_MSG_DRAW_FRAME,
        SAP_MSG_DRAW_LINE,
        SAP_MSG_DRAW_CLIP,
        SAP_MSG_DRAW_UNCLIP,
        SAP_MSG_DRAW_TEXT,
        SAP_MSG_DRAW_TEXT_MEASURE,
        SAP_MSG_DRAW_COPY,
        SAP_MSG_DRAW_FLUSH,
        SAP_MSG_DRAW_BITMAP_NEW,
        SAP_MSG_DRAW_BITMAP_FREE,
        SAP_MSG_DRAW_DISC,
        SAP_MSG_DRAW_CIRCLE,
        SAP_MSG_DRAW_ELLIPSE,
        SAP_MSG_DRAW_POLYGON,
        SAP_MSG_DRAW_POLYLINE,
        SAP_MSG_DRAW_ROUND_BOX,
        SAP_MSG_DRAW_PATTERN_FILL,
        SAP_MSG_DRAW_INVERT,
        /* Additional drawing operations for MAXVIEW's compatibility layer (D402) */
        SAP_MSG_DRAW_GET_PIXEL,       ///< Read a pixel's colour.
        SAP_MSG_DRAW_PATTERN_FILL_OVER, ///< Pattern's set pixels over what is there.
        SAP_MSG_DRAW_DOTTED_HLINE,    ///< A dotted horizontal line.
        SAP_MSG_DRAW_SAVE,            ///< Save a rectangle's pixels; returns a handle.
        SAP_MSG_DRAW_RESTORE,         ///< Restore saved pixels.
        SAP_MSG_DRAW_SAVE_FREE,       ///< Free a save buffer.
        SAP_MSG_DRAW_SAVE_SIZE,       ///< Bytes a save of a rectangle needs.
        SAP_MSG_DRAW_BITMAP_DRAW,     ///< Draw a 1-bit bitmap (mask+image).
        SAP_MSG_FONT_UPLOAD,          ///< Upload font glyphs; returns a font handle.
        SAP_MSG_FONT_FREE,            ///< Free a font handle.
        SAP_MSG_BITMAP_UPLOAD,        ///< Upload 1-bit bitmap data; returns a handle.
        /* Windows and events (window.h) */
        SAP_MSG_WINDOW_CREATE,
        SAP_MSG_WINDOW_DESTROY,
        SAP_MSG_WINDOW_SHOW,
        SAP_MSG_WINDOW_TOP,
        SAP_MSG_WINDOW_MOVE,
        SAP_MSG_WINDOW_SIZE,
        SAP_MSG_WINDOW_SET_TITLE,
        SAP_MSG_WINDOW_CONTENT,
        SAP_MSG_EVENT_WAIT,
        SAP_MSG_EVENT_TIMER,
        /* Controls (control.h) */
        SAP_MSG_MENU_BAR_SET,   ///< Register the program's menubar (D404: once, async events).
        SAP_MSG_DIALOG_RUN,
        SAP_MSG_DIALOG_ALERT,
        /* Resources (resource.h) */
        SAP_MSG_RESOURCE_FIND,
        SAP_MSG_RESOURCE_STRING,
        SAP_MSG_RESOURCE_DATA,
    } sap_msg_function;

    /** A request header: what to do, and how large the payload is. */
    typedef struct
    {
        uint32_t function;   ///< sap_msg_function.
        uint32_t payload_size;
    } sap_msg_request_header;

    /** An answer header: the result, and how large the payload is. */
    typedef struct
    {
        int64_t  result;       ///< 0 for success, a negated error, or a handle/pointer value.
        uint32_t payload_size;
    } sap_msg_answer_header;

    /** A colour, as the protocol carries it: red, green, blue, alpha. */
    typedef struct
    {
        uint8_t r, g, b, a;
    } sap_msg_colour;

    /** A rectangle, as the protocol carries it. */
    typedef struct
    {
        int32_t x, y, w, h;
    } sap_msg_rect;

    /** A point, as the protocol carries it. */
    typedef struct
    {
        int32_t x, y;
    } sap_msg_point;

    // ----- Payloads, one per message that carries one. The header comes first, then the payload.

    /** SAP_MSG_DRAW_PIXEL, SAP_MSG_DRAW_HLINE, SAP_MSG_DRAW_VLINE. */
    typedef struct
    {
        int32_t       x, y;
        int32_t       length;   ///< hline/vline: how long; pixel: unused.
        sap_msg_colour colour;
    } sap_msg_draw_line_payload;

    /** SAP_MSG_DRAW_FILL, SAP_MSG_DRAW_FRAME, SAP_MSG_DRAW_CLIP. */
    typedef struct
    {
        sap_msg_rect  rect;
        int32_t       thickness;  ///< frame: how wide; others: unused.
        sap_msg_colour colour;
    } sap_msg_draw_rect_payload;

    /** SAP_MSG_DRAW_LINE. */
    typedef struct
    {
        int32_t       x0, y0, x1, y1;
        sap_msg_colour colour;
    } sap_msg_draw_line_to_payload;

    /** SAP_MSG_DRAW_TEXT. */
    typedef struct
    {
        int32_t       x, y;
        uint32_t      font_handle;
        sap_msg_colour foreground, background;
        uint32_t      length;      ///< Bytes of UTF-8 text that follow.
        /* char text[length] follows. */
    } sap_msg_draw_text_payload;

    /** SAP_MSG_DRAW_COPY. */
    typedef struct
    {
        sap_msg_rect  rect;
        int32_t       to_x, to_y;
        uint32_t      from_bitmap;  ///< 0 for the screen.
    } sap_msg_draw_copy_payload;

    /** SAP_MSG_DRAW_FLUSH. */
    typedef struct
    {
        sap_msg_rect  rect;
    } sap_msg_draw_flush_payload;

    /** SAP_MSG_DRAW_BITMAP_NEW. */
    typedef struct
    {
        int32_t       width, height;
    } sap_msg_bitmap_new_payload;

    /** SAP_MSG_WINDOW_CREATE. */
    typedef struct
    {
        sap_msg_rect  rect;
        uint32_t      title_length;
        /* char title[title_length] follows. */
    } sap_msg_window_create_payload;

    /** SAP_MSG_WINDOW_MOVE, SAP_MSG_WINDOW_SIZE. */
    typedef struct
    {
        uint32_t      window_handle;
        int32_t       a, b;  ///< move: x, y; size: width, height.
    } sap_msg_window_geom_payload;

    /** SAP_MSG_WINDOW_SHOW, SAP_MSG_WINDOW_TOP, SAP_MSG_WINDOW_DESTROY. */
    typedef struct
    {
        uint32_t      window_handle;
        uint32_t      show;  ///< show: whether to show; others: unused.
    } sap_msg_window_handle_payload;

    /** SAP_MSG_EVENT_WAIT. */
    typedef struct
    {
        uint32_t      milliseconds;
    } sap_msg_event_wait_payload;

    /** SAP_MSG_EVENT_WAIT answer payload: the event. */
    typedef struct
    {
        uint32_t      kind;       ///< sap_event_kind.
        uint32_t      window_handle;
        int32_t       x, y;
        uint8_t       buttons;
        uint8_t       modifiers;
        uint16_t      key;
        sap_msg_rect  rect;
        int32_t       command;
        int32_t       timer_id;
    } sap_msg_event_payload;

    /** SAP_MSG_EVENT_TIMER. */
    typedef struct
    {
        int32_t       timer_id;
        uint32_t      milliseconds;
    } sap_msg_event_timer_payload;

    /** SAP_MSG_RESOURCE_FIND. */
    typedef struct
    {
        uint32_t      type;
        int32_t       number;
    } sap_msg_resource_find_payload;

    /** SAP_MSG_DIALOG_ALERT. */
    typedef struct
    {
        int32_t       icon;
        int32_t       default_button;
        uint32_t      text_length;
        uint32_t      buttons_length;
        /* char text[text_length], char buttons[buttons_length] follow. */
    } sap_msg_dialog_alert_payload;

    /** SAP_MSG_DIALOG_RUN (D404): runs a dialog tree. The host reads the tree in the program's memory (D403),
     *  draws it, tracks its controls, and answers with the chosen exit object's value (-1 for Escape). */
    typedef struct
    {
        uint64_t tree_address;  ///< The root sap_object of the dialog tree, in the program's memory.
        int32_t  width;         ///< The screen's width.
        int32_t  height;        ///< The screen's height.
    } sap_msg_dialog_run_payload;

    /* ----- Additional payloads for MAXVIEW's compatibility layer (D402). */

    /** SAP_MSG_DRAW_GET_PIXEL. Answer payload: sap_msg_colour. */
    typedef struct
    {
        int32_t x, y;
    } sap_msg_draw_get_pixel_payload;

    /** SAP_MSG_DRAW_PATTERN_FILL, SAP_MSG_DRAW_PATTERN_FILL_OVER. */
    typedef struct
    {
        sap_msg_rect  rect;
        uint8_t       pattern[8];  ///< A byte a row, bit 7 its left pixel.
        sap_msg_colour foreground;
        sap_msg_colour background;  ///< FILL only; OVER leaves what is there.
    } sap_msg_draw_pattern_payload;

    /** SAP_MSG_DRAW_DOTTED_HLINE. */
    typedef struct
    {
        int32_t       x, y, w;
        sap_msg_colour colour;
    } sap_msg_draw_dotted_payload;

    /** SAP_MSG_DRAW_SAVE, SAP_MSG_DRAW_SAVE_SIZE. Answer: handle (SAVE) or byte count (SAVE_SIZE). */
    typedef struct
    {
        sap_msg_rect rect;
    } sap_msg_draw_save_payload;

    /** SAP_MSG_DRAW_RESTORE, SAP_MSG_DRAW_SAVE_FREE. */
    typedef struct
    {
        uint32_t     handle;
        sap_msg_rect rect;  ///< RESTORE only; FREE ignores it.
    } sap_msg_draw_restore_payload;

    /** SAP_MSG_DRAW_BITMAP_DRAW. */
    typedef struct
    {
        uint32_t      handle;  ///< From SAP_MSG_BITMAP_UPLOAD.
        int32_t       x, y;
        sap_msg_colour foreground, background;
    } sap_msg_draw_bitmap_draw_payload;

    /** SAP_MSG_FONT_UPLOAD. Answer: font handle. Glyph data follows the payload. */
    typedef struct
    {
        int32_t  height;       ///< Bytes per glyph; 256 glyphs follow.
        uint32_t glyphs_bytes; ///< 256 * height.
        /* uint8_t glyphs[glyphs_bytes] follows. */
    } sap_msg_font_upload_payload;

    /** SAP_MSG_FONT_FREE. */
    typedef struct
    {
        uint32_t handle;
    } sap_msg_font_free_payload;

    /** SAP_MSG_BITMAP_UPLOAD. Answer: bitmap handle. Mask and image data follow. */
    typedef struct
    {
        int32_t  width, height;  ///< Width a multiple of 8.
        uint32_t mask_bytes;     ///< height * (width / 8).
        uint32_t image_bytes;    ///< height * (width / 8).
        /* uint8_t mask[mask_bytes], uint8_t image[image_bytes] follow. */
    } sap_msg_bitmap_upload_payload;

    /** SAP_MSG_MENU_BAR_SET (D404): registers the program's menu tree. The host reads the tree in the program's
     *  own memory, for the .APP is mapped into the host's address space (D403); nothing is copied through the pipe.
     */
    typedef struct
    {
        uint64_t tree_address;  ///< The root sap_object of the menu tree, in the program's memory.
        int32_t  width;         ///< The screen's width.
        int32_t  height;        ///< The screen's height.
    } sap_msg_menu_bar_set_payload;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_PROTOCOL_H
