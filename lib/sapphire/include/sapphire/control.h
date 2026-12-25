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
 * The AES's object, form and menu parts (D402). Trees of objects (boxes, text, editable fields, buttons, check
 * boxes, radio buttons, lists, icons, images, a program's own drawing) with their states and flags, drawn, found
 * under the mouse and edited; menus and dialogs made from them. Grown from MAXVIEW's ui.c.
 */

#ifndef DOS64_SAPPHIRE_CONTROL_H
#define DOS64_SAPPHIRE_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/draw.h>
#include <sapphire/window.h>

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
#define SAP_OBJ_SELECTABLE 0x01  ///< Can be chosen.
#define SAP_OBJ_DEFAULT    0x02  ///< The button Enter chooses.
#define SAP_OBJ_EXIT       0x04  ///< Ends the dialog.
#define SAP_OBJ_EDITABLE   0x08  ///< Its text can be edited.
#define SAP_OBJ_RADIO_GROUP 0x10 ///< The first of a radio group.
#define SAP_OBJ_HIDDEN     0x20  ///< Not drawn.
#define SAP_OBJ_FOCUS_FIRST 0x40 ///< Takes the focus first.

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
        const char     *title;
        sap_menu_item  *items;
        int             count;
    } sap_menu;

    /** A menu bar. */
    typedef struct
    {
        sap_menu *menus;
        int       count;
        int       right;  ///< The menus from this one on are at the bar's right end.
    } sap_menubar;

    /** Creates a tree of objects from a resource. Returns NULL when the resource is not found or corrupt. */
    sap_tree *sap_control_tree_load(sap_handle *h, int resource_id);

    /** Frees a tree. */
    void sap_control_tree_free(sap_handle *h, sap_tree *t);

    /** Draws a tree in @p r of the surface. */
    void sap_control_tree_draw(sap_handle *h, sap_surface *s, sap_tree *t, sap_rect r);

    /** The object under @p x, @p y in the tree, or NULL. */
    sap_object *sap_control_tree_find(sap_handle *h, sap_tree *t, int x, int y);

    /** Edits the focused object with a key. Returns false when the key is not for it. */
    bool sap_control_tree_key(sap_handle *h, sap_tree *t, uint16_t key, uint8_t modifiers);

    /** An object's state. */
    int sap_control_get_state(sap_handle *h, sap_object *o);

    /** Sets an object's state. */
    void sap_control_set_state(sap_handle *h, sap_object *o, int state);

    /** An editable field's text. */
    const char *sap_control_get_text(sap_handle *h, sap_object *o);

    /** Sets an editable field's text. */
    void sap_control_set_text(sap_handle *h, sap_object *o, const char *text);

    /** Runs a menu bar until a command is chosen. Returns the command, or 0. */
    int sap_menu_run(sap_handle *h, sap_window *w, const sap_menubar *bar, int menu, bool by_mouse);

    /** Draws a menu bar; @p open is the open menu, or -1. */
    void sap_menu_draw(sap_handle *h, sap_surface *s, const sap_menubar *bar, int open);

    /** Runs a dialog from a tree until an exit button is chosen. Returns its index, or -1 for Esc. */
    int sap_dialog_run(sap_handle *h, sap_tree *t);

    /** An alert: an icon, text in lines separated by \n, and buttons separated by |, as "&Cancel|&Retry".
     *  Returns the button chosen, from 0, or -1 for Esc. */
    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button);

    /** The alert icons. */
#define SAP_ICON_NOTE 1  ///< Make note, and go on.
#define SAP_ICON_READ 2  ///< Read the text: help.
#define SAP_ICON_STOP 3  ///< An error.

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_CONTROL_H
