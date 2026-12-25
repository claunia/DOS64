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
 * The AES's object, form and menu parts (D344, D402, D404), grown from MAXVIEW's ui.c. These are the components
 * inside SAPPHIRE.EXE, the host. Programs never include this header; they use the bindings in the SDK, which share
 * the sap_object definition with this one: the host reads the program's trees in the program's own memory (D403).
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

    /* ----- The object tree (D344): shared with the SDK's <sapphire/control.h>. */

    /** The kinds of object in a tree (D344). */
    typedef enum
    {
        SAP_OBJ_BOX,     ///< A box that groups other objects; draws its fill and frame.
        SAP_OBJ_TEXT,    ///< A label; value is the command sent when chosen, 0 for none.
        SAP_OBJ_FIELD,   ///< An editable text field; value is the longest length.
        SAP_OBJ_BUTTON,  ///< A push button; value is the command sent when chosen.
        SAP_OBJ_CHECK,   ///< A check box; state SAP_OBJ_STATE_CHECKED is its value.
        SAP_OBJ_RADIO,   ///< A radio button; flags SAP_OBJ_FLAG_RADIO_GROUP starts a group.
        SAP_OBJ_LIST,    ///< A list box; text is its strings, separated by \n.
        SAP_OBJ_ICON,    ///< An icon from the .icon section; value is its number.
        SAP_OBJ_IMAGE,   ///< An image from the .rsrc section; value is its number.
        SAP_OBJ_FRAME,   ///< A frame round other objects, its text on its top line.
        SAP_OBJ_USER     ///< The program's own drawing; the host sends SAP_EVENT_USER_DRAW.
    } sap_obj_kind;

    /** Object flags (D344). */
#define SAP_OBJ_FLAG_SELECTABLE   0x01
#define SAP_OBJ_FLAG_DEFAULT      0x02
#define SAP_OBJ_FLAG_EXIT         0x04
#define SAP_OBJ_FLAG_EDITABLE     0x08
#define SAP_OBJ_FLAG_RADIO_GROUP  0x10
#define SAP_OBJ_FLAG_HIDDEN       0x20
#define SAP_OBJ_FLAG_FOCUS_FIRST  0x40
#define SAP_OBJ_FLAG_SEPARATOR    0x80

    /** Object states (D344). */
