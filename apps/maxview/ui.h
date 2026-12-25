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
 * @file ui.h
 * @brief MAXVIEW's menus, windows, dialogs and alerts, as the ViewMAX User Guide describes them.
 *
 * Labels mark their underlined letter with &, as "&File", which Alt with the letter chooses. The layout, the hit
 * tests, the scroll bars' sliders and the editing of text fields are apart from the drawing and unit tested.
 */

#ifndef MAXVIEW_UI_H
#define MAXVIEW_UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sap_compat.h"
#include "sap_compat.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define UI_MENU_HEIGHT 18  ///< The menu bar's.
#define UI_LINE        16  ///< A line of text in the 8x16 font.

    /** A pattern in two colours. */
    typedef struct
    {
        gfx_pattern pattern;
        uint8_t     foreground, background;
    } ui_fill;

    /** The colours and patterns things are drawn with, which the colour schemes change. */
    typedef struct
    {
        uint8_t text, paper;        ///< Text, and the white of windows, menus and dialogs' insides.
        uint8_t mnemonic;           ///< The bar under an underlined letter.
        uint8_t highlight, shadow;  ///< The light and dark edges of raised things.
        ui_fill desktop;            ///< Between the windows.
        ui_fill face;               ///< Raised things: buttons, boxes, sliders, dialogs' frames.
        ui_fill title;              ///< An active window's title bar.
        ui_fill inactive;           ///< Other windows' title bars, under a white checker that dims them.
        ui_fill info;               ///< Information lines.
        ui_fill track;              ///< Scroll bars, under the slider.
        ui_fill dialog_title;       ///< A dialog's title bar.
    } ui_theme;

    /** What drawing needs, and what the user prefers. */
    typedef struct
    {
        gfx_surface    *g;
        const gfx_font *font;
        ui_theme        theme;
        bool            click_menus;  ///< Menus drop down when their title is clicked, not touched.
        void (*present)(gfx_rect r);  ///< Shows what was drawn; NULL in the tests.
    } ui;

    /** The default theme, ViewMAX's Colour scheme: blue desktop, cyan and grey raised things, black on white. */
    ui_theme ui_default_theme(void);

    // ----- Labels

    /** @p label without its &, into @p out; @p underline gets the index of the underlined letter, or -1. */
    size_t ui_label(const char *label, char *out, size_t size, int *underline);

    /** The underlined letter of @p label, in upper case, or 0. */
    char ui_mnemonic(const char *label);

    /** Pixels @p label takes across. */
    int ui_label_width(const char *label);

    /** Draws @p label with its letter underlined; returns the x after it. */
    int ui_label_draw(ui *u, int x, int y, const char *label, uint8_t colour);

    /** The letter Alt with a key gives, in upper case, or 0. */
    char ui_alt_letter(uint16_t key, unsigned shift);

    // ----- Menus

    typedef struct
    {
        const char *label;  ///< NULL for a separator.
        int         command;
        bool        enabled;
    } ui_item;

    typedef struct
    {
        const char *title;
        ui_item    *items;
        int         count;
    } ui_menu;

    typedef struct
    {
        ui_menu *menus;
        int      count;
        int      right;  ///< The menus from this one on are at the bar's right end, as ViewMAX's own menu.
        int      width;  ///< The bar's, the screen's.
    } ui_menubar;

    gfx_rect ui_menubar_title(const ui_menubar *bar, int menu);
    gfx_rect ui_menu_box(const ui_menubar *bar, int menu);
    gfx_rect ui_menu_item_rect(const ui_menubar *bar, int menu, int item);

    /** The menu whose title is at @p x, @p y, or -1. */
    int ui_menubar_at(const ui_menubar *bar, int x, int y);

    /** The item of an open menu at @p x, @p y, separators and dimmed ones included, or -1. */
    int ui_menu_item_at(const ui_menubar *bar, int menu, int x, int y);

    /** The menu with the underlined letter @p letter, or -1. */
    int ui_menubar_find(const ui_menubar *bar, char letter);

    void ui_menubar_draw(ui *u, const ui_menubar *bar, int open);

    /**
     * Opens menu @p menu and runs it until a command is chosen or the menu is left: by the mouse when @p by_mouse, by
     * the keyboard otherwise. Returns the command, or 0.
     */
    int ui_menu_run(ui *u, const ui_menubar *bar, int menu, bool by_mouse);

    // ----- Windows

    /** What a scroll bar shows: @p first of @p total lines, @p visible at once. */
    typedef struct
    {
        int total, visible, first;
    } ui_scroll;

    typedef enum
    {
        UI_NOWHERE,
        UI_TITLE,
        UI_CLOSE,
        UI_RESIZE,
        UI_INFO,
        UI_UP,
        UI_DOWN,
        UI_PAGE_UP,
        UI_PAGE_DOWN,
        UI_VSLIDER,
        UI_LEFT,
        UI_RIGHT,
        UI_PAGE_LEFT,
        UI_PAGE_RIGHT,
        UI_HSLIDER,
        UI_CONTENT
    } ui_part;

    typedef struct
    {
        gfx_rect    r;
        const char *title;
        const char *info;  ///< The information line under the title, or NULL for none.
        bool        active;
        bool        close, resize;  ///< Its boxes.
        bool        vbar, hbar;     ///< Its scroll bars.
        ui_scroll   v, h;
    } ui_window;

    /** Where a window shows its contents. */
    gfx_rect ui_window_content(const ui_window *w);

    ui_part ui_window_part(const ui_window *w, int x, int y);

    /** Where a scroll bar's slider is in a @p track pixels long, and how long it is. */
    void ui_slider(int track, ui_scroll s, int *start, int *length);

    /** The first line a slider dragged to @p start shows. */
    int ui_slider_first(int track, ui_scroll s, int start);

    /** Draws a window's frame, title, information line and scroll bars; its contents are the caller's. */
    void ui_window_draw(ui *u, const ui_window *w);

    // ----- Text fields

    typedef struct
    {
        char text[80];
        int  length, cursor;
        int  max;  ///< Characters it takes, at most 79.
    } ui_field;

    void ui_field_set(ui_field *f, const char *text, int max);

    /** Edits the field with a key: characters, Backspace, Ctrl+Backspace, Delete, the arrows, Home and End. False when
     *  the key is not for it. */
    bool ui_field_key(ui_field *f, uint16_t key, unsigned shift);

    // ----- Dialogs

    typedef enum
    {
        UI_TEXT,    ///< A label.
        UI_FIELD,   ///< A text field, after its label.
        UI_BUTTON,  ///< An exit button.
        UI_CHECK,   ///< A check box, value 0 or 1.
        UI_RADIO,   ///< A radio button of group @c group, value 1 for the chosen one.
        UI_GROUP,   ///< A frame round other controls, its label on its top line.
        UI_ICON,    ///< An alert's icon, value UI_ICON_*.
        UI_LIST,    ///< A list box, value the line chosen or -1; a double click chooses the default button. With a
                    ///< label, it is drawn as a window: the label in its title bar, over an information line.
        UI_PANEL    ///< A framed panel in the desktop's pattern, which other controls are drawn on.
    } ui_kind;

