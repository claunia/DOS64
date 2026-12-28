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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file main.c
 * @brief PAINT.APP, Sapphire Paint: a clean-room recreation of GEM Paint 2.01's interface.
 *
 * The first increment: the window, the menu bar as GEM Paint 2.01 shows it, and the panels — the tool
 * palette, the ink colours, the width slider and the fill patterns — with their selections. The picture
 * canvas and the tools' drawing come in the next increments. Built as CPANEL is (D409): the host draws
 * the desktop, the window frame and the menus; the program draws its panels on redraw events. An
 * additional program in \APPS\PAINT with its own package (D247), not part of the base system.
 */

#include "paint.h"

#include <dos64.h>

#include <stdio.h>
#include <string.h>

/* ----- The menu bar, as GEM Paint 2.01 shows it. GEM's submenus (the typefaces and the justifications
 * have arrows) are flat items here: the host's pull-downs have no submenus yet. */

/** One item of a pull-down: its text's string id, the command it answers, its state and its shortcut key.
 *  A text id of 0 is a separator. */
typedef struct
{
    int      text_id;
    int      command;
    int      state;
    uint16_t key;
} pt_item_def;

/** One title of the bar: its text's string id, its flags and its items. */
typedef struct
{
    int                 title_id;
    int                 flags;
    const pt_item_def  *items;
    int                 count;
} pt_menu_def;

#define PT_ITEMS(a) (int)(sizeof(a) / sizeof((a)[0]))

/* Save and Abandon are disabled on an untitled, unmodified picture, as GEM Paint shows them. */
static const pt_item_def file_items[] = {
    {PT_STR_MENU_NEW, PT_CMD_NEW, 0, 0},
    {PT_STR_MENU_OPEN, PT_CMD_OPEN, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_CLOSE, PT_CMD_CLOSE, 0, 0},
    {PT_STR_MENU_SAVE, PT_CMD_SAVE, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_SAVE_AS, PT_CMD_SAVE_AS, 0, 0},
    {PT_STR_MENU_ABANDON, PT_CMD_ABANDON, SAP_OBJ_STATE_DISABLED, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_TO_OUTPUT, PT_CMD_TO_OUTPUT, 0, 0},
    {PT_STR_MENU_QUIT, PT_CMD_QUIT, 0, 0},
};

static const pt_item_def tools_items[] = {
    {PT_STR_MENU_UNDO, PT_CMD_UNDO, 0, 0x011B}, /* Escape */
    {0, 0, 0, 0},
    {PT_STR_MENU_GRID_ON, PT_CMD_GRID_ON, 0, 0},
    {PT_STR_MENU_TRANSPARENT_ON, PT_CMD_TRANSPARENT_ON, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_BRUSH_SHAPE, PT_CMD_BRUSH_SHAPE, 0, 0},
    {PT_STR_MENU_VIEW_PICTURE, PT_CMD_VIEW_PICTURE, 0, 0},
    {PT_STR_MENU_SIZE_PICTURE, PT_CMD_SIZE_PICTURE, 0, 0},
};

/* The Selection menu's items are disabled while nothing is selected, as GEM Paint shows them. */
static const pt_item_def selection_items[] = {
    {PT_STR_MENU_CLEAR, PT_CMD_CLEAR, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_COMPLEMENT, PT_CMD_COMPLEMENT, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_FLIP_H, PT_CMD_FLIP_H, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_FLIP_V, PT_CMD_FLIP_V, SAP_OBJ_STATE_DISABLED, 0},
};

static const pt_item_def patterns_items[] = {
    {PT_STR_MENU_HIDE_PATTERNS, PT_CMD_HIDE_PATTERNS, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_MAKE_PATTERN, PT_CMD_MAKE_PATTERN, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_EDIT_PATTERN, PT_CMD_EDIT_PATTERN, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_LOAD_PATTERNS, PT_CMD_LOAD_PATTERNS, 0, 0},
    {PT_STR_MENU_SAVE_PATTERNS, PT_CMD_SAVE_PATTERNS, 0, 0},
};

/* The sizes GEM Paint greys out for its built-in faces are disabled here too. */
static const pt_item_def typeface_items[] = {
    {PT_STR_MENU_SYSTEM, PT_CMD_TYPEFACE_SYSTEM, 0, 0},
    {PT_STR_MENU_SWISS, PT_CMD_TYPEFACE_SWISS, 0, 0},
    {PT_STR_MENU_DUTCH, PT_CMD_TYPEFACE_DUTCH, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_7PT, PT_CMD_SIZE_7PT, 0, 0},
    {PT_STR_MENU_8PT, PT_CMD_SIZE_8PT, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_10PT, PT_CMD_SIZE_10PT, 0, 0},
    {PT_STR_MENU_14PT, PT_CMD_SIZE_14PT, 0, 0},
    {PT_STR_MENU_16PT, PT_CMD_SIZE_16PT, SAP_OBJ_STATE_DISABLED, 0},
    {PT_STR_MENU_18PT, PT_CMD_SIZE_18PT, 0, 0},
    {PT_STR_MENU_20PT, PT_CMD_SIZE_20PT, 0, 0},
    {PT_STR_MENU_28PT, PT_CMD_SIZE_28PT, 0, 0},
    {PT_STR_MENU_36PT, PT_CMD_SIZE_36PT, 0, 0},
    {PT_STR_MENU_72PT, PT_CMD_SIZE_72PT, 0, 0},
};

static const pt_item_def typestyle_items[] = {
    {PT_STR_MENU_NORMAL, PT_CMD_STYLE_NORMAL, 0, 0},
    {PT_STR_MENU_BOLD, PT_CMD_STYLE_BOLD, 0, 0},
    {PT_STR_MENU_ITALIC, PT_CMD_STYLE_ITALIC, 0, 0},
    {PT_STR_MENU_UNDERLINE, PT_CMD_STYLE_UNDERLINE, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_LEFT_JUSTIFY, PT_CMD_STYLE_LEFT, 0, 0},
    {PT_STR_MENU_CENTER, PT_CMD_STYLE_CENTER, 0, 0},
    {PT_STR_MENU_RIGHT_JUSTIFY, PT_CMD_STYLE_RIGHT, 0, 0},
};

