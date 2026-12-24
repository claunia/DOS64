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
 * @file ifsboot.h
 * @brief Booting from an installable file system: the mini driver, then the hand-over to the full driver (D392).
 */

#ifndef DOS64_KERNEL_FS_IFSBOOT_H
#define DOS64_KERNEL_FS_IFSBOOT_H

#include <bootinfo.h>

/** Copies the mini driver the loader read, before the kernel takes the loader's memory back. */
void ifs_boot_take(const dos64_boot_info *info);

/**
 * Mounts the boot drive with the mini driver, reads its full driver through it, and hands the drive over to the full
 * driver, which reads everything from then on: once the drives are known, before anything else is read.
 */
void ifs_boot(void);

#endif  // DOS64_KERNEL_FS_IFSBOOT_H