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
 * @file symbols_tests.cpp
 * @brief Tests of mkpkg's debug files: an image's GUID and age, its debug file's path in the symbol tree, and debug
 * packages' manifests.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "symbols.h"

namespace
{
void put16(std::vector<uint8_t> &b, size_t at, uint16_t v)
{
    b[at]     = (uint8_t)v;
    b[at + 1] = (uint8_t)(v >> 8);
}

void put32(std::vector<uint8_t> &b, size_t at, uint32_t v)
{
    put16(b, at, (uint16_t)v);
    put16(b, at + 2, (uint16_t)(v >> 16));
}

/**
 * A PE32+ image as lld writes one: .rdata holding the debug directory with a CodeView entry, and a section with a long
 * name in the string table, ".debug_info" when @p dwarf.
 */
std::vector<uint8_t> image(bool dwarf, bool codeview = true, uint32_t age = 1)
{
    std::vector<uint8_t> b(0x900, 0);

    b[0] = 'M';
    b[1] = 'Z';
    put32(b, 0x3C, 0x40);
    std::memcpy(&b[0x40], "PE\0\0", 4);
    put16(b, 0x44, 0x8664);
    put16(b, 0x46, 2);      // Sections.
    put32(b, 0x4C, 0x800);  // The symbols, none, and the string table after them.
    put32(b, 0x50, 0);
    put16(b, 0x54, 240);  // The optional header's size.
    put16(b, 0x58, 0x20B);
    put32(b, 0x58 + 108, 16);

    if(codeview)
    {
        put32(b, 0x58 + 112 + 6 * 8, 0x1000);
        put32(b, 0x58 + 112 + 6 * 8 + 4, 28);
    }

    size_t s = 0x58 + 240;

    std::memcpy(&b[s], ".rdata", 6);
    put32(b, s + 8, 0x200);
    put32(b, s + 12, 0x1000);
    put32(b, s + 16, 0x200);
    put32(b, s + 20, 0x400);
    std::memcpy(&b[s + 40], "/4", 2);
    put32(b, s + 48, 0x10);
    put32(b, s + 52, 0x2000);
    put32(b, s + 56, 0x200);
    put32(b, s + 60, 0x600);

    // The CodeView entry, and its record: GUID 802DD890-4EC2-49CE-4C4C-44205044422E.
    put32(b, 0x400 + 12, 2);
    put32(b, 0x400 + 16, 24 + 12);
    put32(b, 0x400 + 24, 0x500);

    const uint8_t guid[16] = {0x90, 0xD8, 0x2D, 0x80, 0xC2, 0x4E, 0xCE, 0x49,
                              0x4C, 0x4C, 0x44, 0x20, 0x50, 0x44, 0x42, 0x2E};

    std::memcpy(&b[0x500], "RSDS", 4);
    std::memcpy(&b[0x504], guid, 16);
    put32(b, 0x514, age);

    const char *name = dwarf ? ".debug_info" : ".tls_data_x";

    put32(b, 0x800, 4 + (uint32_t)std::strlen(name) + 1);
    std::memcpy(&b[0x804], name, std::strlen(name) + 1);
    return b;
}
}  // namespace

TEST(MkpkgSymbols, ReadsTheGuidAndAgeOfAnImage)
{
    auto        b = image(true);
    mkpkg_image i;

    ASSERT_TRUE(mkpkg_image_read(b.data(), b.size(), &i));
    EXPECT_STREQ(i.key, "802DD8904EC249CE4C4C44205044422E1");
    EXPECT_TRUE(i.has_debug_sections);
}

TEST(MkpkgSymbols, WritesTheAgeInHexadecimalWithoutLeadingZeros)
{
    auto        b = image(false, true, 0x1A);
    mkpkg_image i;

    ASSERT_TRUE(mkpkg_image_read(b.data(), b.size(), &i));
    EXPECT_STREQ(i.key, "802DD8904EC249CE4C4C44205044422E1A");
    EXPECT_FALSE(i.has_debug_sections);
}

TEST(MkpkgSymbols, AnImageWithoutCodeViewHasNoKey)
{
    auto        b = image(true, false);
    mkpkg_image i;

    ASSERT_TRUE(mkpkg_image_read(b.data(), b.size(), &i));
    EXPECT_STREQ(i.key, "");
    EXPECT_TRUE(i.has_debug_sections);
}