static const pt_item_def app_items[] = {
    {PT_STR_MENU_PAINT_INFO, PT_CMD_INFO, 0, 0},
    {0, 0, 0, 0},
    {PT_STR_MENU_SNAPSHOT, PT_CMD_SNAPSHOT, 0, 0},
};

static const pt_menu_def menu_defs[] = {
    {PT_STR_MENU_FILE, 0, file_items, PT_ITEMS(file_items)},
    {PT_STR_MENU_TOOLS, 0, tools_items, PT_ITEMS(tools_items)},
    {PT_STR_MENU_SELECTION, 0, selection_items, PT_ITEMS(selection_items)},
    {PT_STR_MENU_PATTERNS, 0, patterns_items, PT_ITEMS(patterns_items)},
    {PT_STR_MENU_TYPEFACE, 0, typeface_items, PT_ITEMS(typeface_items)},
    {PT_STR_MENU_TYPESTYLE, 0, typestyle_items, PT_ITEMS(typestyle_items)},
    {PT_STR_MENU_APP, SAP_OBJ_APP_MENU, app_items, PT_ITEMS(app_items)},
};

/* The menu tree's objects, built once at start-up from the tables above; the pool covers them with room
 * to spare (7 titles, 7 pull-downs and 54 items and separators). */
#define PT_MENU_OBJECTS 96

static sap_object  menu_objects[PT_MENU_OBJECTS];
static int         menu_used;
static sap_object  menu_root;
static sap_object *grid_item;       /* the Grid On item, whose checked state toggles */
static sap_object *transparent_item;

static sap_object *new_object(void)
{
    sap_object *o = &menu_objects[menu_used++];
    memset(o, 0, sizeof(*o));
    return o;
}

static void append_child(sap_object *parent, sap_object *child)
{
    if(parent->last)
        parent->last->next = child;
    else
        parent->child = child;

    parent->last = child;
}

static void build_menu(sap_handle *h)
{
    sap_rect desktop = sap_desktop_rect(h);

    menu_used = 0;
    memset(&menu_root, 0, sizeof(menu_root));
    menu_root.kind = SAP_OBJ_BOX;
    menu_root.w    = desktop.x + desktop.w;
    menu_root.h    = 18;

    for(int m = 0; m < PT_ITEMS(menu_defs); m++)
    {
        const pt_menu_def *def = &menu_defs[m];
        sap_object        *title = new_object();
        title->kind  = SAP_OBJ_BOX;
        title->flags = SAP_OBJ_FLAG_SELECTABLE | def->flags;
        title->text  = PT_STR(def->title_id);

        sap_object *pulldown = new_object();
        pulldown->kind = SAP_OBJ_BOX;
        title->child   = pulldown;
        title->last    = pulldown;

        for(int i = 0; i < def->count; i++)
        {
            const pt_item_def *it = &def->items[i];
            sap_object        *o  = new_object();

            if(!it->text_id)
            {
                o->kind  = SAP_OBJ_BOX;
                o->flags = SAP_OBJ_FLAG_SEPARATOR;
            }
            else
            {
                o->kind  = SAP_OBJ_TEXT;
                o->flags = SAP_OBJ_FLAG_SELECTABLE;
                o->text  = PT_STR(it->text_id);
                o->value = (uintptr_t)it->command;
                o->state = it->state;
                o->key   = it->key;

                if(it->command == PT_CMD_GRID_ON) grid_item = o;
                if(it->command == PT_CMD_TRANSPARENT_ON) transparent_item = o;
            }

            append_child(pulldown, o);
        }

        append_child(&menu_root, title);
    }
}

/* ----- The panels' state. */

static sap_surface *the_screen;
static int          selected_tool    = PT_TOOL_BRUSH; /* GEM Paint opens with the brush selected */
static int          selected_ink     = 15;           /* black */
static int          selected_pattern = -1;           /* none: a black preview and the name NONE */
static int          line_width       = 1;
static bool         grid_on;

/* GEM Paint's sixteen ink colours in its own order — white, red, green, yellow, blue, magenta, cyan, the
 * greys, the dark variants, black — mapped to Sapphire's named colours. Filled at start-up: the named
 * colours are the SDK's externs, not compile-time constants. */
static sap_colour ink_colours[16];

static void init_colours(void)
{
    ink_colours[0]  = SAP_WHITE;
    ink_colours[1]  = SAP_LIGHT_RED;
    ink_colours[2]  = SAP_LIGHT_GREEN;
    ink_colours[3]  = SAP_YELLOW;
    ink_colours[4]  = SAP_LIGHT_BLUE;
    ink_colours[5]  = SAP_LIGHT_MAGENTA;
    ink_colours[6]  = SAP_LIGHT_CYAN;
    ink_colours[7]  = SAP_LIGHT_GRAY;
    ink_colours[8]  = SAP_DARK_GRAY;
    ink_colours[9]  = SAP_RED;
    ink_colours[10] = SAP_GREEN;
    ink_colours[11] = SAP_BROWN;
    ink_colours[12] = SAP_BLUE;
    ink_colours[13] = SAP_MAGENTA;
    ink_colours[14] = SAP_CYAN;
    ink_colours[15] = SAP_BLACK;
}

/* The fill patterns of the right panel, in the order GEM Paint 2.01 shows them with its default set: eight
 * solid inks and then thirteen half dithers of two inks each, as its panel renders them. Each names a
 * foreground and a background ink colour and a kind, 0 solid, 1 a half dither. They are generated
 * procedurally from what the original's panel shows; the exact patterns come with .PAT loading in a later
 * increment. */
