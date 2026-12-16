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
 * @file qemu_tests.cpp
 * @brief Unit tests against the DSDT QEMU builds for a q35 machine with a floppy controller and a 1.44 MB drive.
 *
 * The table, data/qemu-q35-fdc-dsdt.aml, was dumped from a virtual machine; data/UPSTREAM.md says how.
 */

#include <gtest/gtest.h>

#include "fake_host.h"

namespace
{

class Qemu : public ::testing::Test
{
protected:
    FakeHost h;

    void SetUp() override { ASSERT_TRUE(h.load(DOS64_ACPI_DATA "/qemu-q35-fdc-dsdt.aml")); }
};

TEST_F(Qemu, LoadsWithoutErrors)
{
    uint32_t nodes = 0;

    for(aml_node *n = aml_root(h.ns); n; n = aml_next_node(n)) nodes++;

    EXPECT_FALSE(h.errors()) << h.text();
    EXPECT_GT(nodes, 200u);
    EXPECT_NE(aml_find(h.ns, nullptr, "\\_SB.PCI0.SF8.FDC0"), nullptr);
}

TEST_F(Qemu, InitializesWithoutErrors)
{
    aml_object *mode = aml_integer(h.ns, 1), *result;

    EXPECT_EQ(aml_evaluate(h.ns, nullptr, "\\_PIC", &mode, 1, &result), AML_OK);
    aml_unref(h.ns, mode);
    aml_unref(h.ns, result);
    aml_initialize(h.ns);
    EXPECT_FALSE(h.errors()) << h.text();
}

TEST_F(Qemu, EveryDeviceStatusAndResources)
{
    uint32_t devices = 0;

    for(aml_node *n = aml_root(h.ns); n; n = aml_next_node(n))
    {
        if(n->object == nullptr || n->object->type != AML_DEVICE) continue;

        devices++;
        aml_device_status(h.ns, n);

        if(!aml_find(h.ns, n, "_CRS")) continue;

        aml_object *crs;
        char        path[64];

        aml_path(n, path, sizeof(path));
        ASSERT_EQ(aml_evaluate(h.ns, n, "_CRS", nullptr, 0, &crs), AML_OK) << path;
        ASSERT_TRUE(crs && crs->type == AML_BUFFER) << path;
        EXPECT_TRUE(aml_decode_resources(
            crs->buffer.data, crs->buffer.length, [](void *, const aml_resource *) { return true; }, nullptr))
            << path;
        aml_unref(h.ns, crs);
    }

    EXPECT_GT(devices, 30u);
    EXPECT_FALSE(h.errors()) << h.text();
}

TEST_F(Qemu, Floppy)
{
    aml_floppy fdc;
    char       path[64];

    ASSERT_TRUE(aml_floppy_find(h.ns, 0, &fdc));
    aml_path(fdc.node, path, sizeof(path));
    EXPECT_STREQ(path, "\\_SB_.PCI0.SF8_.FDC0");
    EXPECT_EQ(fdc.base, 0x3F0);
    EXPECT_EQ(fdc.irq, 6);
    EXPECT_EQ(fdc.dma, 2);
    EXPECT_TRUE(fdc.has_fde);
    EXPECT_FALSE(fdc.tape);
    EXPECT_TRUE(fdc.drives[0].present);
    EXPECT_EQ(fdc.drives[0].type, 4);
    EXPECT_EQ(fdc.drives[0].max_cylinder, 82);
    EXPECT_EQ(fdc.drives[0].max_sector, 24);
    EXPECT_EQ(fdc.drives[0].max_head, 1);
    EXPECT_FALSE(fdc.drives[1].present);
    EXPECT_FALSE(aml_floppy_find(h.ns, 1, &fdc));
}

TEST_F(Qemu, SleepStatesAndRouting)
{
    aml_object *s5, *prt, *mode = aml_integer(h.ns, 1), *result;

    ASSERT_EQ(aml_evaluate(h.ns, nullptr, "\\_S5", nullptr, 0, &s5), AML_OK);
    ASSERT_TRUE(s5 && s5->type == AML_PACKAGE);
    EXPECT_EQ(s5->package.count, 4u);
    EXPECT_EQ(s5->package.items[0]->integer, 0u);
    aml_unref(h.ns, s5);

    // In APIC mode the routing table names the GSI link devices.
    EXPECT_EQ(aml_evaluate(h.ns, nullptr, "\\_PIC", &mode, 1, &result), AML_OK);
    aml_unref(h.ns, mode);
    aml_unref(h.ns, result);
    ASSERT_EQ(aml_evaluate(h.ns, nullptr, "\\_SB.PCI0._PRT", nullptr, 0, &prt), AML_OK);
    ASSERT_TRUE(prt && prt->type == AML_PACKAGE);
    EXPECT_EQ(prt->package.count, 128u);

    aml_object *entry = prt->package.items[0];

    ASSERT_TRUE(entry && entry->type == AML_PACKAGE && entry->package.count == 4);
    EXPECT_EQ(entry->package.items[0]->integer, 0xFFFFu);
    aml_unref(h.ns, prt);
}

TEST_F(Qemu, ThirtyTwoBitIntegers)
{
    aml_object *ones = nullptr;
    uint64_t    v;

    // The table is revision 1.
    EXPECT_EQ(aml_evaluate_integer(h.ns, nullptr, "\\_SB.PCI0.SF8._ADR", &v), AML_OK);
    EXPECT_EQ(v, 0x001F0000u);
    ones = aml_integer(h.ns, ~0ULL);
    EXPECT_EQ(ones->integer, 0xFFFFFFFFu);
    aml_unref(h.ns, ones);
}

}  // namespace