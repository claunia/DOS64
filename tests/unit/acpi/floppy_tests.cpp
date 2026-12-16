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
 * @file floppy_tests.cpp
 * @brief Unit tests for floppy controller detection through PNP0700, _CRS, _FDE and _FDI.
 */

#include <gtest/gtest.h>

#include "fake_host.h"

namespace
{

TEST(Floppy, ControllerResourcesAndDrives)
{
    FakeHost h;

    if(!h.load(DOS64_ACPI_TABLES "/floppy.aml")) GTEST_SKIP() << "floppy.aml was not built";

    aml_floppy fdc;

    ASSERT_TRUE(aml_floppy_find(h.ns, 0, &fdc));
    EXPECT_FALSE(h.errors()) << h.text();

    char path[64];

    aml_path(fdc.node, path, sizeof(path));
    EXPECT_STREQ(path, "\\_SB_.PCI0.ISA_.FDC0");
    EXPECT_EQ(fdc.base, 0x3F0);
    ASSERT_EQ(fdc.port_count, 2);
    EXPECT_EQ(fdc.ports[0], 0x3F2);
    EXPECT_EQ(fdc.port_lengths[0], 4);
    EXPECT_EQ(fdc.ports[1], 0x3F7);
    EXPECT_EQ(fdc.port_lengths[1], 1);
    EXPECT_EQ(fdc.irq, 6);
    EXPECT_EQ(fdc.dma, 2);
    EXPECT_TRUE(fdc.has_fde);
    EXPECT_FALSE(fdc.tape);

    EXPECT_TRUE(fdc.drives[0].present);
    EXPECT_TRUE(fdc.drives[0].has_geometry);
    EXPECT_EQ(fdc.drives[0].type, 4);
    EXPECT_EQ(fdc.drives[0].max_cylinder, 79);
    EXPECT_EQ(fdc.drives[0].max_sector, 18);
    EXPECT_EQ(fdc.drives[0].max_head, 1);
    EXPECT_EQ(fdc.drives[0].parameters[0], 0xAF);
    EXPECT_EQ(fdc.drives[0].parameters[10], 0x08);

    EXPECT_TRUE(fdc.drives[1].present);
    EXPECT_EQ(fdc.drives[1].type, 2);
    EXPECT_EQ(fdc.drives[1].max_sector, 15);

    EXPECT_FALSE(fdc.drives[2].present);
    EXPECT_FALSE(fdc.drives[3].has_geometry);

    // The second controller's _STA says it is absent.
    EXPECT_FALSE(aml_floppy_find(h.ns, 1, &fdc));
}

TEST(Floppy, NoController)
{
    FakeHost   h;
    aml_floppy fdc;

    EXPECT_FALSE(aml_floppy_find(h.ns, 0, &fdc));
}

}  // namespace