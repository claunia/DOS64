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
 * @file resource_tests.cpp
 * @brief Unit tests for resource template decoding.
 */

#include <vector>

#include <gtest/gtest.h>

#include "acpi/aml.h"

namespace
{

std::vector<aml_resource> decode(const std::vector<uint8_t> &bytes, bool *ok = nullptr)
{
    std::vector<aml_resource> list;
    bool                      result = aml_decode_resources(
        bytes.data(), bytes.size(),
        [](void *context, const aml_resource *r)
        {
            static_cast<std::vector<aml_resource> *>(context)->push_back(*r);
            return true;
        },
        &list);

    if(ok) *ok = result;

    return list;
}

TEST(Resources, SmallDescriptors)
{
    // IO (Decode16, 0x3F2, 0x3F2, 0, 4), FixedIO (0x60, 1), IRQ (Level, ActiveLow, Shared) {9, 11}, IRQNoFlags {6},
    // DMA (Compatibility, NotBusMaster, Transfer8) {2}, end tag.
    auto list = decode({0x47, 0x01, 0xF2, 0x03, 0xF2, 0x03, 0x00, 0x04, 0x4B, 0x60, 0x00, 0x01,
                        0x23, 0x00, 0x0A, 0x18, 0x22, 0x40, 0x00, 0x2A, 0x04, 0x00, 0x79, 0x00});

    ASSERT_EQ(list.size(), 5u);
    EXPECT_EQ(list[0].type, AML_RESOURCE_IO);
    EXPECT_EQ(list[0].minimum, 0x3F2u);
    EXPECT_EQ(list[0].length, 4u);
    EXPECT_EQ(list[0].flags, 1);
    EXPECT_EQ(list[1].type, AML_RESOURCE_IO);
    EXPECT_EQ(list[1].minimum, 0x60u);
    EXPECT_EQ(list[1].length, 1u);
    EXPECT_EQ(list[2].type, AML_RESOURCE_IRQ);
    ASSERT_EQ(list[2].count, 2);
    EXPECT_EQ(list[2].numbers[0], 9u);
    EXPECT_EQ(list[2].numbers[1], 11u);
    EXPECT_EQ(list[2].flags, AML_IRQ_ACTIVE_LOW | AML_IRQ_SHARED);
    EXPECT_EQ(list[3].type, AML_RESOURCE_IRQ);
    EXPECT_EQ(list[3].numbers[0], 6u);
    EXPECT_EQ(list[3].flags, AML_IRQ_EDGE);
    EXPECT_EQ(list[4].type, AML_RESOURCE_DMA);
    EXPECT_EQ(list[4].numbers[0], 2u);
}

TEST(Resources, LargeDescriptors)
{
    // Memory32Fixed (ReadWrite, 0xFED00000, 0x400), DWordIO (0x0D00-0xFFFF), Interrupt (Edge, ActiveHigh) {16, 17}
    auto list = decode({0x86, 0x09, 0x00, 0x01, 0x00, 0x00, 0xD0, 0xFE, 0x00, 0x04, 0x00, 0x00,  //
                        0x87, 0x17, 0x00, 0x01, 0x0C, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x00,
                        0x00, 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF3, 0x00, 0x00,  //
                        0x89, 0x0A, 0x00, 0x03, 0x02, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,  //
                        0x79, 0x00});

    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].type, AML_RESOURCE_MEMORY);
    EXPECT_EQ(list[0].minimum, 0xFED00000u);
    EXPECT_EQ(list[0].length, 0x400u);
    EXPECT_EQ(list[1].type, AML_RESOURCE_ADDRESS);
    EXPECT_EQ(list[1].flags, 1);
    EXPECT_EQ(list[1].minimum, 0xD00u);
    EXPECT_EQ(list[1].maximum, 0xFFFFu);
    EXPECT_EQ(list[1].length, 0xF300u);
    EXPECT_EQ(list[2].type, AML_RESOURCE_INTERRUPT);
    ASSERT_EQ(list[2].count, 2);
    EXPECT_EQ(list[2].numbers[1], 17u);
    EXPECT_EQ(list[2].flags, AML_IRQ_EDGE);
}

TEST(Resources, Malformed)
{
    bool ok = true;

    decode({0x86, 0x09, 0x00, 0x01}, &ok);
    EXPECT_FALSE(ok);

    // An unknown descriptor is skipped.
    auto list = decode({0x76, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x22, 0x01, 0x00, 0x79, 0x00}, &ok);

    EXPECT_TRUE(ok);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].numbers[0], 0u);
}

}  // namespace