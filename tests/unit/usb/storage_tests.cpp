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
 * @file storage_tests.cpp
 * @brief Unit tests for lib/usb's Bulk-Only wrappers and SCSI commands.
 */

#include <gtest/gtest.h>

#include <usb/storage.h>

TEST(UsbStorage, CommandBlockWrapper)
{
    const uint8_t cdb[6] = {SCSI_INQUIRY, 0, 0, 0, 36, 0};
    uint8_t       cbw[USB_BOT_CBW_LENGTH];

    usb_bot_cbw(cbw, 0x12345678, 36, true, 1, cdb, sizeof(cdb));

    const uint8_t expected[USB_BOT_CBW_LENGTH] = {'U', 'S', 'B',  'C', 0x78, 0x56,         0x34, 0x12, 36, 0,
                                                  0,   0,   0x80, 1,   6,    SCSI_INQUIRY, 0,    0,    0,  36};

    EXPECT_EQ(0, memcmp(cbw, expected, sizeof(cbw)));
}

TEST(UsbStorage, CommandStatusWrapper)
{
    uint8_t  csw[USB_BOT_CSW_LENGTH] = {'U', 'S', 'B', 'S', 7, 0, 0, 0, 0x00, 0x02, 0, 0, 0};
    uint32_t residue                 = 0;

    EXPECT_EQ(USB_BOT_PASSED, usb_bot_csw(csw, sizeof(csw), 7, &residue));
    EXPECT_EQ(512u, residue);

    csw[12] = 1;
    EXPECT_EQ(USB_BOT_FAILED, usb_bot_csw(csw, sizeof(csw), 7, &residue));
    csw[12] = 2;
    EXPECT_EQ(USB_BOT_PHASE_ERROR, usb_bot_csw(csw, sizeof(csw), 7, &residue));
    csw[12] = 0;

    // Another command's tag, a short wrapper, a bad signature.
    EXPECT_EQ(USB_BOT_INVALID, usb_bot_csw(csw, sizeof(csw), 8, &residue));
    EXPECT_EQ(USB_BOT_INVALID, usb_bot_csw(csw, 12, 7, &residue));
    csw[3] = 'C';
    EXPECT_EQ(USB_BOT_INVALID, usb_bot_csw(csw, sizeof(csw), 7, &residue));
}

TEST(UsbStorage, ReadWrite)
{
    uint8_t cdb[16];

    ASSERT_EQ(10, scsi_read_write(cdb, false, 0x01020304, 8, 0));
    const uint8_t read10[10] = {SCSI_READ_10, 0, 1, 2, 3, 4, 0, 0, 8, 0};
    EXPECT_EQ(0, memcmp(cdb, read10, sizeof(read10)));

    // UFI pads it to 12 bytes.
    ASSERT_EQ(12, scsi_read_write(cdb, true, 33, 1, 12));
    EXPECT_EQ(SCSI_WRITE_10, cdb[0]);
    EXPECT_EQ(33, cdb[5]);
    EXPECT_EQ(0, cdb[10]);

    // Past the 32 bit block numbers.
    ASSERT_EQ(16, scsi_read_write(cdb, false, 0x100000000ULL, 128, 0));
    const uint8_t read16[16] = {SCSI_READ_16, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 128, 0, 0};
    EXPECT_EQ(0, memcmp(cdb, read16, sizeof(read16)));

    // The last blocks below 2^32 still fit READ (10); one more does not.
    EXPECT_EQ(10, scsi_read_write(cdb, false, 0xFFFFFFF0ULL, 16, 0));
    EXPECT_EQ(16, scsi_read_write(cdb, false, 0xFFFFFFF0ULL, 17, 0));
}

TEST(UsbStorage, Capacity)
{
    scsi_capacity capacity;
    const uint8_t ten[8] = {0, 0x3F, 0xFF, 0xFF, 0, 0, 2, 0};

    ASSERT_TRUE(scsi_capacity_10(ten, &capacity));
    EXPECT_EQ(0x400000u, capacity.blocks);
    EXPECT_EQ(512u, capacity.block_size);

    const uint8_t big[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 2, 0};
    EXPECT_FALSE(scsi_capacity_10(big, &capacity));

    const uint8_t odd[8] = {0, 0, 0, 1, 0, 0, 2, 1};
    EXPECT_FALSE(scsi_capacity_10(odd, &capacity));

    const uint8_t sixteen[12] = {0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0x10, 0};
    ASSERT_TRUE(scsi_capacity_16(sixteen, &capacity));
    EXPECT_EQ(0x100000001ULL, capacity.blocks);
    EXPECT_EQ(4096u, capacity.block_size);
}

