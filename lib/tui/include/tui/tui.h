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
 * @file tui.h
 * @brief The text-mode user interface DOS64's programs share: screens, menus, dialogs and message boxes.
 *
 * Programs draw into a screen of character cells, which a backend shows and feeds with events: DOS64's backend, in
 * backend/dos64.c, writes to the text screen and reads the keyboard and the mouse; the tests' backend keeps the cells
 * and plays back events. The look and the keys are MS-DOS 6's EDIT and ScanDisk: a menu bar that Alt or F10 opens,
 * pull-down menus, dialogs with buttons, fields, check boxes, radio buttons and lists, moved through with Tab,
 * Shift-Tab and Alt with each control's letter, marked in labels with an ampersand ("&File").
 */

#ifndef DOS64_TUI_TUI_H
#define DOS64_TUI_TUI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    // ----- Events

    /** Keys: characters are themselves (Enter 13, Esc 27, Tab 9, Backspace 8); the others are above 255. */
    enum
    {
        TUI_KEY_UP = 0x100,
        TUI_KEY_DOWN,
        TUI_KEY_LEFT,
        TUI_KEY_RIGHT,
        TUI_KEY_HOME,
        TUI_KEY_END,
        TUI_KEY_PAGE_UP,
        TUI_KEY_PAGE_DOWN,
        TUI_KEY_INSERT,
        TUI_KEY_DELETE,
        TUI_KEY_BACKTAB,  ///< Shift-Tab.
        TUI_KEY_ALT,      ///< Alt pressed and let go alone: opens the menu bar.
        TUI_KEY_F1,       ///< F1 to F12 follow in order.
        TUI_KEY_F12 = TUI_KEY_F1 + 11,
    };

#define TUI_MOD_SHIFT 0x01
#define TUI_MOD_CTRL  0x02
#define TUI_MOD_ALT   0x04

