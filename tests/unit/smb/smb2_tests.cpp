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
 * @file smb2_tests.cpp
 * @brief Tests of lib/smb's SMB2 client against a scripted server.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "smb/crypto.h"
#include "smb/smb2.h"

namespace
{
uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

uint32_t Get32(const uint8_t *p) { return (uint32_t)(Get16(p) | Get16(p + 2) << 16); }

uint64_t Get64(const uint8_t *p) { return Get32(p) | (uint64_t)Get32(p + 4) << 32; }

void Put16(std::vector<uint8_t> &v, size_t at, uint16_t x)
{
    v[at]     = (uint8_t)x;
    v[at + 1] = (uint8_t)(x >> 8);
}

void Put32(std::vector<uint8_t> &v, size_t at, uint32_t x)
{
    Put16(v, at, (uint16_t)x);
    Put16(v, at + 2, (uint16_t)(x >> 16));
}

void Put64(std::vector<uint8_t> &v, size_t at, uint64_t x)
{
    Put32(v, at, (uint32_t)x);
    Put32(v, at + 4, (uint32_t)(x >> 32));
}

std::vector<uint8_t> Utf16(const std::string &text)
{
    std::vector<uint8_t> out;

    for(char c : text) out.insert(out.end(), {(uint8_t)c, 0});

    return out;
}

/** A request the client sent: its header's fields and its body. */
struct Request
{
    uint16_t             command;
    uint64_t             message_id, session_id;
    uint32_t             tree;
    std::vector<uint8_t> body;
    std::vector<uint8_t> header;  ///< Its 64 bytes, with its flags and signature.
};

/** A server that answers each request with what a test queued, the response's body built for it. */
class Server
{
public:
    using Answer = std::function<std::vector<uint8_t>(const Request &, uint32_t &status, uint32_t &tree)>;

    std::deque<Answer>   answers;
    std::vector<Request> requests;
    std::vector<uint8_t> pending;
    uint64_t             session         = 0x1122334455667788ULL;
    int                  smb1_negotiates = 0;
    const uint8_t       *key_in = nullptr, *key_out = nullptr;  ///< An encrypted session's keys, the client's.
    bool                 gcm = false;                           ///< They are AES-128-GCM's, as 3.1.1 agreed.
    std::vector<std::vector<uint8_t>> wire;  ///< Each SMB2 message, in the clear: requests and answers in turn.
    int                               encrypted_requests = 0;

