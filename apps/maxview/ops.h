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
 * @file ops.h
 * @brief MAXVIEW's File menu: opening and running, showing a file, finding, copying, deleting, information and
 *        renaming, Undelete, Format diskette, and DOS's prompt.
 */

#ifndef MAXVIEW_OPS_H
#define MAXVIEW_OPS_H

#include "view.h"

/** Carries out a File menu command, or Options' Enter DOS commands. */
void ops_command(view *v, int command);

/** Opens an item in the active window as Open/Run does: programs run, documents with the program asked for. */
void ops_run_item(view *v, const item *it);

/** Copies the active window's chosen items to @p folder, as Copy and dragging do. */
void ops_copy_to(view *v, const char *folder);

#endif  // MAXVIEW_OPS_H