#define TUI_MOUSE_LEFT   0x01
#define TUI_MOUSE_RIGHT  0x02
#define TUI_MOUSE_MIDDLE 0x04

    typedef enum
    {
        TUI_EVENT_NONE,
        TUI_EVENT_KEY,
        TUI_EVENT_MOUSE,  ///< A button pressed, let go or held, the pointer moved, or the wheel turned.
    } tui_event_kind;

    /**
     * An event. A mouse event is in the cell at row and column, with the buttons down after it; it presses or lets go
     * of buttons, or moves the pointer to another cell (a drag with buttons down), or turns the wheel, or with repeat,
     * says that buttons are still held where they were, a few times a second, as scroll bar arrows want.
     */
    typedef struct
    {
        tui_event_kind kind;
        uint16_t       key;           ///< TUI_EVENT_KEY: a character or TUI_KEY_*; with Alt, the letter in capitals.
        uint8_t        modifiers;     ///< TUI_MOD_*; for the mouse, the keys held.
        uint8_t        buttons;       ///< TUI_EVENT_MOUSE: the buttons down, TUI_MOUSE_*.
        uint8_t        pressed;       ///< TUI_EVENT_MOUSE: the buttons this event pressed.
        uint8_t        released;      ///< TUI_EVENT_MOUSE: the buttons this event let go of.
        int8_t         wheel;         ///< TUI_EVENT_MOUSE: wheel steps, towards the user (down) when positive.
        bool           double_click;  ///< TUI_EVENT_MOUSE: the left button pressed twice quickly on the same cell.
        bool           repeat;        ///< TUI_EVENT_MOUSE: buttons still held.
        uint16_t       row, column;
    } tui_event;

    // ----- The screen

    /** How a screen reaches the display and the keyboard. */
    typedef struct
    {
        /** Shows rows @p top to @p top + @p count - 1 of @p cells (character | attribute << 8, @p columns a row). */
        void (*present)(void *context, const uint16_t *cells, unsigned columns, unsigned top, unsigned count);

        /** The next event; without @p wait, false at once when there is none. */
        bool (*next_event)(void *context, tui_event *event, bool wait);

        /** Places the text cursor, or hides it. */
        void (*cursor)(void *context, unsigned row, unsigned column, bool visible);

        void *(*allocate)(size_t size);
        void (*free)(void *pointer);
        void *context;

        /**
         * What shows code page 437's characters 0x80 to 0xFF (boxes, lines, shades, blocks, the check mark and the
         * others the library and its programs draw) on this display, from 0x80; NULL when they are themselves, in code
         * page 437. Another code page gives its own byte for the same character, or the nearest it has, or ASCII: a
         * double-byte one has none of the lines among its single bytes (D056).
         */
        const uint8_t *glyphs;

        /**
         * The ranges of lead bytes of the display's double-byte code page, first and last, ending with 0, 0; NULL in a
         * single-byte one. A lead byte and the byte after it are one character two cells wide (D056), which text and
         * fields keep whole.
         */
        const uint8_t *lead_bytes;
    } tui_backend;

    /** The attributes of everything the library draws. */
    typedef struct
    {
        uint8_t desktop;
        uint8_t menu_bar, menu_hotkey, menu_selected, menu_selected_hotkey, menu_disabled;
        uint8_t dialog, dialog_hotkey, dialog_title;
        uint8_t button, button_hotkey, button_focused;
        uint8_t field, field_focused;
        uint8_t list, list_selected;
        uint8_t progress, progress_done;
        uint8_t status, status_hotkey;
        uint8_t shadow;  ///< What shadows turn the cells they fall on into, keeping their characters.
        uint8_t error, error_hotkey;
    } tui_theme;

    /** MS-DOS 6's colours, and a scheme for monochrome screens (MS-DOS's /B and /MONO). */
    extern const tui_theme tui_theme_dos;
    extern const tui_theme tui_theme_mono;

    typedef struct
    {
        int row, column, rows, columns;
    } tui_rect;

    typedef struct
    {
        unsigned         columns, rows;
        uint16_t        *cells;
        const tui_theme *theme;
        tui_backend      backend;
        int              dirty_top, dirty_bottom;  ///< Rows changed since the last flush; top > bottom when none.
    } tui_screen;

    /** Sets up a screen of @p columns x @p rows; the cells come from the backend's allocate. False without memory. */
    bool tui_open(tui_screen *screen, unsigned columns, unsigned rows, const tui_backend *backend,
                  const tui_theme *theme);
    void tui_close(tui_screen *screen);

    /** Shows what changed. Every function that waits for the user flushes first. */
    void tui_flush(tui_screen *screen);

    /** Waits for the next event, @p wait false to only look. */
    bool tui_event_next(tui_screen *screen, tui_event *event, bool wait);

    // ----- Drawing

    /**
     * Writes a cell. On a double-byte code page's screen, the other half of a character whose half it overwrites
     * becomes a blank, as half a character is not one (D056).
     */
    void tui_put(tui_screen *screen, int row, int column, uint8_t character, uint8_t attribute);

    /** Writes a double-byte code page's lead and trail byte across two cells; a blank in the last column. */
    void tui_put_pair(tui_screen *screen, int row, int column, uint8_t lead, uint8_t trail, uint8_t attribute);

    /**
     * The byte that shows code page 437's character @p character, such as a line, a shade or the check mark, on the
     * screen; bytes below 0x80 are themselves, as are the glyphs of 0x01 to 0x1F that every font has.
     */
    uint8_t tui_line(const tui_screen *screen, uint8_t character);
    void    tui_fill(tui_screen *screen, tui_rect rect, uint8_t character, uint8_t attribute);

    /** Whether @p byte starts a character of two bytes on the screen's double-byte code page. */
    bool tui_lead_byte(const tui_screen *screen, uint8_t byte);

    /**
     * Writes @p text from @p column, at most @p width cells, padding with blanks to @p width when @p pad. A pair of a
     * double-byte code page that does not fit whole leaves a blank.
     */
    int tui_text(tui_screen *screen, int row, int column, int width, const char *text, uint8_t attribute, bool pad);

    /** Writes a label, its letter after '&' in @p hot_attribute; "&&" is an ampersand. Returns the cells it took. */
    int tui_label(tui_screen *screen, int row, int column, const char *label, uint8_t attribute, uint8_t hot_attribute);

    /** The cells a label takes, and its hotkey letter in capitals, or 0. */
    int  tui_label_width(const char *label);
    char tui_label_hotkey(const char *label);

    /** A frame around @p rect's edge, single or double lined, with @p title centred on its top edge. */
    void tui_frame(tui_screen *screen, tui_rect rect, uint8_t attribute, bool double_line, const char *title,
                   uint8_t title_attribute);

    /** The shadow MS-DOS's windows cast: two columns to the right of @p rect and one row below it. */
    void tui_shadow(tui_screen *screen, tui_rect rect);

    /** A copy of @p rect's cells, from the backend's allocate, to put back with tui_restore(), which frees it. */
    uint16_t *tui_save(tui_screen *screen, tui_rect rect);
    void      tui_restore(tui_screen *screen, tui_rect rect, uint16_t *saved);

    /** The status bar on the last row: @p text, its keys marked with '&'. */
    void tui_status(tui_screen *screen, const char *text);

    // ----- Menus

