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
 * @file smb1_tests.cpp
 * @brief Tests of lib/smb's SMB1 (NT LM 0.12) client against a scripted server.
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

/** A request the client sent: its command, ids, words and bytes, and where its bytes start in the message. */
struct Request
{
    uint8_t              command;
    uint16_t             tree, uid, mid;
    std::vector<uint8_t> words, bytes;
    size_t               bytes_at;
    std::vector<uint8_t> message;  ///< From the SMB header.
};

/** An answer: status, words and bytes; the bytes may hold offsets from the header, which Answer's maker knows. */
struct Answer
{
    uint32_t             status = 0;
    std::vector<uint8_t> words, bytes;
    uint16_t             tree = 0, uid = 0;
};

constexpr size_t kBytesAt(size_t words) { return 32 + 1 + 2 * words + 2; }

/** A server that answers each request with what a test queued for it. */
class Server
{
public:
    std::deque<std::function<Answer(const Request &)>> answers;
    std::vector<Request>                               requests;
    std::vector<uint8_t>                               pending;

    static bool Send(void *context, const void *data, size_t length)
    {
        auto          *s = static_cast<Server *>(context);
        const uint8_t *d = static_cast<const uint8_t *>(data);
        const uint8_t *h = d + 4;

        EXPECT_EQ(length - 4, (size_t)(d[1] << 16 | d[2] << 8 | d[3]));
        EXPECT_EQ(0xFF, h[0]);

        Request r;

        r.command  = h[4];
        r.tree     = Get16(h + 24);
        r.uid      = Get16(h + 28);
        r.mid      = Get16(h + 30);
        r.words    = {h + 33, h + 33 + 2 * h[32]};
        r.bytes_at = kBytesAt(h[32]);
        r.bytes    = {h + r.bytes_at, d + length};
        r.message  = {h, d + length};
        s->requests.push_back(r);

        if(s->answers.empty())
        {
            ADD_FAILURE() << "no answer for command " << (int)r.command;
            return false;
        }

        Answer a = s->answers.front()(r);

        s->answers.pop_front();

        std::vector<uint8_t> m(4 + 32);

        m[4] = 0xFF;
        m[5] = 'S';
        m[6] = 'M';
        m[7] = 'B';
        m[8] = r.command;
        Put32(m, 9, a.status);
        m[13] = 0x98;  // A response.
        Put16(m, 14, 0xC801);
        Put16(m, 28, a.tree ? a.tree : r.tree);
        Put16(m, 32, a.uid ? a.uid : r.uid);
        Put16(m, 34, r.mid);
        m.push_back((uint8_t)(a.words.size() / 2));
        m.insert(m.end(), a.words.begin(), a.words.end());
        m.push_back((uint8_t)a.bytes.size());
        m.push_back((uint8_t)(a.bytes.size() >> 8));
        m.insert(m.end(), a.bytes.begin(), a.bytes.end());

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

/** NT LM 0.12 chosen: large reads and writes, extended security, pass-through levels; @p security its mode. */
Answer Negotiate(uint8_t security = 0x03)
{
    Answer a;

    a.words.resize(34);
    a.words[2] = security;
    Put16(a.words, 3, 1);
    Put32(a.words, 7, 16644);
    Put32(a.words, 15, 0xA5A5);
    Put32(a.words, 19, 0x8000E0FC);  // Unicode, NT status, large files and I/O, pass-through, extended security.
    Put64(a.words, 23, 0x01DA000000000000ULL);
    a.bytes.resize(16);  // The server's GUID, and no security blob.
    return a;
}

/** SESSION_SETUP's first answer: a NegTokenResp with a CHALLENGE_MESSAGE. */
Answer Challenge()
{
    std::vector<uint8_t> challenge(56);

    std::memcpy(challenge.data(), "NTLMSSP", 8);
    challenge[8] = 2;
    Put32(challenge, 20, 0x00880201);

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

    Answer a;

    a.status = 0xC0000016;  // More processing required.
    a.uid    = 0x0800;
    a.words.resize(8);
    a.words[0] = 0xFF;
    Put16(a.words, 6, (uint16_t)token.size());
    a.bytes = token;
    return a;
}

Answer Accepted()
{
    Answer a;

    a.words.resize(8);
    a.words[0] = 0xFF;
    return a;
}

Answer TreeConnected(const char *service, uint16_t tree)
{
    Answer a;

    a.words.resize(6);
    a.words[0] = 0xFF;
    a.bytes    = {service, service + std::strlen(service) + 1};
    a.tree     = tree;
    return a;
}

Answer Created(uint16_t fid, uint64_t size, bool directory)
{
    Answer a;

    a.words.resize(68);
    a.words[0] = 0xFF;
    Put16(a.words, 5, fid);
    Put32(a.words, 43, directory ? 0x10 : 0x20);
    Put64(a.words, 55, size);
    a.words[67] = directory;
    return a;
}

/** A TRANS2 answer with @p parameters and @p data, in one message. */
Answer Trans2(const std::vector<uint8_t> &parameters, const std::vector<uint8_t> &data)
{
    Answer a;
    size_t at = kBytesAt(10) + 1, data_at = at + parameters.size() + ((4 - parameters.size() % 4) % 4);

    a.words.resize(20);
    Put16(a.words, 0, (uint16_t)parameters.size());
    Put16(a.words, 2, (uint16_t)data.size());
    Put16(a.words, 6, (uint16_t)parameters.size());
    Put16(a.words, 8, (uint16_t)at);
    Put16(a.words, 12, (uint16_t)data.size());
    Put16(a.words, 14, (uint16_t)data_at);
    a.bytes.resize(data_at - kBytesAt(10));
    std::copy(parameters.begin(), parameters.end(), a.bytes.begin() + 1);
    a.bytes.insert(a.bytes.end(), data.begin(), data.end());
    return a;
}

/** A FILE_BOTH_DIRECTORY_INFO entry. */
std::vector<uint8_t> Entry(const std::string &name, uint32_t attributes, uint64_t size, bool last)
{
    std::vector<uint8_t> e(94);
    auto                 n = Utf16(name);

    Put64(e, 40, size);
    Put32(e, 56, attributes);
    Put32(e, 60, (uint32_t)n.size());
    e.insert(e.end(), n.begin(), n.end());

    while(e.size() % 8) e.push_back(0);

    if(!last) Put32(e, 0, (uint32_t)e.size());

    return e;
}

class Smb1 : public ::testing::Test
{
protected:
    Server        server;
    smb_transport transport = {Server::Send, Server::Receive, Server::Random, Server::Filetime, &server};
    smb_client   *client    = new smb_client;

    ~Smb1() override { delete client; }

    void Connect()
    {
        server.answers.push_back([](const Request &) { return Negotiate(); });
        server.answers.push_back([](const Request &) { return Challenge(); });
        server.answers.push_back([](const Request &) { return Accepted(); });
        ASSERT_EQ(SMB_STATUS_SUCCESS, smb_connect(client, &transport, "user", "DOM", "pass", "DOS64"));
    }
};
}  // namespace

TEST_F(Smb1, NegotiatesNtLm012WhenTheServerHasNoSmb2)
{
    server.answers.push_back([](const Request &) { return Negotiate(); });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_negotiate(client, &transport));

