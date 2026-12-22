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
 * @file ahci_port.c
 * @brief An AHCI port's command engine: one command in slot 0, and what is done when it fails.
 */

#include <base/string.h>

#include "ahci_port.h"
#include "core/log.h"

#define POLL_SPINS 20000  ///< Looks at a port without interrupts before waiting for a tick.

/** Command header in the command list. */
typedef struct
{
    uint16_t          flags;  ///< Bits 0-4 FIS length in dwords, 5 ATAPI, 6 write, 10 clear busy on R_OK.
    uint16_t          prdt_length;
    volatile uint32_t transferred;
    uint64_t          table;
    uint32_t          reserved[4];
} command_header;

/** Physical region descriptor. */
typedef struct
{
    uint64_t address;
    uint32_t reserved;
    uint32_t count;  ///< Bytes - 1 in bits 0-21; bit 31 interrupts on completion.
} prd;

static uint32_t port_read(ahci_port *p, uint32_t reg) { return ahci_read(p->registers, reg); }

static void port_write(ahci_port *p, uint32_t reg, uint32_t value) { ahci_write(p->registers, reg, value); }

bool ahci_wait(volatile uint8_t *registers, uint32_t reg, uint32_t mask, uint32_t value, uint32_t milliseconds)
{
    uint64_t until = ahci_milliseconds() + milliseconds;

    while((ahci_read(registers, reg) & mask) != value)
    {
        if(ahci_milliseconds() >= until) return false;

        ahci_halt();
    }

    return true;
}

uint32_t ahci_transferred(const ahci_port *p) { return ((const command_header *)p->memory)->transferred; }

block_status ahci_execute(ahci_port *p, const ahci_command *cmd, uint8_t *error)
{
    command_header *h     = (command_header *)p->memory;
    uint8_t        *table = p->memory + 2048;
    uint8_t        *fis   = table;
    prd            *entry = (prd *)(table + 0x80);

    *error = 0;

    if(!ahci_wait(p->registers, PORT_TFD, TFD_BSY | TFD_DRQ, 0, cmd->timeout)) return BLOCK_TIMEOUT;

    base_memset(table, 0, 0x80 + sizeof(prd));

    fis[0]  = 0x27;  // Host to device register FIS
    fis[1]  = 0x80;  // Command
    fis[2]  = cmd->command;
    fis[3]  = cmd->features;
    fis[4]  = (uint8_t)cmd->lba;
    fis[5]  = (uint8_t)(cmd->lba >> 8);
    fis[6]  = (uint8_t)(cmd->lba >> 16);
    fis[7]  = 0x40;  // LBA mode
    fis[8]  = (uint8_t)(cmd->lba >> 24);
    fis[9]  = (uint8_t)(cmd->lba >> 32);
    fis[10] = (uint8_t)(cmd->lba >> 40);
    fis[12] = (uint8_t)cmd->count;
    fis[13] = (uint8_t)(cmd->count >> 8);

    if(cmd->packet) base_memcpy(table + 0x40, cmd->packet, 12);

    h->flags       = (uint16_t)(5 | (cmd->packet ? 1 << 5 : 0) | (cmd->write ? 1 << 6 : 0));
    h->prdt_length = cmd->bytes ? 1 : 0;
    h->transferred = 0;
    h->table       = p->memory_physical + 2048;

    if(cmd->bytes)
    {
        entry->address = p->bounce_physical;
        entry->count   = (cmd->bytes - 1) | 1U << 31;
    }

    port_write(p, PORT_IS, 0xFFFFFFFF);
    p->pending = 0;
    port_write(p, PORT_CI, 1);

    uint64_t until = ahci_milliseconds() + cmd->timeout;
    uint32_t spins = 0;

    for(;;)
    {
        // An error sets the task file error status, and the slot stays busy until a restart. The task file's own
        // error bit is no sign of one until the command ends: it still holds the last command's status before that.
        if((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) break;
        if(!(port_read(p, PORT_CI) & 1)) break;

        if(ahci_milliseconds() >= until)
        {
            klog("ahci", "port %u: command %02x timed out", p->number, cmd->command);
            return BLOCK_TIMEOUT;
        }

        // Without an interrupt, a command that ends within microseconds would wait for the next tick, a millisecond
        // for each 64 KiB: look again for a while first.
        if(!p->interrupts && spins < POLL_SPINS)
        {
            spins++;
            ahci_pause();
            continue;
        }

        // Checked again with interrupts off, so that the halt cannot miss the completion's interrupt.
        ahci_interrupts_off();

        if(((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) || !(port_read(p, PORT_CI) & 1))
            ahci_interrupts_on();
        else
            ahci_halt();
    }

    uint32_t tfd = port_read(p, PORT_TFD);

    if(((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) || (tfd & TFD_ERR))
    {
        *error = (uint8_t)(tfd >> 8);

        // Restart the port's command engine so the next command can run.
        port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_ST);
        ahci_wait(p->registers, PORT_CMD, CMD_CR, 0, 500);
        port_write(p, PORT_SERR, 0xFFFFFFFF);
        port_write(p, PORT_IS, 0xFFFFFFFF);
        port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_ST);

        return BLOCK_ERROR;
    }

    return BLOCK_OK;
}