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
 * @file identity_tests.cpp
 * @brief Unit tests for SYSINFO's disk identity decoding: ATA with SMART, NVMe with its health log, and SCSI.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "identity.h"

namespace
{

/** An ATA string: two characters a word, the first in the high byte, padded with blanks. */
void ata_string(std::vector<uint8_t> &id, unsigned word, unsigned words, const char *text)
{
    for(unsigned i = 0; i < words * 2; i++)
    {
        char c = i < std::strlen(text) ? text[i] : ' ';

        id[word * 2 + (i ^ 1)] = (uint8_t)c;
    }
}

void put_word(std::vector<uint8_t> &id, unsigned word, uint16_t value)
{
    id[word * 2]     = (uint8_t)value;
    id[word * 2 + 1] = (uint8_t)(value >> 8);
}

std::string text_of(doc &d)
{
    doc_lines   lines;
    std::string out;

    doc_layout(&d, 100, &lines);

    for(size_t i = 0; i < lines.count; i++) out += std::string(lines.lines[i].text) + "\n";

    doc_lines_free(&lines);
    doc_free(&d);
    return out;
}

}  // namespace

TEST(SysinfoIdentity, AtaWithSmart)
{
    std::vector<uint8_t> id(512, 0), smart(512, 0), thresholds(512, 0);

    ata_string(id, 27, 20, "Samsung SSD 860 EVO 500GB");
    ata_string(id, 10, 10, "S3Z1NB0K123456");
    ata_string(id, 23, 4, "RVT04B6Q");
    put_word(id, 83, 1 << 10);  // 48-bit.
    put_word(id, 100, 0x6C30);
    put_word(id, 101, 0x3A38);  // 976773168 sectors.
    put_word(id, 80, 1 << 10);  // ACS-3.
    put_word(id, 217, 1);       // Solid state.
    put_word(id, 168, 3);       // 2.5".
    put_word(id, 76, 0x010E);   // 1.5, 3 and 6 Gb/s, NCQ.
    put_word(id, 77, 3 << 1);   // At 6.
    put_word(id, 75, 31);
    put_word(id, 82, 1 | 1 << 5);
    put_word(id, 85, 1 | 1 << 5);
    put_word(id, 169, 1);

    // Attribute 5, reallocated sectors, past its threshold; 194, temperature, 35 C with its range above.
    uint8_t realloc[12] = {5, 0x33, 0, 9, 9, 200, 0, 0, 0, 0, 0, 0};
    uint8_t temp[12]    = {194, 0x22, 0, 65, 50, 35, 0, 20, 0, 45, 0, 0};

    std::memcpy(&smart[2], realloc, 12);
    std::memcpy(&smart[14], temp, 12);
    thresholds[2] = 5;
    thresholds[3] = 10;

    doc d;

    doc_init(&d);
    identity_decode(&d, IDENTITY_ATA, id.data(), smart.data(), thresholds.data());

    std::string text = text_of(d);

    EXPECT_NE(text.find("Samsung SSD 860 EVO 500GB"), std::string::npos) << text;
    EXPECT_NE(text.find("S3Z1NB0K123456"), std::string::npos);
    EXPECT_NE(text.find("RVT04B6Q"), std::string::npos);
    EXPECT_NE(text.find("500.1 GB"), std::string::npos) << text;
    EXPECT_NE(text.find("ACS-3"), std::string::npos);
    EXPECT_NE(text.find("Solid state"), std::string::npos);
    EXPECT_NE(text.find("2.5\""), std::string::npos);
    EXPECT_NE(text.find("1.5 Gb/s, 3.0 Gb/s, 6.0 Gb/s, now 6.0 Gb/s"), std::string::npos) << text;
    EXPECT_NE(text.find("Queue depth"), std::string::npos);
    EXPECT_NE(text.find("Reallocated sectors"), std::string::npos);
    EXPECT_NE(text.find("FAILING"), std::string::npos);
    EXPECT_NE(text.find("back up the disk"), std::string::npos);
    EXPECT_NE(text.find("Temperature"), std::string::npos);

    char model[64];

    identity_model(IDENTITY_ATA, id.data(), model, sizeof(model));
    EXPECT_STREQ(model, "Samsung SSD 860 EVO 500GB");
}

TEST(SysinfoIdentity, NvmeWithHealth)
{
    std::vector<uint8_t> id(4096, 0), log(512, 0);

    std::memcpy(&id[4], "S4EWNX0N123456      ", 20);
    std::memcpy(&id[24], "Samsung SSD 970 EVO Plus 1TB            ", 40);
    std::memcpy(&id[64], "2B2QEXM7", 8);
    id[80]   = 0x00;
    id[81]   = 0x03;
    id[82]   = 0x01;  // 1.3.0.
    id[516]  = 1;
    log[1]   = 0x3B;
    log[2]   = 0x01;  // 315 K: 42 C.
    log[3]   = 100;
    log[4]   = 10;
    log[5]   = 3;
    log[128] = 0x10;  // 16 hours.

    doc d;

    doc_init(&d);
    identity_decode(&d, IDENTITY_NVME, id.data(), log.data(), nullptr);

    std::string text = text_of(d);

    EXPECT_NE(text.find("Samsung SSD 970 EVO Plus 1TB"), std::string::npos) << text;
    EXPECT_NE(text.find("1.3.0"), std::string::npos);
    EXPECT_NE(text.find("42 C"), std::string::npos);
    EXPECT_NE(text.find("Power-on hours"), std::string::npos);
    EXPECT_NE(text.find("None"), std::string::npos) << "no critical warning";
}

TEST(SysinfoIdentity, ScsiInquiry)
{
    std::vector<uint8_t> inquiry(96, ' ');

    inquiry[0] = 5;
    inquiry[1] = 0x80;
    inquiry[2] = 5;
    std::memcpy(&inquiry[8], "QEMU    ", 8);
    std::memcpy(&inquiry[16], "QEMU DVD-ROM    ", 16);
    std::memcpy(&inquiry[32], "2.5+", 4);

    doc d;

    doc_init(&d);
    identity_decode(&d, IDENTITY_SCSI, inquiry.data(), nullptr, nullptr);

    std::string text = text_of(d);

    EXPECT_NE(text.find("CD/DVD"), std::string::npos) << text;
    EXPECT_NE(text.find("SPC-3"), std::string::npos);
    EXPECT_NE(text.find("2.5+"), std::string::npos);

    char model[64];

    identity_model(IDENTITY_SCSI, inquiry.data(), model, sizeof(model));
    EXPECT_STREQ(model, "QEMU QEMU DVD-ROM");
}