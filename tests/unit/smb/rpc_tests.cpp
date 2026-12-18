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
 * @file rpc_tests.cpp
 * @brief Tests of lib/smb's DCE/RPC PDUs and SRVSVC's NetrShareEnum stubs.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "smb/rpc.h"

namespace
{
uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

uint32_t Get32(const uint8_t *p) { return (uint32_t)(Get16(p) | Get16(p + 2) << 16); }

/** Builds NDR stubs, little-endian and 4-byte aligned as NDR wants. */
struct Ndr
{
    std::vector<uint8_t> b;

    void Align()
    {
        while(b.size() % 4) b.push_back(0);
    }

    void U32(uint32_t v)
    {
        Align();

        for(int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (8 * i)));
    }

    /** A conformant and varying string, with its terminator. */
    void String(const std::string &text)
    {
        U32((uint32_t)text.size() + 1);
        U32(0);
        U32((uint32_t)text.size() + 1);

        for(char c : text)
        {
            b.push_back((uint8_t)c);
            b.push_back(0);
        }

        b.push_back(0);
        b.push_back(0);
    }
};

struct Share
{
    std::string name;
    uint32_t    type;
    std::string remark;
};

bool Collect(void *context, const char *name, uint32_t type, const char *remark)
{
    static_cast<std::vector<Share> *>(context)->push_back({name, type, remark});
    return true;
}

/** NetrShareEnum's response, level 1, with these shares and that WERROR. */
std::vector<uint8_t> ShareEnumResponse(const std::vector<Share> &shares, uint32_t error = 0)
{
    Ndr n;

    n.U32(1);
    n.U32(1);
    n.U32(0x00020000);
    n.U32((uint32_t)shares.size());
    n.U32(0x00020004);
    n.U32((uint32_t)shares.size());

    for(size_t i = 0; i < shares.size(); i++)
    {
        n.U32(0x00020008 + (uint32_t)i * 8);
        n.U32(shares[i].type);
        n.U32(shares[i].remark.empty() ? 0 : 0x0002000C + (uint32_t)i * 8);
    }

    for(const auto &s : shares)
    {
        n.String(s.name);

        if(!s.remark.empty()) n.String(s.remark);
    }

    n.U32((uint32_t)shares.size());
    n.U32(0);  // No resume handle.
    n.U32(error);
    return n.b;
}
}  // namespace

TEST(Rpc, BindsWithTheNdrSyntax)
{
    uint8_t pdu[100];
    size_t  length = smb_rpc_bind_pdu(pdu, sizeof(pdu), 7, &smb_rpc_srvsvc);

    ASSERT_EQ(72u, length);
    EXPECT_EQ(5, pdu[0]);
    EXPECT_EQ(11, pdu[2]);
    EXPECT_EQ(0x03, pdu[3]);
    EXPECT_EQ(0x10, pdu[4]);
    EXPECT_EQ(72, Get16(pdu + 8));
    EXPECT_EQ(7u, Get32(pdu + 12));
    EXPECT_EQ(SMB_RPC_FRAGMENT, Get16(pdu + 16));
    EXPECT_EQ(1, pdu[24]);

    // SRVSVC's UUID, 4b324fc8-1670-01d3-1278-5a47bf6ee188, its first fields little-endian, and version 3.0.
    const uint8_t srvsvc[16] = {0xC8, 0x4F, 0x32, 0x4B, 0x70, 0x16, 0xD3, 0x01,
                                0x12, 0x78, 0x5A, 0x47, 0xBF, 0x6E, 0xE1, 0x88};

    EXPECT_EQ(0, std::memcmp(pdu + 32, srvsvc, 16));
    EXPECT_EQ(3, Get16(pdu + 48));

    // NDR, 8a885d04-1ceb-11c9-9fe8-08002b104860, version 2.
    const uint8_t ndr[16] = {0x04, 0x5D, 0x88, 0x8A, 0xEB, 0x1C, 0xC9, 0x11,
                             0x9F, 0xE8, 0x08, 0x00, 0x2B, 0x10, 0x48, 0x60};

    EXPECT_EQ(0, std::memcmp(pdu + 52, ndr, 16));
    EXPECT_EQ(2u, Get32(pdu + 68));

    EXPECT_EQ(0u, smb_rpc_bind_pdu(pdu, 71, 7, &smb_rpc_srvsvc));
}