typedef struct
{
    uint8_t fg, bg, kind;
} pt_swatch_def;

static const pt_swatch_def swatch_defs[PT_PATTERN_COUNT] = {
    {15, 15, 0}, /* black */
    {2, 2, 0},   /* green */
    {6, 6, 0},   /* cyan */
    {5, 5, 0},   /* magenta */
    {3, 3, 0},   /* yellow */
    {4, 4, 0},   /* blue */
    {1, 1, 0},   /* red */
    {8, 8, 0},   /* dark gray */
    {0, 1, 1},   /* white and red */
    {1, 4, 1},   /* red and blue */
    {3, 4, 1},   /* yellow and blue */
    {3, 5, 1},   /* yellow and magenta */
    {5, 6, 1},   /* magenta and cyan */
    {2, 6, 1},   /* green and cyan */
    {2, 7, 1},   /* green and light gray */
    {1, 3, 1},   /* red and yellow */
    {2, 3, 1},   /* green and yellow */
    {2, 4, 1},   /* green and blue */
    {0, 5, 1},   /* white and magenta */
    {3, 6, 1},   /* yellow and cyan */
    {1, 7, 1},   /* red and light gray */
};

/* The sixteen inks in the order GEM Paint's palette grid shows them, row by row: each row pairs a light ink
 * with its dark variant. The value is the ink's index in ink_colours. */
static const uint8_t ink_order[16] = {
    0, 4, 7, 12,  /* white, blue, light gray, dark blue */
    15, 6, 8, 14, /* black, cyan, dark gray, dark cyan */
    1, 3, 9, 11,  /* red, yellow, dark red, olive */
    2, 5, 10, 13, /* green, magenta, dark green, dark magenta */
};

/* ----- Layout. */

static sap_rect content_rect(sap_handle *h, sap_window *win, sap_rect wr)
{
    sap_rect c       = sap_window_content(h, win);
    sap_rect content = {wr.x + c.x, wr.y + c.y, c.w, c.h};
    return content;
}

static sap_rect tool_cell(sap_rect content, int tool)
{
    int col = tool % PT_TOOL_COLS;
    int row = tool / PT_TOOL_COLS;
    return (sap_rect){content.x + 2 + col * PT_TOOL_CELL_W, content.y + 4 + row * PT_TOOL_CELL_H,
                      PT_TOOL_CELL_W - 2, PT_TOOL_CELL_H - 2};
}

/* The ink palette: a black band holding the sixteen cells, two pixels apart, as GEM Paint draws it. */
static sap_rect ink_grid(sap_rect content)
{
    int w = PT_INK_COLS * PT_INK_CELL_W + (PT_INK_COLS - 1) * PT_INK_GAP;
    int h = PT_INK_COLS * PT_INK_CELL_H + (PT_INK_COLS - 1) * PT_INK_GAP;

    return (sap_rect){content.x + (PT_PANEL_L_W - w) / 2, content.y + 4 + PT_TOOL_ROWS * PT_TOOL_CELL_H + 8, w, h};
}

/** One ink cell by its place in the grid, 0 to 15; the ink it shows is ink_order[place]. */
static sap_rect ink_cell(sap_rect content, int place)
{
    sap_rect grid = ink_grid(content);
    int      col  = place % PT_INK_COLS;
    int      row  = place / PT_INK_COLS;

    return (sap_rect){grid.x + col * (PT_INK_CELL_W + PT_INK_GAP), grid.y + row * (PT_INK_CELL_H + PT_INK_GAP),
                      PT_INK_CELL_W, PT_INK_CELL_H};
}

/* The width slider: a white box holding the track with its scale, the line's preview and the readout. */
static sap_rect slider_box(sap_rect content)
{
    sap_rect grid = ink_grid(content);

    return (sap_rect){content.x + (PT_PANEL_L_W - PT_SLIDER_W) / 2, grid.y + grid.h + 10, PT_SLIDER_W, PT_SLIDER_H};
}

static sap_rect width_track(sap_rect content)
{
    sap_rect box = slider_box(content);

    return (sap_rect){box.x + 11, box.y + 6, 12, 55};
}

static sap_rect width_readout(sap_rect content)
{
    sap_rect box = slider_box(content);

    return (sap_rect){box.x + 56, box.y + 55, 23, 19};
}

static sap_rect right_panel(sap_rect content)
{
    return (sap_rect){content.x + content.w - PT_PANEL_R_W, content.y, PT_PANEL_R_W, content.h};
}

/* The preview: a white card holding the black preview box and, below it, the pattern's name. */
static sap_rect preview_card(sap_rect content)
{
    sap_rect panel = right_panel(content);
    int      w     = PT_PREVIEW_W + 12;

    return (sap_rect){panel.x + (panel.w - w) / 2, panel.y + 6, w, PT_PREVIEW_H + 12 + 18};
}

static sap_rect preview_box(sap_rect content)
{
    sap_rect card = preview_card(content);

    return (sap_rect){card.x + 6, card.y + 6, PT_PREVIEW_W, PT_PREVIEW_H};
}

static sap_rect swatch_grid(sap_rect content, int line_h)
{
    sap_rect panel = right_panel(content);
    sap_rect card  = preview_card(content);
    int      w     = PT_SWATCH_COLS * PT_SWATCH_W - 2;
    int      y     = card.y + card.h + 6;

    (void)line_h;
    return (sap_rect){panel.x + (panel.w - w) / 2, y, w, PT_SWATCH_ROWS * PT_SWATCH_H - 2};
}

static sap_rect swatch_cell(sap_rect content, int pattern, int line_h)
{
    sap_rect grid = swatch_grid(content, line_h);
    int      col  = pattern % PT_SWATCH_COLS;
    int      row  = pattern / PT_SWATCH_COLS;

    return (sap_rect){grid.x + col * PT_SWATCH_W, grid.y + row * PT_SWATCH_H, PT_SWATCH_W - 2, PT_SWATCH_H - 2};
}

