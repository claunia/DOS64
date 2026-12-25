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
 * @brief ACPI table discovery, and the AML namespace.
 *
 * acpi_init() reads the static tables and collects what the rest of the kernel needs from them in acpi_info. Later,
 * once memory, the timer and PCI are up, acpi_namespace_init() loads the DSDT and the SSDTs into the AML
 * interpreter, initializes the devices, and looks up the objects the kernel uses: the floppy controller and \_S5.
 */

#ifndef DOS64_KERNEL_ACPI_ACPI_H
#define DOS64_KERNEL_ACPI_ACPI_H

#include <stdbool.h>
#include <stdint.h>

#include "acpi/aml.h"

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
    uint64_t     dsdt_address;
    uint32_t     smi_command;   ///< The port that switches the firmware into ACPI mode.
    uint8_t      acpi_enable;   ///< The value that does it.
    acpi_address pm1a_control;  ///< PM1 control registers, where sleep states are entered.
    acpi_address pm1b_control;
    acpi_address pm1a_event;  ///< PM1 event blocks: status, then enable, each half the block.
    acpi_address pm1b_event;
    uint8_t      pm1_event_length;
    acpi_address gpe_blocks[2];  ///< General-purpose event blocks: status bytes, then as many enable bytes.
    uint8_t      gpe_lengths[2];
    acpi_address reset_register;
    uint8_t      reset_value;
    bool         has_reset_register;
    uint8_t      century_register;  ///< CMOS register holding the century, 0 when none.
    uint8_t      day_alarm;         ///< CMOS register of the RTC alarm's day of the month, 0 when none.
    uint8_t      month_alarm;       ///< CMOS register of the RTC alarm's month, 0 when none.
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

/** Maps the table at @p physical and checks its checksum. Returns NULL when it is not valid. */
const acpi_header *acpi_map_table(uint64_t physical);

/** Maps @p length bytes of firmware memory at @p physical, without checking them; NULL when they cannot be. */
const void *acpi_map_memory(uint64_t physical, uint64_t length);

/**
 * The physical address of table @p index of those the firmware gives: 0 the root table (the XSDT, or the RSDT), then
 * each it lists, then the DSDT and the FACS; 0 past the last.
 */
uint64_t acpi_table_address(uint32_t index);

/**
 * Loads the DSDT and the SSDTs into the AML namespace, tells the firmware the interrupt model (\_PIC), runs the
 * devices' _INI methods, and logs the floppy controllers it finds.
 */
void acpi_namespace_init(void);

/** The AML namespace, or NULL when there is none. */
aml_namespace *acpi_namespace(void);

/** The next device after @p after (NULL to start) whose _HID or _CID is @p id, such as "PNP0501". */
aml_node *acpi_find_device(const char *id, aml_node *after);

/**
 * Evaluates the object or method @p path, relative to @p scope (NULL for the root), with @p count arguments.
 * Returns AML_OK, AML_NOT_FOUND or AML_FAILED; on AML_OK, *result is released with aml_unref(acpi_namespace(), ...).
 */
int acpi_evaluate(aml_node *scope, const char *path, aml_object **args, uint32_t count, aml_object **result);

/** A floppy disk controller as ACPI describes it: its ports, IRQ and DMA channel, and its drives. */
typedef aml_floppy acpi_floppy;

/**
 * Describes the first present floppy disk controller (a PNP0700 device): its _CRS, _FDE and its drives' _FDI.
 * Returns false when ACPI describes none, or has no namespace.
 */
bool acpi_floppy_info(acpi_floppy *out);

/**
 * Enters the S5 sleep state (soft off) through the PM1 control registers, with the RTC's alarm enabled as a wake event
 * (RTC_EN) when @p rtc_wake. Returns only if that fails.
 */
void acpi_power_off(bool rtc_wake);

/** Whether the firmware describes the S5 sleep state, which acpi_power_off() enters. */
bool acpi_has_s5(void);

/** Switches the firmware into ACPI mode (SCI_EN) through the FADT's SMI command, if it is not there yet. */
void acpi_enable_mode(void);

/** Logs the next @p lines register accesses AML code makes, a repeated access as a count. 0 stops. */
void acpi_trace(uint32_t lines);

#endif  // DOS64_KERNEL_ACPI_ACPI_H