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
 * @file paint.h
 * @brief PAINT.APP's shared declarations: the menu commands, the tools and the panel layout.
 *
 * Sapphire Paint is a clean-room recreation of GEM Paint 2.01: its interface follows what the
 * original shows (menus, tool palette, ink colours, width slider, fill patterns), rebuilt from
 * observation, with none of its code. This first increment lays out the window, the menu bar and
 * the panels; the picture canvas and the tools' drawing come in the next ones.
 */

#ifndef PAINT_H
#define PAINT_H

#include <stdint.h>

#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/resource.h>
#include <sapphire/sapphire.h>
#include <sapphire/theme.h>
#include <sapphire/window.h>

#include "strings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* The menu commands, the value each item answers with (SAP_EVENT_MENU's command). */
    enum
    {
        PT_CMD_QUIT = 1,
        PT_CMD_INFO = 2,
        PT_CMD_NEW = 100,
        PT_CMD_OPEN,
        PT_CMD_CLOSE,
        PT_CMD_SAVE,
        PT_CMD_SAVE_AS,
        PT_CMD_ABANDON,
        PT_CMD_TO_OUTPUT,
        PT_CMD_UNDO,
        PT_CMD_GRID_ON,
        PT_CMD_TRANSPARENT_ON,
        PT_CMD_BRUSH_SHAPE,
        PT_CMD_VIEW_PICTURE,
        PT_CMD_SIZE_PICTURE,
        PT_CMD_CLEAR,
        PT_CMD_COMPLEMENT,
        PT_CMD_FLIP_H,
        PT_CMD_FLIP_V,
        PT_CMD_HIDE_PATTERNS,
        PT_CMD_MAKE_PATTERN,
        PT_CMD_EDIT_PATTERN,
        PT_CMD_LOAD_PATTERNS,
        PT_CMD_SAVE_PATTERNS,
        PT_CMD_TYPEFACE_SYSTEM,
        PT_CMD_TYPEFACE_SWISS,
        PT_CMD_TYPEFACE_DUTCH,
        PT_CMD_SIZE_7PT,
        PT_CMD_SIZE_8PT,
        PT_CMD_SIZE_10PT,
        PT_CMD_SIZE_14PT,
        PT_CMD_SIZE_16PT,
        PT_CMD_SIZE_18PT,
        PT_CMD_SIZE_20PT,
        PT_CMD_SIZE_28PT,
        PT_CMD_SIZE_36PT,
        PT_CMD_SIZE_72PT,
        PT_CMD_STYLE_NORMAL,
        PT_CMD_STYLE_BOLD,
        PT_CMD_STYLE_ITALIC,
        PT_CMD_STYLE_UNDERLINE,
        PT_CMD_STYLE_LEFT,
        PT_CMD_STYLE_CENTER,
        PT_CMD_STYLE_RIGHT,
        PT_CMD_SNAPSHOT
    };

    /* The tools of the palette, in their grid order, as GEM Paint 2.01 shows them. */
    enum
    {
        PT_TOOL_MICROSCOPE, /* the microscope: magnify */
        PT_TOOL_MARQUEE,   /* the dotted rectangle: select an area */
        PT_TOOL_TEXT,
        PT_TOOL_PENCIL,    /* the pencil */
        PT_TOOL_ERASER,    /* the gum on the back of a pencil */
        PT_TOOL_LINE,      /* the slash line */
        PT_TOOL_BRUSH,     /* the brush pressed against a surface */
        PT_TOOL_AIRBRUSH,  /* the airbrush */
        PT_TOOL_FAUCET,    /* the faucet, open, water running: fill */
        PT_TOOL_RECT,      /* the dither-filled rectangle */
        PT_TOOL_ROUND_RECT,
        PT_TOOL_POLYGON,   /* the right triangle */
        PT_TOOL_PIE,       /* the quarter disc */
        PT_TOOL_ELLIPSE,
        PT_TOOL_FREEFORM,  /* the freeform blob */
        PT_TOOL_COUNT
    };

    /* The window's size as it opens. */
#define PT_OPEN_W 608
#define PT_OPEN_H 448

    /* The left panel: the tool grid, the ink colours and the width slider. */
#define PT_PANEL_L_W   100
#define PT_TOOL_COLS   3
#define PT_TOOL_ROWS   5
#define PT_TOOL_CELL_W 32
#define PT_TOOL_CELL_H 32
#define PT_INK_COLS    4
#define PT_INK_CELL_W  20
#define PT_INK_CELL_H  8
#define PT_INK_GAP     2
#define PT_WIDTH_MIN   1
#define PT_WIDTH_MAX   41 /* GEM Paint's slider runs to 41, read out under the track */
#define PT_SLIDER_W    96
#define PT_SLIDER_H    84

/* The brush's default tip, as the original's Brush Shape dialog opens with it selected: a solid
 * rectangle whose top left sits at the pointer. The eraser stamps the same shape in white. */
#define PT_TIP_W 14
#define PT_TIP_H 12

/* The text tool's faces and sizes, as the Typeface menu offers them; 8 and 16 point are greyed
 * out in the original and stay disabled here. */
#define PT_FACE_SYSTEM 0
#define PT_FACE_SWISS  1
#define PT_FACE_DUTCH  2
#define PT_SIZE_COUNT  8

    /* The right panel: the pattern preview, its name and the fill patterns. */
#define PT_PANEL_R_W   140
#define PT_PREVIEW_W   82
#define PT_PREVIEW_H   48
#define PT_SWATCH_COLS 3
#define PT_SWATCH_ROWS 7
#define PT_SWATCH_W    32
#define PT_SWATCH_H    32
#define PT_PATTERN_COUNT 21

#ifdef __cplusplus
}
#endif

#endif