static sap_rect canvas_rect(sap_rect content)
{
    return (sap_rect){content.x + PT_PANEL_L_W, content.y, content.w - PT_PANEL_L_W - PT_PANEL_R_W, content.h};
}

/* ----- Drawing. */

static void draw_text_centered(sap_handle *h, sap_rect r, const char *text, sap_colour fg)
{
    int w = 0, height = 0;
    sap_draw_text_measure(h, NULL, text, strlen(text), &w, &height);
    sap_draw_text(h, the_screen, NULL, r.x + (r.w - w) / 2, r.y + (r.h - height) / 2, text, strlen(text), fg,
                  (sap_colour){0, 0, 0, 0});
}

/** A dashed line, three pixels on, two off, for the marquee's rectangle. */
static void draw_dashed_hline(sap_handle *h, int x, int y, int w, sap_colour ink)
{
    for(int i = 0; i < w; i += 5)
        sap_draw_hline(h, the_screen, x + i, y, w - i < 3 ? w - i : 3, ink);
}

static void draw_dashed_vline(sap_handle *h, int x, int y, int height, sap_colour ink)
{
    for(int i = 0; i < height; i += 5)
        sap_draw_vline(h, the_screen, x, y + i, height - i < 3 ? height - i : 3, ink);
}

/** The word TEXT in thick hand-drawn letters, as the original's icon shows it: T, E, X, T, eight pixels
 *  tall with a one-pixel gap between the letters, their strokes two pixels thick. The word is 25 pixels
 *  wide, a column wider than the icon box, so it starts one column left of it, inside the cell. */
static void draw_text_glyph(sap_handle *h, int gx, int gy, sap_colour ink)
{
    int x0 = gx - 1;

    /* T */
    sap_draw_fill(h, the_screen, (sap_rect){x0, gy, 5, 2}, ink);
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 2, gy + 2, 2, 6}, ink);
    /* E */
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 6, gy, 2, 8}, ink);
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 8, gy, 3, 2}, ink);
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 8, gy + 3, 3, 2}, ink);
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 8, gy + 6, 3, 2}, ink);
    /* X */
    sap_draw_line(h, the_screen, x0 + 12, gy, x0 + 17, gy + 7, ink);
    sap_draw_line(h, the_screen, x0 + 13, gy, x0 + 18, gy + 7, ink);
    sap_draw_line(h, the_screen, x0 + 18, gy, x0 + 13, gy + 7, ink);
    sap_draw_line(h, the_screen, x0 + 17, gy, x0 + 12, gy + 7, ink);
    /* T */
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 20, gy, 5, 2}, ink);
    sap_draw_fill(h, the_screen, (sap_rect){x0 + 22, gy + 2, 2, 6}, ink);
}

/** One tool's glyph, hand-drawn with the drawing primitives inside its cell. The icons follow the
 *  original's tool palette, redrawn from it as a copycat: each shows what its tool does — the spray gun
 *  on its stand, the dashed selection rectangle, TEXT, the pencil and the brush pointing down, the line,
 *  the tipping bucket pouring, the airbrush, the roller and its tray, and the dither-filled rectangle,
 *  rounded rectangle, triangle, quarter disc, ellipse and freeform blob. The dither-filled shapes use the
 *  SDK's pattern-filled shape calls (D462). The icon box is 24 by 20 pixels, centred in the cell. */