#define SAP_OBJ_STATE_SELECTED  0x01
#define SAP_OBJ_STATE_CHECKED   0x02
#define SAP_OBJ_STATE_DISABLED  0x04
#define SAP_OBJ_STATE_FOCUSED   0x08

    /** An object in a tree (D344). Shared with the SDK; the host reads the program's trees in its memory. */
    typedef struct sap_object
    {
        struct sap_object *next;
        struct sap_object *child;
        struct sap_object *last;
        int               kind;
        int               flags;
        int               state;
        int               x, y;
        int               w, h;
        const char       *text;
        uintptr_t         value;
        uint16_t          key;
        uint8_t           modifiers;
        uint8_t           reserved;
    } sap_object;

    /* ----- The theme (D269): host-side. */

    /** The colours and patterns things are drawn with, which the themes change (D269). */
    typedef struct
    {
        sap_colour  text, paper;
        sap_colour  mnemonic;
        sap_colour  highlight, shadow;
        sap_pattern desktop_pattern;
        sap_colour  desktop_fg, desktop_bg;
        sap_pattern face_pattern;
        sap_colour  face_fg, face_bg;
        sap_pattern title_pattern;
        sap_colour  title_fg, title_bg;
        sap_pattern inactive_pattern;
        sap_colour  inactive_fg, inactive_bg;
        sap_pattern info_pattern;
        sap_colour  info_fg, info_bg;
        sap_pattern track_pattern;
        sap_colour  track_fg, track_bg;
    } sap_theme;

    /** The default theme, ViewMAX's Colour scheme: blue desktop, cyan and grey raised things, black on white. */
    sap_theme sap_theme_default(void);

    /* ----- Labels (host-side helpers). */

    /** @p label without its &, into @p out; @p underline gets the index of the underlined letter, or -1. */
    size_t sap_label(const char *label, char *out, size_t size, int *underline);

    /** The underlined letter of @p label, in upper case, or 0. */
    char sap_mnemonic(const char *label);

    /** Pixels @p label takes across in @p font. */
    int sap_label_width(const sap_font *font, const char *label);

    /** The letter Alt with a key gives, in upper case, or 0. */
    char sap_alt_letter(uint16_t key, unsigned shift);

    /* ----- Tree walking (host-side): draw, hit-test, measure. */

    /** Draws a tree on @p s, from @p obj and its children, at the absolute position @p x, @p y. */
    void sap_tree_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                       const sap_object *obj, int x, int y);

    /** Finds the innermost selectable object at @p x, @p y in the tree from @p obj, whose absolute position is
     *  @p ox, @p oy. Returns NULL when none is there. */
    sap_object *sap_tree_find(sap_object *obj, int ox, int oy, int x, int y);

    /** The absolute position of @p obj, walking up its parents from the tree's root at @p root_x, @p root_y.
     *  TODO(D404): the tree needs parent pointers or a walk from the root; for now, trees are walked from the root. */
    void sap_tree_offset(const sap_object *root, const sap_object *obj, int root_x, int root_y, int *x, int *y);

    /* ----- Menu bar geometry (host-side), from a menu tree. */

    /** The menu titles of a menu bar tree: the root's children. */
    int sap_menu_bar_count(const sap_object *bar);

    /** The @p index th menu title of a menu bar tree. */
    sap_object *sap_menu_bar_title(sap_object *bar, int index);

    /** The pull-down tree of the @p index th menu title. */
    sap_object *sap_menu_bar_pulldown(sap_object *bar, int index);

    /** Where the @p index th menu title is drawn, in a bar @p width wide, with @p font's metrics. */
    sap_rect sap_menu_title_rect(const sap_font *font, sap_object *bar, int index, int width);

    /** The menu title whose rectangle holds @p x, @p y, or -1. */
    int sap_menu_bar_at(const sap_font *font, sap_object *bar, int x, int y, int width);

    /** Draws a menu bar tree on @p s; @p open is the index of the open menu, or -1. */
    void sap_menu_bar_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                           sap_object *bar, int width, int open);

    /** Draws an open pull-down menu on @p s. */
    void sap_menu_pulldown_draw(sap_surface *s, const sap_font *font, const sap_theme *theme,
                                sap_object *bar, int index, int width, int selected);

    /** Draws a window's frame: title bar, close and size boxes, borders, scroll bars and information line.
     *  @p active says whether the window is the top one (its title is highlighted). The content area is left
     *  for the program to draw (D402). Declared here, beside the theme, which it needs. */
    void sap_window_draw(sap_surface *s, const sap_window *w, const sap_font *font,
                         const sap_theme *theme, bool active);

    /* ----- Text fields (host-side). */

    /** An editable text field. */
    typedef struct
    {
        char text[80];
        int  length, cursor;
        int  max;
    } sap_field;

    void sap_field_set(sap_field *f, const char *text, int max);
    bool sap_field_key(sap_field *f, uint16_t key, unsigned shift);

    /* ----- List boxes (host-side). */

    /** A list box's state. The object's text holds the lines, separated by \n.
     *  When paint is not NULL, the host calls it for each visible line instead of drawing the text. */
    typedef struct
    {
        int top;       ///< The first visible line.
        int selected;  ///< The selected line, or -1 for none.
        void (*paint)(int x, int y, int w, int h, int line, void *data);
        void *paint_data;
    } sap_list;

    /* ----- Alert icons. */

#define SAP_ICON_NOTE 1
#define SAP_ICON_READ 2
#define SAP_ICON_STOP 3

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_CONTROL_H
