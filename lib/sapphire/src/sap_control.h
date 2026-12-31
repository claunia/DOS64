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
#include "sap_theme.h"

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
        SAP_OBJ_USER,    ///< The program's own drawing; the host sends SAP_EVENT_USER_DRAW.
        SAP_OBJ_COMBO    ///< A combo box; text is its strings, separated by \n; value points to a sap_combo (D490).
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
#define SAP_OBJ_APP_MENU          0x100  /* The application-name menu title, laid out at the right end (D415). */
#define SAP_OBJ_FLAG_SECRET       0x200  /* A field that shows a star per character, never its text (D431). */
#define SAP_OBJ_FLAG_HELP         0x400  /* The dialog's help button: F1 works it whatever its label (D433). */
#define SAP_OBJ_FLAG_TAB          0x800  /* A button drawn as a tab; SAP_OBJ_STATE_CHECKED is the open one (D438). */

    /** Object states (D344). */
#define SAP_OBJ_STATE_SELECTED  0x01
#define SAP_OBJ_STATE_CHECKED   0x02  /* A check box, round button or tab's value; a menu item's tick (D468). */
#define SAP_OBJ_STATE_DISABLED  0x04
#define SAP_OBJ_STATE_FOCUSED   0x08

    /* A push button's standard size (D437): never smaller, and wider when its label needs the room. */
#define SAP_BUTTON_MIN_W  72  /* The least width. */
#define SAP_BUTTON_MIN_H  22  /* The least height. */
#define SAP_BUTTON_PAD    8   /* The least room between the label and each side border. */
#define SAP_BUTTON_GAP    8   /* The room between two buttons of a row. */
#define SAP_BUTTON_MARGIN 8   /* The least paper between a button and its container's right and bottom borders. */

    /* Where a dialog's children end at most, in a root box w wide and h high. The host puts the white panel of
     * the controls and the face around it, with the button row, from these (D441). */
#define SAP_DIALOG_RIGHT(w)  ((w) - 19)
#define SAP_DIALOG_BOTTOM(h) ((h) - 15)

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

    /* ----- Labels (host-side helpers). */

    /** @p label without its &, into @p out; @p underline gets the index of the underlined letter, or -1. */
    size_t sap_label(const char *label, char *out, size_t size, int *underline);

    /** The underlined letter of @p label, in upper case, or 0. */
    char sap_mnemonic(const char *label);

    /** Pixels @p label takes across in @p font. */
    int sap_label_width(const sap_font *font, const char *label);

    /** The letter Alt with a key gives, in upper case, or the digit, or 0. */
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

    /** Checks the radio button @p selected, a child of @p parent, and clears the others of its group: the radios
     *  from the last one flagged SAP_OBJ_FLAG_RADIO_GROUP at or before @p selected up to the next one flagged. */
    void sap_radio_select(sap_object *parent, sap_object *selected);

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

    /** The rectangle an open pull-down menu covers, in Sapphire pixels; empty when the title has none. */
    sap_rect sap_menu_pulldown_rect(const sap_font *font, sap_object *bar, int index, int width);

    /** The item of the @p index th title's open pull-down menu that is drawn at @p x, @p y, or -1: outside the
     *  menu, and on separators and disabled items, which cannot be chosen. */
    int sap_menu_pulldown_at(const sap_font *font, sap_object *bar, int index, int width, int x, int y);

    /** Draws a window's frame: title bar, close and size boxes, borders, scroll bars and information line.
     *  @p active says whether the window is the top one (its title is highlighted). The content area is left
     *  for the program to draw (D402). Declared here, beside the theme, which it needs. */
    void sap_window_draw(sap_surface *s, const sap_window *w, const sap_font *font,
                         const sap_theme *theme, bool active);

    /** How sap_draw_box3d() draws its box (D438). */
#define SAP_BOX_PRESSED 0x01 /* A raised box held down: its light and dark edges change places. */
#define SAP_BOX_SUNKEN  0x02 /* A well: dark on the top and left, light on the bottom and right. */
#define SAP_BOX_ROUND   0x04 /* The outline leaves its four corner pixels out, as a push button's. */
#define SAP_BOX_PAPER   0x08 /* Filled with the theme's paper and not with its face. */

    /** The pixels a scroll bar's slider stands in from each side of its track (D438). */
