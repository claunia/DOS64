// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file control.h
 * @brief Sapphire's controls: trees of objects, menus, dialogs, alerts.
 *
 * The AES's object, form and menu parts (D402), grown from MAXVIEW's ui.c. These are the components inside
 * SAPPHIRE.EXE, the host. Programs never include this header; they use the bindings in the SDK.
 */

#ifndef DOS64_SAPPHIRE_CONTROL_H
#define DOS64_SAPPHIRE_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include "sap_draw.h"
#include "sap_window.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The kinds of object in a tree (D344). */
    typedef enum
    {
        SAP_OBJ_BOX,     ///< A box that groups other objects.
        SAP_OBJ_TEXT,    ///< A label.
        SAP_OBJ_FIELD,   ///< An editable text field.
        SAP_OBJ_BUTTON,  ///< A push button.
        SAP_OBJ_CHECK,   ///< A check box.
        SAP_OBJ_RADIO,   ///< A radio button.
        SAP_OBJ_LIST,    ///< A list box.
        SAP_OBJ_ICON,    ///< An icon from the .icon section.
        SAP_OBJ_IMAGE,   ///< An image from the .rsrc section.
        SAP_OBJ_FRAME,   ///< A frame round other objects, its label on its top line.
        SAP_OBJ_USER     ///< The program's own drawing.
    } sap_obj_kind;

    /** Object flags (D344). */
#define SAP_OBJ_SELECTABLE   0x01  ///< Can be chosen.
#define SAP_OBJ_DEFAULT      0x02  ///< The button Enter chooses.
#define SAP_OBJ_EXIT         0x04  ///< Ends the dialog.
#define SAP_OBJ_EDITABLE     0x08  ///< Its text can be edited.
#define SAP_OBJ_RADIO_GROUP  0x10  ///< The first of a radio group.
#define SAP_OBJ_HIDDEN       0x20  ///< Not drawn.
#define SAP_OBJ_FOCUS_FIRST  0x40  ///< Takes the focus first.

    /** Object states (D344). */
#define SAP_OBJ_SELECTED  0x01
#define SAP_OBJ_CHECKED   0x02
#define SAP_OBJ_DISABLED  0x04
#define SAP_OBJ_FOCUSED   0x08

    /** An object in a tree. */
    typedef struct sap_object sap_object;

    /** A tree of objects: a dialog, a form, a toolbar. */
    typedef struct sap_tree sap_tree;

    /** A menu item. */
    typedef struct
    {
        const char *label;   ///< NULL for a separator. & marks the underlined letter.
        int         command; ///< The command number the program is sent.
        bool        enabled;
        bool        checked;
    } sap_menu_item;

    /** A menu: a title and its items. */
    typedef struct
    {
        const char    *title;
        sap_menu_item *items;
        int            count;
    } sap_menu;

    /** A menu bar. */
    typedef struct
    {
        sap_menu *menus;
        int       count;
        int       right;  ///< The menus from this one on are at the bar's right end.
    } sap_menubar;

    /** The colours and patterns things are drawn with, which the themes change (D269). */
    typedef struct
    {
        sap_colour  text, paper;        ///< Text, and the white of windows, menus and dialogs' insides.
        sap_colour  mnemonic;           ///< The bar under an underlined letter.
        sap_colour  highlight, shadow;  ///< The light and dark edges of raised things.
        sap_pattern desktop_pattern;    ///< Between the windows.
        sap_colour  desktop_fg, desktop_bg;
        sap_pattern face_pattern;       ///< Raised things: buttons, boxes, sliders, dialogs' frames.
        sap_colour  face_fg, face_bg;
        sap_pattern title_pattern;      ///< An active window's title bar.
        sap_colour  title_fg, title_bg;
        sap_pattern inactive_pattern;   ///< Other windows' title bars.
        sap_colour  inactive_fg, inactive_bg;
        sap_pattern info_pattern;       ///< Information lines.
        sap_colour  info_fg, info_bg;
        sap_pattern track_pattern;      ///< Scroll bars, under the slider.
        sap_colour  track_fg, track_bg;
    } sap_theme;

    /** The default theme, ViewMAX's Colour scheme: blue desktop, cyan and grey raised things, black on white. */
    sap_theme sap_theme_default(void);

    /** @p label without its &, into @p out; @p underline gets the index of the underlined letter, or -1. */
    size_t sap_label(const char *label, char *out, size_t size, int *underline);

    /** The underlined letter of @p label, in upper case, or 0. */
    char sap_mnemonic(const char *label);

    /** Pixels @p label takes across in the 8-pixel font. */
    int sap_label_width(const char *label);

    /** An editable text field. */
    typedef struct
    {
        char text[80];
        int  length, cursor;
        int  max;  ///< Characters it takes, at most 79.
    } sap_field;

    void sap_field_set(sap_field *f, const char *text, int max);

    /** Edits the field with a key: characters, Backspace, Ctrl+Backspace, Delete, the arrows, Home and End.
     *  False when the key is not for it. */
    bool sap_field_key(sap_field *f, uint16_t key, unsigned shift);

    /** Where a menu bar's title is. */
    sap_rect sap_menubar_title(const sap_menubar *bar, int menu, int width);

    /** Where an open menu's box is. */
    sap_rect sap_menu_box(const sap_menubar *bar, int menu, int width);

    /** Where a menu item is. */
    sap_rect sap_menu_item_rect(const sap_menubar *bar, int menu, int item, int width);

    /** The menu whose title is at @p x, @p y, or -1. */
    int sap_menubar_at(const sap_menubar *bar, int x, int y, int width);

    /** The item of an open menu at @p x, @p y, separators and dimmed ones included, or -1. */
    int sap_menu_item_at(const sap_menubar *bar, int menu, int x, int y, int width);

    /** The menu with the underlined letter @p letter, or -1. */
    int sap_menubar_find(const sap_menubar *bar, char letter);

    /** Draws the menu bar on @p s; @p open is the menu shown open, or -1. @p width is the bar's width. */
    void sap_menubar_draw(sap_surface *s, const sap_bitmap_font *font, const sap_theme *theme,
                          const sap_menubar *bar, int width, int open);

    /** The letter Alt with a key gives, in upper case, or 0. */
    char sap_alt_letter(uint16_t key, unsigned shift);

    /**
     * Runs a menu on the host's own event queue: draws the bar and the open menu, reads events until a command is
     * chosen or the menu is left, and returns the command (0 for none). @p queue is the host's event queue,
     * @p screen the surface to draw on, @p width by @p height its size, @p present called after drawing.
     * @p poll is called to fill @p queue when it is empty, with @p poll_ctx; the host backend's hardware poll.
     */
    int sap_menu_run_host(sap_surface *screen, const sap_bitmap_font *font, const sap_theme *theme,
                          const sap_menubar *bar, int width, int height, int menu, bool by_mouse, bool click_menus,
                          sap_event_queue *queue, void (*poll)(sap_event_queue *q, void *ctx), void *poll_ctx,
                          void (*present)(sap_rect));

    /** The alert icons. */
#define SAP_ICON_NOTE 1  ///< Make note, and go on.
#define SAP_ICON_READ 2  ///< Read the text: help.
#define SAP_ICON_STOP 3  ///< An error.

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_CONTROL_H
