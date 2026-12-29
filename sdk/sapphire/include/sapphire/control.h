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
 * @brief Sapphire's controls, as programs see them: trees of objects, menus, dialogs, alerts (D344, D402, D404).
 *
 * The AES's object, form and menu parts. Everything the host draws for a program — a menu bar, a pull-down menu, a
 * dialog, a toolbar, an alert — is a tree of objects, and the host walks the tree to draw it, to find what the
 * pointer is over, and to edit what the keys type. The program builds the tree in its own memory; the host reads it
 * there, for the .APP is mapped into the host's address space (D403).
 *
 * The types (sap_object, sap_obj_kind, sap_field, sap_list) are defined here; the host shares them (D403).
 */

#ifndef DOS64_SDK_SAPPHIRE_CONTROL_H
#define DOS64_SDK_SAPPHIRE_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The kinds of object in a tree (D344). */
    typedef enum
    {
        SAP_OBJ_BOX,     ///< A box that groups other objects; draws its fill and frame.
        SAP_OBJ_TEXT,    ///< A label; value is the command sent when chosen, 0 for none.
        SAP_OBJ_FIELD,   ///< An editable text field; value points to a sap_field in the program's memory.
        SAP_OBJ_BUTTON,  ///< A push button; value is the command sent when chosen.
        SAP_OBJ_CHECK,   ///< A check box; state SAP_OBJ_STATE_CHECKED is its value.
        SAP_OBJ_RADIO,   ///< A radio button; flags SAP_OBJ_FLAG_RADIO_GROUP starts a group.
        SAP_OBJ_LIST,    ///< A list box; text is its strings, separated by \n.
        SAP_OBJ_ICON,    ///< An icon from the .icon section; value is its number.
        SAP_OBJ_IMAGE,   ///< An image from the .rsrc section; value is its number.
        SAP_OBJ_FRAME,   ///< A frame round other objects, its text on its top line.
        SAP_OBJ_USER,    ///< The program's own drawing; the host sends SAP_EVENT_USER_DRAW.
        SAP_OBJ_COMBO    ///< A combo box; text is its strings, separated by \n; value points to a sap_combo (D490).
    } sap_obj_kind;

    /** Object flags (D344). */
#define SAP_OBJ_FLAG_SELECTABLE   0x01  ///< Can be chosen.
#define SAP_OBJ_FLAG_DEFAULT      0x02  ///< The button Enter chooses.
#define SAP_OBJ_FLAG_EXIT         0x04  ///< Ends the dialog.
#define SAP_OBJ_FLAG_EDITABLE     0x08  ///< Its text can be edited.
#define SAP_OBJ_FLAG_RADIO_GROUP  0x10  ///< The first of a radio group.
#define SAP_OBJ_FLAG_HIDDEN       0x20  ///< Not drawn.
#define SAP_OBJ_FLAG_FOCUS_FIRST  0x40  ///< Takes the focus first.
#define SAP_OBJ_FLAG_SEPARATOR    0x80  ///< A menu separator (SAP_OBJ_BOX with no text).
#define SAP_OBJ_APP_MENU          0x100  ///< The application-name menu title, laid out at the right end, separated (D415).
#define SAP_OBJ_FLAG_SECRET       0x200  ///< A field that shows a star per character, never its text (D431).
#define SAP_OBJ_FLAG_HELP         0x400  ///< The dialog's help button: F1 works it whatever its label (D433).
#define SAP_OBJ_FLAG_TAB          0x800  ///< A button drawn as a tab; SAP_OBJ_STATE_CHECKED is the open one (D438).

    /** Object states (D344). */
#define SAP_OBJ_STATE_SELECTED  0x01
#define SAP_OBJ_STATE_CHECKED   0x02  ///< A check box, round button or tab's value; a menu item's tick (D468).
#define SAP_OBJ_STATE_DISABLED  0x04
#define SAP_OBJ_STATE_FOCUSED   0x08

    /** A push button's standard size (D437): never smaller, and wider when its label needs the room. */
#define SAP_BUTTON_MIN_W  72  ///< The least width.
#define SAP_BUTTON_MIN_H  22  ///< The least height.
#define SAP_BUTTON_PAD    8   ///< The least room between the label and each side border.
#define SAP_BUTTON_GAP    8   ///< The room between two buttons of a row.
#define SAP_BUTTON_MARGIN 8   ///< The least paper between a button and its container's right and bottom borders.

    /** Where a dialog's children end at most, in a root box w wide and h high: a button row ends at
     *  SAP_DIALOG_RIGHT(w) and at SAP_DIALOG_BOTTOM(h). The host puts the white panel of the controls and the
     *  face around it, with the button row, from these (D441). */
