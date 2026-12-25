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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file resource_tests.cpp
 * @brief Unit tests for Sapphire's resources: the .icon section reader (header check, entry lookup by number and
 * kind) and the resource data accessor. The .rsrc tree walk is TODO(D402) and tested when implemented.
 */

#include <cstring>

#include <gtest/gtest.h>

#include "sap_resource.h"

namespace
{

/* ----- The .icon section. */

/** Builds a valid .icon section with two entries. */
struct IconSection
{
    sap_icon_header header;
    sap_icon_entry  entries[2];
    uint8_t         data[64];

    IconSection()
    {
        memcpy(header.signature, "ICON", 4);
        header.version = 1;
        header.count = 2;

        entries[0].number = 1;
        entries[0].kind = 2;  /* PNG */
        entries[0].width = 32;
        entries[0].height = 32;
        entries[0].offset = sizeof(header) + sizeof(entries);
        entries[0].size = 32;

        entries[1].number = 2;
        entries[1].kind = 1;  /* SVG */
        entries[1].width = 16;
        entries[1].height = 16;
        entries[1].offset = sizeof(header) + sizeof(entries) + 32;
        entries[1].size = 32;

        memset(data, 0xAB, sizeof(data));
    }

    const void *ptr() const { return this; }
    size_t size() const { return sizeof(*this); }
};

TEST(SapphireIconFind, FindsByNumberAndKind)
{
    IconSection s;

    const sap_icon_entry *e = sap_icon_find(s.ptr(), s.size(), 1, 2);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->number, 1);
    EXPECT_EQ(e->kind, 2);
    EXPECT_EQ(e->width, 32);
    EXPECT_EQ(e->height, 32);
}

TEST(SapphireIconFind, FindsByNumberAnyKind)
{
    IconSection s;

    const sap_icon_entry *e = sap_icon_find(s.ptr(), s.size(), 2, 0);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->number, 2);
    EXPECT_EQ(e->kind, 1);
}

TEST(SapphireIconFind, NotFoundWrongNumber)
{
    IconSection s;
    EXPECT_EQ(sap_icon_find(s.ptr(), s.size(), 99, 0), nullptr);
}

TEST(SapphireIconFind, NotFoundWrongKind)
{
    IconSection s;
    EXPECT_EQ(sap_icon_find(s.ptr(), s.size(), 1, 1), nullptr);  /* Entry 1 is PNG, not SVG. */
}

TEST(SapphireIconFind, BadSignature)
{
    IconSection s;
    memcpy(s.header.signature, "XXXX", 4);
    EXPECT_EQ(sap_icon_find(s.ptr(), s.size(), 1, 0), nullptr);
}

TEST(SapphireIconFind, BadVersion)
{
    IconSection s;
    s.header.version = 2;
    EXPECT_EQ(sap_icon_find(s.ptr(), s.size(), 1, 0), nullptr);
}

TEST(SapphireIconFind, NullSection)
{
    EXPECT_EQ(sap_icon_find(nullptr, 100, 1, 0), nullptr);
}

TEST(SapphireIconFind, SectionTooSmall)
{
    IconSection s;
    EXPECT_EQ(sap_icon_find(s.ptr(), sizeof(sap_icon_header) - 1, 1, 0), nullptr);
}

TEST(SapphireIconFind, TruncatedEntries)
{
    IconSection s;
    /* Only room for one entry, but the header says two. */
    size_t truncated = sizeof(sap_icon_header) + sizeof(sap_icon_entry);
    const sap_icon_entry *e = sap_icon_find(s.ptr(), truncated, 1, 0);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->number, 1);

    /* The second entry is beyond the truncated size. */
    EXPECT_EQ(sap_icon_find(s.ptr(), truncated, 2, 0), nullptr);
}

/* ----- Resource data accessor. */

TEST(SapphireResourceData, NullResource)
{
    size_t size = 99;
    EXPECT_EQ(sap_resource_data(nullptr, &size), nullptr);
}

/* ----- TODO(D402) stubs: these return NULL today, tested when implemented. */

TEST(SapphireResourceFind, NotImplemented)
{
    EXPECT_EQ(sap_resource_find(nullptr, SAP_RESTYPE_TREE, 1), nullptr);
}

TEST(SapphireResourceString, NotImplemented)
{
    EXPECT_EQ(sap_resource_string(nullptr, 1), nullptr);
}

TEST(SapphireIconSection, NotImplemented)
{
    size_t size = 99;
    EXPECT_EQ(sap_icon_section(nullptr, &size), nullptr);
}

} // namespace
