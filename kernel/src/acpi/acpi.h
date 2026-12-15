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
 * @file acpi.h
 * @brief ACPI table discovery.
 *
 * Only the static tables are read; there is no AML interpreter. What the rest of the kernel needs from them is
 * collected in acpi_info.
 */

#ifndef DOS64_KERNEL_ACPI_ACPI_H
#define DOS64_KERNEL_ACPI_ACPI_H

#include <stdbool.h>
#include <stdint.h>

#define ACPI_MAX_IOAPICS   8
#define ACPI_MAX_OVERRIDES 24
#define ACPI_MAX_ECAM      4

/** Header shared by every ACPI table. */
typedef struct __attribute__((packed))
{
    char     signature[4];
    uint32_t length;
    uint8_t  revision;
    uint8_t  checksum;
    char     oem_id[6];
    char     oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} acpi_header;

/** ACPI generic address structure. */
typedef struct __attribute__((packed))
{
    uint8_t  space;  ///< 0 memory, 1 I/O ports
    uint8_t  bit_width;
    uint8_t  bit_offset;
    uint8_t  access_size;
    uint64_t address;
} acpi_address;

#define ACPI_SPACE_MEMORY 0
#define ACPI_SPACE_IO     1

typedef struct
{
    uint8_t  id;
    uint32_t address;
    uint32_t gsi_base;  ///< First global system interrupt it handles.
} acpi_ioapic;

/** An ISA interrupt routed to another global system interrupt, or with other polarity or trigger mode. */
typedef struct
{
    uint8_t  irq;
    uint32_t gsi;
    uint16_t flags;  ///< MPS INTI flags: bits 0-1 polarity, bits 2-3 trigger mode.
} acpi_override;

/** A range of PCI buses with memory-mapped configuration space. */
typedef struct
{
    uint64_t base;
    uint16_t segment;
    uint8_t  bus_start;
    uint8_t  bus_end;
} acpi_ecam;

typedef struct
{
    bool present;  ///< The firmware provided valid ACPI tables.

    // MADT
    bool          has_madt;
    uint64_t      lapic_address;
    uint32_t      cpu_count;
    bool          has_8259;  ///< The MADT says dual 8259 PICs are present.
    acpi_ioapic   ioapics[ACPI_MAX_IOAPICS];
    uint32_t      ioapic_count;
    acpi_override overrides[ACPI_MAX_OVERRIDES];
    uint32_t      override_count;

    // FADT
    bool         has_fadt;
    acpi_address reset_register;
    uint8_t      reset_value;
    bool         has_reset_register;
    uint8_t      century_register;  ///< CMOS register holding the century, 0 when none.
    uint16_t     boot_flags;        ///< IA-PC boot architecture flags.

    // HPET
    uint64_t hpet_address;

    // MCFG
    acpi_ecam ecam[ACPI_MAX_ECAM];
    uint32_t  ecam_count;
} acpi_tables;

/// IA-PC boot architecture flags in the FADT.
#define ACPI_BOOT_LEGACY_DEVICES 0x0001
#define ACPI_BOOT_8042           0x0002
#define ACPI_BOOT_NO_VGA         0x0004
#define ACPI_BOOT_NO_CMOS_RTC    0x0020

extern acpi_tables acpi_info;

/** Validates the RSDP and the root table and reads the MADT, FADT, HPET and MCFG. */
void acpi_init(void);

/** Finds the @p index th table (counting from 0) with @p signature. Returns NULL when there is none. */
const acpi_header *acpi_find_table(const char signature[4], uint32_t index);

#endif  // DOS64_KERNEL_ACPI_ACPI_H