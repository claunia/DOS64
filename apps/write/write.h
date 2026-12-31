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
 * @file write.h
 * @brief WRITE.APP's shared declarations: the menu commands.
 *
 * Sapphire Write is a clean-room recreation of GEM Write 1.0: its interface follows what the
 * original shows (menus, shortcuts, document window, status line), rebuilt from observation in the
 * MS-DOS VM and from the decompilation read only to learn what it does, with none of its code. This
 * first increment lays out the menu bar and the document window; the document, its text and the
 * commands come in the next ones.
 */

#ifndef WRITE_H
#define WRITE_H

#include <stdint.h>

#include <sapphire/control.h>
#include <sapphire/draw.h>
#include <sapphire/resource.h>
#include <sapphire/sapphire.h>
#include <sapphire/selector.h>
#include <sapphire/theme.h>
#include <sapphire/window.h>

#include "strings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* The menu commands, the value each item answers with (SAP_EVENT_MENU's command). The gaps keep
     * each menu's commands together as the tables grow. */
    enum
    {
        WT_CMD_QUIT = 1,
        WT_CMD_INFO = 2,
        WT_CMD_NEW = 100,
        WT_CMD_OPEN,
        WT_CMD_INSERT_TEXT,
        WT_CMD_INSERT_GRAPHICS,
        WT_CMD_SAVE,
        WT_CMD_SAVE_AS,
        WT_CMD_ABANDON,
        WT_CMD_INSERT_LINE = 200,
        WT_CMD_CENTER_LINE,
        WT_CMD_DELETE_LINE,
        WT_CMD_MOVE,
        WT_CMD_COPY,
        WT_CMD_DELETE,
        WT_CMD_FIND = 300,
        WT_CMD_REPLACE,
        WT_CMD_FIND_NEXT,
        WT_CMD_REPLACE_NEXT,
        WT_CMD_GOTO,
        WT_CMD_NORMAL = 400,
        WT_CMD_BOLD,
        WT_CMD_ITALIC,
        WT_CMD_UNDERLINE,
        WT_CMD_SIZE_10 = 410,
        WT_CMD_SIZE_12,
        WT_CMD_SIZE_14,
        WT_CMD_SIZE_16,
        WT_CMD_SIZE_20,
        WT_CMD_SIZE_24,
        WT_CMD_FONT_PICK = 416,
        WT_CMD_GRAPHICS = 500,
        WT_CMD_AUTORREFORMAT,
        WT_CMD_INSERT_MODE,
        WT_CMD_RULER,
        WT_CMD_TABS_MARGINS,
        WT_CMD_FORMAT,
        WT_CMD_REFORMAT,
        WT_CMD_SHORTCUTS = 600,
        WT_CMD_PREFERENCES,
        WT_CMD_SYMBOLS = 700 /* Ctrl+F3: show/hide the attribute symbols */
    };

#ifdef __cplusplus
}
#endif

#endif