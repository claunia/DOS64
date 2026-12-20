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
 * @file password.h
 * @brief MAXVIEW's passwords (the ViewMAX guide's chapter 9): the Password and Global password dialogs, and the
 * Password Protected ones that ask for an item's password when an operation needs it.
 *
 * The kernel keeps the passwords (D239). A password typed in a Password Protected dialog is remembered for the item
 * while MAXVIEW runs, and put back after its name, NAME;PASSWORD, in every path MAXVIEW gives the system, so that a
 * folder opened once with its password opens what is in it, as DR-DOS's current directory did.
 */

#ifndef MAXVIEW_PASSWORD_H
#define MAXVIEW_PASSWORD_H

#include <stdbool.h>
#include <stdint.h>

#include "ui.h"

/** The ui the Password Protected dialogs are drawn on. */
void pw_init(ui *u);

/** @p path with the passwords remembered for it and for the folders on its way; the text lasts four calls. */
const char *pw_apply(const char *path);

/**
 * Runs @p op on @p path, with its passwords, and while the system answers that a password is missing, asks for the
 * item's in the Password Protected File (or Folder) dialog, remembers it and runs @p op again; Cancel gives the
 * failure. Returns what @p op returned.
 */
int64_t pw_run(const char *path, bool folder, int64_t (*op)(void *context, const char *path), void *context);

/** Asks for the passwords a folder needs to be listed, as opening it does; false when they were not given. */
bool pw_folder(const char *path);

/** File's Password: assigns or removes the password of a file or folder, @p path. */
void pw_assign(const char *path, bool folder);

/** Options' Global password: assigns or removes the global password, tried for every item. */
void pw_global(void);

#endif  // MAXVIEW_PASSWORD_H