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
 * @file protect.h
 * @brief Delete protection (D198): the Delete Tracker and the Delete Sentry of each drive.
 */

#ifndef DOS64_KERNEL_PROC_PROTECT_H
#define DOS64_KERNEL_PROC_PROTECT_H

#include <fs/fs.h>

#include "fs/ifs.h"

/**
 * Deletes @p victim, the file @p path names ("C:\DIR\NAME.TXT") and @p target is for its FSD, of drive @p index (0 for
 * A:), as the drive's protection says: the Sentry moves it into \SENTRY, the Tracker records where it was first.
 */
fs_status protect_remove(int index, ifs_target *target, const fs_entry *victim, const char *path);

/** Registers DOS64_SYS_SET_PROTECTION, DOS64_SYS_GET_PROTECTION and DOS64_SYS_PURGE_SENTRY. */
void protect_syscalls_init(void);

#endif  // DOS64_KERNEL_PROC_PROTECT_H