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
 * @file cdrom.h
 * @brief MSCDEX's CD drives on DOS64's: audio, sectors and the tray, for DOS programs (D267).
 */

#ifndef DOS64_VDM_CDROM_H
#define DOS64_VDM_CDROM_H

#include <memory>

class CDROM_Interface;

/** The path MSCDEX is given for DOS64's CD drive @p letter: "DOS64:D". */
void VDM_CdromPath(char letter, char path[8]);

/** A CD drive's interface on DOS64's, for a path VDM_CdromPath() made; empty for any other (DOSBox patch 0030). */
std::unique_ptr<CDROM_Interface> VDM_CdromInterface(const char *path);

#endif  // DOS64_VDM_CDROM_H