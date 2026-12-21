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
 * @file pci.h
 * @brief PCI configuration space, enumeration and device setup.
 *
 * Configuration space is reached through the memory-mapped ECAM window ACPI's MCFG table describes, or through the
 * legacy 0xCF8/0xCFC ports without one, which reach only its first 256 bytes: past them, reads give all ones and writes
 * are dropped. Only segment 0 is reached. Devices are found once at start-up by walking the buses behind bridges.
 * Interrupts use MSI or MSI-X, else the legacy INTx line, which ACPI's _PRT routes to a GSI.
 */

#ifndef DOS64_KERNEL_BUS_PCI_H
#define DOS64_KERNEL_BUS_PCI_H

#include <stdbool.h>
#include <stdint.h>

#define PCI_MAX_DEVICES 256

/// Configuration space registers.
#define PCI_VENDOR_ID      0x00
#define PCI_DEVICE_ID      0x02
#define PCI_COMMAND        0x04
#define PCI_STATUS         0x06
#define PCI_CLASS_REVISION 0x08
#define PCI_HEADER_TYPE    0x0E
#define PCI_BAR0           0x10
#define PCI_SECONDARY_BUS  0x19
#define PCI_INTERRUPT_PIN  0x3D
#define PCI_CAPABILITIES   0x34

#define PCI_COMMAND_IO            0x0001
#define PCI_COMMAND_MEMORY        0x0002
#define PCI_COMMAND_BUS_MASTER    0x0004
#define PCI_COMMAND_NO_INTERRUPTS 0x0400

typedef struct
{
    uint16_t segment;
    uint8_t  bus;
    uint8_t  device;
    uint8_t  function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t  class_code;
    uint8_t  subclass;
    uint8_t  prog_if;
    uint8_t  revision;
    uint8_t  header_type;
} pci_device;

/** Finds the configuration mechanism and lists every device. */
void pci_init(void);

/**
 * The GSI of @p device's INTx line, as ACPI's _PRT routes it, through the bridges above it, and its trigger and
 * polarity: false when it has no line, or no _PRT says where it goes.
 */
bool pci_intx_route(const pci_device *device, uint32_t *gsi, bool *level, bool *active_low);

/** After the AML namespace is loaded: finds ECAM from a PCIe host bridge's _CBA when MCFG gave none, and scans again.
 */
void pci_acpi_init(void);

/** Number of devices found, and the @p index th one. */
uint32_t          pci_device_count(void);
const pci_device *pci_get(uint32_t index);

/**
 * Finds the @p index th device (counting from 0) of a class, subclass and programming interface. 0xFF for
 * @p prog_if matches any interface.
 */
const pci_device *pci_find_class(uint8_t class_code, uint8_t subclass, uint8_t prog_if, uint32_t index);

uint8_t  pci_read8(const pci_device *device, uint16_t offset);
uint16_t pci_read16(const pci_device *device, uint16_t offset);
uint32_t pci_read32(const pci_device *device, uint16_t offset);
void     pci_write32(const pci_device *device, uint16_t offset, uint32_t value);

/**
 * Writes a part of a double word, the rest of which is written back as read, but for the status bits a one would clear
 * (the status register beside the command register, and the like), which are written as zeros: they stay as they were.
 */
void pci_write16(const pci_device *device, uint16_t offset, uint16_t value);
void pci_write8(const pci_device *device, uint16_t offset, uint8_t value);

/** A decoded base address register. */
typedef struct
{
    uint64_t address;
    uint64_t size;
    bool     io;  ///< I/O ports rather than memory.
    bool     prefetchable;
} pci_bar;

/**
 * Decodes BAR @p index (0 to 5), measuring its size, which turns the device's decoding off for a moment: once its
 * driver has started, pci_cached_bar instead. Returns false when it is not implemented.
 */
bool pci_read_bar(const pci_device *device, uint32_t index, pci_bar *bar);

/** BAR @p bar of function @p index as the scan sized it, without touching the device: false for an unused one. */
bool pci_cached_bar(uint32_t index, uint32_t bar, pci_bar *out);

/** Whether the function's extended configuration space, from offset 0x100, can be read: through ECAM. */
bool pci_has_extended(const pci_device *device);

/** Turns on memory and I/O decoding and bus mastering, so the device can do DMA. */
void pci_enable(const pci_device *device);

/**
 * Makes the device signal @p vector on this CPU with MSI, and turns its legacy interrupt line off.
 * @return false when the device has no MSI capability.
 */
bool pci_enable_msi(const pci_device *device, uint8_t vector);

/**
 * Makes entry @p entry of the device's MSI-X table signal @p vector on this CPU, enables MSI-X and turns the legacy
 * interrupt line off. The other entries keep their state.
 * @return false when the device has no MSI-X capability or no such entry.
 */
bool pci_enable_msix(const pci_device *device, uint32_t entry, uint8_t vector);

/** Turns the device's MSI and MSI-X off, where it has them. */
void pci_disable_msi(const pci_device *device);

#endif  // DOS64_KERNEL_BUS_PCI_H