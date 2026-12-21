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
 * @file uas_tests.cpp
 * @brief Unit tests for USB Attached SCSI's information units, pipes, tags and quirks, from drivers/usb/uas_iu.c.
 */

#include <gtest/gtest.h>

#include "uas.h"

TEST(UsbUas, CommandIu)
{
    const uint8_t cdb[10] = {0x28, 0, 0x12, 0x34, 0x56, 0x78, 0, 0, 8, 0};
    uint8_t       iu[UAS_COMMAND_IU_LENGTH];

    memset(iu, 0xAA, sizeof(iu));
    uas_command_iu(iu, 0x0102, 3, cdb, sizeof(cdb));

    EXPECT_EQ(iu[0], UAS_IU_COMMAND);
    EXPECT_EQ(iu[1], 0);
    EXPECT_EQ(iu[2], 0x01);  // The tag, big endian.
    EXPECT_EQ(iu[3], 0x02);
    EXPECT_EQ(iu[4], 0);  // Simple task attribute.
    EXPECT_EQ(iu[6], 0);  // No additional CDB.
    EXPECT_EQ(iu[8], 0);  // LUN 3, peripheral device addressing.
    EXPECT_EQ(iu[9], 3);

    for(int i = 10; i < 16; i++) EXPECT_EQ(iu[i], 0);

    EXPECT_EQ(memcmp(iu + 16, cdb, sizeof(cdb)), 0);

    for(int i = 26; i < 32; i++) EXPECT_EQ(iu[i], 0);
}

TEST(UsbUas, TaskIu)
{
    uint8_t iu[UAS_TASK_IU_LENGTH];

    uas_task_iu(iu, 5, UAS_TASK_ABORT, 0x0203, 1);

    const uint8_t expected[UAS_TASK_IU_LENGTH] = {UAS_IU_TASK, 0, 0, 5, UAS_TASK_ABORT, 0, 2, 3, 0, 1, 0, 0,
                                                  0,           0, 0, 0};

    EXPECT_EQ(memcmp(iu, expected, sizeof(iu)), 0);
}

TEST(UsbUas, SenseIu)
{
    // CHECK CONDITION with 18 bytes of fixed format sense: NOT READY, medium not present.
    uint8_t iu[16 + 18] = {UAS_IU_SENSE, 0, 0, 7, 0, 0, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 18};

    iu[16 + 0]  = 0x70;
    iu[16 + 2]  = 0x02;
    iu[16 + 7]  = 10;
    iu[16 + 12] = 0x3A;

    uas_status status;

    ASSERT_TRUE(uas_parse_status(iu, sizeof(iu), &status));
    EXPECT_EQ(status.id, UAS_IU_SENSE);
    EXPECT_EQ(status.tag, 7);
    EXPECT_EQ(status.status, 2);
    EXPECT_EQ(status.sense, iu + 16);
    EXPECT_EQ(status.sense_length, 18);

    // A sense length past the IU is cut to what came.
    ASSERT_TRUE(uas_parse_status(iu, 16 + 8, &status));
    EXPECT_EQ(status.sense_length, 8);

    // GOOD, with no sense data.
    const uint8_t good[16] = {UAS_IU_SENSE, 0, 0x12, 0x34};

    ASSERT_TRUE(uas_parse_status(good, sizeof(good), &status));
    EXPECT_EQ(status.tag, 0x1234);
    EXPECT_EQ(status.status, 0);
    EXPECT_EQ(status.sense_length, 0);

    EXPECT_FALSE(uas_parse_status(good, 15, &status));
}

TEST(UsbUas, OtherIus)
{
    const uint8_t response[8] = {UAS_IU_RESPONSE, 0, 0, 9, 0, 0, 0, UAS_RESPONSE_INCORRECT_LUN};
    const uint8_t ready[4]    = {UAS_IU_READ_READY, 0, 0, 2};
    const uint8_t write[4]    = {UAS_IU_WRITE_READY, 0, 0, 3};
    const uint8_t command[32] = {UAS_IU_COMMAND, 0, 0, 1};
    uas_status    status;

    ASSERT_TRUE(uas_parse_status(response, sizeof(response), &status));
    EXPECT_EQ(status.id, UAS_IU_RESPONSE);
    EXPECT_EQ(status.tag, 9);
    EXPECT_EQ(status.response, UAS_RESPONSE_INCORRECT_LUN);
    EXPECT_FALSE(uas_parse_status(response, 7, &status));

    ASSERT_TRUE(uas_parse_status(ready, sizeof(ready), &status));
    EXPECT_EQ(status.id, UAS_IU_READ_READY);
    EXPECT_EQ(status.tag, 2);

    ASSERT_TRUE(uas_parse_status(write, sizeof(write), &status));
    EXPECT_EQ(status.id, UAS_IU_WRITE_READY);

    // Not one the status pipe gives, and too short.
    EXPECT_FALSE(uas_parse_status(command, sizeof(command), &status));
    EXPECT_FALSE(uas_parse_status(ready, 3, &status));
}