#define SAP_SLIDER_INSET 2

    /** Draws the 3D box every control is made of, as ViewMAX 2's (D438): a one-pixel outline in the text
     *  colour around @p r, a bezel of @p bezel pixels inside it, light on the top and left and dark on the
     *  bottom and right, and the face. @p flags are SAP_BOX_*. */
    void sap_draw_box3d(sap_surface *s, sap_rect r, const sap_theme *theme, int bezel, unsigned flags);

    /** Draws a vertical scroll bar in @p bar — the up and down arrow boxes, the track between them and
     *  the slider for @p scroll — as a window's bar is drawn. List boxes use it for their own bar (D430).
     *  Declared here, beside the theme, which it needs. */
    void sap_draw_vscrollbar(sap_surface *s, sap_rect bar, const sap_theme *theme, sap_scroll scroll);

    /** Draws a horizontal scroll bar in @p bar — the left and right arrow boxes, the track between them
     *  and the slider for @p scroll — as a window's bar is drawn (D432). Declared here, beside the theme,
     *  which it needs. */
    void sap_draw_hscrollbar(sap_surface *s, sap_rect bar, const sap_theme *theme, sap_scroll scroll);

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
        int line_h;    ///< A line's cell height, or 0 for the font's height (D413).
        void (*paint)(int x, int y, int w, int h, int line, void *data);
        void *paint_data;
    } sap_list;

    /** The height of one list line: the list's own line_h when set, the font's height otherwise (D413). */
    static inline int sap_list_line_h(const sap_list *l, int font_h)
    {
        if(l && l->line_h > 0) return l->line_h;
        return font_h > 0 ? font_h : 1;
    }

    /** A list box's vertical scroll bar width, as a window scroll bar's (D430). */
#define SAP_LIST_SCROLL_W 17

    /** The lines in a list box's text: its strings separated by \n, none when it has no text (D430). */
    static inline int sap_list_line_count(const char *text)
    {
        if(!text) return 0;

        int count = 1;
        for(const char *p = text; *p; p++)
            if(*p == '\n') count++;
        return count;
    }

    /** The lines a list box shows in its height: the inner height in line heights, at least one (D430). */
    static inline int sap_list_visible(int h, int line_h)
    {
        int visible = (h - 4) / (line_h > 0 ? line_h : 1);
        return visible < 1 ? 1 : visible;
    }

    /** The width the list box's vertical scroll bar takes: SAP_LIST_SCROLL_W when its lines overflow what
     *  is visible, 0 when they fit and no bar is drawn (D430). */
    static inline int sap_list_scroll_w(int lines, int visible)
    {
        return lines > visible ? SAP_LIST_SCROLL_W : 0;
    }

    /* ----- Combo boxes (host-side) (D490). */

    /** A combo box's state. The object's text holds the lines to choose from, separated by \n. With
     *  SAP_OBJ_FLAG_EDITABLE the user may also type a text that is none of them, in @p field. */
    typedef struct
    {
        int       selected;  ///< The chosen line, or -1 for none: an editable one's text is no line.
        int       rows;      ///< The most lines the dropped list shows at once, or 0 for SAP_COMBO_ROWS.
        sap_field field;     ///< An editable combo box's text; the chosen line is copied here.
    } sap_combo;

    /** The width of a combo box's button, as a scroll bar's (D490). */
#define SAP_COMBO_BUTTON_W 17

    /** The lines a dropped list shows at once when the combo box does not say. */
#define SAP_COMBO_ROWS 8

    /** The @p index th line of @p text, its strings separated by \n, and its length in @p length; NULL
     *  when there is none. */
    const char *sap_combo_line(const char *text, int index, size_t *length);

    /** The line of @p text that is @p line exactly, or -1. */
    int sap_combo_find(const char *text, const char *line);

    /** Chooses the @p index th line of @p text, and copies it to the field of an @p editable combo box.
     *  Says whether anything changed. */
    bool sap_combo_select(sap_combo *c, const char *text, int index, bool editable);

    /** Gives a key to a closed combo box: Up, Down, Home and End choose a line; an @p editable one edits
     *  its field with the rest, and the chosen line follows its text; another goes to the next line that
     *  starts with the letter typed. Says whether the key was taken. */
    bool sap_combo_key(sap_combo *c, const char *text, bool editable, uint16_t key, unsigned shift);

    /** The lines a dropped list shows of @p lines: at most the combo box's rows, and one at least. */
    int sap_combo_visible(const sap_combo *c, int lines);

    /** Where the list of the combo box at @p control drops, in Sapphire pixels: under it and as wide,
     *  @p visible lines of @p line_h high, or above it when the screen, @p screen_h high, ends first. */
    sap_rect sap_combo_drop_rect(sap_rect control, int visible, int line_h, int screen_h);

    /** Draws a dropped list in @p r: the lines of @p text from @p top, the @p highlighted one marked,
     *  and a scroll bar when there are more than fit. */
    void sap_combo_drop_draw(sap_surface *s, const sap_font *font, const sap_theme *theme, sap_rect r,
                             const char *text, int top, int highlighted);

    /** The line of a dropped list at @p x, @p y, or -1: outside it, on its scroll bar, or below its last
     *  line. */
    int sap_combo_drop_at(sap_rect r, int lines, int top, int line_h, int x, int y);

    /** A dropped list's scroll bar, empty when its @p lines fit in @p r. */
    sap_rect sap_combo_drop_bar(sap_rect r, int lines, int line_h);

    /* ----- Alert icons. */

#define SAP_ICON_NOTE 1
#define SAP_ICON_READ 2
#define SAP_ICON_STOP 3

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_CONTROL_H