    const Request &r = server.requests[0];

    EXPECT_EQ(0x72, r.command);
    EXPECT_EQ(std::string("\2NT LM 0.12\0\2SMB 2.???\0", 23), std::string(r.bytes.begin(), r.bytes.end()));
    EXPECT_TRUE(client->smb1);
    EXPECT_EQ(SMB_DIALECT_NT1, client->dialect);
    EXPECT_EQ(0x01DA000000000000ULL, client->server_time);
    EXPECT_EQ(16644u, client->max_buffer);
}

TEST_F(Smb1, SignsWhenTheServerRequiresIt)
{
    server.answers.push_back([](const Request &) { return Negotiate(0x0F); });
    server.answers.push_back([](const Request &) { return Challenge(); });
    server.answers.push_back([](const Request &) { return Accepted(); });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_connect(client, &transport, "user", "DOM", "pass", "DOS64"));
    EXPECT_TRUE(client->signing);
    EXPECT_EQ(0, Get16(server.requests[2].message.data() + 10) & 4);  // The logon is not signed.

    uint32_t tree;

    server.answers.push_back([](const Request &) { return TreeConnected("A:", 7); });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(client, "\\\\server\\share", &tree));

    // Sequence number 2 after the logon's 0 and 1: MD5 of NTLM's session key and the message.
    std::vector<uint8_t> message = server.requests.back().message;
    uint8_t              digest[16];
    smb_md               md;

    ASSERT_EQ(4, Get16(message.data() + 10) & 4);

    std::vector<uint8_t> signature(message.begin() + 14, message.begin() + 22);

    std::fill(message.begin() + 14, message.begin() + 22, 0);
    message[14] = 2;
    smb_md5_init(&md);
    smb_md_update(&md, client->mac_key, client->mac_length);
    smb_md_update(&md, message.data(), message.size());
    smb_md_final(&md, digest);
    EXPECT_EQ(16u, client->mac_length);
    EXPECT_EQ(0, std::memcmp(digest, signature.data(), 8));
}

