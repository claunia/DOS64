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
 * @file drive.h
 * @brief DOS64's drives under the same letters in the VDM.
 */

#ifndef DOS64_VDM_DRIVE_H
#define DOS64_VDM_DRIVE_H

/**
 * Mounts every DOS64 drive but Z:, DOSBox's own, under its letter, with DOS64's current directory; once DOSBox's DOS
 * is initialised.
 */
void VDM_MountDrives();

#include <cstdint>

class DOS_File;

/** The DOS64 handle of a file the VDM's drives opened, or -1 for one of DOSBox's own. */
int64_t VDM_NativeHandle(const DOS_File &file);

/** Whether a drive of the VDM, 0 for A:, is one of DOS64's. */
bool VDM_IsDos64Drive(uint8_t drive);

/** Mounts DOS64's drive @p drive, 0 for A:, which a DOS program has just connected to a share: false without it. */
bool VDM_MountDrive(uint8_t drive);

/** Takes away the VDM's drive @p drive, 0 for A:, whose share a DOS program has disconnected. */
void VDM_UnmountDrive(uint8_t drive);

#endif  // DOS64_VDM_DRIVE_H