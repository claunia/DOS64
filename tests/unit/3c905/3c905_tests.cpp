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
 * @file 3c905_tests.cpp
 * @brief Tests of 3C905.SYS: the interrupt causes left enabled, on a fake of the card's interrupt line.
 */

#include <gtest/gtest.h>

#include "3c905.h"

namespace
{

/**
 * A fake EtherLink XL, as 3Com's 3C90xC technical reference has it: a cause is reported in IntStatus while
 * SetStatusEnb enables it, and the line is up while one reported is enabled by SetIntrEnb. AckIntr clears the
 * causes it names, but not hostError.
 */
struct Card
{
    uint16_t status     = 0;
    uint16_t status_enb = 0;
    uint16_t intr_enb   = 0;
    uint16_t enabled    = TC905_INTERRUPTS;  ///< The driver's.

    bool line() const { return status & status_enb & intr_enb & 0x07FE; }

    void raise(uint16_t causes) { status |= causes & status_enb; }

    void ack(uint16_t causes) { status &= (uint16_t)~(causes & TC905_INT_ACK); }

    void set_status_enb(uint16_t causes)
    {
        status_enb = causes;
        status &= causes | TC905_INT_LATCH;
    }

    /// The driver's handler: interrupts off, the poll scheduled.
    void interrupt() { intr_enb = 0; }

    /// The driver's poll: the causes acknowledged, hostError taken out once seen, the interrupts back on.
    void poll()
    {
        uint16_t seen = status;

        ack(seen);

        uint16_t enables = tc905_enables_after(seen, enabled);

        if(enables != enabled)
        {
            enabled = enables;
            set_status_enb(enabled);
        }

        intr_enb = enabled;
    }
};

}  // namespace

TEST(Tc905Enables, KeepsTheCausesWithoutHostError)
{ EXPECT_EQ(tc905_enables_after(TC905_INT_UP_COMPLETE | TC905_INT_LATCH, TC905_INTERRUPTS), TC905_INTERRUPTS); }

TEST(Tc905Enables, TakesHostErrorOut)
{
    EXPECT_EQ(tc905_enables_after(TC905_INT_HOST_ERROR, TC905_INTERRUPTS),
              TC905_INTERRUPTS & (uint16_t)~TC905_INT_HOST_ERROR);
}

TEST(Tc905Interrupt, LineFallsAfterAFrame)
{
    Card card;

    card.set_status_enb(TC905_INTERRUPTS);
    card.intr_enb = TC905_INTERRUPTS;
    card.raise(TC905_INT_UP_COMPLETE);
    ASSERT_TRUE(card.line());
    card.interrupt();
    EXPECT_FALSE(card.line());
    card.poll();
    EXPECT_FALSE(card.line());
}

// hostError survives AckIntr: with it enabled again after the poll, the line would never fall.
TEST(Tc905Interrupt, LineFallsAfterAHostError)
{
    Card card;

    card.set_status_enb(TC905_INTERRUPTS);
    card.intr_enb = TC905_INTERRUPTS;
    card.raise(TC905_INT_HOST_ERROR | TC905_INT_UP_COMPLETE);
    ASSERT_TRUE(card.line());
    card.interrupt();
    card.poll();
    EXPECT_FALSE(card.line());

    card.raise(TC905_INT_UP_COMPLETE);
    EXPECT_TRUE(card.line());
    card.interrupt();
    card.poll();
    EXPECT_FALSE(card.line());
}