TEST_F(Smb1, LogsOnThroughSpnego)
{
    Connect();
    ASSERT_EQ(3u, server.requests.size());

    const Request &second = server.requests[2];

    EXPECT_EQ(0x73, second.command);
    EXPECT_EQ(0x0800, second.uid);
    EXPECT_EQ(0xA5A5u, Get32(second.words.data() + 10));
    EXPECT_EQ(0x80000000u, Get32(second.words.data() + 20) & 0x80000000u);
}

TEST_F(Smb1, ConnectsToADiskAndRefusesAPipeAsOne)
{
    Connect();

    uint32_t tree = 0;

    server.answers.push_back([](const Request &) { return TreeConnected("A:", 7); });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_tree_connect(client, "\\\\server\\share", &tree));
    EXPECT_EQ(7u, tree);

    const Request &r = server.requests.back();

    EXPECT_EQ(0x75, r.command);
    EXPECT_EQ(0, (r.bytes_at + 1) % 2);  // The path is Unicode from an even place.

    auto path = Utf16("\\\\server\\share");

    EXPECT_EQ(0, std::memcmp(r.bytes.data() + 1, path.data(), path.size()));

    server.answers.push_back([](const Request &) { return TreeConnected("IPC", 8); });
    server.answers.push_back([](const Request &) { return Answer(); });
    EXPECT_EQ(SMB_STATUS_BAD_NETWORK_NAME, smb_tree_connect(client, "\\\\server\\IPC$", &tree));
    EXPECT_EQ(0x71, server.requests.back().command);
}

TEST_F(Smb1, OpensReadsAndWrites)
{
    Connect();

    smb_fid       fid;
    smb_file_info info;

    server.answers.push_back([](const Request &) { return Created(0x4001, 5, false); });
    ASSERT_EQ(SMB_STATUS_SUCCESS,
              smb_create(client, 7, "dir\\file.txt", SMB_ACCESS_READ, 0, SMB_FILE_OPEN, 0, &fid, &info));
    EXPECT_EQ(0x4001u, fid.volatile_);
    EXPECT_EQ(5u, info.size);

    const Request &create = server.requests.back();
    auto           name   = Utf16("\\dir\\file.txt");

    EXPECT_EQ(0xA2, create.command);
    EXPECT_EQ(7, create.tree);
    EXPECT_EQ(name.size(), Get16(create.words.data() + 5));
    EXPECT_EQ(0, std::memcmp(create.bytes.data() + 1, name.data(), name.size()));

    server.answers.push_back(
        [](const Request &r)
        {
            Answer a;

            EXPECT_EQ(0x4001, Get16(r.words.data() + 4));
            EXPECT_EQ(100u, Get32(r.words.data() + 6));
            a.words.resize(24);
            Put16(a.words, 10, 5);
            Put16(a.words, 12, (uint16_t)kBytesAt(12));
            a.bytes = {'h', 'e', 'l', 'l', 'o'};
            return a;
        });

    char   data[16];
    size_t done = 0;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_read(client, 7, fid, 100, data, sizeof(data), &done));
    EXPECT_EQ(5u, done);
    EXPECT_EQ(0, std::memcmp(data, "hello", 5));

    server.answers.push_back(
        [](const Request &r)
        {
            Answer a;
            size_t at = Get16(r.words.data() + 22);

            EXPECT_EQ(4u, Get16(r.words.data() + 20));
            EXPECT_EQ(0u, at % 2);
            EXPECT_EQ(0, std::memcmp(r.message.data() + at, "data", 4));
            a.words.resize(12);
            Put16(a.words, 4, 4);
            return a;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_write(client, 7, fid, 0, "data", 4, &done));
    EXPECT_EQ(4u, done);

    server.answers.push_back([](const Request &) { return Answer(); });
    EXPECT_EQ(SMB_STATUS_SUCCESS, smb_close(client, 7, fid));
    EXPECT_EQ(0x04, server.requests.back().command);
}

