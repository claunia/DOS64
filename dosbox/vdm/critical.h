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
 * @file critical.h
 * @brief DOS64's critical errors through the DOS program's INT 24h (D264).
 */

#ifndef DOS64_VDM_CRITICAL_H
#define DOS64_VDM_CRITICAL_H

#include <cstdint>

/**
 * Takes DOS64's critical errors for the VDM and points INT 24h at DOS's prompt, drawn on the VDM's screen: the shell
 * chains its INT 24h to it (DOSBox patch 0028).
 */
void VDM_CriticalInit();

/** Forgets an Abort: each INT 21h call starts without one (DOSBox patch 0028). */
void VDM_CriticalAbortClear();

/** Whether the program's handler answered Abort during the INT 21h call, which then ends the program. */
bool VDM_CriticalAbortPending();

/**
 * Makes a DOS64 call for the DOS program. A critical error it meets is put to the program's INT 24h, as DOS put it:
 * Retry makes the call again, Ignore gives @p ignored, and Fail and Abort the call's error, Abort ending the program
 * after its INT 21h call.
 */
int64_t VDM_CriticalCall(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f,
                         int64_t ignored);

/**
 * Before a call on drive @p drive, 0 for A:: when A: and B: are one floppy drive that is the other letter now, asks
 * for the diskette as DOS did, on the VDM's screen rather than the kernel on the console: the program's INT 2Fh
 * AX=4A00h first, then "Insert diskette for drive B:" unless it answered CX=FFFFh, and the drive becomes the letter,
 * kept at 0050h:0004h as in DOS (D268).
 */
void VDM_FloppyLetter(uint8_t drive);

#endif  // DOS64_VDM_CRITICAL_H