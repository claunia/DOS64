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
 * @file builtin.h
 * @brief The file system drivers built into DOS64.SYS for now: FAT, EXFAT and CDFS on lib/fs, and the old redirector's.
 *
 * D392's step 2: drivers/fs's adapter compiled into the kernel, so that DOS64 reads its volumes as before through the
 * IFS manager, until FAT.IFS, EXFAT.IFS and CDFS.IFS take their place; and REDIR, a remote FSD that serves the drives
 * the old network redirector gives the kernel, until SMB.SYS becomes SMB.IFS.
 */

#ifndef DOS64_KERNEL_FS_BUILTIN_H
#define DOS64_KERNEL_FS_BUILTIN_H

#include "fs/ifs.h"
#include "fsd.h"

/** The old redirector's drives' FSD, which vfs_add_network() attaches them to. */
extern ifs_fsd builtin_redirector_fsd;

/**
 * Registers FAT, EXFAT and CDFS, in that order, and REDIR: at the end of FS_MOUNT's poll, which the FSDs loaded from
 * files go before.
 */
void builtin_fsds_register(void);

#endif  // DOS64_KERNEL_FS_BUILTIN_H