TEST_F(Smb1, ListsADirectoryByItsPath)
{
    Connect();

    smb_fid fid;

    server.answers.push_back([](const Request &) { return Created(0x4002, 0, true); });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_create(client, 7, "Sub Dir", SMB_ACCESS_READ, 0, SMB_FILE_OPEN,
                                             SMB_FILE_DIRECTORY_FILE, &fid, nullptr));

    server.answers.push_back(
        [](const Request &r)
        {
            std::vector<uint8_t> parameters(10), data;
            auto                 a = Entry("a.txt", 0x20, 3, false), b = Entry("Long name.doc", 0x20, 9, true);

            EXPECT_EQ(1u, Get16(r.words.data() + 28));  // FIND_FIRST2.

            auto pattern = Utf16("\\Sub Dir\\*");

            EXPECT_EQ(0,
                      std::memcmp(r.message.data() + Get16(r.words.data() + 20) + 12, pattern.data(), pattern.size()));
            Put16(parameters, 0, 0x99);
            Put16(parameters, 2, 2);
            Put16(parameters, 4, 1);  // The end of the search.
            data.insert(data.end(), a.begin(), a.end());
            data.insert(data.end(), b.begin(), b.end());
            return Trans2(parameters, data);
        });

    std::vector<std::string> names;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_list(
                                      client, 7, fid, "*",
                                      [](void *context, const smb_file_info *e)
                                      {
                                          static_cast<std::vector<std::string> *>(context)->push_back(e->name);
                                          return true;
                                      },
                                      &names));
    EXPECT_EQ((std::vector<std::string>{"a.txt", "Long name.doc"}), names);
}

TEST_F(Smb1, AsksTheShareForItsSpace)
{
    Connect();

    server.answers.push_back(
        [](const Request &r)
        {
            std::vector<uint8_t> data(24);

            EXPECT_EQ(3u, Get16(r.words.data() + 28));  // QUERY_FS_INFORMATION.
            Put64(data, 0, 1000);
            Put64(data, 8, 400);
            Put32(data, 16, 8);
            Put32(data, 20, 512);
            return Trans2({}, data);
        });
    server.answers.push_back(
        [](const Request &)
        {
            std::vector<uint8_t> data(18);
            auto                 label = Utf16("DATA");

            Put32(data, 8, 0x1234);
            Put32(data, 12, (uint32_t)label.size());
            data.insert(data.end(), label.begin(), label.end());
            return Trans2({}, data);
        });

    smb_fs_info info;

    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_fs_query(client, 7, smb_fid{}, &info));
    EXPECT_EQ(1000u, info.total_units);
    EXPECT_EQ(400u, info.free_units);
    EXPECT_EQ(8u, info.sectors_per_unit);
    EXPECT_EQ(512u, info.bytes_per_sector);
    EXPECT_EQ(0x1234u, info.serial);
    EXPECT_STREQ("DATA", info.label);
}

