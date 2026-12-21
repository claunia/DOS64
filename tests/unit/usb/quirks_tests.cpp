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
 * @file quirks_tests.cpp
 * @brief Unit tests for the USB mass storage quirks, drivers/usb/quirks.c, with the table made from Linux's lists.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "quirks.h"

TEST(UsbQuirks, TableFromLinuxLists)
{
    size_t           count;
    usb_quirk_counts counts;

    usb_quirk_statistics(&count, &counts);

    size_t entries;

    usb_quirk_table(&entries);

    EXPECT_EQ(entries, counts.kept);
    EXPECT_EQ(counts.kept + counts.skipped_init + counts.skipped_subclass + counts.skipped_transport, counts.entries);
    EXPECT_GT(counts.kept, 200u);
    EXPECT_GT(counts.uas, 20u);
    EXPECT_LT(counts.uas, counts.kept);
}

// A quirk name of an entry that is in the table must be one DOS64 knows: a new one, from an update of the lists, is
// to be given a meaning in quirks.h and a line in tools/usb/mkquirks.py.
TEST(UsbQuirks, EveryNameKept)
{
    size_t           count;
    usb_quirk_counts counts;

    const usb_quirk_statistic *names = usb_quirk_statistics(&count, &counts);

    ASSERT_GT(count, 20u);

    for(size_t i = 0; i < count; i++)
        EXPECT_TRUE(names[i].known || !names[i].kept) << names[i].name << " is in " << names[i].kept << " entries";
}

TEST(UsbQuirks, FindsByRelease)
{
    usb_quirk q;

    // An Apricorn dongle whose UAS fails, in firmware 1.28 alone.
    EXPECT_TRUE(usb_quirk_find(0x0984, 0x0301, 0x0128, true, &q));
    EXPECT_TRUE(q.flags & USB_QUIRK_NO_UAS);
    EXPECT_FALSE(usb_quirk_find(0x0984, 0x0301, 0x0129, true, &q));
    EXPECT_EQ(q.flags, 0u);
    EXPECT_EQ(q.subclass, USB_QUIRK_OWN);
    EXPECT_TRUE(usb_quirk_no_uas(0x0984, 0x0301, 0x0128));
    EXPECT_FALSE(usb_quirk_no_uas(0x0984, 0x0301, 0x0127));

    // A device of no list.
    EXPECT_FALSE(usb_quirk_find(0x46F4, 0x0001, 0x0100, false, &q));
    EXPECT_FALSE(usb_quirk_no_uas(0x46F4, 0x0001, 0x0100));
}

