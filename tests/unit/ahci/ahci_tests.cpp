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
 * @file ahci_tests.cpp
 * @brief Unit tests for the AHCI port's command engine, against a model of a port and its disk.
 *
 * The model keeps the port's registers as an AHCI 1.3.1 port does: write-one-to-clear interrupt and error status, the
 * command engine's running bit following its start bit, and a COMRESET through PxSCTL that brings the link down and up
 * again. Time is a counter that each halt moves on by a millisecond.
 */

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include "ahci_port.h"
}

namespace
{

struct model
{
    uint64_t now = 0;  ///< Milliseconds.

    uint32_t is = 0, cmd = CMD_FRE | CMD_FR, tfd = 0x50, ssts = 0x113, sctl = 0, serr = 0, ci = 0;

    uint32_t takes          = 3;      ///< Milliseconds a command takes.
    int      stuck          = 0;      ///< Commands that never end, from the next one.
    bool     device_error   = false;  ///< The next command ends with ERR and ABRT.
    bool     interface_once = false;  ///< The next command ends with an interface error.
    bool     link_down      = false;  ///< PxSCTL.DET is 1: COMRESET held.
    uint64_t done_at        = 0;      ///< When the command under way ends; 0 when it never does.
    uint64_t link_up_at     = 0;      ///< When the link comes back after a COMRESET.
    uint64_t ready_at       = 0;      ///< When the device clears BSY after a COMRESET.

    int                  resets = 0;
    std::vector<uint8_t> issued;  ///< The command byte of each command issued.

    uint8_t *memory = nullptr;

    void tick()
    {
        now++;

        if(link_up_at && now >= link_up_at)
        {
            link_up_at = 0;
            ssts       = 0x113;
            serr |= 1U << 26 | 1U << 16;  // Exchanged, PhyRdy changed
            is |= 1U << 22;
        }

        if(ready_at && now >= ready_at && ssts == 0x113)
        {
            ready_at = 0;
            tfd      = 0x50;
        }

        if(ci && done_at && now >= done_at)
        {
            ci      = 0;
            done_at = 0;

            if(device_error)
            {
                device_error = false;
                tfd          = 0x0451;  // ABRT, DRDY DSC ERR
                is |= IS_TFES;
                ci = 1;  // The slot stays busy until the engine restarts.
            }
            else if(interface_once)
            {
                interface_once = false;
                is |= 1U << 27;  // Interface fatal error
                serr |= 1U << 10;
                ci = 1;
            }
            else
            {
                tfd = 0x50;
                is |= 1;  // Device to host register FIS
            }
        }
    }

    void issue()
    {
        if(!(cmd & CMD_ST) || link_down) return;

        ci = 1;
        issued.push_back(memory[2048 + 2]);
        tfd = 0xD0;  // BSY

        if(stuck > 0)
        {
            stuck--;
            done_at = 0;
        }
        else
            done_at = now + takes;
    }

    uint32_t read(uint32_t reg) const
    {
        switch(reg)
        {
            case PORT_IS:
                return is;
            case PORT_CMD:
                return cmd;
            case PORT_TFD:
                return tfd;
            case PORT_SSTS:
                return ssts;
            case PORT_SCTL:
                return sctl;
            case PORT_SERR:
                return serr;
            case PORT_CI:
                return ci;
            default:
                return 0;
        }
    }

    void write(uint32_t reg, uint32_t value)
    {
        switch(reg)
        {
            case PORT_IS:
                is &= ~value;
                break;
            case PORT_SERR:
                serr &= ~value;
                if(!(serr & 1U << 16)) is &= ~(1U << 22);
                break;
            case PORT_CI:
                if(value & 1) issue();
                break;
            case PORT_CMD:
                if(value & CMD_ST)
                    cmd = value | CMD_CR;
                else
                {
                    // Stopping the engine drops the command under way.
                    cmd = value & ~CMD_CR;
                    ci  = 0;
                }
                break;
            case PORT_SCTL:
                sctl = value;
                if((value & 0xF) == 1)
                {
                    resets++;
                    link_down = true;
                    ssts      = 0;
                    ci        = 0;
                    done_at   = 0;
                    tfd       = 0x80;
                }
                else if(link_down)
                {
                    link_down  = false;
                    link_up_at = now + 2;
                    ready_at   = now + 5;
                }
                break;
        }
    }
};

model                   *current;
std::vector<std::string> log_lines;
alignas(4096) uint8_t port_memory[4096];

class AhciPort : public ::testing::Test
{
protected:
    model     m;
    ahci_port p{};

    void SetUp() override
    {
        current = &m;
        log_lines.clear();
        memset(port_memory, 0, sizeof(port_memory));
        m.memory          = port_memory;
        m.cmd             = CMD_FRE | CMD_FR | CMD_ST | CMD_CR;
        p.number          = 0;
        p.registers       = reinterpret_cast<volatile uint8_t *>(&m);
        p.memory          = port_memory;
        p.memory_physical = 0x100000;
        p.bounce_physical = 0x200000;
        p.interrupts      = true;
    }

    static ahci_command write_command()
    {
        ahci_command cmd{};

        cmd.command = 0x35;  // WRITE DMA EXT
        cmd.lba     = 0x123456789AULL;
        cmd.count   = 1929;
        cmd.bytes   = 1929 * 512;
        cmd.write   = true;
        cmd.timeout = 5000;
        return cmd;
    }

