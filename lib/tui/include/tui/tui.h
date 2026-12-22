// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tui.h
 * @brief The text-mode user interface DOS64's programs share: screens, menus, dialogs, message boxes, and views
 * (tabs, tables, trees, gauges and graphs).
 *
 * Programs draw into a screen of character cells, which a backend shows and feeds with events: DOS64's backend, in
 * backend/dos64.c, writes to the text screen and reads the keyboard and the mouse; the tests' backend keeps the cells
 * and plays back events. The look and the keys are MS-DOS 6's EDIT and ScanDisk: a menu bar that Alt or F10 opens,
 * pull-down menus, dialogs with buttons, fields, check boxes, radio buttons and lists, moved through with Tab,
 * Shift-Tab and Alt with each control's letter, marked in labels with an ampersand ("&File").
 */

#ifndef DOS64_TUI_TUI_H
#define DOS64_TUI_TUI_H

#include <limits.h>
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

    /**
     * The text cursor's shapes, as MS-DOS 6's EDIT and its dialogs show them: a thin line under the character while
     * typing puts characters in, a block over it while typing replaces them (overtype).
     */
    typedef enum
    {
        TUI_CURSOR_HIDDEN,
        TUI_CURSOR_INSERT,    ///< The last two scan lines of the cell.
        TUI_CURSOR_OVERTYPE,  ///< The whole cell.
    } tui_cursor_shape;

    /** How a screen reaches the display and the keyboard. */
    typedef struct
    {
        /** Shows rows @p top to @p top + @p count - 1 of @p cells (character | attribute << 8, @p columns a row). */
        void (*present)(void *context, const uint16_t *cells, unsigned columns, unsigned top, unsigned count);

        /** The next event; without @p wait, false at once when there is none. */
        bool (*next_event)(void *context, tui_event *event, bool wait);

        /** Places the text cursor and gives it @p shape, or hides it with TUI_CURSOR_HIDDEN. */
        void (*cursor)(void *context, unsigned row, unsigned column, tui_cursor_shape shape);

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
        uint8_t tab, tab_hotkey, tab_selected;  ///< Tabs, and the one shown.
        uint8_t heading;                        ///< A table's column headings.
    } tui_theme;

    /** MS-DOS 6's colours, and a scheme for monochrome screens (MS-DOS's /B and /MONO). */
    extern const tui_theme tui_theme_dos;
    extern const tui_theme tui_theme_mono;

    /** The classes of a program's syntax that EDIT and RBASIC colour, each with its colour and its name (D329). */
    typedef enum
    {
        TUI_SYNTAX_NAME,       ///< Names: variables, procedures, any word of no other class.
        TUI_SYNTAX_KEYWORD,    ///< Keywords: statements and clauses.
        TUI_SYNTAX_TYPE,       ///< Types.
        TUI_SYNTAX_FUNCTION,   ///< Built-in functions.
        TUI_SYNTAX_OPERATOR,   ///< Operators, symbols and words.
        TUI_SYNTAX_NUMBER,     ///< Numbers.
        TUI_SYNTAX_STRING,     ///< Strings.
        TUI_SYNTAX_COMMENT,    ///< Comments.
        TUI_SYNTAX_DIRECTIVE,  ///< Directives: C's preprocessor, BASIC's metacommands.
        TUI_SYNTAX_LABEL,      ///< Labels and line numbers.
        TUI_SYNTAX_ERROR,      ///< A line with a syntax error, in an editor that parses.
        TUI_SYNTAX_COUNT
    } tui_syntax_class;

    /** Each class's default attribute, on QBasic's and EDIT's blue. */
    extern const uint8_t     tui_syntax_colours[TUI_SYNTAX_COUNT];
    /** Each class's name, as the editors' colour dialogs show it ("Keywords"). */
    extern const char *const tui_syntax_names[TUI_SYNTAX_COUNT];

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
        /**
         * Typing replaces the character at the cursor rather than putting one in: the program's one Insert state, as
         * in MS-DOS, which Insert toggles in a field and which the program's own editors may share, reading and
         * setting it. False when the screen opens; tui_cursor() shows it by the cursor's shape.
         */
        bool             overtype;
    } tui_screen;

    /** Sets up a screen of @p columns x @p rows; the cells come from the backend's allocate. False without memory. */
    bool tui_open(tui_screen *screen, unsigned columns, unsigned rows, const tui_backend *backend,
                  const tui_theme *theme);
    void tui_close(tui_screen *screen);

    /** Shows what changed. Every function that waits for the user flushes first. */
    void tui_flush(tui_screen *screen);

    /** Waits for the next event, @p wait false to only look. */
    bool tui_event_next(tui_screen *screen, tui_event *event, bool wait);

    /**
     * Places the text cursor at @p row and @p column, shaped by the screen's Insert state: a line under the character
     * while inserting, a block while overtyping; @p visible false hides it.
     */
    void tui_cursor(tui_screen *screen, int row, int column, bool visible);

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

    /**
     * Writes a label, each character after an '&' in @p hot_attribute, the first being its hotkey; "&&" is an
     * ampersand. Returns the cells it took, as tui_label_width() counts them.
     */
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

    /** The status bar on the last row: @p text, each of its keys marked with '&', as "&F1=Help  &Esc=Exit". */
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

    /** True when @p event opens the menu bar: Alt alone, F10 without Shift, Ctrl or Alt, or Alt with a menu's letter.
     */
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
        TUI_FIELD,     ///< One line of text to edit, in text, of size bytes, with a cursor; Insert toggles overtype.
        TUI_CHECK,     ///< [X] or [ ].
        TUI_RADIO,     ///< (*) or ( ): one of each group.
        TUI_LIST,      ///< A framed list of items to choose from.
        TUI_PROGRESS,  ///< A bar from 0 to maximum.
        TUI_CANVAS,    ///< An area its owner draws, each time the dialog is drawn: as a preview of a field's text.
    } tui_control_kind;

    typedef struct
    {
        tui_control_kind kind;
        /**
         * Inside the dialog's frame. A label with a width is cut to it; a button with one takes that many cells, its
         * label centred; without, both take what their label needs.
         */
        int              row, column, width, height;
        const char      *label;
        int              id;  ///< Buttons: what the dialog returns, any number but TUI_DIALOG_ESCAPE.

        char  *text;  ///< Fields.
        size_t size;
        bool   secret;  ///< Fields: a * shown for each character, as for a password.
        /**
         * Fields: the whole text is selected, so that typing replaces it. Tab and the other keys that bring the focus
         * to a field select its text; a click does not; a dialog's first focus does when its owner sets it.
         */
        bool   select_all;
        /**
         * Fields: the cursor, a byte of text, and the first byte shown; the library keeps them, putting the cursor at
         * the end of the text when the dialog starts to run and when the keyboard brings the focus to the field.
         */
        size_t cursor, first;

        bool checked;  ///< Check boxes and radio buttons.
        int  group;    ///< Radio buttons: one of each group is checked.

        const char *const *items;  ///< Lists.
        unsigned           count;
        int                selected, top;
        bool              *checks;  ///< Lists of check boxes: whether each item is checked, Space checking it.

        uint64_t value, maximum;  ///< Progress bars.

        /** Canvases: draws the area, of height rows from row and width columns from column, on the screen. */
        void (*paint)(tui_screen *screen, int row, int column, int width, int height, void *context);
        void *context;

        bool is_default;  ///< Buttons: Enter presses it, from any control but another button; the first, of several.
        bool is_cancel;   ///< Buttons: Esc presses it; Esc does nothing while it is disabled.
        bool disabled;
    } tui_control;

    /** A key that ends a dialog wherever the focus is, before the control with the focus sees it. */
    typedef struct
    {
        uint16_t key;        ///< A character or TUI_KEY_*.
        int      id;         ///< What the dialog returns.
        uint8_t  modifiers;  ///< TUI_MOD_* held with the key, those alone; Shift is part of a character.
    } tui_dialog_key;

    typedef struct
    {
        const char  *title;
        int          row, column;  ///< The top left corner of the frame; -1 centres it.
        int          rows, columns;
        tui_control *controls;
        unsigned     count;
        int          focus;  ///< The control with the focus.
        bool         error;  ///< Drawn in the error colours.

        /**
         * Keys of the dialog's own, as End for a wizard's last page; NULL for none. They come before the control with
         * the focus, except while a field has it: the keys it edits with, without Ctrl or Alt (characters, the arrows
         * Left and Right, Home, End, Backspace, Del and Insert), are the field's.
         */
        const tui_dialog_key *keys;
        unsigned              key_count;
    } tui_dialog;

    void tui_dialog_draw(tui_screen *screen, tui_dialog *dialog);

    /** What tui_dialog_run() returns when Esc ends a dialog that has no cancel button. */
