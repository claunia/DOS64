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
 * @file ahci_port.h
 * @brief An AHCI port's command engine: one command in slot 0, and what is done when it fails.
 *
 * The engine reaches the hardware only through the hooks at the end of this file, which ahci.c gives the kernel and
 * the unit tests give a model of a port, so that what it does on timeouts and errors is tested on the host.
 */

#ifndef DOS64_DRIVERS_STORAGE_AHCI_PORT_H
#define DOS64_DRIVERS_STORAGE_AHCI_PORT_H

#include <stdbool.h>
#include <stdint.h>

#include "block/block.h"

// Port registers, from 0x100 + port * 0x80
#define PORT_CLB  0x00
#define PORT_CLBU 0x04
#define PORT_FB   0x08
#define PORT_FBU  0x0C
#define PORT_IS   0x10
#define PORT_IE   0x14
#define PORT_CMD  0x18
#define PORT_TFD  0x20
#define PORT_SIG  0x24
#define PORT_SSTS 0x28
#define PORT_SCTL 0x2C
#define PORT_SERR 0x30
#define PORT_CI   0x38

#define CMD_ST  (1U << 0)
#define CMD_SUD (1U << 1)
#define CMD_POD (1U << 2)
#define CMD_FRE (1U << 4)
#define CMD_FR  (1U << 14)
#define CMD_CR  (1U << 15)

#define IS_TFES    (1U << 30)
#define IS_ERRORS  0x7DC00000U  ///< Task file, host bus, interface and overflow errors.
#define IE_DEFAULT (IS_ERRORS | 0x0000002FU)

#define TFD_ERR 0x01
#define TFD_DRQ 0x08
#define TFD_BSY 0x80

#define AHCI_TRIES 3  ///< Tries at a command that times out or fails on the link, each after a port reset.

struct controller;

/** A port with a device on it. */
typedef struct ahci_port
{
    struct controller *hba;
    uint32_t           number;
    volatile uint8_t  *registers;
    uint8_t           *memory;  ///< The port's page: command list, received FIS, command table.
    uint64_t           memory_physical;
    uint8_t           *bounce;
    uint64_t           bounce_physical;
    uint32_t           bounce_size;
    bool               interrupts;  ///< The controller signals completions by MSI.
    bool               atapi;
    bool               lba48;
    uint8_t            identity[512];  ///< What IDENTIFY said, for DOS64_IOCTL_IDENTIFY.
    volatile uint32_t  pending;        ///< Interrupt status bits the interrupt handler took from PORT_IS.
    block_device       device;
} ahci_port;

/** A command for the port's single slot. */
typedef struct
{
    uint8_t        command;
    uint64_t       lba;
    uint16_t       count;
    uint8_t        features;
    const uint8_t *packet;  ///< 12-byte ATAPI command, or NULL.
    uint32_t       bytes;   ///< Data to move through the bounce buffer.
    bool           write;
    uint32_t       timeout;  ///< Milliseconds for each try.
    bool           once;     ///< Tried once, as a SCSI command passed through is, which its caller may try again.
} ahci_command;

/** Waits until (register & mask) == value, or @p milliseconds pass. */
bool ahci_wait(volatile uint8_t *registers, uint32_t reg, uint32_t mask, uint32_t value, uint32_t milliseconds);

/**
 * Runs a command in slot 0 and waits for it. A command that times out, or that the link or the controller fails, ends
 * with a port reset and is tried again, up to AHCI_TRIES times; one the device ends with an error is not.
 * @return BLOCK_OK, BLOCK_TIMEOUT, or BLOCK_ERROR with the task file error register in @p error.
 */
block_status ahci_execute(ahci_port *p, const ahci_command *cmd, uint8_t *error);

/** The bytes the last command moved, as the controller counted them. */
uint32_t ahci_transferred(const ahci_port *p);

// Hooks, which the kernel's driver and the unit tests give.

/** Reads a 32-bit register. */
uint32_t ahci_read(volatile uint8_t *registers, uint32_t reg);

/** Writes a 32-bit register. */
void ahci_write(volatile uint8_t *registers, uint32_t reg, uint32_t value);

/** Milliseconds from any point, counted by a clock that goes on whether interrupts come or not. */
uint64_t ahci_milliseconds(void);

/** Waits a moment for the port, without sleeping: the CPU's pause. */
void ahci_pause(void);

/** Turns interrupts off, so that a check and the halt that follows cannot miss one. */
void ahci_interrupts_off(void);

/** Turns interrupts on again. */
void ahci_interrupts_on(void);

/** Turns interrupts on and halts until the next one, a completion's or the timer's. */
void ahci_halt(void);

#endif  // DOS64_DRIVERS_STORAGE_AHCI_PORT_H