TEST(UsbQuirks, UasListAlone)
{
    usb_quirk q;

    // In unusual_devs.h only: its quirks apply to Bulk-Only, not to UAS, but its UAS is set aside.
    EXPECT_TRUE(usb_quirk_find(0x2109, 0x0715, 0x0100, false, &q));
    EXPECT_TRUE(q.flags & USB_QUIRK_NO_UAS);
    EXPECT_FALSE(usb_quirk_find(0x2109, 0x0715, 0x0100, true, &q));
    EXPECT_TRUE(usb_quirk_no_uas(0x2109, 0x0715, 0x0100));

    // In both lists, with a release unusual_devs.h's entry covers: it comes first for Bulk-Only.
    EXPECT_TRUE(usb_quirk_find(0x357D, 0x7788, 0x0114, false, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_NO_FUA | USB_QUIRK_NO_UAS);
    EXPECT_TRUE(usb_quirk_find(0x357D, 0x7788, 0x0114, true, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_NO_REPORT_OPCODES | USB_QUIRK_NO_UAS);

    // And with one it does not: the UAS list's entry is the first.
    EXPECT_TRUE(usb_quirk_find(0x357D, 0x7788, 0x0200, false, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_NO_REPORT_OPCODES | USB_QUIRK_NO_UAS);
}

TEST(UsbQuirks, Names)
{
    char buffer[128];

    usb_quirk_names(0, buffer, sizeof(buffer));
    EXPECT_STREQ(buffer, "none");

    usb_quirk_names(USB_QUIRK_NO_UAS | USB_QUIRK_MAX_64 | USB_QUIRK_OVERRIDE, buffer, sizeof(buffer));
    EXPECT_STREQ(buffer, "NO_UAS, MAX_64, OVERRIDE");

    // Cut at a whole name.
    usb_quirk_names(USB_QUIRK_NO_UAS | USB_QUIRK_SINGLE_LUN, buffer, 12);
    EXPECT_STREQ(buffer, "NO_UAS");

    // Every quirk has its name.
    for(unsigned bit = 0; bit <= 30; bit++)
    {
        usb_quirk_names(1u << bit, buffer, sizeof(buffer));
        EXPECT_STRNE(buffer, "none") << bit;
        EXPECT_NE(buffer[0], 0) << bit;
    }
}

TEST(UsbQuirks, CommandsAnswered)
{
    const uint8_t lock[6] = {0x1E, 0, 0, 0, 1, 0}, ata12[12] = {0xA1}, ata16[16] = {0x85};
    const uint8_t opcodes[12] = {0xA3, 0x0C}, other_in[12] = {0xA3, 0x0A}, same10[10] = {0x41}, same16[16] = {0x93};
    const uint8_t disc[10] = {0x51}, read[10] = {0x28};
    bool          refused;

    // Nothing is answered without its quirk.
    EXPECT_FALSE(usb_quirk_answers(0, lock, 6, &refused));
    EXPECT_FALSE(usb_quirk_answers(0, ata12, 12, &refused));
    EXPECT_FALSE(usb_quirk_answers(0, opcodes, 12, &refused));

    // A lock the device cannot take is taken as done.
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_LOCK, lock, 6, &refused));
    EXPECT_FALSE(refused);

    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_ATA_PASS, ata12, 12, &refused));
    EXPECT_TRUE(refused);
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_ATA_PASS, ata16, 16, &refused));
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_REPORT_OPCODES, opcodes, 12, &refused));
    EXPECT_FALSE(usb_quirk_answers(USB_QUIRK_NO_REPORT_OPCODES, other_in, 12, &refused));
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_WRITE_SAME, same10, 10, &refused));
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_WRITE_SAME, same16, 16, &refused));
    EXPECT_TRUE(usb_quirk_answers(USB_QUIRK_NO_DISC_INFO, disc, 10, &refused));

    // Every quirk at once leaves other commands to the device.
    EXPECT_FALSE(usb_quirk_answers(0x7FFFFFFFu, read, 10, &refused));
    EXPECT_FALSE(refused);
    EXPECT_FALSE(usb_quirk_answers(0x7FFFFFFFu, read, 0, &refused));
}

TEST(UsbQuirks, Fua)
{
    uint8_t write10[10] = {0x2A, 0x08}, write16[16] = {0x8A, 0x0A}, read10[10] = {0x28, 0x08};

    EXPECT_FALSE(usb_quirk_clear_fua(0, write10, 10));
    EXPECT_EQ(write10[1], 0x08);
    EXPECT_TRUE(usb_quirk_clear_fua(USB_QUIRK_NO_FUA, write10, 10));
    EXPECT_EQ(write10[1], 0);
    EXPECT_FALSE(usb_quirk_clear_fua(USB_QUIRK_NO_FUA, write10, 10));  // Already clear.
    EXPECT_TRUE(usb_quirk_clear_fua(USB_QUIRK_NO_FUA, write16, 16));
    EXPECT_EQ(write16[1], 0x02);  // The other bits stay.
    EXPECT_FALSE(usb_quirk_clear_fua(USB_QUIRK_NO_FUA, read10, 10));
    EXPECT_EQ(read10[1], 0x08);
}

TEST(UsbQuirks, Capacity)
{
    EXPECT_EQ(usb_quirk_capacity(0, 1000001), 1000001u);
    EXPECT_EQ(usb_quirk_capacity(USB_QUIRK_CAPACITY_COUNT, 1000001), 1000000u);
    EXPECT_EQ(usb_quirk_capacity(USB_QUIRK_CAPACITY_COUNT, 1000000), 999999u);
    EXPECT_EQ(usb_quirk_capacity(USB_QUIRK_CAPACITY_ODD, 1000001), 1000000u);
    EXPECT_EQ(usb_quirk_capacity(USB_QUIRK_CAPACITY_ODD, 1000000), 1000000u);
    EXPECT_EQ(usb_quirk_capacity(USB_QUIRK_CAPACITY_COUNT, 1), 1u);
}

TEST(UsbQuirks, MaxTransfer)
{
    EXPECT_EQ(usb_quirk_max_transfer(0, 65536, 512), 65536u);
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_64, 65536, 512), 32768u);
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_64, 1048576, 2048), 131072u);
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_64, 16384, 512), 16384u);  // Already smaller.
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_240, 1048576, 512), 122880u);
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_PAGE, 65536, 512), 4096u);
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_PAGE, 65536, 8192), 8192u);  // A block at least.
    EXPECT_EQ(usb_quirk_max_transfer(USB_QUIRK_MAX_64 | USB_QUIRK_MAX_PAGE, 65536, 512), 4096u);
}