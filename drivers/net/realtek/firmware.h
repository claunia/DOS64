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
 * @file firmware.h
 * @brief Realtek's firmware files for their Ethernet chips, as linux-firmware has them in rtl_nic (D134).
 *
 * A file is a header and a program of 32-bit operations on the PHY's registers, or with a switch on the MAC's: reads,
 * writes, masks, comparisons, jumps and delays. The program loads the chip's microcode and sets its parameters, so
 * the driver only checks the file and runs it; how a register number reaches the chip is the driver's.
 */

#ifndef DOS64_REALTEK_FIRMWARE_H
#define DOS64_REALTEK_FIRMWARE_H

#include <linux/firmware.h>

/** How a program reaches the chip: register numbers as the file has them, 0x1F selecting a page. */
typedef struct
{
    void *context;
    u16 (*phy_read)(void *context, unsigned reg);
    void (*phy_write)(void *context, unsigned reg, u16 value);
    u16 (*mac_read)(void *context, unsigned reg);  ///< NULL when the chip has no MAC MCU to reach.
    void (*mac_write)(void *context, unsigned reg, u16 value);
} rtl_fw_access;

/** A checked program. */
typedef struct
{
    const struct firmware *file;
    const __le32          *code;
    size_t                 length;       ///< In operations.
    char                   version[33];  ///< As the file names it, or the file's name.
} rtl_fw;

/** Reads and checks firmware file @p name: 0, or a negated error with nothing loaded. */
int rtl_fw_load(rtl_fw *fw, const char *name, struct device *device);

/** Runs a loaded program. */
void rtl_fw_run(const rtl_fw *fw, const rtl_fw_access *access);

void rtl_fw_release(rtl_fw *fw);

#endif  // DOS64_REALTEK_FIRMWARE_H