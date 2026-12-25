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
 * @file tg3_tests.cpp
 * @brief Tests of TG3.SYS: the interrupt's decisions, on a fake of the chip's INTA.
 */

#include <gtest/gtest.h>

#include "tg3.h"

namespace
{

/**
 * A fake Tigon3, as Broadcom's BCM570X Programmer's Reference Guide has it, in non-tagged status mode: each status
 * block the host coalescing engine writes sets Updated and makes an interrupt pending; INTA is asserted while one is
 * pending and neither mailbox 0 nor MASK_PCI_INT masks it; a write of mailbox 0 drops the pending interrupt.
 */
struct Chip
{
    uint32_t status    = 0;  ///< The status block's first word, in host memory.
    uint32_t mhc       = TG3_MHC_SETUP | TG3_MHC_MASK_PCI_INT;
    bool     masked    = false;
    bool     pending   = false;
    int      frames    = 0;  ///< Frames in the return ring, not yet taken.
    bool     scheduled = false;

    bool line() const { return pending && !masked && !(mhc & TG3_MHC_MASK_PCI_INT); }

    uint32_t pci_state() const { return line() ? 0 : TG3_PCISTATE_INT_NOT_ACTIVE; }

    void write_mailbox(uint32_t value)
    {
        masked  = value & 1;
        pending = false;
    }

    /// A frame received: the block written, Updated set.
    void receive()
    {
        frames++;
        status |= TG3_SB_UPDATED;
        pending = true;
    }

    /// The driver's handler.
    bool interrupt()
    {
        if(!tg3_interrupt_is_ours(status, pci_state())) return false;

        write_mailbox(1);
        scheduled = true;
        return true;
    }

    /// The driver's poll: Updated cleared, the frames taken, then the interrupt unmasked. @p during is what comes
    /// after the frames are taken and before the unmask.
    template <typename F>
    void poll(F during)
    {
        scheduled = false;
        status &= ~(uint32_t)(TG3_SB_UPDATED | TG3_SB_LINK_CHANGED);
        frames = 0;
        during();
        write_mailbox(0);

        if(tg3_poll_again(status)) scheduled = true;
    }

    void poll()
    {
        poll([] {});
    }
};

}  // namespace

TEST(Tg3Interrupt, OursWhenTheBlockIsUpdated)
{ EXPECT_TRUE(tg3_interrupt_is_ours(TG3_SB_UPDATED, TG3_PCISTATE_INT_NOT_ACTIVE)); }

// INTA can reach the processor before the status block's write does.
TEST(Tg3Interrupt, OursWhenIntaIsAssertedBeforeTheBlock) { EXPECT_TRUE(tg3_interrupt_is_ours(0, 0)); }

TEST(Tg3Interrupt, NotOursOnAnotherCardsLine) { EXPECT_FALSE(tg3_interrupt_is_ours(0, TG3_PCISTATE_INT_NOT_ACTIVE)); }

TEST(Tg3Interrupt, NotOursWhenTheCardIsGone) { EXPECT_FALSE(tg3_interrupt_is_ours(TG3_SB_UPDATED, 0xFFFFFFFF)); }

// MASK_PCI_INT, which the driver used to keep set, holds INTA down: an interrupt routed to the card never came.
TEST(Tg3Interrupt, OpenedCardLetsIntaAssert)
{
    Chip chip;

    chip.receive();
    EXPECT_FALSE(chip.line());

    chip.mhc = TG3_MHC_SETUP;
    EXPECT_TRUE(chip.line());
    EXPECT_EQ(TG3_MHC_SETUP & TG3_MHC_MASK_PCI_INT, 0u);
}

// The line is level triggered: the handler must take it down before it returns, and the poll lets it up again.
TEST(Tg3Interrupt, LineFallsAfterTheHandler)
{
    Chip chip;

    chip.mhc = TG3_MHC_SETUP;

    for(int frame = 0; frame < 3; frame++)
    {
        chip.receive();
        ASSERT_TRUE(chip.line());
        EXPECT_TRUE(chip.interrupt());
        EXPECT_FALSE(chip.line());
        chip.poll();
        EXPECT_FALSE(chip.line());
        EXPECT_FALSE(chip.scheduled);
        EXPECT_FALSE(chip.masked);
    }
}

// A frame arriving while the poll runs, masked, raises no interrupt when the mailbox unmasks: the poll runs again.
TEST(Tg3Interrupt, FrameWhileMaskedIsNotLost)
{
    Chip chip;

    chip.mhc = TG3_MHC_SETUP;
    chip.receive();
    ASSERT_TRUE(chip.interrupt());
    chip.poll([&] { chip.receive(); });

    EXPECT_FALSE(chip.line());
    EXPECT_EQ(chip.frames, 1);
    EXPECT_TRUE(chip.scheduled);

    chip.poll();
    EXPECT_EQ(chip.frames, 0);
    EXPECT_FALSE(chip.scheduled);
}