    static bool Send(void *context, const void *data, size_t length)
    {
        auto          *s = static_cast<Server *>(context);
        const uint8_t *d = static_cast<const uint8_t *>(data);

        EXPECT_EQ(length - 4, (size_t)(d[1] << 16 | d[2] << 8 | d[3]));

        const uint8_t *h = d + 4;

        // An encrypted request: the server opens it with the client's key for what it sends, and answers encrypted.
        std::vector<uint8_t> plain;
        bool                 encrypted = h[0] == 0xFD;

        if(encrypted)
        {
            EXPECT_NE(nullptr, s->key_in);

            size_t inner = Get32(h + 36);

            plain.assign(h + 52, h + 52 + inner);
            EXPECT_TRUE(s->gcm ? smb_aes_gcm_decrypt(s->key_in, h + 20, h + 20, 32, plain.data(), plain.size(), h + 4)
                               : smb_aes_ccm_decrypt(s->key_in, h + 20, h + 20, 32, plain.data(), plain.size(), h + 4));
            s->encrypted_requests++;
            h      = plain.data();
            length = 4 + plain.size();
            d      = plain.data() - 4;  // Only h onwards is read below.
        }

        // SMB1's NEGOTIATE comes first; a server that speaks SMB2 answers it with SMB2's wildcard dialect.
        if(h[0] == 0xFF)
        {
            EXPECT_EQ(0x72, h[4]);

            std::vector<uint8_t> m(4 + 64 + 65);

            m[4] = 0xFE;
            m[5] = 'S';
            m[6] = 'M';
            m[7] = 'B';
            Put16(m, 8, 64);
            Put32(m, 20, 1);
            Put16(m, 68, 65);
            Put16(m, 72, 0x02FF);
            m[3] = (uint8_t)(m.size() - 4);
            s->smb1_negotiates++;
            s->pending.insert(s->pending.end(), m.begin(), m.end());
            return true;
        }

        Request r = {
            Get16(h + 12), Get64(h + 24), Get64(h + 40), Get32(h + 36), {h + 64, d + length}
        };

        r.header.assign(h, h + 64);
        s->requests.push_back(r);
        s->wire.emplace_back(h, d + length);

        if(s->answers.empty())
        {
            ADD_FAILURE() << "no answer for command " << r.command;
            return false;
        }

        uint32_t status = 0, tree = r.tree;
        auto     body = s->answers.front()(r, status, tree);

        s->answers.pop_front();

        std::vector<uint8_t> m(4 + 64);

        m[4] = 0xFE;
        m[5] = 'S';
        m[6] = 'M';
        m[7] = 'B';
        Put16(m, 8, 64);
        Put32(m, 12, status);
        Put16(m, 16, r.command);
        Put16(m, 18, 1);
        Put32(m, 20, 1);  // A response.
        Put64(m, 28, r.message_id);
        Put32(m, 40, tree);
        Put64(m, 44, r.command == 1 ? s->session : r.session_id);
        m.insert(m.end(), body.begin(), body.end());

        s->wire.emplace_back(m.begin() + 4, m.end());

        if(encrypted)
        {
            std::vector<uint8_t> t(4 + 52);

            t[4]  = 0xFD;
            t[5]  = 'S';
            t[6]  = 'M';
            t[7]  = 'B';
            t[24] = 0x42;  // The nonce.
            Put32(t, 4 + 36, (uint32_t)(m.size() - 4));
            Put16(t, 4 + 42, 1);
            Put64(t, 4 + 44, s->session);
            t.insert(t.end(), m.begin() + 4, m.end());
            if(s->gcm)
                smb_aes_gcm_encrypt(s->key_out, t.data() + 24, t.data() + 24, 32, t.data() + 56, m.size() - 4,
                                    t.data() + 8);
            else
                smb_aes_ccm_encrypt(s->key_out, t.data() + 24, t.data() + 24, 32, t.data() + 56, m.size() - 4,
                                    t.data() + 8);
            m = t;
        }

        size_t n = m.size() - 4;

        m[1] = (uint8_t)(n >> 16);
        m[2] = (uint8_t)(n >> 8);
        m[3] = (uint8_t)n;
        s->pending.insert(s->pending.end(), m.begin(), m.end());
        return true;
    }

    static bool Receive(void *context, void *data, size_t length)
    {
        auto *s = static_cast<Server *>(context);

        if(s->pending.size() < length) return false;

        std::memcpy(data, s->pending.data(), length);
        s->pending.erase(s->pending.begin(), s->pending.begin() + (long)length);
        return true;
    }

    static void Random(void *, void *buffer, size_t length) { std::memset(buffer, 0x42, length); }

