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
 * @file pcnet_tests.cpp
 * @brief Tests of PCNET.SYS: the interrupt's acknowledgement, on a fake of the chip's interrupt causes.
 */

#include <gtest/gtest.h>

#include "pcnet.h"

namespace
{

/** A fake PCnet's CSR0 and CSR4, as the Am79C973's datasheet has them: INTR is up while any unmasked cause is. */
struct Chip
{
    uint16_t csr0 = 0;
    uint16_t csr4 = 0x0115;  ///< Reset's value: JABM, TXSTRTM, RCVCCOM and MFCOM set.

    bool intr() const
    {
        bool csr4_cause = ((csr4 & PCNET_CSR4_JAB) && !(csr4 & PCNET_CSR4_JABM)) ||
                          ((csr4 & PCNET_CSR4_TXSTRT) && !(csr4 & PCNET_CSR4_TXSTRTM)) ||
                          ((csr4 & PCNET_CSR4_RCVCCO) && !(csr4 & PCNET_CSR4_RCVCCOM)) ||
                          ((csr4 & PCNET_CSR4_MFCO) && !(csr4 & PCNET_CSR4_MFCOM)) || (csr4 & PCNET_CSR4_UINT);

        return (csr0 & PCNET_CSR0_ACK) || csr4_cause;
    }

    uint16_t read_csr0() const { return (uint16_t)((csr0 & ~PCNET_CSR0_INTR) | (intr() ? PCNET_CSR0_INTR : 0)); }

    /// The interrupt line: INTR while IENA is set.
    bool line() const { return intr() && (csr0 & PCNET_CSR0_IENA); }

    void write_csr0(uint16_t value)
    {
        csr0 &= (uint16_t)~(value & PCNET_CSR0_ACK);
        csr0 = (uint16_t)((csr0 & ~PCNET_CSR0_IENA) | (value & PCNET_CSR0_IENA));
    }

    void write_csr4(uint16_t value)
    {
        uint16_t causes = (uint16_t)(csr4 & PCNET_CSR4_ACK & ~value);

        csr4 = (uint16_t)((value & ~PCNET_CSR4_ACK) | causes);
    }

    /// Sending a frame: TXSTRT as it starts, TINT when it is done.
    void send()
    {
        csr4 |= PCNET_CSR4_TXSTRT;
        csr0 |= PCNET_CSR0_TINT;
    }

    /** The driver's interrupt handler and poll: acknowledges, then turns interrupts back on. */
    bool interrupt()
    {
        pcnet_ack ack;

        if(!pcnet_acknowledge(read_csr0(), csr4, &ack)) return false;

        if(ack.csr4_write) write_csr4(ack.csr4);

        write_csr0(ack.csr0);
        write_csr0(PCNET_CSR0_IENA);
        return true;
    }
};

}  // namespace

TEST(PcnetAcknowledge, IgnoresAChipNotInterrupting)
{
    pcnet_ack ack;

    EXPECT_FALSE(pcnet_acknowledge(PCNET_CSR0_IENA | PCNET_CSR0_STRT, PCNET_CSR4_SETUP, &ack));
    EXPECT_FALSE(pcnet_acknowledge(0xFFFF, 0xFFFF, &ack));
}

TEST(PcnetAcknowledge, ClearsCsr0sCausesWithInterruptsOff)
{
    pcnet_ack ack;
    uint16_t  csr0 =
        PCNET_CSR0_INTR | PCNET_CSR0_IENA | PCNET_CSR0_RINT | PCNET_CSR0_TINT | PCNET_CSR0_STRT | PCNET_CSR0_MISS;

    ASSERT_TRUE(pcnet_acknowledge(csr0, PCNET_CSR4_SETUP, &ack));
    EXPECT_EQ(ack.csr0, PCNET_CSR0_RINT | PCNET_CSR0_TINT | PCNET_CSR0_MISS);
    EXPECT_FALSE(ack.csr4_write);
}

TEST(PcnetAcknowledge, ClearsCsr4sCausesKeepingItsSetup)
{
    pcnet_ack ack;

    ASSERT_TRUE(pcnet_acknowledge(PCNET_CSR0_INTR, PCNET_CSR4_SETUP | PCNET_CSR4_TXSTRT | PCNET_CSR4_UINTCMD, &ack));
    EXPECT_EQ(ack.csr0, 0);
    EXPECT_TRUE(ack.csr4_write);
    EXPECT_EQ(ack.csr4, PCNET_CSR4_SETUP | PCNET_CSR4_TXSTRT);
}

TEST(PcnetSetup, MasksCsr4sCauses)
{
    EXPECT_EQ(PCNET_CSR4_SETUP & 0x0115, 0x0115);
    EXPECT_TRUE(PCNET_CSR4_SETUP & PCNET_CSR4_APAD_XMT);
}

// VirtualBox's PCnet-FAST III sets TXSTRT at every frame sent: the interrupt line must come down after the handler.
TEST(PcnetInterrupt, LineFallsAfterAFrameSent)
{
    Chip chip;

    chip.write_csr4(PCNET_CSR4_SETUP);
    chip.write_csr0(PCNET_CSR0_IENA);

    for(int frame = 0; frame < 3; frame++)
    {
        chip.send();
        ASSERT_TRUE(chip.line());
        EXPECT_TRUE(chip.interrupt());
        EXPECT_FALSE(chip.line());
        EXPECT_FALSE(chip.interrupt());
    }
}

// Even with CSR4's causes unmasked, as another program may leave them, the handler clears them.
TEST(PcnetInterrupt, LineFallsWithCsr4sCausesUnmasked)
{
    Chip chip;

    chip.write_csr4(PCNET_CSR4_APAD_XMT | PCNET_CSR4_DMAPLUS);
    chip.write_csr0(PCNET_CSR0_IENA);
    chip.send();
    chip.csr4 |= PCNET_CSR4_MFCO | PCNET_CSR4_RCVCCO;

    ASSERT_TRUE(chip.line());
    EXPECT_TRUE(chip.interrupt());
    EXPECT_FALSE(chip.line());
    EXPECT_EQ(chip.csr4 & PCNET_CSR4_ACK, 0);
    EXPECT_EQ(chip.csr4 & PCNET_CSR4_APAD_XMT, PCNET_CSR4_APAD_XMT);
}