#define TUI_ITEM_DISABLED  0x01
#define TUI_ITEM_CHECKED   0x02
#define TUI_ITEM_SEPARATOR 0x04

    typedef struct
    {
        const char *label;     ///< With its letter after '&'.
        const char *shortcut;  ///< Shown on the right, such as "Ctrl+X", or NULL.
        int         command;   ///< What tui_menu_run() returns when it is chosen.
        uint8_t     flags;     ///< TUI_ITEM_*.
    } tui_menu_item;

    typedef struct
    {
        const char          *label;
        const tui_menu_item *items;
        unsigned             count;
    } tui_menu;

    typedef struct
    {
        tui_menu *menus;
        unsigned  count;
        int       row;  ///< Where the bar is, usually 0.
    } tui_menu_bar;

    void tui_menu_bar_draw(tui_screen *screen, const tui_menu_bar *bar, int highlighted, bool letters);

    /** True when @p event opens the menu bar: Alt alone, F10, or Alt with a menu's letter. */
    bool tui_menu_opens(const tui_menu_bar *bar, const tui_event *event);

    /**
     * Runs the menu bar from @p event, which opened it: the command chosen, or 0 when the user left the menus.
     * Disabled items cannot be chosen.
     */
    int tui_menu_run(tui_screen *screen, const tui_menu_bar *bar, const tui_event *event);

    // ----- Dialogs

    typedef enum
    {
        TUI_LABEL,     ///< Text; a label with a letter gives the focus to the control after it.
        TUI_BUTTON,    ///< Ends the dialog with its id.
        TUI_FIELD,     ///< One line of text to edit, in text, of size bytes.
        TUI_CHECK,     ///< [X] or [ ].
        TUI_RADIO,     ///< (*) or ( ): one of each group.
        TUI_LIST,      ///< A framed list of items to choose from.
        TUI_PROGRESS,  ///< A bar from 0 to maximum.
    } tui_control_kind;

    typedef struct
    {
        tui_control_kind kind;
        int              row, column, width, height;  ///< Inside the dialog's frame.
        const char      *label;
        int              id;  ///< Buttons: what the dialog returns.

        char  *text;  ///< Fields.
        size_t size;

        bool checked;  ///< Check boxes and radio buttons.
        int  group;    ///< Radio buttons: one of each group is checked.

        const char *const *items;  ///< Lists.
        unsigned           count;
        int                selected, top;

        uint64_t value, maximum;  ///< Progress bars.

        bool is_default;  ///< Buttons: Enter presses it, from any control but another button.
        bool is_cancel;   ///< Buttons: Esc presses it.
        bool disabled;
    } tui_control;

    typedef struct
    {
        const char  *title;
        int          row, column;  ///< The top left corner of the frame; -1 centres it.
        int          rows, columns;
        tui_control *controls;
        unsigned     count;
        int          focus;  ///< The control with the focus.
        bool         error;  ///< Drawn in the error colours.
    } tui_dialog;

    void tui_dialog_draw(tui_screen *screen, tui_dialog *dialog);

    /**
     * Runs a dialog until a button is pressed, and puts back what was under it: the button's id, or the cancel
     * button's on Esc, or -1 on Esc when it has none.
     */
    int tui_dialog_run(tui_screen *screen, tui_dialog *dialog);

    /**
     * Shows a dialog that does not wait, such as a progress window, saving what is under it; tui_dialog_draw()
     * updates it and tui_dialog_hide() takes it away.
     */
    uint16_t *tui_dialog_show(tui_screen *screen, tui_dialog *dialog);
    void      tui_dialog_hide(tui_screen *screen, tui_dialog *dialog, uint16_t *saved);

    /**
     * A message box: @p text, lines separated by '\n', and @p buttons separated by '|', such as "&Yes|&No|Cancel".
     * The index of the button pressed; Esc gives the last button's, as it is the one that cancels, or OK alone.
     */
    int tui_message(tui_screen *screen, const char *title, const char *text, const char *buttons, bool error);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TUI_TUI_H