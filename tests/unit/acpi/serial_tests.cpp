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
 * @file serial_tests.cpp
 * @brief Unit tests for serial port detection through PNP0501 and PNP0500, _CRS and _UID.
 */

#include <gtest/gtest.h>

#include "fake_host.h"

namespace
{

TEST(Serial, PortsResourcesAndNumbers)
{
    FakeHost h;

    if(!h.load(DOS64_ACPI_TABLES "/serial.aml")) GTEST_SKIP() << "serial.aml was not built";

    aml_serial port;
    char       path[64];

    ASSERT_TRUE(aml_serial_find(h.ns, 0, &port));
    aml_path(port.node, path, sizeof(path));
    EXPECT_STREQ(path, "\\_SB_.PCI0.ISA_.COM1");
    EXPECT_EQ(port.uid, 1u);
    EXPECT_EQ(port.base, 0x3F8);
    EXPECT_EQ(port.irq, 4);
    EXPECT_EQ(port.irq_flags & (AML_IRQ_EDGE | AML_IRQ_ACTIVE_LOW | AML_IRQ_SHARED),
              AML_IRQ_ACTIVE_LOW | AML_IRQ_SHARED);

    // From methods, at another address and IRQ.
    ASSERT_TRUE(aml_serial_find(h.ns, 1, &port));
    EXPECT_EQ(port.uid, 3u);
    EXPECT_EQ(port.base, 0x3E0);
    EXPECT_EQ(port.irq, 5);

    // COM2 is absent; the 8250 skips an I/O range too small for a UART and has an extended interrupt.
    ASSERT_TRUE(aml_serial_find(h.ns, 2, &port));
    aml_path(port.node, path, sizeof(path));
    EXPECT_STREQ(path, "\\_SB_.PCI0.ISA_.UAR8");
    EXPECT_EQ(port.uid, 0u);
    EXPECT_EQ(port.base, 0x280);
    EXPECT_EQ(port.irq, 11);

    EXPECT_FALSE(aml_serial_find(h.ns, 3, &port));
    EXPECT_FALSE(h.errors()) << h.text();
}

TEST(Serial, QemuCom1)
{
    FakeHost h;

    ASSERT_TRUE(h.load(DOS64_ACPI_DATA "/qemu-q35-fdc-dsdt.aml"));

    aml_serial port;

    ASSERT_TRUE(aml_serial_find(h.ns, 0, &port));
    EXPECT_EQ(port.uid, 1u);
    EXPECT_EQ(port.base, 0x3F8);
    EXPECT_EQ(port.irq, 4);
    EXPECT_FALSE(aml_serial_find(h.ns, 1, &port));
}

}  // namespace