static void draw_tool_glyph(sap_handle *h, int tool, sap_rect cell)
{
    const sap_theme *theme = sap_theme_get(h);
    sap_colour       ink   = theme->text;
    int              gx    = cell.x + (cell.w - 24) / 2;
    int              gy    = cell.y + (cell.h - 20) / 2;

    switch(tool)
    {
        case PT_TOOL_MICROSCOPE: /* the microscope: eyepiece, tube, arm, stage, base */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 8, gy + 1, 6, 2}, ink);  /* the eyepiece */
            sap_draw_vline(h, the_screen, gx + 9, gy + 3, 7, ink);                /* the tube, hollow */
            sap_draw_vline(h, the_screen, gx + 12, gy + 3, 7, ink);
            sap_draw_hline(h, the_screen, gx + 8, gy + 5, 6, ink);                /* its lens ring */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 10, gy + 10, 2, 2}, ink); /* the objective */
            sap_draw_hline(h, the_screen, gx + 13, gy + 3, 4, ink);                /* the arm */
            sap_draw_line(h, the_screen, gx + 17, gy + 4, gx + 19, gy + 8, ink);
            sap_draw_line(h, the_screen, gx + 19, gy + 8, gx + 20, gy + 15, ink);
            sap_draw_line(h, the_screen, gx + 18, gy + 4, gx + 20, gy + 8, ink);
            sap_draw_line(h, the_screen, gx + 20, gy + 8, gx + 21, gy + 15, ink);
            sap_draw_hline(h, the_screen, gx + 4, gy + 12, 16, ink);               /* the stage */
            sap_draw_hline(h, the_screen, gx + 4, gy + 13, 16, ink);
            sap_draw_hline(h, the_screen, gx + 3, gy + 15, 18, ink);               /* the base */
            sap_draw_hline(h, the_screen, gx + 1, gy + 16, 5, ink);                /* its feet */
            sap_draw_hline(h, the_screen, gx + 18, gy + 16, 5, ink);
            break;

        case PT_TOOL_MARQUEE: /* the dashed selection rectangle */
            draw_dashed_hline(h, gx + 2, gy + 3, 20, ink);
            draw_dashed_hline(h, gx + 2, gy + 16, 20, ink);
            draw_dashed_vline(h, gx + 2, gy + 3, 14, ink);
            draw_dashed_vline(h, gx + 21, gy + 3, 14, ink);
            break;

        case PT_TOOL_TEXT:
            draw_text_glyph(h, gx, gy + 6, ink);
            break;

        case PT_TOOL_PENCIL: /* the pencil, point down */
            sap_draw_pattern_fill(h, the_screen, (sap_rect){gx + 8, gy + 1, 6, 8}, &SAP_PATTERN_HALF, ink,
                                  theme->paper);
            sap_draw_frame(h, the_screen, (sap_rect){gx + 8, gy + 1, 6, 8}, 1, ink);
            {
                sap_point tip[3] = {{gx + 8, gy + 9}, {gx + 14, gy + 9}, {gx + 11, gy + 18}};
                sap_draw_polygon(h, the_screen, tip, 3, ink);
            }
            break;

        case PT_TOOL_ERASER: /* the gum on the back of a pencil, the pencil pointing down */
            /* the rubber, checkered */
            sap_draw_pattern_fill(h, the_screen, (sap_rect){gx + 8, gy + 1, 6, 4}, &SAP_PATTERN_HALF, ink,
                                  theme->paper);
            sap_draw_frame(h, the_screen, (sap_rect){gx + 8, gy + 1, 6, 4}, 1, ink);
            /* the ferrule: solid bands with crimp ticks between */
            sap_draw_hline(h, the_screen, gx + 7, gy + 5, 9, ink);
            sap_draw_hline(h, the_screen, gx + 7, gy + 8, 9, ink);
            sap_draw_vline(h, the_screen, gx + 7, gy + 6, 2, ink);
            sap_draw_vline(h, the_screen, gx + 15, gy + 6, 2, ink);
            sap_draw_vline(h, the_screen, gx + 10, gy + 6, 2, ink); /* the crimps */
            sap_draw_vline(h, the_screen, gx + 12, gy + 6, 2, ink);
            sap_draw_vline(h, the_screen, gx + 14, gy + 6, 2, ink);
            /* the body, checkered, tapering to the tip */
            {
                sap_point body[6] = {{gx + 8, gy + 9},
                                     {gx + 15, gy + 9},
                                     {gx + 15, gy + 13},
                                     {gx + 13, gy + 16},
                                     {gx + 11, gy + 17},
                                     {gx + 8, gy + 9}};
                sap_draw_pattern_polygon(h, the_screen, body, 5, &SAP_PATTERN_HALF, ink, theme->paper);
                sap_draw_polyline(h, the_screen, body, 6, ink);
            }
            sap_draw_fill(h, the_screen, (sap_rect){gx + 11, gy + 17, 2, 2}, ink); /* the tip */
            sap_draw_vline(h, the_screen, gx + 17, gy + 1, 4, ink);                 /* the dark edge */
            break;

        case PT_TOOL_LINE: /* the line, three pixels thick */
            sap_draw_line(h, the_screen, gx + 3, gy + 17, gx + 18, gy + 2, ink);
            sap_draw_line(h, the_screen, gx + 4, gy + 17, gx + 19, gy + 2, ink);
            sap_draw_line(h, the_screen, gx + 5, gy + 17, gx + 20, gy + 2, ink);
            break;

        case PT_TOOL_BRUSH: /* the brush pressed against a surface */
            /* the handle, with the bar beside it */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 5, gy + 1, 7, 5}, ink);
            sap_draw_pixel(h, the_screen, gx + 12, gy + 1, theme->paper); /* its notch */
            sap_draw_pixel(h, the_screen, gx + 12, gy + 2, theme->paper);
            sap_draw_vline(h, the_screen, gx + 14, gy + 1, 4, ink);
            /* the ferrule */
            sap_draw_vline(h, the_screen, gx + 6, gy + 6, 3, ink);
            sap_draw_vline(h, the_screen, gx + 13, gy + 6, 3, ink);
            sap_draw_hline(h, the_screen, gx + 6, gy + 9, 8, ink);
            /* the bristles, checkered, descending to the right */
            {
                sap_point bristles[5] = {{gx + 7, gy + 10},
                                         {gx + 13, gy + 10},
                                         {gx + 15, gy + 16},
                                         {gx + 9, gy + 16},
                                         {gx + 7, gy + 10}};
                sap_draw_pattern_polygon(h, the_screen, bristles, 4, &SAP_PATTERN_HALF, ink, theme->paper);
                sap_draw_polyline(h, the_screen, bristles, 5, ink);
            }
            /* the surface, with a blob of paint on it */
            sap_draw_hline(h, the_screen, gx + 11, gy + 17, 12, ink);
            sap_draw_fill(h, the_screen, (sap_rect){gx + 21, gy + 16, 2, 2}, ink);
            break;

        case PT_TOOL_AIRBRUSH: /* the airbrush, spraying to the left */
            /* the spray from the nozzle */
            sap_draw_pixel(h, the_screen, gx + 1, gy + 3, ink);
            sap_draw_pixel(h, the_screen, gx + 3, gy + 2, ink);
            sap_draw_pixel(h, the_screen, gx + 2, gy + 5, ink);
            sap_draw_pixel(h, the_screen, gx + 4, gy + 4, ink);
            sap_draw_pixel(h, the_screen, gx + 0, gy + 6, ink);
            /* the body, horizontal, its nozzle at the left */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 6, gy + 4, 13, 2}, ink);
            sap_draw_pixel(h, the_screen, gx + 5, gy + 5, ink);                 /* the nozzle tip */
            /* the trigger button on top */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 14, gy + 2, 3, 2}, ink);
            /* the paint cup below the body, its label checkered */
            sap_draw_round_box_outline(h, the_screen, (sap_rect){gx + 6, gy + 8, 11, 9}, 3, ink);
            sap_draw_pattern_fill(h, the_screen, (sap_rect){gx + 8, gy + 11, 7, 4}, &SAP_PATTERN_HALF, ink,
                                  theme->paper);
            /* the air hose, curving down at the right */
            sap_draw_line(h, the_screen, gx + 19, gy + 6, gx + 21, gy + 9, ink);
            sap_draw_line(h, the_screen, gx + 21, gy + 9, gx + 21, gy + 14, ink);
            sap_draw_line(h, the_screen, gx + 21, gy + 14, gx + 19, gy + 17, ink);
            /* the base */
            sap_draw_hline(h, the_screen, gx + 6, gy + 18, 17, ink);
            break;

        case PT_TOOL_FAUCET: /* the faucet, side view, open, water running */
            /* the lever handle */
            sap_draw_hline(h, the_screen, gx + 12, gy + 2, 8, ink);
            sap_draw_line(h, the_screen, gx + 12, gy + 2, gx + 11, gy + 3, ink);
            sap_draw_line(h, the_screen, gx + 19, gy + 2, gx + 20, gy + 3, ink);
            sap_draw_fill(h, the_screen, (sap_rect){gx + 15, gy + 3, 2, 1}, ink); /* the stem */
            /* the body, with its mounting flange */
            sap_draw_fill(h, the_screen, (sap_rect){gx + 14, gy + 4, 4, 10}, ink);
            sap_draw_fill(h, the_screen, (sap_rect){gx + 12, gy + 14, 8, 2}, ink);
            /* the spout: a pipe from the body, curving down at its end */
            {
                sap_point spout[8] = {{gx + 14, gy + 6}, {gx + 6, gy + 6}, {gx + 3, gy + 9}, {gx + 3, gy + 12},
                                      {gx + 5, gy + 12}, {gx + 5, gy + 10}, {gx + 7, gy + 8}, {gx + 14, gy + 8}};
                sap_draw_polygon(h, the_screen, spout, 8, ink);
            }
            /* the water running from the spout */
            sap_draw_vline(h, the_screen, gx + 4, gy + 13, 3, ink);
            sap_draw_pixel(h, the_screen, gx + 4, gy + 17, ink);
            sap_draw_pixel(h, the_screen, gx + 5, gy + 19, ink);
            break;

        case PT_TOOL_RECT:
            sap_draw_pattern_fill(h, the_screen, (sap_rect){gx + 1, gy + 4, 22, 12}, &SAP_PATTERN_HALF, ink,
                                  theme->paper);
            sap_draw_frame(h, the_screen, (sap_rect){gx + 1, gy + 4, 22, 12}, 1, ink);
            break;

        case PT_TOOL_ROUND_RECT:
            sap_draw_pattern_round_box(h, the_screen, (sap_rect){gx + 1, gy + 4, 22, 12}, 5, &SAP_PATTERN_HALF,
                                       ink, theme->paper);
            sap_draw_round_box_outline(h, the_screen, (sap_rect){gx + 1, gy + 4, 22, 12}, 5, ink);
            break;

        case PT_TOOL_POLYGON: /* the right triangle, its hypotenuse curved */
        {
            sap_point tri[6] = {{gx + 2, gy + 17},
                                {gx + 21, gy + 17},
                                {gx + 21, gy + 2},
                                {gx + 14, gy + 5},
                                {gx + 8, gy + 11},
                                {gx + 2, gy + 17}};
            sap_draw_pattern_polygon(h, the_screen, tri, 5, &SAP_PATTERN_HALF, ink, theme->paper);
            sap_draw_polyline(h, the_screen, tri, 6, ink);
            break;
        }

        case PT_TOOL_PIE: /* the quarter disc, its corner at the bottom right */
        {
            sap_point pie[7] = {{gx + 18, gy + 15},
                                {gx + 18, gy + 2},
                                {gx + 13, gy + 2},
                                {gx + 9, gy + 5},
                                {gx + 6, gy + 9},
                                {gx + 4, gy + 15},
                                {gx + 18, gy + 15}};
            sap_draw_pattern_polygon(h, the_screen, pie, 6, &SAP_PATTERN_HALF, ink, theme->paper);
            sap_draw_polyline(h, the_screen, pie, 7, ink);
            break;
        }

        case PT_TOOL_ELLIPSE:
            sap_draw_pattern_ellipse(h, the_screen, (sap_rect){gx + 1, gy + 5, 22, 11}, &SAP_PATTERN_HALF, ink,
                                     theme->paper);
            sap_draw_ellipse(h, the_screen, (sap_rect){gx + 1, gy + 5, 22, 11}, ink);
            break;

        case PT_TOOL_FREEFORM: /* the freeform blob */
        {
            sap_point blob[13] = {{gx + 3, gy + 5},  {gx + 7, gy + 2},  {gx + 13, gy + 3}, {gx + 19, gy + 5},
                                  {gx + 22, gy + 8}, {gx + 20, gy + 11}, {gx + 15, gy + 12}, {gx + 11, gy + 15},
                                  {gx + 7, gy + 17}, {gx + 5, gy + 14},  {gx + 6, gy + 10},  {gx + 3, gy + 5},
                                  {gx + 3, gy + 5}};
            sap_draw_pattern_polygon(h, the_screen, blob, 12, &SAP_PATTERN_HALF, ink, theme->paper);
            sap_draw_polyline(h, the_screen, blob, 13, ink);
            break;
        }

        default:
            break;
    }
}