    static uint64_t Filetime(void *) { return 0x01D0000000000000ULL; }
};

std::vector<uint8_t> NegotiateResponse(uint16_t dialect, uint16_t security_mode)
{
    std::vector<uint8_t> b(64);

    Put16(b, 0, 65);
    Put16(b, 2, security_mode);
    Put16(b, 4, dialect);
    Put32(b, 28, 65536);
    Put32(b, 32, 65536);
    Put32(b, 36, 65536);
    return b;
}

/** 3.1.1's NEGOTIATE answer: its contexts, SHA-512 and @p cipher (0 for none), after the fixed part. */
std::vector<uint8_t> Negotiate311(uint16_t security_mode, uint16_t cipher)
{
    std::vector<uint8_t> b = NegotiateResponse(0x0311, security_mode);

    Put16(b, 6, cipher ? 2 : 1);
    Put32(b, 60, 128);

    std::vector<uint8_t> preauth(8 + 38);

    Put16(preauth, 0, 1);
    Put16(preauth, 2, 38);
    Put16(preauth, 8, 1);
    Put16(preauth, 10, 32);
    Put16(preauth, 12, 1);
    b.insert(b.end(), preauth.begin(), preauth.end());

    if(cipher)
    {
        b.resize(64 + 48);

        std::vector<uint8_t> encryption(8 + 4);

        Put16(encryption, 0, 2);
        Put16(encryption, 2, 4);
        Put16(encryption, 8, 1);
        Put16(encryption, 10, cipher);
        b.insert(b.end(), encryption.begin(), encryption.end());
    }

    return b;
}

/** SESSION_SETUP's first answer: a NegTokenResp with a CHALLENGE_MESSAGE. */
std::vector<uint8_t> ChallengeResponse()
{
    std::vector<uint8_t> challenge(56);

    std::memcpy(challenge.data(), "NTLMSSP", 8);
    challenge[8] = 2;
    Put32(challenge, 20, 0x00880201);  // Unicode, NTLM, extended security, target info.

    for(int i = 0; i < 8; i++) challenge[24 + i] = (uint8_t)(i + 1);

    std::vector<uint8_t> av = {1, 0, 2, 0, 'S', 0, 0, 0, 0, 0};

    Put16(challenge, 40, (uint16_t)av.size());
    Put16(challenge, 42, (uint16_t)av.size());
    Put32(challenge, 44, 56);
    challenge.insert(challenge.end(), av.begin(), av.end());

    std::vector<uint8_t> token = {0xA1, 0x00, 0x30, 0x00, 0xA0, 0x03, 0x0A, 0x01, 0x01, 0xA2, 0x00, 0x04, 0x00};

    token[12] = (uint8_t)challenge.size();
    token[10] = (uint8_t)(challenge.size() + 2);
    token.insert(token.end(), challenge.begin(), challenge.end());
    token[3] = (uint8_t)(token.size() - 4);
    token[1] = (uint8_t)(token.size() - 2);

    std::vector<uint8_t> b(8);

    Put16(b, 0, 9);
    Put16(b, 4, 64 + 8);
    Put16(b, 6, (uint16_t)token.size());
    b.insert(b.end(), token.begin(), token.end());
    return b;
}

class Smb2 : public ::testing::Test
{
protected:
    void SetUp() override { transport = {Server::Send, Server::Receive, Server::Random, Server::Filetime, &server}; }

    /** Queues the answers of a negotiation and a logon, as the guest when @p guest. */
    void ExpectLogon(bool guest = false)
    {
        server.answers.push_back([](const Request &, uint32_t &, uint32_t &) { return NegotiateResponse(0x0210, 1); });
        server.answers.push_back(
            [](const Request &, uint32_t &status, uint32_t &)
            {
                status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
                return ChallengeResponse();
            });
        server.answers.push_back(
            [guest](const Request &, uint32_t &, uint32_t &)
            {
                std::vector<uint8_t> b(8);

                Put16(b, 0, 9);
                Put16(b, 2, guest ? 1 : 0);
                return b;
            });
    }

    smb_status Connect() { return smb_connect(&client, &transport, "user", "DOMAIN", "secret", "DOS64"); }

    Server        server;
    smb_transport transport;
    smb_client    client;
};
}  // namespace