TEST(UsbUas, Pipes)
{
    usb_interface setting = {};

    setting.interface_class = USB_CLASS_STORAGE;
    setting.protocol        = 0x62;
    setting.endpoint_count  = 4;
    setting.endpoints[0]    = {0x81, USB_ENDPOINT_BULK, 512, 0, 0, 0, UAS_PIPE_STATUS, 0};
    setting.endpoints[1]    = {0x02, USB_ENDPOINT_BULK, 512, 0, 0, 0, UAS_PIPE_COMMAND, 0};
    setting.endpoints[2]    = {0x03, USB_ENDPOINT_BULK, 512, 0, 0, 0, UAS_PIPE_DATA_OUT, 0};
    setting.endpoints[3]    = {0x84, USB_ENDPOINT_BULK, 512, 0, 0, 0, UAS_PIPE_DATA_IN, 0};

    uas_pipes pipes;

    ASSERT_TRUE(uas_find_pipes(&setting, &pipes));
    EXPECT_EQ(pipes.command, 0x02);
    EXPECT_EQ(pipes.status, 0x81);
    EXPECT_EQ(pipes.in, 0x84);
    EXPECT_EQ(pipes.out, 0x03);

    // A pipe in the wrong direction is no pipe.
    setting.endpoints[3].address = 0x04;
    EXPECT_FALSE(uas_find_pipes(&setting, &pipes));

    // Nor one without its pipe usage descriptor.
    setting.endpoints[3] = {0x84, USB_ENDPOINT_BULK, 512, 0, 0, 0, 0, 0};
    EXPECT_FALSE(uas_find_pipes(&setting, &pipes));
}

TEST(UsbUas, Tags)
{
    uas_tags tags;

    uas_tags_init(&tags, 4);

    // In turn, each once, then none.
    EXPECT_EQ(uas_tag_get(&tags), 1);
    EXPECT_EQ(uas_tag_get(&tags), 2);
    EXPECT_EQ(uas_tag_get(&tags), 3);
    EXPECT_EQ(uas_tag_get(&tags), 4);
    EXPECT_EQ(uas_tag_get(&tags), 0);

    // A freed tag comes back; the next search starts after the last one given.
    uas_tag_put(&tags, 2);
    EXPECT_EQ(uas_tag_get(&tags), 2);
    uas_tag_put(&tags, 1);
    uas_tag_put(&tags, 4);
    EXPECT_EQ(uas_tag_get(&tags), 4);
    EXPECT_EQ(uas_tag_get(&tags), 1);

    // One command at a time goes round all of them: a stream is not used again straight after.
    uas_tags_init(&tags, 16);

    for(uint16_t i = 1; i <= 40; i++)
    {
        uint16_t tag = uas_tag_get(&tags);

        EXPECT_EQ(tag, (i - 1) % 16 + 1);
        uas_tag_put(&tags, tag);
    }

    // Tags out of range are ignored, and the count is bounded.
    uas_tag_put(&tags, 0);
    uas_tag_put(&tags, 17);
    uas_tags_init(&tags, 1000);
    EXPECT_EQ(tags.count, UAS_MAX_TAGS);

    for(uint16_t i = 1; i <= UAS_MAX_TAGS; i++) EXPECT_EQ(uas_tag_get(&tags), i);

    EXPECT_EQ(uas_tag_get(&tags), 0);
}

TEST(UsbUas, ReportLuns)
{
    // Four entries: LUN 0 and LUN 2 by peripheral addressing, LUN 5 by flat space, LUN 20 (too high), and a fifth past
    // the list's length.
    uint8_t data[8 + 5 * 8] = {0, 0, 0, 32};

    data[8 + 1]      = 0;
    data[16 + 1]     = 2;
    data[24 + 0]     = 0x40;
    data[24 + 1]     = 5;
    data[32 + 1]     = 20;
    data[40 + 1]     = 7;
    uint8_t luns[16] = {};

    ASSERT_EQ(uas_parse_report_luns(data, sizeof(data), luns, 16), 3u);
    EXPECT_EQ(luns[0], 0);
    EXPECT_EQ(luns[1], 2);
    EXPECT_EQ(luns[2], 5);

    EXPECT_EQ(uas_parse_report_luns(data, sizeof(data), luns, 2), 2u);
    EXPECT_EQ(uas_parse_report_luns(data, 7, luns, 16), 0u);
}

TEST(UsbUas, Quirks)
{
    // The list is empty for now.
    EXPECT_FALSE(uas_broken(0x46F4, 0x0001));
    EXPECT_FALSE(uas_broken(0, 0));
}