static void draw_left_panel(sap_handle *h, sap_rect content)
{
    const sap_theme *theme = sap_theme_get(h);
    sap_rect         panel = {content.x, content.y, PT_PANEL_L_W, content.h};

    /* GEM Paint's panels sit on its desktop's half dither, a one-pixel black and white checker. */
    sap_draw_pattern_fill(h, the_screen, panel, &SAP_PATTERN_HALF, SAP_BLACK, SAP_WHITE);
    sap_draw_vline(h, the_screen, panel.x + panel.w - 1, panel.y, panel.h, theme->text);

    for(int t = 0; t < PT_TOOL_COUNT; t++)
    {
        sap_rect cell = tool_cell(content, t);
        sap_draw_fill(h, the_screen, cell, theme->paper);
        sap_draw_frame(h, the_screen, cell, 2, theme->text);
        draw_tool_glyph(h, t, cell);

        if(t == selected_tool) sap_draw_invert(h, the_screen, cell);
    }

    /* The ink palette: a black band with the sixteen cells on it, the selected one framed. */
    sap_rect grid = ink_grid(content);
    sap_draw_fill(h, the_screen, (sap_rect){grid.x - 2, grid.y - 2, grid.w + 4, grid.h + 4}, SAP_BLACK);

    for(int i = 0; i < 16; i++)
    {
        sap_rect cell = ink_cell(content, i);
        sap_draw_fill(h, the_screen, cell, ink_colours[ink_order[i]]);

        if(ink_order[i] == selected_ink) sap_draw_frame(h, the_screen, cell, 1, SAP_WHITE);
    }

    /* The width slider, as GEM Paint draws it: a framed white box holding the track with its slot, the
     * thumb, the scale beside the track, the line's width as a vertical stroke over the readout, and the
     * readout box at the bottom right. */
    sap_rect box = slider_box(content);
    sap_draw_fill(h, the_screen, box, theme->paper);
    sap_draw_frame(h, the_screen, box, 1, theme->text);

    sap_rect track = width_track(content);
    sap_draw_frame(h, the_screen, track, 1, theme->text);
    sap_draw_vline(h, the_screen, track.x + track.w / 2, track.y + 2, track.h - 4, theme->text);

    /* The scale: a spine beside the track with a tick per width, the end ticks the longer. */
    int spine_x = box.x + 32;
    sap_draw_vline(h, the_screen, spine_x, track.y, track.h, theme->text);

    for(int i = 0; i <= PT_WIDTH_MAX - PT_WIDTH_MIN; i++)
    {
        int ty  = track.y + i * (track.h - 1) / (PT_WIDTH_MAX - PT_WIDTH_MIN);
        int end = (i == 0 || i == PT_WIDTH_MAX - PT_WIDTH_MIN);

        sap_draw_hline(h, the_screen, spine_x - (end ? 8 : 5), ty, end ? 10 : 6, theme->text);
    }

    /* The thumb: a dithered band over a solid body, a margin wider than the track. */
    int thumb_h = 11;
    int thumb_y = track.y + (line_width - PT_WIDTH_MIN) * (track.h - thumb_h) / (PT_WIDTH_MAX - PT_WIDTH_MIN);
    sap_rect thumb = {track.x - 1, thumb_y, track.w + 2, thumb_h};

    sap_draw_pattern_fill(h, the_screen, (sap_rect){thumb.x, thumb.y, thumb.w, 4}, &SAP_PATTERN_HALF,
                          theme->text, theme->paper);
    sap_draw_fill(h, the_screen, (sap_rect){thumb.x, thumb.y + 4, thumb.w, thumb.h - 4}, theme->text);
    sap_draw_frame(h, the_screen, thumb, 1, theme->text);

    /* The line's width as a vertical stroke, centred over the readout. */
    sap_rect readout  = width_readout(content);
    int      stroke_x = readout.x + readout.w / 2 - (line_width - 1) / 2;

    for(int i = 0; i < line_width; i++)
        sap_draw_vline(h, the_screen, stroke_x + i, box.y + 4, readout.y - box.y - 8, theme->text);

    char number[8];
    snprintf(number, sizeof(number), "%d", line_width);
    sap_draw_fill(h, the_screen, readout, theme->paper);
    sap_draw_frame(h, the_screen, readout, 1, theme->text);
    draw_text_centered(h, readout, number, theme->text);
}