TEST(MkpkgSymbols, OtherFilesAreNotImages)
{
    mkpkg_image i;
    auto        b = image(true);

    const uint8_t text[] = "ECHO OFF\r\n";

    EXPECT_FALSE(mkpkg_image_read(text, sizeof(text), &i));

    // A DOS program without a PE header, and an image cut short.
    b[0x40] = 'N';
    EXPECT_FALSE(mkpkg_image_read(b.data(), b.size(), &i));
    b = image(true);
    EXPECT_FALSE(mkpkg_image_read(b.data(), 0x100, &i));

    // A PE32 image, not PE32+.
    b = image(true);
    put16(b, 0x58, 0x10B);
    EXPECT_FALSE(mkpkg_image_read(b.data(), b.size(), &i));
}

TEST(MkpkgSymbols, ADebugDirectoryOutsideTheFileIsPassedOver)
{
    auto        b = image(true);
    mkpkg_image i;

    put32(b, 0x400 + 24, 0x10000);
    ASSERT_TRUE(mkpkg_image_read(b.data(), b.size(), &i));
    EXPECT_STREQ(i.key, "");
}

TEST(MkpkgSymbols, PathsInTheSymbolTree)
{
    char path[PKG_PATH_MAX];

    ASSERT_TRUE(mkpkg_symbol_path("FORMAT.EXE", "802DD8904EC249CE4C4C44205044422E1", '\\', path, sizeof(path)));
    EXPECT_STREQ(path, "FORMAT.EXE\\802DD8904EC249CE4C4C44205044422E1\\FORMAT.DBG");
    ASSERT_TRUE(mkpkg_symbol_path("testdll.dll", "AB1", '/', path, sizeof(path)));
    EXPECT_STREQ(path, "testdll.dll/AB1/testdll.dbg");
    ASSERT_TRUE(mkpkg_symbol_path("KERNEL", "AB1", '/', path, sizeof(path)));
    EXPECT_STREQ(path, "KERNEL/AB1/KERNEL.DBG");
    EXPECT_FALSE(mkpkg_symbol_path("FORMAT.EXE", "AB1", '/', path, 12));
}

TEST(MkpkgSymbols, TheDebugPackageDependsOnItsPackageAtExactlyItsVersion)
{
    pkg_manifest package, debug;

    pkg_manifest_init(&package);
    std::strcpy(package.name, "DOS64");
    std::strcpy(package.version, "0.1.0");
    std::strcpy(package.title, "DOS64");
    std::strcpy(package.group, "System");
    std::strcpy(package.licenses, "GPL-3.0-or-later");
    std::strcpy(package.commit, "0123456789abcdef0123456789abcdef01234567");

    ASSERT_TRUE(mkpkg_debug_manifest(&package, &debug));
    EXPECT_STREQ(debug.name, "DOS64-DBG");
    EXPECT_STREQ(debug.version, "0.1.0");
    EXPECT_STREQ(debug.title, "Debugging information for DOS64");
    EXPECT_STREQ(debug.group, "System");
    EXPECT_STREQ(debug.licenses, "GPL-3.0-or-later");
    EXPECT_STREQ(debug.commit, package.commit);
    ASSERT_EQ(debug.depend_count, 1u);
    EXPECT_STREQ(debug.depends[0].name, "DOS64");
    EXPECT_EQ(debug.depends[0].relation, PKG_EQUAL);
    EXPECT_STREQ(debug.depends[0].version, "0.1.0");

    // As PKG reads it back.
    char *text = pkg_manifest_format(&debug);

    ASSERT_NE(text, nullptr);
    EXPECT_NE(std::string(text).find("Depends=DOS64 = 0.1.0"), std::string::npos);

    pkg_manifest read;
    char         error[256];

    ASSERT_TRUE(pkg_manifest_parse(text, &read, error, sizeof(error))) << error;
    EXPECT_STREQ(read.name, "DOS64-DBG");
    ASSERT_EQ(read.depend_count, 1u);
    EXPECT_TRUE(pkg_version_satisfies("0.1.0", &read.depends[0]));
    EXPECT_FALSE(pkg_version_satisfies("0.1.1", &read.depends[0]));
    pkg_manifest_free(&read);
    free(text);
    mkpkg_debug_manifest_free(&debug);
}

TEST(MkpkgSymbols, ANameTooLongHasNoDebugPackage)
{
    pkg_manifest package, debug;

    pkg_manifest_init(&package);
    std::strcpy(package.name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ01");
    std::strcpy(package.version, "1");
    EXPECT_FALSE(mkpkg_debug_manifest(&package, &debug));
    mkpkg_debug_manifest_free(&debug);
}