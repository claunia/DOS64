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
 * @file efiboot_tests.cpp
 * @brief Tests of SETUP's UEFI boot entries (lib/efiboot's efiboot.c): telling DOS64's loader from another system's,
 * and the loader's path in the entry, in \EFI\BOOT or \EFI\DOS64, on UEFI variables held in memory.
 */

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include <efiboot/efiboot.h>
}

namespace
{
std::map<std::string, std::vector<uint8_t>> variables;

/** @p text as UTF-16, as the loader and the boot entries have it, without its ending zero. */
std::string utf16(const char *text)
{
    std::string out;

    for(; *text; text++) out += std::string{*text, '\0'};

    return out;
}

/** The loader's path in boot entry @p name: its file path node's text, as ASCII. */
std::string loader_of(const std::string &name)
{
    const std::vector<uint8_t> &option = variables[name];
    size_t                      at     = 6;

    while(at + 1 < option.size() && (option[at] || option[at + 1])) at += 2;

    at += 2 + 42;  // Past the description's zero and the hard drive node: the file path node.

    std::string path;

    for(at += 4; at + 1 < option.size() && (option[at] || option[at + 1]); at += 2) path += (char)option[at];

    return path;
}

efiboot_partition partition(bool own)
{
    efiboot_partition where = {};

    where.number        = 1;
    where.first         = 2048;
    where.sectors       = 204800;
    where.gpt           = true;
    where.own_directory = own;
    std::memset(where.signature, 0x5A, sizeof(where.signature));
    return where;
}
}  // namespace

extern "C" int64_t dos64_uefi_get_variable(const char *name, const dos64_guid *, uint32_t *attributes, void *buffer,
                                           size_t size)
{
    auto found = variables.find(name);

    if(found == variables.end() || found->second.size() > size) return -1;

    std::memcpy(buffer, found->second.data(), found->second.size());

    if(attributes) *attributes = 7;

    return (int64_t)found->second.size();
}

extern "C" int64_t dos64_uefi_set_variable(const char *name, const dos64_guid *, uint32_t, const void *buffer,
                                           size_t size)
{
    if(!size)
        variables.erase(name);
    else
        variables[name].assign((const uint8_t *)buffer, (const uint8_t *)buffer + size);

    return 0;
}

TEST(EfiBoot, TellsDos64sLoaderByTheSettingsItReads)
{
    std::string dos64 = "MZ" + std::string(301, 'x') + utf16("\\EFI\\DOS64\\LOADER.INI") + std::string(8, '\0');
    std::string other = "MZ" + utf16("\\EFI\\Microsoft\\Boot\\BCD") + "\\EFI\\DOS64\\LOADER.INI";

    EXPECT_TRUE(efiboot_is_dos64_loader((const uint8_t *)dos64.data(), dos64.size()));
    EXPECT_FALSE(efiboot_is_dos64_loader((const uint8_t *)other.data(), other.size()));
    EXPECT_FALSE(efiboot_is_dos64_loader((const uint8_t *)dos64.data(), 310));
    EXPECT_FALSE(efiboot_is_dos64_loader(nullptr, 0));
}

TEST(EfiBoot, EntryNamesTheLoaderWhereItIs)
{
    variables.clear();

    efiboot_partition fallback = partition(false), own = partition(true);
    uint16_t          first, second, again;

    ASSERT_TRUE(efiboot_install(&fallback, "DOS64", false, &first));
    EXPECT_EQ(loader_of("Boot0000"), "\\EFI\\BOOT\\BOOTX64.EFI");

    // In \EFI\DOS64 the loader is another place: an entry of its own.
    ASSERT_TRUE(efiboot_install(&own, "DOS64", true, &second));
    EXPECT_NE(first, second);
    EXPECT_EQ(loader_of("Boot0001"), "\\EFI\\DOS64\\BOOTX64.EFI");

    // Installing there again updates that entry.
    ASSERT_TRUE(efiboot_install(&own, "DOS64", false, &again));
    EXPECT_EQ(again, second);

    const std::vector<uint8_t> &order = variables["BootOrder"];

    ASSERT_EQ(order.size(), 4u);
    EXPECT_EQ(order[0] | order[1] << 8, second);
}