TEST_F(Smb2, NegotiatesAndLogsOn)
{
    ExpectLogon();
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_EQ(0x0210, client.dialect);
    EXPECT_EQ(0x1122334455667788ULL, client.session_id);
    EXPECT_FALSE(client.guest);

    ASSERT_EQ(3u, server.requests.size());

    // NEGOTIATE offers five dialects, with signing enabled but not required, and 3.1.1's two contexts.
    const auto &n = server.requests[0].body;

    EXPECT_EQ(0, server.requests[0].command);
    EXPECT_EQ(36, Get16(&n[0]));
    EXPECT_EQ(5, Get16(&n[2]));
    EXPECT_EQ(1, Get16(&n[4]));
    EXPECT_EQ(0x0202, Get16(&n[36]));
    EXPECT_EQ(0x0302, Get16(&n[42]));
    EXPECT_EQ(0x0311, Get16(&n[44]));
    EXPECT_EQ(2, Get16(&n[32]));

    size_t context = Get32(&n[28]) - 64;

    EXPECT_EQ(0u, (context + 64) % 8);
    EXPECT_EQ(1, Get16(&n[context]));       // Pre-authentication integrity,
    EXPECT_EQ(1, Get16(&n[context + 12]));  // with SHA-512;
    EXPECT_EQ(2, Get16(&n[context + 48]));  // then encryption,
    EXPECT_EQ(2, Get16(&n[context + 58]));  // GCM first.

    // SESSION_SETUP: a NegTokenInit first, then a NegTokenResp with the AUTHENTICATE_MESSAGE, in the session.
    EXPECT_EQ(1, server.requests[1].command);
    EXPECT_EQ(0x60, server.requests[1].body[24]);
    EXPECT_EQ(0u, server.requests[1].session_id);
    EXPECT_EQ(1, server.requests[2].command);
    EXPECT_EQ(0xA1, server.requests[2].body[24]);
    EXPECT_EQ(0x1122334455667788ULL, server.requests[2].session_id);
    EXPECT_LT(server.requests[0].message_id, server.requests[1].message_id);
}

/** Queues a logon to a server of @p dialect that requires signing. */
void ExpectSigningLogon(Server &server, uint16_t dialect, bool guest)
{
    server.answers.push_back([dialect](const Request &, uint32_t &, uint32_t &)
                             { return NegotiateResponse(dialect, 3); });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
            return ChallengeResponse();
        });
    server.answers.push_back(
        [guest](const Request &, uint32_t &, uint32_t &)
        {
            std::vector<uint8_t> b(8);

            Put16(b, 0, 9);
            Put16(b, 2, guest ? 1 : 0);
            return b;
        });
}

TEST_F(Smb2, SignsWhenTheServerRequiresIt)
{
    ExpectSigningLogon(server, 0x0302, false);
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_TRUE(client.signing);

    // The logon itself is not signed; the tree's connection is, with AES-CMAC under the derived key.
    EXPECT_EQ(0u, Get32(server.requests[2].header.data() + 16) & 8);

    uint32_t tree = 0;

    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &tree_id)
        {
            std::vector<uint8_t> b(16);

            Put16(b, 0, 16);
            b[2]    = 1;
            tree_id = 5;
            return b;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(&client, "\\\\server\\share", &tree));

    const Request &r = server.requests.back();

    ASSERT_EQ(8u, Get32(r.header.data() + 16) & 8);

    std::vector<uint8_t> message = r.header;
    uint8_t              key[16], mac[16];

    message.insert(message.end(), r.body.begin(), r.body.end());
    std::fill(message.begin() + 48, message.begin() + 64, 0);
    smb_kdf(client.ntlm_key, "SMB2AESCMAC", 12, "SmbSign", 8, key);
    smb_aes_cmac(key, message.data(), message.size(), mac);
    EXPECT_EQ(0, std::memcmp(mac, r.header.data() + 48, 16));
}

TEST_F(Smb2, LeavesAGuestUnsignedWhereSigningIsRequired)
{
    ExpectSigningLogon(server, 0x0210, true);
    EXPECT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_TRUE(client.guest);
    EXPECT_FALSE(client.signing);
}

TEST_F(Smb2, ReportsLogonFailures)
{
    server.answers.push_back([](const Request &, uint32_t &, uint32_t &) { return NegotiateResponse(0x0302, 1); });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
            return ChallengeResponse();
        });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_LOGON_FAILURE;
            return std::vector<uint8_t>(9);
        });
    EXPECT_EQ(SMB_STATUS_LOGON_FAILURE, Connect());
}

