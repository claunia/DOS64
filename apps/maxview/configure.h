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
 * @file configure.h
 * @brief MAXVIEW's Configure Application dialog: an application's document types, whether it takes parameters, and
 *        its icon set.
 */

#ifndef MAXVIEW_CONFIGURE_H
#define MAXVIEW_CONFIGURE_H

#include "view.h"

/** Configures the application selected, or the application of the document selected. */
void configure_application(view *v);

/** Whether there is something Configure application can be used on: an application or a document selected. */
bool configure_possible(view *v);

#endif  // MAXVIEW_CONFIGURE_H