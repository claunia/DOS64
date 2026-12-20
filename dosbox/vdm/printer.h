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
 * @file printer.h
 * @brief The VDM's printers: LPT1 to LPT3 through DOS64's, network printers included (D266).
 */

#ifndef DOS64_VDM_PRINTER_H
#define DOS64_VDM_PRINTER_H

class DOS_Device;

/** The DOS device LPTn, @p index 0 for LPT1, whose output goes to DOS64's LPTn (DOSBox patch 0029). */
DOS_Device *VDM_PrinterDevice(int index);

/** INT 17h, the BIOS's printer functions, on DOS64's LPTn, in the emulated CPU's registers. */
void VDM_PrinterInt17();

/** A DOS program ends: while jobs are separate, what it printed on network printers prints now. */
void VDM_PrinterProgramEnded();

#endif  // DOS64_VDM_PRINTER_H