#define TUI_DIALOG_ESCAPE INT_MIN

    /**
     * Runs a dialog until a button is pressed, and puts back what was under it: the button's id, or the cancel
     * button's on Esc, or TUI_DIALOG_ESCAPE on Esc when it has none, or the id of one of its own keys.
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

    // ----- Views: tabs, tables, trees, gauges and graphs, which a program places where it wants, drawing them and
    // giving them the events, for windows of information larger than a dialog's, such as SYSINFO's.

    /**
     * A vertical scroll bar in column @p column from @p row, @p height cells: arrows at its ends and a thumb on the
     * track for @p top of @p total lines, @p shown at a time.
     */
    void tui_scroll_bar(tui_screen *screen, int row, int column, int height, int top, int total, int shown,
                        uint8_t attribute);

    /** A row of tabs, their labels with a letter after '&', one of them shown. */
    typedef struct
    {
        const char *const *labels;
        unsigned           count;
        int                selected;
    } tui_tabs;

    /** Draws the tabs from @p column of @p row, at most @p width cells; the selected one marked, more when @p focused.
     */
    void tui_tabs_draw(tui_screen *screen, int row, int column, int width, const tui_tabs *tabs, bool focused);

    /**
     * Gives the tabs an event: a click on one, Ctrl-PgUp and Ctrl-PgDn, Alt with a tab's letter, and with @p focused
     * Left and Right. True when another tab is selected.
     */
    bool tui_tabs_event(tui_tabs *tabs, int row, int column, int width, const tui_event *event, bool focused);

    /** A column of a table. */
    typedef struct
    {
        const char *heading;
        int         width;  ///< Cells; 0 takes the rest of the table's width.
        bool        right;  ///< Its text is aligned to the right, as numbers are.
    } tui_column;

    /**
     * A table of rows of text under column headings, scrolled, with a selected row, or with selected at -1 none, as a
     * list of names and values has. The program gives the cells' text when they are drawn.
     */
    typedef struct
    {
        const tui_column *columns;
        unsigned          column_count;
        unsigned          rows;
        const char *(*cell)(void *context, unsigned row, unsigned column);
        void *context;
        bool  headings;  ///< The first line shows the columns' headings.
        int   selected;  ///< The row selected, or -1 for a table whose rows are not chosen.
        int   top;       ///< The first row shown.
        int   drawn;     ///< The library's: the row selected when the table was last drawn.
    } tui_table;

    /**
     * Draws the table. A row selected since it was last drawn, by the program or by an event, is brought into sight,
     * as is the last row when fewer rows leave the selection past them; the first row shown is kept in range.
     */
    void tui_table_draw(tui_screen *screen, tui_rect rect, tui_table *table, bool focused);

    /**
     * Gives the table an event: with @p focused the arrows, PgUp, PgDn, Home and End, which move the selection or,
     * without one, scroll; the mouse in @p rect selects and scrolls, and the wheel scrolls. True when it took it.
     */
    bool tui_table_event(tui_table *table, tui_rect rect, const tui_event *event, bool focused);

    /** A node of a tree, in a list of them in order, a node's children after it one level deeper. */
    typedef struct
    {
        const char *label;
        uint8_t     depth;  ///< 0 for the top ones.
        bool        open;   ///< Its children are shown.
    } tui_tree_node;

    typedef struct
    {
        tui_tree_node *nodes;
        unsigned       count;
        int            selected;  ///< The node selected, an index of nodes.
        int            top;       ///< The first line shown, of the nodes shown.
    } tui_tree;

    /** Draws the tree with lines joining each node to its parent, and + or - before the nodes with children. */
    void tui_tree_draw(tui_screen *screen, tui_rect rect, tui_tree *tree, bool focused);

    /**
     * Gives the tree an event: with @p focused the arrows, Right opening a node or going to its first child, Left
     * closing it or going to its parent, Enter, + and - opening and closing; the mouse selects, a click on the + or -
     * or a double click opens and closes, and the wheel scrolls. True when it took it.
     */
    bool tui_tree_event(tui_tree *tree, tui_rect rect, const tui_event *event, bool focused);

    /** A bar of @p value out of @p maximum, @p width cells, with @p text, if any, over its middle. */
    void tui_gauge(tui_screen *screen, int row, int column, int width, uint64_t value, uint64_t maximum,
                   const char *text, uint8_t attribute, uint8_t done_attribute);

    /**
     * A graph of bars, one column each, of the last values of @p values that fit, scaled to @p maximum, in half
     * cells: @p attribute's foreground is the bars'.
     */
    void tui_graph(tui_screen *screen, tui_rect rect, const uint32_t *values, unsigned count, uint32_t maximum,
                   uint8_t attribute);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_TUI_TUI_H