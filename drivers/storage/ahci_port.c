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

/** How a try at a command ended. */
typedef enum
{
    ENDED,         ///< The command ended well.
    DEVICE_ERROR,  ///< The device ended it with an error: it answered, so the command is not tried again.
    LINK_ERROR,    ///< The controller or the link failed: interface, host bus or overflow errors.
    STILL_BUSY,    ///< The device stayed busy with something before: the command could not be issued.
    TIMED_OUT,     ///< The command did not end in time.
} outcome;

/** Waits @p milliseconds, at least, halting until each interrupt. */
static void delay(uint32_t milliseconds)
{
    uint64_t until = ahci_milliseconds() + milliseconds + 1;

    while(ahci_milliseconds() < until) ahci_halt();
}

/** Restarts the port's command engine after an error, so that the next command can run (AHCI 1.3.1 6.2.2.1). */
static bool restart_engine(ahci_port *p)
{
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_ST);

    if(!ahci_wait(p->registers, PORT_CMD, CMD_CR, 0, 500)) return false;

    port_write(p, PORT_SERR, 0xFFFFFFFF);
    port_write(p, PORT_IS, 0xFFFFFFFF);
    p->pending = 0;
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_ST);

    return true;
}

/**
 * Resets the port and its device with a COMRESET (AHCI 1.3.1 10.4.2), which ends whatever the device was doing, then
 * waits for the link and for the device to be ready, and starts the command engine again.
 */
static bool reset_port(ahci_port *p)
{
    klog("ahci", "port %u: resetting the port", p->number);

    port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_ST);

    if(!ahci_wait(p->registers, PORT_CMD, CMD_CR, 0, 500))
        klog("ahci", "port %u: the command engine does not stop, resetting anyway", p->number);

    // DET 1 sends COMRESET for as long as it stays, at least a millisecond.
    uint32_t control = port_read(p, PORT_SCTL) & ~0xFU;

    port_write(p, PORT_SCTL, control | 1);
    delay(1);
    port_write(p, PORT_SCTL, control);

    if(!ahci_wait(p->registers, PORT_SSTS, 0xF, 3, 1000))
    {
        klog("ahci", "port %u: no link after the reset", p->number);
        return false;
    }

    // Until the error register's exchanged bit is cleared, no FIS is taken, and the device's first one says it is
    // ready.
    port_write(p, PORT_SERR, 0xFFFFFFFF);

    if(!ahci_wait(p->registers, PORT_TFD, TFD_BSY | TFD_DRQ, 0, 10000))
    {
        klog("ahci", "port %u: the device is still busy 10 s after the reset", p->number);
        return false;
    }

    port_write(p, PORT_SERR, 0xFFFFFFFF);
    port_write(p, PORT_IS, 0xFFFFFFFF);
    p->pending = 0;
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_ST);
    klog("ahci", "port %u: reset, the device is ready", p->number);

    return true;
}

/** Issues the command in slot 0 once and waits for it to end. */
static outcome try_command(ahci_port *p, const ahci_command *cmd, uint8_t *error, uint32_t *status)
{
    command_header *h     = (command_header *)p->memory;
    uint8_t        *table = p->memory + 2048;
    uint8_t        *fis   = table;
    prd            *entry = (prd *)(table + 0x80);

    *error  = 0;
    *status = 0;

    if(!ahci_wait(p->registers, PORT_TFD, TFD_BSY | TFD_DRQ, 0, cmd->timeout)) return STILL_BUSY;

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
        if(ahci_milliseconds() >= until) return TIMED_OUT;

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

    *status = (port_read(p, PORT_IS) | p->pending) & IS_ERRORS;
    *error  = (uint8_t)(tfd >> 8);

    if(*status & ~IS_TFES) return LINK_ERROR;
    if(*status || (tfd & TFD_ERR)) return DEVICE_ERROR;

    *error = 0;
    return ENDED;
}

block_status ahci_execute(ahci_port *p, const ahci_command *cmd, uint8_t *error)
{
    uint32_t tries = cmd->once ? 1 : AHCI_TRIES;

    for(uint32_t attempt = 1;; attempt++)
    {
        uint32_t status;
        outcome  result = try_command(p, cmd, error, &status);

        switch(result)
        {
            case ENDED:
                if(attempt > 1)
                    klog("ahci", "port %u: command %02x done on try %u of %u", p->number, cmd->command, attempt, tries);
                return BLOCK_OK;
            case DEVICE_ERROR:
                if(!restart_engine(p)) reset_port(p);
                return BLOCK_ERROR;
            case LINK_ERROR:
                klog("ahci", "port %u: command %02x failed on try %u of %u: interface error, status %08x, error %08x",
                     p->number, cmd->command, attempt, tries, status, port_read(p, PORT_SERR));
                break;
            case STILL_BUSY:
                klog("ahci", "port %u: busy for %u ms before command %02x, try %u of %u", p->number, cmd->timeout,
                     cmd->command, attempt, tries);
                break;
            case TIMED_OUT:
                klog("ahci", "port %u: command %02x timed out after %u ms, try %u of %u", p->number, cmd->command,
                     cmd->timeout, attempt, tries);
                break;
        }

        // The command, or the device, is stuck: a COMRESET ends it, and the command is tried again.
        reset_port(p);

        if(attempt == tries)
        {
            klog("ahci", "port %u: command %02x failed %u times, giving up", p->number, cmd->command, tries);
            return result == LINK_ERROR ? BLOCK_ERROR : BLOCK_TIMEOUT;
        }

        klog("ahci", "port %u: trying command %02x again", p->number, cmd->command);
    }
}