    bool logged(const char *text) const
    {
        for(const std::string &line : log_lines)
            if(line.find(text) != std::string::npos) return true;

        return false;
    }
};

}  // namespace

extern "C"
{
    uint32_t ahci_read(volatile uint8_t *, uint32_t reg) { return current->read(reg); }

    void ahci_write(volatile uint8_t *, uint32_t reg, uint32_t value) { current->write(reg, value); }

    uint64_t ahci_milliseconds(void) { return current->now; }

    void ahci_pause(void) {}

    void ahci_interrupts_off(void) {}

    void ahci_interrupts_on(void) {}

    void ahci_halt(void) { current->tick(); }

    void klog(const char *tag, const char *format, ...)
    {
        char    line[256];
        va_list args;

        va_start(args, format);
        vsnprintf(line, sizeof(line), format, args);
        va_end(args);
        log_lines.push_back(std::string("[") + tag + "] " + line);
    }
}

TEST_F(AhciPort, RunsACommandAndBuildsItsFis)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
    EXPECT_EQ(error, 0);

    const uint8_t *fis = port_memory + 2048;

    EXPECT_EQ(fis[0], 0x27);
    EXPECT_EQ(fis[2], 0x35);
    EXPECT_EQ(fis[4], 0x9A);
    EXPECT_EQ(fis[9], 0x12);
    EXPECT_EQ(fis[10], 0);
    EXPECT_EQ(fis[12], 1929 & 0xFF);
    EXPECT_EQ(fis[13], 1929 >> 8);

    // The header: a five-dword FIS, written to the device, one region of the whole transfer.
    uint16_t flags;
    uint32_t region;

    memcpy(&flags, port_memory, sizeof(flags));
    memcpy(&region, port_memory + 2048 + 0x80 + 12, sizeof(region));
    EXPECT_EQ(flags, 5 | 1 << 6);
    EXPECT_EQ(region & 0x3FFFFF, 1929u * 512 - 1);
    EXPECT_EQ(m.issued.size(), 1u);
    EXPECT_TRUE(log_lines.empty());
}

TEST_F(AhciPort, ReturnsADeviceErrorAtOnceAndRestartsTheEngine)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.device_error = true;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_ERROR);
    EXPECT_EQ(error, 0x04);
    EXPECT_EQ(m.issued.size(), 1u);
    EXPECT_EQ(m.resets, 0);
    EXPECT_TRUE(m.cmd & CMD_ST);

    // The port takes the next command.
    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
}

TEST_F(AhciPort, WaitsForASlowCommandWithinItsTimeout)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.takes     = 20000;
    cmd.timeout = 30000;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
    EXPECT_GE(m.now, 20000u);
    EXPECT_EQ(m.resets, 0);
    EXPECT_TRUE(log_lines.empty());
}

TEST_F(AhciPort, ResetsThePortAndTriesAgainAfterATimeout)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.stuck = 1;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
    EXPECT_GE(m.now, 5000u);
    EXPECT_EQ(m.resets, 1);
    ASSERT_EQ(m.issued.size(), 2u);
    EXPECT_EQ(m.issued[1], 0x35);
    EXPECT_TRUE(m.cmd & CMD_ST);
    EXPECT_EQ(m.sctl & 0xF, 0u);
    EXPECT_TRUE(logged("port 0: command 35 timed out after 5000 ms, try 1 of 3"));
    EXPECT_TRUE(logged("port 0: resetting the port"));
    EXPECT_TRUE(logged("port 0: reset, the device is ready"));
    EXPECT_TRUE(logged("port 0: trying command 35 again"));
    EXPECT_TRUE(logged("port 0: command 35 done on try 2 of 3"));
}

TEST_F(AhciPort, GivesUpAfterThreeTries)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.stuck = 100;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_TIMEOUT);
    EXPECT_EQ(m.issued.size(), 3u);
    EXPECT_EQ(m.resets, 3);
    EXPECT_GE(m.now, 15000u);
    EXPECT_TRUE(logged("try 3 of 3"));
    EXPECT_TRUE(logged("port 0: command 35 failed 3 times, giving up"));

    // The port was reset after the last try too, so it takes the next command.
    m.stuck = 0;
    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
}

TEST_F(AhciPort, TriesAgainAfterAnInterfaceError)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.interface_once = true;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
    EXPECT_EQ(m.issued.size(), 2u);
    EXPECT_EQ(m.resets, 1);
    EXPECT_TRUE(logged("interface error"));
}

TEST_F(AhciPort, TriesAPassedThroughCommandOnce)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    cmd.once = true;
    m.stuck  = 1;

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_TIMEOUT);
    EXPECT_EQ(m.issued.size(), 1u);
    EXPECT_EQ(m.resets, 1);
    EXPECT_TRUE(logged("try 1 of 1"));

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
}

TEST_F(AhciPort, ResetsADeviceStillBusyBeforeTheCommand)
{
    ahci_command cmd = write_command();
    uint8_t      error;

    m.tfd = 0xD0;  // Busy with something that never ends

    EXPECT_EQ(ahci_execute(&p, &cmd, &error), BLOCK_OK);
    EXPECT_EQ(m.resets, 1);
    EXPECT_EQ(m.issued.size(), 1u);
    EXPECT_TRUE(logged("port 0: busy for 5000 ms before command 35, try 1 of 3"));
}