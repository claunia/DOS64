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
 * @file hwinfo.h
 * @brief The system calls that list the machine's hardware (D174).
 */

#ifndef DOS64_KERNEL_CORE_HWINFO_H
#define DOS64_KERNEL_CORE_HWINFO_H

/** Registers DOS64_SYS_PCI_FUNCTION, DOS64_SYS_USB_DEVICE, DOS64_SYS_ACPI_DEVICE, DOS64_SYS_SMBIOS and
 * DOS64_SYS_ACPI_TABLE. */
void hwinfo_syscalls_init(void);

#endif  // DOS64_KERNEL_CORE_HWINFO_H