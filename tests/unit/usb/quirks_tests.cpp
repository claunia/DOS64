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

#include <cstdio>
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

TEST(UsbQuirks, NamedAndLettered)
{
    EXPECT_EQ(usb_quirk_named("NO_UAS", 6), USB_QUIRK_NO_UAS);
    EXPECT_EQ(usb_quirk_named("slow", 4), USB_QUIRK_SLOW);
    EXPECT_EQ(usb_quirk_named("SLOWER", 4), USB_QUIRK_SLOW);  // Only the length given.
    EXPECT_EQ(usb_quirk_named("SLO", 3), 0u);
    EXPECT_EQ(usb_quirk_named("OVERRIDE", 8), USB_QUIRK_OVERRIDE);

    // Linux's letters, each the quirk the same quirk of the lists became.
    EXPECT_EQ(usb_quirk_letter('u'), USB_QUIRK_NO_UAS);
    EXPECT_EQ(usb_quirk_letter('U'), USB_QUIRK_NO_UAS);
    EXPECT_EQ(usb_quirk_letter('c'), USB_QUIRK_CAPACITY_COUNT);
    EXPECT_EQ(usb_quirk_letter('h'), USB_QUIRK_CAPACITY_ODD);
    EXPECT_EQ(usb_quirk_letter('m'), USB_QUIRK_MAX_64);
    EXPECT_EQ(usb_quirk_letter('r'), USB_QUIRK_NO_RESIDUE);
    EXPECT_EQ(usb_quirk_letter('w'), USB_QUIRK_NO_MODE_SENSE);
    EXPECT_EQ(usb_quirk_letter('y'), USB_QUIRK_SYNC_WRITES);
    EXPECT_EQ(usb_quirk_letter('q'), 0u);
    EXPECT_EQ(usb_quirk_letter('v'), 0u);
    EXPECT_EQ(usb_quirk_letter('x'), 0u);
    EXPECT_EQ(usb_quirk_letter('z'), 0u);
    EXPECT_EQ(usb_quirk_letter('1'), 0u);

    // Every letter has a quirk of its own.
    uint32_t seen = 0;

    for(char c = 'a'; c <= 'z'; c++)
    {
        uint32_t quirk = usb_quirk_letter(c);

        EXPECT_EQ(seen & quirk, 0u) << c;
        seen |= quirk;
    }
}