TEST(UsbStorage, Inquiry)
{
    uint8_t data[36] = {0x00, 0x80, 0x02, 0x02, 31};

    memcpy(data + 8, "QEMU    ", 8);
    memcpy(data + 16, "QEMU HARDDISK   ", 16);

    scsi_inquiry inquiry;

    ASSERT_TRUE(scsi_parse_inquiry(data, sizeof(data), &inquiry));
    EXPECT_EQ(SCSI_TYPE_DISK, inquiry.type);
    EXPECT_TRUE(inquiry.removable);
    EXPECT_STREQ("QEMU", inquiry.vendor);
    EXPECT_STREQ("QEMU HARDDISK", inquiry.product);

    EXPECT_FALSE(scsi_parse_inquiry(data, 35, &inquiry));

    // No unit at this LUN.
    data[0] = 0x7F;
    EXPECT_FALSE(scsi_parse_inquiry(data, sizeof(data), &inquiry));
}

TEST(UsbStorage, Sense)
{
    scsi_sense    sense;
    const uint8_t fixed[18] = {0x70, 0, SCSI_SENSE_NOT_READY, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x3A, 0x01};

    ASSERT_TRUE(scsi_parse_sense(fixed, sizeof(fixed), &sense));
    EXPECT_EQ(SCSI_SENSE_NOT_READY, sense.key);
    EXPECT_EQ(0x3A, sense.asc);
    EXPECT_EQ(0x01, sense.ascq);

    const uint8_t descriptor[8] = {0x72, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00};

    ASSERT_TRUE(scsi_parse_sense(descriptor, sizeof(descriptor), &sense));
    EXPECT_EQ(SCSI_SENSE_UNIT_ATTENTION, sense.key);
    EXPECT_EQ(0x28, sense.asc);

    const uint8_t none[18] = {};
    EXPECT_FALSE(scsi_parse_sense(none, sizeof(none), &sense));
}

TEST(UsbStorage, FormatCapacities)
{
    // A 1.44 MB disk in the drive, and the drive's 1.44 MB, 720 KB and 1.25 MB formats.
    const uint8_t        data[] = {0, 0, 0,    32,                            //
                                   0, 0, 0x0B, 0x40, 0x02, 0x00, 0x02, 0x00,  //
                                   0, 0, 0x0B, 0x40, 0x00, 0x00, 0x02, 0x00,  //
                                   0, 0, 0x05, 0xA0, 0x00, 0x00, 0x02, 0x00,  //
                                   0, 0, 0x04, 0xD0, 0x00, 0x00, 0x04, 0x00};
    scsi_format_capacity capacities[8];

    ASSERT_EQ(4u, scsi_parse_format_capacities(data, sizeof(data), capacities, 8));
    EXPECT_EQ(2880u, capacities[0].blocks);
    EXPECT_EQ(512u, capacities[0].block_size);
    EXPECT_EQ(2, capacities[0].kind);
    EXPECT_EQ(1440u, capacities[2].blocks);
    EXPECT_EQ(0, capacities[2].kind);
    EXPECT_EQ(1232u, capacities[3].blocks);
    EXPECT_EQ(1024u, capacities[3].block_size);

    // The list length bounds it, and so does max.
    EXPECT_EQ(2u, scsi_parse_format_capacities(data, sizeof(data), capacities, 2));
    EXPECT_EQ(0u, scsi_parse_format_capacities(data, 3, capacities, 8));
}

TEST(UsbStorage, UfiFormatTrack)
{
    uint8_t cdb[12], parameters[12];

    ufi_format_track(cdb, parameters, 79, 1, 2880, 512);

    const uint8_t expected_cdb[12] = {SCSI_FORMAT_UNIT, 0x17, 79, 0, 0, 0, 0, 0, 12, 0, 0, 0};
    const uint8_t expected[12]     = {0, 0xB1, 0, 8, 0, 0, 0x0B, 0x40, 0, 0, 0x02, 0};

    EXPECT_EQ(0, memcmp(cdb, expected_cdb, sizeof(cdb)));
    EXPECT_EQ(0, memcmp(parameters, expected, sizeof(parameters)));
}