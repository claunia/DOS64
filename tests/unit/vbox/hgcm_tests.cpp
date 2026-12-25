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
 * @file hgcm_tests.cpp
 * @brief Tests of VBOXSF.IFS's VMM device requests, HGCM calls and shared folders calls (drivers/vbox/hgcm.c,
 * shflcall.c), against a fake device.
 */

#include <cstdlib>
#include <cstring>

#include <gtest/gtest.h>

#include "fake_vmmdev.h"

extern "C"
{
#include "hgcm.h"
#include "shflcall.h"
}

namespace
{
constexpr uint64_t PHYSICAL = 0x00200000;
constexpr size_t   SIZE     = VMMDEV_REQUEST_AREA + 16384;

class Hgcm : public ::testing::Test
{
protected:
    FakeVmmdev  fake;
    vmmdev_link link{};
    shfl_client client{};
    void       *block = nullptr;

    static void Submit(void *context, uint64_t physical)
    {
        ASSERT_LT(physical, 0x100000000ull);
        static_cast<FakeVmmdev *>(context)->Submit((uint32_t)physical);
    }

    void SetUp() override
    {
        block = std::aligned_alloc(4096, SIZE);
        std::memset(block, 0xCC, SIZE);
        fake.memory   = static_cast<uint8_t *>(block);
        fake.physical = PHYSICAL;
        fake.size     = SIZE;
        link.submit   = Submit;
        link.pause    = nullptr;
        link.context  = &fake;
        link.memory   = fake.memory;
        link.physical = PHYSICAL;
        link.size     = SIZE;
    }

    void TearDown() override { std::free(block); }

    void Connect()
    {
        ASSERT_EQ(vmmdev_report_guest(&link), VINF_SUCCESS);
        ASSERT_EQ(shfl_connect(&client, &link), VINF_SUCCESS);
    }
};
}  // namespace

TEST_F(Hgcm, ReportsTheGuestBeforeAnythingElse)
{
    uint32_t id = 0;

    // The device takes nothing but the report first.
    EXPECT_EQ(hgcm_connect(&link, SHFL_SERVICE, &id), VERR_NOT_SUPPORTED);
    EXPECT_EQ(vmmdev_report_guest(&link), VINF_SUCCESS);
    EXPECT_TRUE(fake.reported);

    vmmdev_host_version version;

    ASSERT_EQ(vmmdev_get_host_version(&link, &version), VINF_SUCCESS);
    EXPECT_EQ(version.major, 7);
    EXPECT_EQ(version.minor, 2);
    EXPECT_EQ(version.build, 22u);
    EXPECT_TRUE(version.features & VMMDEV_HVF_PAGE_LIST);
}

TEST_F(Hgcm, ConnectsAndAsksForUtf8)
{
    Connect();
    EXPECT_EQ(client.client, 7u);
    EXPECT_TRUE(fake.utf8);
    EXPECT_EQ(fake.Count("CONNECT"), 1u);
    EXPECT_EQ(fake.Count("SET_UTF8"), 1u);

    uint32_t id = 0;

    EXPECT_EQ(hgcm_connect(&link, "VBoxNoSuchService", &id), VERR_HGCM_SERVICE_NOT_FOUND);

    shfl_disconnect(&client);
    EXPECT_EQ(fake.Count("DISCONNECT"), 1u);
    EXPECT_EQ(client.client, 0u);
}

TEST_F(Hgcm, WaitsForCallsTheHostFinishesLater)
{
    fake.async = true;
    Connect();

    uint32_t root = 0;

    EXPECT_EQ(shfl_map_folder(&client, "projects", true, &root), VINF_SUCCESS);
    EXPECT_EQ(root, 0u);
    EXPECT_EQ(fake.delimiter, (uint32_t)'\\');
    EXPECT_EQ(shfl_map_folder(&client, "Missing", true, &root), VERR_FILE_NOT_FOUND);
}