#define SAP_DIALOG_RIGHT(w)  ((w) - 19)
#define SAP_DIALOG_BOTTOM(h) ((h) - 15)

    /** An object in a tree (D344). The program builds trees of these in its own memory; the host reads them there.
     *  Position and size are relative to the parent, in pixels. */
    struct sap_object
    {
        struct sap_object *next;    ///< The next sibling, NULL for none.
        struct sap_object *child;   ///< The first child, NULL for none.
        struct sap_object *last;    ///< The last child, NULL for none.
        int               kind;     ///< SAP_OBJ_*.
        int               flags;    ///< SAP_OBJ_FLAG_*.
        int               state;    ///< SAP_OBJ_STATE_*, which the host changes as the user interacts.
        int               x, y;     ///< Position relative to the parent's content origin.
        int               w, h;     ///< Size.
        const char       *text;     ///< UTF-8 label; & marks the underlined letter; NULL for none.
        uintptr_t         value;    ///< The kind's value: a command, an icon or image number, a field's length.
        uint16_t          key;      ///< The shortcut key that chooses it, 0 for none.
        uint8_t           modifiers;///< SAP_MOD_* with the key.
        uint8_t           reserved;
    };

    /** An editable text field, for SAP_OBJ_FIELD objects. The program allocates one of these, initializes it, and
     *  sets the object's value to point to it. The host reads and edits it in the program's memory (D403). */
    typedef struct
    {
        char text[80];  ///< The text, NUL-terminated.
        int  length;   ///< The current length, without the NUL.
        int  cursor;   ///< The cursor position, 0 to length.
        int  max;      ///< The longest length the field takes.
    } sap_field;

    /** A list box's state, for SAP_OBJ_LIST objects. The program allocates one of these, initializes it, and sets
     *  the object's value to point to it. The object's text holds the lines, separated by \n. The host reads and
     *  updates this in the program's memory (D403).
     *
     *  When @p paint is not NULL, the host calls it for each visible line instead of drawing the text itself. The
     *  callback runs in the program's memory (D403) and draws through the sap_draw_* bindings. A list whose lines
     *  are taller than the font's height (an icon per line, say) sets @p line_h, and every line's cell is that
     *  many pixels tall (D413). */
    typedef struct
    {
        int top;       ///< The first visible line.
        int selected;  ///< The selected line, or -1 for none.
        int line_h;    ///< A line's cell height in pixels, or 0 for the font's height (D413).
        /** Custom painter for a line. @p x, @p y, @p w, @p h are the absolute screen coordinates of the line's
         *  cell; @p line is the line's index; @p data is this struct's paint_data. The callback draws through the
         *  sap_draw_* bindings using the program's own sap_handle. */
        void (*paint)(int x, int y, int w, int h, int line, void *data);
        void *paint_data;  ///< Passed to paint as its last argument.
    } sap_list;

    /** A combo box's state, for SAP_OBJ_COMBO objects (D490). The program allocates one of these, initializes it,
     *  and sets the object's value to point to it. The object's text holds the lines to choose from, separated by
     *  \n. The host shows the chosen line with a button beside it, drops the list of the lines when the button is
     *  pressed, and updates this in the program's memory (D403).
     *
     *  With SAP_OBJ_FLAG_EDITABLE the user may also type a text that is none of the lines: the text is then in
     *  @p field, to which a chosen line is copied, and @p selected is -1 while it is no line. */
    typedef struct
    {
        int       selected;  ///< The chosen line, from 0, or -1 for none.
        int       rows;      ///< The most lines the dropped list shows at once, or 0 for eight.
        sap_field field;     ///< An editable combo box's text; unused otherwise.
    } sap_combo;

    /** Registers the program's menu bar with the host (D404). @p tree is the root of the program's menu tree, which
     *  the host reads in the program's memory and keeps until replaced or the program ends. The host draws the bar
     *  and its pull-down menus and sends SAP_EVENT_MENU with the chosen item's value as e.command. */
    void sap_menu_bar_set(sap_handle *h, const sap_object *tree);

    /** Runs a dialog from a tree until an exit object is chosen. @p tree is the root, in the program's memory.
     *  Returns the chosen object's value, or -1 for Escape. The host draws the dialog, edits its fields, and tracks
     *  its buttons. The root's w and h are the content area: the host frames it, draws the root's text as a title
     *  strip above it, and draws the children inside it at its origin + 8 across and + 4 down, so the program
     *  lays them out within w by h without knowing the host's font metrics. */
    int sap_dialog_run(sap_handle *h, sap_object *tree);

    /** An alert: an icon, text in lines separated by \n, and buttons separated by |, as "&Cancel|&Retry".
     *  Returns the button chosen, from 0, or -1 for Escape. */
    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button);

    /** The alert icons. */
#define SAP_ICON_NOTE 1  ///< Make note, and go on.
#define SAP_ICON_READ 2  ///< Read the text: help.
#define SAP_ICON_STOP 3  ///< An error.

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_CONTROL_H