#define UI_DEFAULT  0x01  ///< The button Enter chooses: a thicker border.
#define UI_DISABLED 0x02  ///< Dimmed, and not chosen.

#define UI_ICON_NOTE 1  ///< Make note, and go on.
#define UI_ICON_READ 2  ///< Read the text: help.
#define UI_ICON_STOP 3  ///< An error.

    typedef struct
    {
        ui_kind            kind;
        int                x, y, w, h;  ///< In the dialog, from its inside's top left.
        const char        *label;
        int                value;
        int                flags;
        int                group;
        ui_field          *field;
        const char *const *lines;  ///< A list box's lines.
        int                count;  ///< How many.
        int                top;    ///< The first shown.
        /** Draws a list box's line @p line in @p r, the whole of the window it is drawn as, its title the line's
         *  text: one line a page, as the Configure Application dialog's icon sets. NULL for lines of text. */
        void (*paint)(ui *u, gfx_rect r, int line);
    } ui_control;

    typedef struct ui_dialog
    {
        const char *title;  ///< NULL for an alert, which has none.
        int         w, h;   ///< Of its inside.
        ui_control *controls;
        int         count;
        const char *help;  ///< The help alert's text, lines separated by \n; NULL for no ? button.
        /** Called when a list box's chosen line changes, with its index; it may change the theme, which the dialog
         *  is drawn with. NULL for none. */
        void (*changed)(ui *u, struct ui_dialog *d, int control);
        void *data;  ///< For changed.
    } ui_dialog;

    /** Runs a dialog until an exit button is chosen; returns its index in the controls, or -1 for Esc. */
    int ui_dialog_run(ui *u, ui_dialog *d);

    /**
     * An alert: an icon, text in lines separated by \n, and buttons separated by |, as "&Cancel|&Retry", the
     * @p default_button one the default. Returns the button chosen, from 0, or -1 for Esc.
     */
    int ui_alert(ui *u, int icon, const char *text, const char *buttons, int default_button);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_UI_H