static void draw_right_panel(sap_handle *h, sap_rect content, int line_h)
{
    const sap_theme *theme = sap_theme_get(h);
    sap_rect         panel = right_panel(content);

    sap_draw_pattern_fill(h, the_screen, panel, &SAP_PATTERN_HALF, SAP_BLACK, SAP_WHITE);
    sap_draw_vline(h, the_screen, panel.x, panel.y, panel.h, theme->text);

    /* The preview card: white, holding the black preview box and the pattern's name below it. The preview
     * shows the selected pattern, or black with the name NONE when none is selected, as GEM Paint opens. */
    sap_rect card = preview_card(content);
    sap_draw_fill(h, the_screen, card, theme->paper);

    sap_rect preview = preview_box(content);

    if(selected_pattern >= 0)
    {
        const pt_swatch_def *sw  = &swatch_defs[selected_pattern];
        const sap_pattern   *pat = sw->kind ? &SAP_PATTERN_HALF : &SAP_PATTERN_SOLID;
        sap_draw_pattern_fill(h, the_screen, preview, pat, ink_colours[sw->fg], ink_colours[sw->bg]);
    }
    else
    {
        sap_draw_fill(h, the_screen, preview, theme->text);
    }

    sap_draw_frame(h, the_screen, preview, 1, theme->text);

    char name[16];

    if(selected_pattern >= 0)
        snprintf(name, sizeof(name), "%d", selected_pattern + 1);
    else
        snprintf(name, sizeof(name), "%s", PT_STR(PT_STR_PATTERN_NONE));

    draw_text_centered(h, (sap_rect){card.x, preview.y + preview.h + 2, card.w, card.h - (preview.y - card.y) - preview.h - 2},
                       name, theme->text);

    /* The patterns: a black band holding the twenty-one cells, two pixels apart, the selected one
     * inverted. */
    sap_rect grid = swatch_grid(content, line_h);
    sap_draw_fill(h, the_screen, (sap_rect){grid.x - 2, grid.y - 2, grid.w + 4, grid.h + 4}, SAP_BLACK);

    for(int p = 0; p < PT_PATTERN_COUNT; p++)
    {
        sap_rect             cell = swatch_cell(content, p, line_h);
        const pt_swatch_def *sw   = &swatch_defs[p];
        const sap_pattern   *pat  = sw->kind ? &SAP_PATTERN_HALF : &SAP_PATTERN_SOLID;
        sap_draw_pattern_fill(h, the_screen, cell, pat, ink_colours[sw->fg], ink_colours[sw->bg]);

        if(p == selected_pattern) sap_draw_invert(h, the_screen, cell);
    }
}

