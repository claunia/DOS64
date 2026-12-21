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
 * @file quirks_generator_tests.cpp
 * @brief Unit tests for tools/usb/mkquirks.py: the table it makes from the made-up lists in quirks/.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>

#include "quirks.h"

TEST(UsbQuirksGenerator, Counts)
{
    size_t           count;
    usb_quirk_counts counts;

    usb_quirk_statistics(&count, &counts);

    EXPECT_EQ(counts.entries, 11u);  // Not the one of the #else, nor the one of a driver Linux is not built with.
    EXPECT_EQ(counts.kept, 8u);
    EXPECT_EQ(counts.uas, 2u);
    EXPECT_EQ(counts.class_entries, 2u);
    EXPECT_EQ(counts.skipped_init, 1u);
    EXPECT_EQ(counts.skipped_subclass, 1u);
    EXPECT_EQ(counts.skipped_transport, 1u);
}

TEST(UsbQuirksGenerator, CountsByName)
{
    size_t                                           count;
    usb_quirk_counts                                 counts;
    const usb_quirk_statistic                       *names = usb_quirk_statistics(&count, &counts);
    std::map<std::string, std::pair<unsigned, bool>> kept;
    std::map<std::string, unsigned>                  skipped;

    for(size_t i = 0; i < count; i++)
    {
        kept[names[i].name]    = {names[i].kept, names[i].known};
        skipped[names[i].name] = names[i].skipped;
    }

    EXPECT_EQ(count, 12u);
    EXPECT_EQ(kept["IGNORE_UAS"], std::make_pair(2u, true));
    EXPECT_EQ(kept["MADE_UP"], std::make_pair(1u, false));  // Not known: counted, its entry kept.
    EXPECT_EQ(kept["SINGLE_LUN"], std::make_pair(1u, true));
    EXPECT_EQ(kept["CAPACITY_OK"], std::make_pair(1u, true));  // COMPLIANT_DEV's entries are entries.
    EXPECT_EQ(kept["GO_SLOW"], std::make_pair(0u, true));
    EXPECT_EQ(skipped["GO_SLOW"], 1u);        // Its entry has a vendor's transport.
    EXPECT_EQ(skipped["IGNORE_DEVICE"], 1u);  // A vendor's initialisation.
    EXPECT_EQ(kept.count("MAX_SECTORS_64"), 1u);
}

TEST(UsbQuirksGenerator, Entries)
{
    size_t                 count;
    const usb_quirk_entry *table = usb_quirk_table(&count);

    ASSERT_EQ(count, 8u);

    // Comment marks in strings are not comments; quirks ORed over lines.
    EXPECT_EQ(table[0].vendor, 0xF001);
    EXPECT_EQ(table[0].product, 0x0001);
    EXPECT_EQ(table[0].release_min, 0x0100);
    EXPECT_EQ(table[0].release_max, 0x0100);
    EXPECT_EQ(table[0].flags, USB_QUIRK_NO_RESIDUE | USB_QUIRK_CAPACITY_COUNT);
    EXPECT_FALSE(table[0].uas);

    // The subclass and transport forced; the name it does not know left out of the quirks.
    EXPECT_EQ(table[1].subclass, 0x06);
    EXPECT_EQ(table[1].protocol, 0x50);
    EXPECT_EQ(table[1].flags, USB_QUIRK_SINGLE_LUN);
    EXPECT_EQ(table[2].subclass, 0x04);
    EXPECT_EQ(table[2].protocol, 0x00);

    // The #ifdef of a symbol the list itself defines.
    EXPECT_EQ(table[3].product, 0x0003);
    EXPECT_EQ(table[3].protocol, 0x01);

    // The included UAS list, after the entries before its #include.
    EXPECT_TRUE(table[6].uas);
    EXPECT_EQ(table[6].vendor, 0xF004);
    EXPECT_TRUE(table[7].uas);
}

TEST(UsbQuirksGenerator, Lookup)
{
    usb_quirk q;

    EXPECT_TRUE(usb_quirk_find(0xF001, 0x0002, 0x0199, false, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_SINGLE_LUN);
    EXPECT_EQ(q.protocol, 0x50);
    EXPECT_TRUE(usb_quirk_find(0xF001, 0x0002, 0x0200, false, &q));
    EXPECT_EQ(q.flags, 0u);
    EXPECT_EQ(q.subclass, 0x04);

    // In both lists: Bulk-Only takes the first, UAS the UAS list's; either sets UAS aside.
    EXPECT_TRUE(usb_quirk_find(0xF004, 0x0001, 0x0000, false, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_NO_UAS | USB_QUIRK_NO_MODE_SENSE);
    EXPECT_TRUE(usb_quirk_find(0xF004, 0x0001, 0x0000, true, &q));
    EXPECT_EQ(q.flags, USB_QUIRK_NO_REPORT_OPCODES);
    EXPECT_TRUE(usb_quirk_no_uas(0xF004, 0x0001, 0x0000));
    EXPECT_TRUE(usb_quirk_no_uas(0xF005, 0x0001, 0x1234));

    // Left out and not configured.
    EXPECT_FALSE(usb_quirk_find(0xF002, 0x0001, 0x0000, false, &q));
    EXPECT_FALSE(usb_quirk_find(0xF001, 0x0004, 0x0000, false, &q));
    EXPECT_FALSE(usb_quirk_find(0xF001, 0x0005, 0x0000, false, &q));
}