TEST_F(Hgcm, ListsBuffersByTheirPages)
{
    Connect();

    // A buffer that crosses pages: the call's page list names each, and what the host wrote comes back.
    std::string data(10000, '\0');

    for(size_t i = 0; i < data.size(); i++) data[i] = (char)(i * 13 % 251);

    fake.Projects().nodes["big.bin"] = FakeVmmdev::File(data);

    uint32_t root;

    ASSERT_EQ(shfl_map_folder(&client, "Projects", true, &root), VINF_SUCCESS);

    shfl_create_parms parms;

    std::memset(&parms, 0, sizeof(parms));
    parms.flags = SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | SHFL_CF_ACCESS_READ;
    ASSERT_EQ(shfl_create(&client, root, "\\big.bin", &parms), VINF_SUCCESS);
    ASSERT_NE(parms.handle, SHFL_HANDLE_NIL);
    EXPECT_EQ(parms.info.size, 10000);

    std::string got(10000, 'x');
    uint32_t    length = 10000;

    ASSERT_EQ(shfl_read(&client, root, parms.handle, 0, got.data(), &length), VINF_SUCCESS);
    EXPECT_EQ(length, 10000u);
    EXPECT_EQ(got, data);

    // Past the end, nothing.
    length = 100;
    ASSERT_EQ(shfl_read(&client, root, parms.handle, 20000, got.data(), &length), VINF_SUCCESS);
    EXPECT_EQ(length, 0u);

    EXPECT_EQ(shfl_close(&client, root, parms.handle), VINF_SUCCESS);
}

TEST_F(Hgcm, RefusesBuffersLargerThanTheMemory)
{
    Connect();

    std::string big(SIZE, 'a');
    hgcm_parm   p[1] = {
        {HGCM_IN, 0, 0, big.data(), (uint32_t)big.size()}
    };
    uint32_t before = fake.requests;

    EXPECT_EQ(hgcm_call(&link, client.client, SHFL_FN_FLUSH, p, 1), VERR_BUFFER_OVERFLOW);
    EXPECT_EQ(fake.requests, before);
    EXPECT_EQ(hgcm_capacity(&link), SIZE - VMMDEV_REQUEST_AREA);
}

TEST_F(Hgcm, QueriesTheMappings)
{
    Connect();

    uint32_t roots[8], count = 0;

    ASSERT_EQ(shfl_query_mappings(&client, false, roots, 8, &count), VINF_SUCCESS);
    ASSERT_EQ(count, 2u);
    EXPECT_EQ(roots[0], 0u);
    EXPECT_EQ(roots[1], 1u);

    ASSERT_EQ(shfl_query_mappings(&client, true, roots, 8, &count), VINF_SUCCESS);
    EXPECT_EQ(count, 1u);

    char     name[64], mount[16];
    uint64_t flags = 0;

    ASSERT_EQ(shfl_query_map_info(&client, 0, name, sizeof(name), mount, sizeof(mount), &flags), VINF_SUCCESS);
    EXPECT_STREQ(name, "Projects");
    EXPECT_STREQ(mount, "P:");
    EXPECT_EQ(flags, SHFL_MIF_WRITABLE | SHFL_MIF_AUTO_MOUNT);

    ASSERT_EQ(shfl_query_map_name(&client, 1, name, sizeof(name)), VINF_SUCCESS);
    EXPECT_STREQ(name, "ReadOnly");
}

TEST_F(Hgcm, ListsDirectoriesInSeveralCalls)
{
    Connect();

    for(int i = 0; i < 30; i++) fake.Projects().nodes["file" + std::to_string(i)] = FakeVmmdev::File("x");

    fake.list_limit = 7;

    uint32_t root;

    ASSERT_EQ(shfl_map_folder(&client, "Projects", true, &root), VINF_SUCCESS);

    shfl_create_parms parms;

    std::memset(&parms, 0, sizeof(parms));
    parms.flags = SHFL_CF_DIRECTORY | SHFL_CF_ACT_OPEN_IF_EXISTS | SHFL_CF_ACT_FAIL_IF_NEW | SHFL_CF_ACCESS_READ;
    ASSERT_EQ(shfl_create(&client, root, "\\", &parms), VINF_SUCCESS);

    uint32_t total = 0;
    bool     more  = true;
    uint8_t  buffer[4096];

    while(more)
    {
        uint32_t length = sizeof(buffer), count = 0;
        int32_t  rc = shfl_list(&client, root, parms.handle, SHFL_LIST_NONE, buffer, &length, &count, &more);

        if(rc == VERR_NO_MORE_FILES) break;

        ASSERT_EQ(rc, VINF_SUCCESS);
        EXPECT_LE(count, 7u);
        total += count;
    }

    EXPECT_EQ(total, 32u);  // "." and ".." too.
}