TEST_F(Smb2, ConnectsToAShareAndReadsAFile)
{
    ExpectLogon(true);
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_TRUE(client.guest);

    server.answers.push_back(
        [](const Request &r, uint32_t &, uint32_t &tree)
        {
            EXPECT_EQ(Utf16("\\\\HOST\\share"), std::vector<uint8_t>(r.body.begin() + 8, r.body.end()));
            tree = 7;

            std::vector<uint8_t> b(16);

            Put16(b, 0, 16);
            b[2] = 1;  // A disk.
            return b;
        });

    uint32_t tree;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(&client, "\\\\HOST\\share", &tree));
    EXPECT_EQ(7u, tree);

    server.answers.push_back(
        [](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(7u, r.tree);
            EXPECT_EQ(SMB_ACCESS_READ, Get32(&r.body[24]));
            EXPECT_EQ((uint32_t)SMB_FILE_OPEN, Get32(&r.body[36]));
            EXPECT_EQ(Utf16("DIR\\File name.txt"), std::vector<uint8_t>(r.body.begin() + 56, r.body.end()));

            std::vector<uint8_t> b(88);

            Put16(b, 0, 89);
            Put64(b, 24, 0x01D9000000000000ULL);
            Put64(b, 48, 11);
            Put32(b, 56, SMB_ATTR_ARCHIVE);
            Put64(b, 64, 0xAAAA);
            Put64(b, 72, 0xBBBB);
            return b;
        });

    smb_fid       fid;
    smb_file_info info;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_create(&client, tree, "/DIR/File name.txt", SMB_ACCESS_READ, 0, SMB_FILE_OPEN,
                                             SMB_FILE_NON_DIRECTORY_FILE, &fid, &info));
    EXPECT_EQ(0xAAAAu, fid.persistent);
    EXPECT_EQ(0xBBBBu, fid.volatile_);
    EXPECT_EQ(11u, info.size);
    EXPECT_EQ(SMB_ATTR_ARCHIVE, info.attributes);

    server.answers.push_back(
        [](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(5u, Get32(&r.body[4]));
            EXPECT_EQ(6u, Get64(&r.body[8]));
            EXPECT_EQ(0xAAAAu, Get64(&r.body[16]));

            std::vector<uint8_t> b(16);

            Put16(b, 0, 17);
            b[2] = 64 + 16;
            Put32(b, 4, 5);

            for(char c : std::string("world")) b.push_back((uint8_t)c);

            return b;
        });

    char   text[16] = {0};
    size_t done;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_read(&client, tree, fid, 6, text, 5, &done));
    EXPECT_EQ(5u, done);
    EXPECT_STREQ("world", text);

    // Past the end: nothing, without an error.
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_END_OF_FILE;
            return std::vector<uint8_t>(9);
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_read(&client, tree, fid, 11, text, 5, &done));
    EXPECT_EQ(0u, done);

    server.answers.push_back(
        [](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(6, r.command);
            return std::vector<uint8_t>(60);
        });
    EXPECT_EQ(SMB_STATUS_SUCCESS, smb_close(&client, tree, fid));
}

TEST_F(Smb2, KeepsDiskAndPipeTreesApart)
{
    ExpectLogon();
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());

    // IPC$ is a pipe tree: not a drive's, but RPC's.
    auto pipe_tree = [](const Request &, uint32_t &, uint32_t &tree)
    {
        tree = 3;

        std::vector<uint8_t> b(16);

        Put16(b, 0, 16);
        b[2] = 2;  // Named pipes.
        return b;
    };

    uint32_t tree = 0;

    server.answers.push_back(pipe_tree);
    EXPECT_EQ(SMB_STATUS_BAD_NETWORK_NAME, smb_tree_connect(&client, "\\\\HOST\\IPC$", &tree));

    server.answers.push_back(pipe_tree);
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect_ipc(&client, "\\\\HOST\\IPC$", &tree));
    EXPECT_EQ(3u, tree);
}