TEST(UsbQuirks, Parse)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    char           error[96];

    // Linux's own example.
    ASSERT_EQ(usb_quirk_parse("0419:aaf5:rl,0421:0433:rc", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 2u);
    EXPECT_STREQ(error, "");
    EXPECT_EQ(entries[0].vendor, 0x0419);
    EXPECT_EQ(entries[0].product, 0xAAF5);
    EXPECT_EQ(entries[0].flags, USB_QUIRK_NO_RESIDUE | USB_QUIRK_NO_LOCK);
    EXPECT_FALSE(entries[0].add);
    EXPECT_EQ(entries[1].vendor, 0x0421);
    EXPECT_EQ(entries[1].product, 0x0433);
    EXPECT_EQ(entries[1].flags, USB_QUIRK_NO_RESIDUE | USB_QUIRK_CAPACITY_COUNT);

    // Names and letters, added, blanks around the parts, a comma at the end.
    ASSERT_EQ(usb_quirk_parse(" 46F4 : 1 : +SLOW + cbw_32+su , ", entries, USB_QUIRK_USER_MAX, error, sizeof(error)),
              1u);
    EXPECT_STREQ(error, "");
    EXPECT_EQ(entries[0].vendor, 0x46F4);
    EXPECT_EQ(entries[0].product, 0x0001);
    EXPECT_TRUE(entries[0].add);
    EXPECT_EQ(entries[0].flags, USB_QUIRK_SLOW | USB_QUIRK_CBW_32 | USB_QUIRK_SINGLE_LUN | USB_QUIRK_NO_UAS);

    // No quirks at all: the table's are taken away.
    ASSERT_EQ(usb_quirk_parse("46f4:0003:", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 1u);
    EXPECT_EQ(entries[0].flags, 0u);
    EXPECT_FALSE(entries[0].add);

    // Nothing.
    EXPECT_EQ(usb_quirk_parse("", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_STREQ(error, "");
    EXPECT_EQ(usb_quirk_parse(NULL, entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
}

TEST(UsbQuirks, ParseLeavesOutWhatIsWrong)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    char           error[96];

    // Each wrong device is left out, the others kept, and the first one is told of.
    ASSERT_EQ(usb_quirk_parse("46f4:0001:s,46f4:0002,46f4:0003:u", entries, USB_QUIRK_USER_MAX, error, sizeof(error)),
              2u);
    EXPECT_STREQ(error, "not VID:PID:QUIRKS: 46f4:0002");
    EXPECT_EQ(entries[1].product, 3);

    EXPECT_EQ(usb_quirk_parse("46f4:00001:s", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_STREQ(error, "the vendor and product are 4 hexadecimal digits each: 46f4:00001:s");
    EXPECT_EQ(usb_quirk_parse("46g4:0001:s", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_EQ(usb_quirk_parse(":0001:s", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_NE(error[0], 0);

    EXPECT_EQ(usb_quirk_parse("46f4:0001:sq", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_STREQ(error, "no quirk is named so, nor has those letters: sq");
    EXPECT_EQ(usb_quirk_parse("46f4:0001:SLOWZ", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_EQ(usb_quirk_parse("46f4:0001:slowly", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 1u);  // Letters.
    EXPECT_EQ(entries[0].flags, USB_QUIRK_SINGLE_LUN | USB_QUIRK_NO_LOCK | USB_QUIRK_CAPACITY_OK |
                                    USB_QUIRK_NO_MODE_SENSE | USB_QUIRK_SYNC_WRITES);
    EXPECT_EQ(usb_quirk_parse("46f4:0001:s++u", entries, USB_QUIRK_USER_MAX, error, sizeof(error)), 0u);
    EXPECT_STREQ(error, "a quirk is missing between two +: ");

    // Too many.
    ASSERT_EQ(usb_quirk_parse("1:1:s,2:2:s,3:3:s", entries, 2, error, sizeof(error)), 2u);
    EXPECT_STREQ(error, "too many devices: 3:3:s");

    // What is told is cut to the room given, and no room is fine.
    EXPECT_EQ(usb_quirk_parse("46f4:0002", entries, USB_QUIRK_USER_MAX, error, 8), 0u);
    EXPECT_STREQ(error, "not VID");
    EXPECT_EQ(usb_quirk_parse("46f4:0002", entries, USB_QUIRK_USER_MAX, NULL, 0), 0u);
}

TEST(UsbQuirks, UserOwn)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    usb_quirk      q, before;

    // A device of the table, with a quirk the lists' entry gives it, and QEMU's usb-uas, in none of the lists.
    const usb_quirk_entry *table;
    size_t                 count;

    table = usb_quirk_table(&count);
    ASSERT_GT(count, 0u);

    const usb_quirk_entry *e = &table[0];

    ASSERT_TRUE(usb_quirk_find(e->vendor, e->product, e->release_min, false, &before));
    EXPECT_FALSE(before.user);
    EXPECT_FALSE(usb_quirk_find(0x46F4, 0x0003, 0x0100, true, &q));

    char text[64];

    snprintf(text, sizeof(text), "%04x:%04x:+SLOW,46f4:0003:uj,%04x:%04x:s", e->vendor, e->product, e->vendor,
             e->product);
    ASSERT_EQ(usb_quirk_parse(text, entries, USB_QUIRK_USER_MAX, NULL, 0), 3u);
    usb_quirk_set_user(entries, 3);

    // Added to the table's, whose subclass and transport stay; the first entry for a device is the one.
    ASSERT_TRUE(usb_quirk_find(e->vendor, e->product, e->release_min, false, &q));
    EXPECT_TRUE(q.user);
    EXPECT_EQ(q.flags, before.flags | USB_QUIRK_SLOW);
    EXPECT_EQ(q.subclass, before.subclass);
    EXPECT_EQ(q.protocol, before.protocol);

    // A device in no list gets them through UAS and Bulk-Only alike, and every release.
    ASSERT_TRUE(usb_quirk_find(0x46F4, 0x0003, 0x0100, true, &q));
    EXPECT_TRUE(q.user);
    EXPECT_EQ(q.flags, USB_QUIRK_NO_UAS | USB_QUIRK_NO_REPORT_LUNS);
    EXPECT_EQ(q.subclass, USB_QUIRK_OWN);
    ASSERT_TRUE(usb_quirk_find(0x46F4, 0x0003, 0x9999, false, &q));
    EXPECT_TRUE(usb_quirk_no_uas(0x46F4, 0x0003, 0x0100));

    // Taking the table's place: no quirks at all.
    snprintf(text, sizeof(text), "%04x:%04x:", e->vendor, e->product);
    ASSERT_EQ(usb_quirk_parse(text, entries, USB_QUIRK_USER_MAX, NULL, 0), 1u);
    usb_quirk_set_user(entries, 1);
    ASSERT_TRUE(usb_quirk_find(e->vendor, e->product, e->release_min, false, &q));
    EXPECT_TRUE(q.user);
    EXPECT_EQ(q.flags, 0u);

    // None again, for the other tests.
    usb_quirk_set_user(entries, 0);
    ASSERT_TRUE(usb_quirk_find(e->vendor, e->product, e->release_min, false, &q));
    EXPECT_FALSE(q.user);
    EXPECT_EQ(q.flags, before.flags);
    EXPECT_FALSE(usb_quirk_find(0x46F4, 0x0003, 0x0100, false, &q));
}