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
 * @file commands.h
 * @brief MAXVIEW's commands, as its menus give them.
 */

#ifndef MAXVIEW_COMMANDS_H
#define MAXVIEW_COMMANDS_H

#define MAXVIEW_CPANEL_COMMAND "C:\\DOS64\\SAPPHIRE\\CPANEL.APP"

enum
{
    CMD_OPEN = 1,
    CMD_SHOW,
    CMD_FIND,
    CMD_COPY,
    CMD_DELETE,
    CMD_INFO,
    CMD_PASSWORD,
    CMD_UNDELETE,
    CMD_FORMAT,
    CMD_EXIT,
    CMD_CONFIGURE,
    CMD_PREFERENCES,
    CMD_GLOBAL_PASSWORD,
    CMD_SAVE,
    CMD_DOS,
    CMD_CLOSE,
    CMD_RESIZE,
    CMD_REFRESH,
    CMD_TREE,
    CMD_TEXT,
    CMD_ICONS,
    CMD_NAME,
    CMD_TYPE,
    CMD_SIZE,
    CMD_DATE,
    CMD_WILDCARDS,
    CMD_HELP_MENUS,
    CMD_HELP_DIALOGS,
    CMD_HELP_WINDOWS,
    CMD_HELP_TREES,
    CMD_INFORMATION,
    CMD_NEWWINDOW,
    CMD_CONTROLPANEL,
    CMD_NEWGROUP,
    CMD_NEWSHORTCUT,
    CMD_RENAMEGROUP,
    CMD_REMOVEGROUP,
    CMD_REMOVESHORTCUT,
};

#endif  // MAXVIEW_COMMANDS_H