TEST_F(Smb2, WritesAndWaitsPastInterimResponses)
{
    ExpectLogon();
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());

    // An interim STATUS_PENDING, async, comes before the real answer.
    server.answers.push_back(
        [this](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(9, r.command);
            EXPECT_EQ(112, Get16(&r.body[2]));
            EXPECT_EQ(4u, Get32(&r.body[4]));
            EXPECT_EQ(std::string("data"), std::string(r.body.begin() + 48, r.body.begin() + 52));

            std::vector<uint8_t> interim(4 + 64 + 9);

            interim[4] = 0xFE;
            interim[5] = 'S';
            interim[6] = 'M';
            interim[7] = 'B';
            Put32(interim, 12, SMB_STATUS_PENDING);
            Put32(interim, 20, 3);  // A response, async.
            Put64(interim, 28, r.message_id);
            interim[3] = (uint8_t)(interim.size() - 4);
            server.pending.insert(server.pending.begin(), interim.begin(), interim.end());

            std::vector<uint8_t> b(16);

            Put16(b, 0, 17);
            Put32(b, 4, 4);
            return b;
        });

    size_t done;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_write(&client, 1, {1, 2}, 0, "data", 4, &done));
    EXPECT_EQ(4u, done);
}

TEST_F(Smb2, ListsADirectoryAcrossResponses)
{
    ExpectLogon();
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());

    auto entry = [](const std::string &name, uint32_t attributes, uint64_t size, bool last)
    {
        auto                 n = Utf16(name);
        std::vector<uint8_t> e(94);

        Put64(e, 40, size);
        Put32(e, 56, attributes);
        Put32(e, 60, (uint32_t)n.size());
        e.insert(e.end(), n.begin(), n.end());

        while(e.size() % 8) e.push_back(0);

        if(!last) Put32(e, 0, (uint32_t)e.size());

        return e;
    };

    auto listing = [](std::vector<uint8_t> entries)
    {
        std::vector<uint8_t> b(8);

        Put16(b, 0, 9);
        Put16(b, 2, 64 + 8);
        Put32(b, 4, (uint32_t)entries.size());
        b.insert(b.end(), entries.begin(), entries.end());
        return b;
    };

    server.answers.push_back(
        [&](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(1, r.body[3]);  // RESTART_SCANS.

            auto a = entry(".", SMB_ATTR_DIRECTORY, 0, false),
                 b = entry("Long file name.txt", SMB_ATTR_ARCHIVE, 1234, true);

            a.insert(a.end(), b.begin(), b.end());
            return listing(a);
        });
    server.answers.push_back(
        [&](const Request &r, uint32_t &, uint32_t &)
        {
            EXPECT_EQ(0, r.body[3]);
            return listing(entry("SUB", SMB_ATTR_DIRECTORY, 0, true));
        });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_NO_MORE_FILES;
            return std::vector<uint8_t>(9);
        });

    std::vector<smb_file_info> found;
    auto                       visit = [](void *context, const smb_file_info *e)
    {
        static_cast<std::vector<smb_file_info> *>(context)->push_back(*e);
        return true;
    };

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_list(&client, 1, {1, 2}, "*", visit, &found));
    ASSERT_EQ(3u, found.size());
    EXPECT_STREQ("Long file name.txt", found[1].name);
    EXPECT_EQ(1234u, found[1].size);
    EXPECT_STREQ("SUB", found[2].name);
    EXPECT_EQ(SMB_ATTR_DIRECTORY, found[2].attributes);
}

TEST(SmbTime, ConvertsFiletimes)
{
    EXPECT_EQ(0, smb_filetime_to_unix(116444736000000000ULL));
    EXPECT_EQ(116444736000000000ULL, smb_unix_to_filetime(0));
    EXPECT_EQ(1700000000, smb_filetime_to_unix(smb_unix_to_filetime(1700000000)));
}