static void draw_all(sap_handle *h, sap_window *win, sap_rect wr)
{
    const sap_theme *theme = sap_theme_get(h);
    sap_rect         content = content_rect(h, win, wr);
    int              line_h  = 16;

    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);
    sap_draw_set_window(h, win);

    sap_draw_fill(h, the_screen, content, theme->paper);

    draw_left_panel(h, content);
    draw_right_panel(h, content, line_h);

    /* The canvas: empty paper until the picture increments, with the grid when Grid On is checked. */
    sap_rect canvas = canvas_rect(content);
    sap_draw_fill(h, the_screen, canvas, theme->paper);
    sap_draw_frame(h, the_screen, canvas, 1, theme->text);

    if(grid_on)
        for(int x = canvas.x + 8; x < canvas.x + canvas.w - 1; x += 8)
            for(int y = canvas.y + 8; y < canvas.y + canvas.h - 1; y += 8)
                sap_draw_pixel(h, the_screen, x, y, theme->text);

    sap_draw_flush(h, content);
}

/* ----- Hit testing, in desktop coordinates. Returns a tool index, 100 + an ink index, 200 + a pattern
 * index, 300 for the width track, or -1. */
static int panel_hit(sap_handle *h, sap_window *win, sap_rect wr, int x, int y, int line_h)
{
    sap_rect content = content_rect(h, win, wr);

    for(int t = 0; t < PT_TOOL_COUNT; t++)
        if(sap_rect_contains(tool_cell(content, t), x, y)) return t;

    for(int i = 0; i < 16; i++)
        if(sap_rect_contains(ink_cell(content, i), x, y)) return 100 + ink_order[i];

    for(int p = 0; p < PT_PATTERN_COUNT; p++)
        if(sap_rect_contains(swatch_cell(content, p, line_h), x, y)) return 200 + p;

    if(sap_rect_contains(width_track(content), x, y)) return 300;

    return -1;
}

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls with the host's function table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    pt_strings_load(h);
    init_colours();
    build_menu(h);
    sap_menu_bar_set(h, &menu_root);

    sap_rect desktop = sap_desktop_rect(h);

    if(desktop.w <= 0 || desktop.h <= 0) desktop = (sap_rect){0, 0, 640, 480};

    int w   = PT_OPEN_W;
    int hgt = PT_OPEN_H;

    if(w > desktop.w) w = desktop.w;

    if(hgt > desktop.h) hgt = desktop.h;

    sap_rect wr = {desktop.x + (desktop.w - w) / 2, desktop.y + (desktop.h - hgt) / 2, w, hgt};

    sap_window *win = sap_window_create(h, wr, PT_STR(PT_STR_UNTITLED));

    if(!win)
    {
        sap_exit(h);
        return 1;
    }

    the_screen = sap_draw_screen(h);
    sap_window_show(h, win, true);

    int  line_h    = 16;
    bool running   = true;
    bool redraw    = true;
    bool mouse_down = false;

    sap_draw_text_measure(h, NULL, "", 0, NULL, &line_h);

    while(running)
    {
        if(redraw)
        {
            draw_all(h, win, wr);
            redraw = false;
        }

        sap_event e;
        sap_event_wait(h, &e, 100);

        switch(e.kind)
        {
            case SAP_EVENT_MOUSE:
            {
                bool down = (e.buttons & SAP_MOUSE_LEFT) != 0;

                if(e.window == win && down && !mouse_down)
                {
                    int hit = panel_hit(h, win, wr, e.x, e.y, line_h);

                    if(hit >= 0 && hit < 100) selected_tool = hit;
                    else if(hit >= 100 && hit < 200) selected_ink = hit - 100;
                    else if(hit >= 200 && hit < 300) selected_pattern = hit - 200;
                    else if(hit == 300)
                    {
                        sap_rect track = width_track(content_rect(h, win, wr));
                        int      pos   = e.y - track.y;

                        if(pos < 0) pos = 0;
                        if(pos > track.h - 1) pos = track.h - 1;

                        line_width = PT_WIDTH_MIN + pos * (PT_WIDTH_MAX - PT_WIDTH_MIN) / (track.h - 1);
                    }

                    if(hit >= 0) redraw = true;
                }

                mouse_down = down;
                break;
            }

            case SAP_EVENT_SIZED:
            case SAP_EVENT_MOVED:
            case SAP_EVENT_TOPPED:
                if(e.window == win && e.rect.w > 0 && e.rect.h > 0) wr = e.rect;

                redraw = true;
                break;

            case SAP_EVENT_REDRAW:
                redraw = true;
                break;

            case SAP_EVENT_CLOSED:
                if(e.window == win) running = false;
                break;

            case SAP_EVENT_MENU:
                switch(e.command)
                {
                    case PT_CMD_QUIT:
                    case PT_CMD_CLOSE: /* one document: closing it ends the program for now */
                        running = false;
                        break;

                    case PT_CMD_INFO:
                        sap_dialog_alert(h, SAP_ICON_NOTE, PT_STR(PT_STR_ABOUT), PT_STR(PT_STR_BTN_OK), 0);
                        break;

                    case PT_CMD_GRID_ON:
                        grid_on = !grid_on;
                        if(grid_item) grid_item->state ^= SAP_OBJ_STATE_CHECKED;
                        redraw = true;
                        break;

                    case PT_CMD_TRANSPARENT_ON:
                        if(transparent_item) transparent_item->state ^= SAP_OBJ_STATE_CHECKED;
                        break;

                    default:
                        sap_dialog_alert(h, SAP_ICON_NOTE, PT_STR(PT_STR_NOT_THERE_YET), PT_STR(PT_STR_BTN_OK),
                                         0);
                        break;
                }

                break;

            default:
                break;
        }
    }

    sap_window_destroy(h, win);
    sap_exit(h);
    return 0;
}