TEST_F(Smb1, RenamesWithinADirectoryByTheNewNameAlone)
{
    Connect();

    smb_fid fid;

    server.answers.push_back([](const Request &) { return Created(0x4003, 1, false); });
    ASSERT_EQ(SMB_STATUS_SUCCESS,
              smb_create(client, 7, "New dir\\back.com", SMB_ACCESS_DELETE, 0, SMB_FILE_OPEN, 0, &fid, nullptr));
    server.answers.push_back(
        [](const Request &r)
        {
            const uint8_t *parameters = r.message.data() + Get16(r.words.data() + 20);
            const uint8_t *data       = r.message.data() + Get16(r.words.data() + 24);
            auto           name       = Utf16("moved.com");

            EXPECT_EQ(8u, Get16(r.words.data() + 28));  // SET_FILE_INFORMATION.
            EXPECT_EQ(1010u, Get16(parameters + 2));
            EXPECT_EQ(name.size(), Get32(data + 8));
            EXPECT_EQ(0, std::memcmp(data + 12, name.data(), name.size()));
            return Trans2({0, 0}, {});
        });
    EXPECT_EQ(SMB_STATUS_SUCCESS, smb_rename(client, 7, fid, "New dir\\moved.com", false));
}

TEST_F(Smb1, RenamesIntoAnotherDirectoryByNames)
{
    Connect();

    smb_fid fid;

    server.answers.push_back([](const Request &) { return Created(0x4004, 1, false); });
    ASSERT_EQ(SMB_STATUS_SUCCESS,
              smb_create(client, 7, "a.txt", SMB_ACCESS_DELETE, 0, SMB_FILE_OPEN, 0, &fid, nullptr));
    server.answers.push_back(
        [](const Request &r)
        {
            auto from = Utf16("\\a.txt"), to = Utf16("\\Sub\\b.txt");

            EXPECT_EQ(0x07, r.command);
            EXPECT_EQ(0x04, r.bytes[0]);
            EXPECT_EQ(0, std::memcmp(r.bytes.data() + 1, from.data(), from.size()));
            EXPECT_EQ(0x04, r.bytes[1 + from.size() + 2]);
            EXPECT_EQ(0, std::memcmp(r.bytes.data() + 1 + from.size() + 4, to.data(), to.size()));
            return Answer();
        });
    EXPECT_EQ(SMB_STATUS_SUCCESS, smb_rename(client, 7, fid, "Sub\\b.txt", false));
}

TEST_F(Smb1, LogsOnWithTheChallengeWithoutExtendedSecurity)
{
    server.answers.push_back(
        [](const Request &)
        {
            Answer a = Negotiate();

            Put32(a.words, 19, 0x0000E0FC);  // No extended security.
            a.words[33] = 8;
            a.bytes     = {1, 2, 3, 4, 5, 6, 7, 8};
            auto domain = Utf16("WORKGROUP");

            a.bytes.insert(a.bytes.end(), domain.begin(), domain.end());
            a.bytes.insert(a.bytes.end(), {0, 0});
            return a;
        });
    server.answers.push_back(
        [](const Request &r)
        {
            Answer a;

            EXPECT_EQ(0x73, r.command);
            EXPECT_EQ(26u, r.words.size());  // 13 words.
            EXPECT_EQ(0, Get16(r.message.data() + 10) & 0x0800);
            EXPECT_EQ(24u, Get16(r.words.data() + 14));
            EXPECT_EQ(48u, Get16(r.words.data() + 16));
            EXPECT_EQ(0x01, r.bytes[24 + 16]);  // The NTLMv2 blob's version, after the LMv2 response and the proof.

            auto   user = Utf16("user");
            size_t at   = 24 + 48 + ((r.bytes_at + 72) & 1);

            EXPECT_EQ(0, std::memcmp(r.bytes.data() + at, user.data(), user.size()));
            a.words.resize(6);
            a.words[0] = 0xFF;
            a.uid      = 0x0900;
            return a;
        });
    ASSERT_EQ(SMB_STATUS_SUCCESS, smb_connect(client, &transport, "user", "DOM", "pass", "DOS64"));
    EXPECT_FALSE(client->extended);
    EXPECT_EQ(0x0900, client->uid);
}