TEST(Rpc, ReadsTheBindAcknowledgement)
{
    // A bind_ack: the secondary address "\PIPE\srvsvc", padded to 4 bytes, then one result.
    std::vector<uint8_t> ack = {5, 0, 12, 3, 0x10, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0xB8, 0x10, 0xB8, 0x10, 0, 0, 0, 0};
    const char           address[] = "\\PIPE\\srvsvc";

    ack.push_back(sizeof(address));
    ack.push_back(0);
    ack.insert(ack.end(), address, address + sizeof(address));

    while(ack.size() % 4) ack.push_back(0);

    ack.insert(ack.end(), {1, 0, 0, 0, 0, 0, 0, 0});
    ack.insert(ack.end(), 20, 0);
    ack[8] = (uint8_t)ack.size();

    EXPECT_TRUE(smb_rpc_bind_accepted(ack.data(), ack.size()));

    // A provider rejection.
    size_t result = ack.size() - 20 - 4;

    ack[result] = 2;
    EXPECT_FALSE(smb_rpc_bind_accepted(ack.data(), ack.size()));

    // A truncated one, and a bind_nak.
    EXPECT_FALSE(smb_rpc_bind_accepted(ack.data(), 20));
    ack[result] = 0;
    ack[2]      = 13;
    EXPECT_FALSE(smb_rpc_bind_accepted(ack.data(), ack.size()));
}

TEST(Rpc, MakesRequests)
{
    uint8_t       pdu[64];
    const uint8_t stub[] = {1, 2, 3, 4, 5};
    size_t        length = smb_rpc_request_pdu(pdu, sizeof(pdu), 9, 15, stub, sizeof(stub));

    ASSERT_EQ(29u, length);
    EXPECT_EQ(0, pdu[2]);
    EXPECT_EQ(29, Get16(pdu + 8));
    EXPECT_EQ(9u, Get32(pdu + 12));
    EXPECT_EQ(5u, Get32(pdu + 16));
    EXPECT_EQ(0, Get16(pdu + 20));
    EXPECT_EQ(15, Get16(pdu + 22));
    EXPECT_EQ(0, std::memcmp(pdu + 24, stub, sizeof(stub)));

    EXPECT_EQ(0u, smb_rpc_request_pdu(pdu, 28, 9, 15, stub, sizeof(stub)));
}

TEST(Srvsvc, AsksForEveryShareAtLevel1)
{
    uint8_t stub[128];
    size_t  length = smb_srvsvc_share_enum_request("SRV", stub, sizeof(stub));

    // A pointer to "\\SRV" with its terminator, 6 units, padded to 4 bytes: 4 + 12 + 12 bytes.
    ASSERT_EQ(28u + 28u, length);
    EXPECT_NE(0u, Get32(stub));
    EXPECT_EQ(6u, Get32(stub + 4));
    EXPECT_EQ(0u, Get32(stub + 8));
    EXPECT_EQ(6u, Get32(stub + 12));
    EXPECT_EQ('\\', stub[16]);
    EXPECT_EQ('S', stub[20]);
    EXPECT_EQ(0, Get16(stub + 26));

    EXPECT_EQ(1u, Get32(stub + 28));
    EXPECT_EQ(1u, Get32(stub + 32));
    EXPECT_NE(0u, Get32(stub + 36));
    EXPECT_EQ(0u, Get32(stub + 40));
    EXPECT_EQ(0u, Get32(stub + 44));
    EXPECT_EQ(0xFFFFFFFFu, Get32(stub + 48));
    EXPECT_EQ(0u, Get32(stub + 52));

    EXPECT_EQ(0u, smb_srvsvc_share_enum_request("SRV", stub, 40));
}

TEST(Srvsvc, ListsTheShares)
{
    auto               response = ShareEnumResponse({
        {"share",                    SMB_SHARE_DISK, "DOS64 tests"},
        { "IPC$", SMB_SHARE_IPC | SMB_SHARE_SPECIAL,            ""}
    });
    std::vector<Share> shares;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_srvsvc_share_enum_response(response.data(), response.size(), Collect, &shares));
    ASSERT_EQ(2u, shares.size());
    EXPECT_EQ("share", shares[0].name);
    EXPECT_EQ(SMB_SHARE_DISK, shares[0].type);
    EXPECT_EQ("DOS64 tests", shares[0].remark);
    EXPECT_EQ("IPC$", shares[1].name);
    EXPECT_EQ(SMB_SHARE_IPC | SMB_SHARE_SPECIAL, shares[1].type);
    EXPECT_EQ("", shares[1].remark);
}

TEST(Srvsvc, RefusesBrokenResponses)
{
    auto               response = ShareEnumResponse({
        {"share", SMB_SHARE_DISK, "DOS64 tests"}
    });
    std::vector<Share> shares;

    for(size_t length = 0; length < response.size(); length += 3)
        EXPECT_EQ(SMB_STATUS_INVALID_NETWORK_RESPONSE,
                  smb_srvsvc_share_enum_response(response.data(), length, Collect, &shares))
            << "at " << length;

    response = ShareEnumResponse({}, 5);
    EXPECT_EQ(SMB_STATUS_ACCESS_DENIED,
              smb_srvsvc_share_enum_response(response.data(), response.size(), Collect, &shares));
}