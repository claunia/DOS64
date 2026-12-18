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
 * @brief Tests of SERVER.EXE's srvsvc pipe (apps/server/rpc.c) against SMB.SYS's client (drivers/smb/rpc.c).
 */

extern "C"
{
#include "../../../apps/server/rpc.h"
#include "../../../drivers/smb/rpc.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>
#include <vector>

namespace
{
const char *const names[]   = {"DOCS", "GAMES"};
const char *const remarks[] = {"My documents", nullptr};
const rpc_shares  shares    = {"DOS64", "DOS64's server", 2, names, remarks};

struct share
{
    std::string name, remark;
    uint32_t    type;
};

bool collect(void *context, const char *name, uint32_t type, const char *remark)
{
    static_cast<std::vector<share> *>(context)->push_back({name, remark ? remark : "", type});
    return true;
}

/** Binds @p state, the client offering @p fragment bytes. */
void bind(rpc_state *state, uint16_t fragment)
{
    uint8_t pdu[256], answer[512];
    size_t  n = smb_rpc_bind_pdu(pdu, sizeof(pdu), 1, &smb_rpc_srvsvc);

    pdu[18] = (uint8_t)fragment;
    pdu[19] = (uint8_t)(fragment >> 8);

    size_t m = rpc_handle(state, &shares, pdu, n, answer, sizeof(answer));

    ASSERT_GT(m, 0u);
    EXPECT_TRUE(smb_rpc_bind_accepted(answer, m));
}

/** Calls @p opnum with @p stub, gathering the answer's stub from its fragments. */
std::vector<uint8_t> call(rpc_state *state, uint16_t opnum, const uint8_t *stub, size_t length, uint8_t *type = nullptr)
{
    uint8_t pdu[1024], answer[65536];
    size_t  n = smb_rpc_request_pdu(pdu, sizeof(pdu), 2, opnum, stub, length);
    size_t  m = rpc_handle(state, &shares, pdu, n, answer, sizeof(answer));

    std::vector<uint8_t> out;

    for(size_t at = 0; at < m;)
    {
        size_t fragment = answer[at + 8] | answer[at + 9] << 8;

        if(type) *type = answer[at + 2];

        out.insert(out.end(), answer + at + 24, answer + at + fragment);
        at += fragment;
    }

    return out;
}
}  // namespace

TEST(ServerRpc, BindRefusesOtherInterfaces)
{
    rpc_state         state = {};
    smb_rpc_interface other = smb_rpc_srvsvc;
    uint8_t           pdu[256], answer[512];

    other.uuid[0] ^= 1;

    size_t n = smb_rpc_bind_pdu(pdu, sizeof(pdu), 1, &other);
    size_t m = rpc_handle(&state, &shares, pdu, n, answer, sizeof(answer));

    ASSERT_GT(m, 0u);
    EXPECT_FALSE(smb_rpc_bind_accepted(answer, m));
    EXPECT_FALSE(state.bound);
}

TEST(ServerRpc, ShareEnumListsTheSharesAndIpc)
{
    rpc_state state = {};
    uint8_t   stub[256];

    bind(&state, 4280);

    size_t               n      = smb_srvsvc_share_enum_request("DOS64", stub, sizeof(stub));
    std::vector<uint8_t> answer = call(&state, 15, stub, n);
    std::vector<share>   found;

    ASSERT_EQ(smb_srvsvc_share_enum_response(answer.data(), answer.size(), collect, &found), SMB_STATUS_SUCCESS);
    ASSERT_EQ(found.size(), 3u);
    EXPECT_EQ(found[0].name, "DOCS");
    EXPECT_EQ(found[0].remark, "My documents");
    EXPECT_EQ(found[0].type, SMB_SHARE_DISK);
    EXPECT_EQ(found[1].name, "GAMES");
    EXPECT_EQ(found[1].remark, "");
    EXPECT_EQ(found[2].name, "IPC$");
    EXPECT_EQ(found[2].type, SMB_SHARE_IPC | SMB_SHARE_SPECIAL);

    // NetrShareEnumSticky has the same parameters and answer.
    std::vector<uint8_t> sticky = call(&state, 36, stub, n);

    EXPECT_EQ(sticky, answer);
}

TEST(ServerRpc, LongAnswersComeInFragments)
{
    // Many shares with long remarks, and a client that takes 1024-byte fragments.
    static std::vector<std::string>  many_names, many_remarks;
    static std::vector<const char *> name_pointers, remark_pointers;

    for(int i = 0; i < 30; i++)
    {
        many_names.push_back("SHARE" + std::to_string(i));
        many_remarks.push_back(std::string(60, 'a' + i % 26));
    }

    for(int i = 0; i < 30; i++)
    {
        name_pointers.push_back(many_names[i].c_str());
        remark_pointers.push_back(many_remarks[i].c_str());
    }

    rpc_shares big   = {"DOS64", "", 30, name_pointers.data(), remark_pointers.data()};
    rpc_state  state = {};
    uint8_t    pdu[256], answer[65536], stub[256];
    size_t     n = smb_rpc_bind_pdu(pdu, sizeof(pdu), 1, &smb_rpc_srvsvc);

    pdu[18] = 0x00;
    pdu[19] = 0x04;
    ASSERT_GT(rpc_handle(&state, &big, pdu, n, answer, sizeof(answer)), 0u);

    n = smb_rpc_request_pdu(pdu, sizeof(pdu), 2, 15, stub, smb_srvsvc_share_enum_request("DOS64", stub, sizeof(stub)));

    size_t m         = rpc_handle(&state, &big, pdu, n, answer, sizeof(answer));
    int    fragments = 0;

    std::vector<uint8_t> joined;

    for(size_t at = 0; at < m; fragments++)
    {
        size_t fragment = answer[at + 8] | answer[at + 9] << 8;

        EXPECT_LE(fragment, 1024u);
        joined.insert(joined.end(), answer + at + 24, answer + at + fragment);
        at += fragment;
    }

    EXPECT_GT(fragments, 2);

    std::vector<share> found;

    ASSERT_EQ(smb_srvsvc_share_enum_response(joined.data(), joined.size(), collect, &found), SMB_STATUS_SUCCESS);
    ASSERT_EQ(found.size(), 31u);
    EXPECT_EQ(found[29].name, "SHARE29");
    EXPECT_EQ(found[29].remark, many_remarks[29]);
}

TEST(ServerRpc, OtherCallsFault)
{
    rpc_state state = {};
    uint8_t   type  = 0;

    bind(&state, 4280);
    call(&state, 99, nullptr, 0, &type);
    EXPECT_EQ(type, 3);
}

TEST(ServerRpc, ServerAndShareInfo)
{
    rpc_state state = {};

    bind(&state, 4280);

    // NetrServerGetInfo, level 101: a null server name, then the level.
    uint8_t              request[8] = {0, 0, 0, 0, 101, 0, 0, 0};
    std::vector<uint8_t> answer     = call(&state, 21, request, sizeof(request));

    ASSERT_GE(answer.size(), 32u);
    EXPECT_EQ(answer[0], 101);
    EXPECT_EQ(answer[8] | answer[9] << 8, 500);  // PLATFORM_ID_NT.
    EXPECT_EQ(answer[answer.size() - 4], 0);     // WERROR.

    // NetrShareGetInfo of a missing share: NERR_NetNameNotFound, 2310.
    uint8_t get[] = {0,   0, 0,   0, 5,   0, 0,   0, 0, 0, 0, 0, 5, 0, 0, 0,
                     'N', 0, 'O', 0, 'N', 0, 'E', 0, 0, 0, 0, 0, 1, 0, 0, 0};

    answer = call(&state, 16, get, sizeof(get));
    ASSERT_GE(answer.size(), 8u);
    EXPECT_EQ(answer[answer.size() - 4] | answer[answer.size() - 3] << 8, 2310);
}