TEST_F(Smb2, EncryptsASessionTheServerWantsEncrypted)
{
    server.answers.push_back([](const Request &, uint32_t &, uint32_t &) { return NegotiateResponse(0x0302, 1); });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
            return ChallengeResponse();
        });
    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &)
        {
            std::vector<uint8_t> b(8);

            Put16(b, 0, 9);
            Put16(b, 2, 4);  // SMB2_SESSION_FLAG_ENCRYPT_DATA.
            return b;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_TRUE(client.encrypting);
    EXPECT_EQ(0x40u, Get32(server.requests[0].body.data() + 8) & 0x40);  // NEGOTIATE offers encryption.

    server.key_in  = client.encryption_key;
    server.key_out = client.decryption_key;

    uint32_t tree = 0;

    server.answers.push_back(
        [](const Request &r, uint32_t &, uint32_t &tree_id)
        {
            std::vector<uint8_t> b(16);

            EXPECT_EQ(3, r.command);
            EXPECT_EQ(0u, Get32(r.header.data() + 16) & 8);  // Encrypted, not signed.
            Put16(b, 0, 16);
            b[2]    = 1;
            tree_id = 9;
            return b;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(&client, "\\\\server\\share", &tree));
    EXPECT_EQ(9u, tree);
    EXPECT_EQ(1, server.encrypted_requests);
}

TEST_F(Smb2, RefusesEncryptionForAGuest)
{
    server.answers.push_back([](const Request &, uint32_t &, uint32_t &) { return NegotiateResponse(0x0302, 1); });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
            return ChallengeResponse();
        });
    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &)
        {
            std::vector<uint8_t> b(8);

            Put16(b, 0, 9);
            Put16(b, 2, 4 | 1);  // A guest, encrypted.
            return b;
        });
    EXPECT_EQ(SMB_STATUS_NOT_SUPPORTED, Connect());
}

TEST_F(Smb2, Negotiates311WithItsPreauthenticationHashAndGcm)
{
    server.answers.push_back([](const Request &, uint32_t &, uint32_t &) { return Negotiate311(1, 2); });
    server.answers.push_back(
        [](const Request &, uint32_t &status, uint32_t &)
        {
            status = SMB_STATUS_MORE_PROCESSING_REQUIRED;
            return ChallengeResponse();
        });
    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &)
        {
            std::vector<uint8_t> b(8);

            Put16(b, 0, 9);
            Put16(b, 2, 4);  // Encrypted.
            return b;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, Connect());
    EXPECT_EQ(0x0311, client.dialect);
    EXPECT_EQ(2, client.cipher);
    EXPECT_TRUE(client.encrypting);

    // The hash: NEGOTIATE's request and answer, then the logon's messages but its last answer.
    ASSERT_EQ(6u, server.wire.size());

    uint8_t hash[64] = {0};

    for(int i = 0; i < 5; i++) smb_preauth_update(hash, server.wire[i].data(), server.wire[i].size());

    EXPECT_EQ(0, std::memcmp(hash, client.session_preauth, 64));

    uint8_t key[16];

    smb_kdf(client.ntlm_key, "SMBC2SCipherKey", 16, (const char *)hash, 64, key);
    EXPECT_EQ(0, std::memcmp(key, client.encryption_key, 16));
    smb_kdf(client.ntlm_key, "SMBSigningKey", 14, (const char *)hash, 64, key);
    EXPECT_EQ(0, std::memcmp(key, client.signing_key, 16));

    // An encrypted TREE_CONNECT, both ways with AES-GCM.
    server.key_in  = client.encryption_key;
    server.key_out = client.decryption_key;
    server.gcm     = true;

    uint32_t tree = 0;

    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &tree_id)
        {
            std::vector<uint8_t> b(16);

            Put16(b, 0, 16);
            b[2]    = 1;
            tree_id = 4;
            return b;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(&client, "\\\\server\\share", &tree));
    EXPECT_EQ(4u, tree);
    EXPECT_EQ(1, server.encrypted_requests);
}

TEST_F(Smb2, Refuses311WithoutSha512)
{
    server.answers.push_back(
        [](const Request &, uint32_t &, uint32_t &)
        {
            std::vector<uint8_t> b = Negotiate311(1, 0);

            Put16(b, 64 + 12, 2);  // A hash other than SHA-512.
            return b;
        });
    EXPECT_NE(SMB_STATUS_SUCCESS, Connect());
}