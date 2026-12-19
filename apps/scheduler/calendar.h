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
 * @file calendar.h
 * @brief SCHEDULER's calendar, where the events of SCHEDULER.INI are added, changed and deleted.
 */

#ifndef SCHEDULER_CALENDAR_H
#define SCHEDULER_CALENDAR_H

#include <stdbool.h>

/**
 * Runs the calendar on the events of @p ini_path. @p command, when not NULL, is the command the events added start
 * with. 0 when the schedule was not changed, 1 when the changes were saved, -1 when the screen could not be used.
 */
int calendar_run(const char *ini_path, const char *command);

#endif  // SCHEDULER_CALENDAR_H