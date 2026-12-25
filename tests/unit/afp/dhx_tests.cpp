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
 * @file dhx_tests.cpp
 * @brief Tests of DHCAST128's and DHX2's password changes against a server played by the test: Netatalk's UAMs change
 * no password, so the test computes the server's side of the exchange, from the client's random bytes, which it
 * knows, and checks what the client encrypted.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <vector>

#include <mbedtls/bignum.h>
#include <smb/crypto.h>
#include "afpproto.h"
#include "cast128.h"
#include "fake_transport.h"
#include "logon.h"
#include "netatalk_exchanges.h"

namespace
{
using Bytes = std::vector<uint8_t>;

const uint8_t c2s_iv[8] = {'L', 'W', 'a', 'l', 'l', 'a', 'c', 'e'};
const uint8_t s2c_iv[8] = {'C', 'J', 'a', 'l', 'b', 'e', 'r', 't'};

/** The tests' random bytes, as logon_tests.cpp's: byte n is (n + 1) * 37 + 11. */
struct RandomBytes
{
    uint8_t next = 1;

    static void Fill(void *context, void *data, size_t length)
    {
        auto *self = static_cast<RandomBytes *>(context);

        for(size_t i = 0; i < length; i++) static_cast<uint8_t *>(data)[i] = (uint8_t)(self->next++ * 37 + 11);
    }

    Bytes Take(size_t length)
    {
        Bytes out(length);

        Fill(this, out.data(), length);
        return out;
    }
};

/** base ^ exponent mod modulus, of the modulus's length. */
Bytes Power(const Bytes &base, const Bytes &exponent, const Bytes &modulus)
{
    mbedtls_mpi b, e, m, r;
    Bytes       out(modulus.size());

    mbedtls_mpi_init(&b);
    mbedtls_mpi_init(&e);
    mbedtls_mpi_init(&m);
    mbedtls_mpi_init(&r);
    EXPECT_EQ(0, mbedtls_mpi_read_binary(&b, base.data(), base.size()));
    EXPECT_EQ(0, mbedtls_mpi_read_binary(&e, exponent.data(), exponent.size()));
    EXPECT_EQ(0, mbedtls_mpi_read_binary(&m, modulus.data(), modulus.size()));
    EXPECT_EQ(0, mbedtls_mpi_exp_mod(&r, &b, &e, &m, nullptr));
    EXPECT_EQ(0, mbedtls_mpi_write_binary(&r, out.data(), out.size()));
    mbedtls_mpi_free(&b);
    mbedtls_mpi_free(&e);
    mbedtls_mpi_free(&m);
    mbedtls_mpi_free(&r);
    return out;
}

Bytes Cbc(const Bytes &key, const uint8_t (&start)[8], Bytes data, bool encrypt)
{
    cast128_key schedule;
    uint8_t     iv[8];

    std::memcpy(iv, start, 8);
    cast128_set_key(&schedule, key.data(), key.size());

    if(encrypt)
        cast128_cbc_encrypt(&schedule, iv, data.data(), data.data(), data.size());
    else
        cast128_cbc_decrypt(&schedule, iv, data.data(), data.data(), data.size());

    return data;
}

Bytes PlusOne(Bytes number)
{
    for(size_t i = number.size(); i-- > 0;)
        if(++number[i]) break;

    return number;
}

Bytes Cat(std::initializer_list<Bytes> parts)
{
    Bytes out;

    for(const Bytes &part : parts) out.insert(out.end(), part.begin(), part.end());

    return out;
}

Bytes Padded(const char *text, size_t length)
{
    Bytes out(length, 0);

    std::memcpy(out.data(), text, std::strlen(text));
    return out;
}

/** The requests the client sent, each without its DSI header. */
std::vector<Bytes> Requests(const Bytes &sent)
{
    std::vector<Bytes> out;

    for(size_t at = 0; at + DSI_HEADER_SIZE <= sent.size();)
    {
        size_t length =
            (size_t)sent[at + 8] << 24 | (size_t)sent[at + 9] << 16 | (size_t)sent[at + 10] << 8 | sent[at + 11];

        out.emplace_back(sent.begin() + (long)(at + DSI_HEADER_SIZE),
                         sent.begin() + (long)(at + DSI_HEADER_SIZE + length));
        at += DSI_HEADER_SIZE + length;
    }

    return out;
}

Bytes Tail(const Bytes &data, size_t length) { return Bytes(data.end() - (long)length, data.end()); }
}  // namespace

// DHCAST128: Ma checked, then the nonce plus one, the new password and the old one, as the server decrypts them.
TEST(DhxChange, Dhcast128)
{
    const Bytes p = {0xBA, 0x28, 0x73, 0xDF, 0xB0, 0x60, 0x57, 0xD4, 0x3F, 0x20, 0x24, 0x74, 0x4C, 0xEE, 0xE7, 0x5B};
    const Bytes g = {7}, rb(32, 0x5A), nonce = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

    RandomBytes mirror;
    Bytes       ra = mirror.Take(32);
    Bytes       ma = Power(g, ra, p), mb = Power(g, rb, p), key = Power(ma, rb, p);

    FakeTransport fake;

    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0, (uint32_t)AFP_AUTH_CONTINUE,
                     Cat({
                         {0x12, 0x34},
                         mb, Cbc(key, s2c_iv, Cat({nonce, Bytes(16, 0)}
                         ), true)
    }));
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 1, 0, {});

    std::unique_ptr<uint8_t[]> buffer(new uint8_t[4096]);
    dsi_session                dsi;
    RandomBytes                random;
    afp_logon                  logon = {AFP_VERSION_3_3,
                                        AFP_UAM_DHCAST128,
                                        nullptr,
                                        "carol",
                                        reinterpret_cast<const uint8_t *>("old"),
                                        3,
                                        RandomBytes::Fill,
                                        &random};

    dsi_init(&dsi, &fake.transport, buffer.get(), 4096, 0);
    ASSERT_EQ(AFP_NO_ERR, afp_change_password(&dsi, &logon, reinterpret_cast<const uint8_t *>("newer"), 5, nullptr));

    std::vector<Bytes> requests = Requests(fake.sent);

    ASSERT_EQ(2u, requests.size());

    // FPChangePassword, "DHCAST128", the user's name as two zero bytes on AFP 3, the ID 0, then Ma.
    EXPECT_EQ(Cat({
                  {AFP_CHANGE_PASSWORD, 0, 9},
                  Bytes{'D', 'H', 'C', 'A', 'S', 'T', '1', '2', '8'},
                  {0, 0, 0, 0},
                  ma
    }),
              requests[0]);
    EXPECT_EQ(Cat({
                  {AFP_CHANGE_PASSWORD, 0, 9},
                  Bytes{'D', 'H', 'C', 'A', 'S', 'T', '1', '2', '8'},
                  {0, 0, 0x12, 0x34}
    }),
              Bytes(requests[1].begin(), requests[1].end() - 144));
    EXPECT_EQ(Cat({PlusOne(nonce), Padded("newer", 64), Padded("old", 64)}),
              Cbc(key, c2s_iv, Tail(requests[1], 144), false));
}

// DHX2: Ma and the client's nonce, the server's nonce answered, then the new password and the old one.
TEST(DhxChange, Dhx2)
{
    // Netatalk's prime and generator, from the recorded DHX2 logon: its first reply after DSIOpenSession's.
    size_t         at   = DSI_HEADER_SIZE + login_v7_u6_received[11] + DSI_HEADER_SIZE;
    const uint8_t *data = login_v7_u6_received + at;
    size_t         len  = (size_t)data[6] << 8 | data[7];
    const Bytes    g(data + 2, data + 6), p(data + 8, data + 8 + len);

    ASSERT_EQ(128u, len);

    const Bytes rb(len, 0x33), server_nonce(16, 0xC4);
    RandomBytes mirror;
    Bytes       ra = mirror.Take(len), client_nonce = mirror.Take(16);
    Bytes       ma = Power(g, ra, p), mb = Power(g, rb, p);
    uint8_t     digest[16];
    Bytes       shared = Power(ma, rb, p);

    smb_md5(shared.data(), shared.size(), digest);

    Bytes key(digest, digest + 16);

    FakeTransport fake;

    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0, (uint32_t)AFP_AUTH_CONTINUE,
                     Cat({
                         {               0x00,         0x07},
                         g, {(uint8_t)(len >> 8), (uint8_t)len},
                         p, mb
    }));
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 1, (uint32_t)AFP_AUTH_CONTINUE,
                     Cat({
                         {                 0x00,         0x08},
                         Cbc(key, s2c_iv, Cat({PlusOne(client_nonce), server_nonce}
                         ), true)
    }));
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 2, 0, {});

    std::unique_ptr<uint8_t[]> buffer(new uint8_t[4096]);
    dsi_session                dsi;
    RandomBytes                random;
    afp_logon logon = {AFP_VERSION_2_2,   AFP_UAM_DHX2, nullptr, "carol", reinterpret_cast<const uint8_t *>("old"), 3,
                       RandomBytes::Fill, &random};

    dsi_init(&dsi, &fake.transport, buffer.get(), 4096, 0);
    ASSERT_EQ(AFP_NO_ERR, afp_change_password(&dsi, &logon, reinterpret_cast<const uint8_t *>("newer"), 5, nullptr));

    std::vector<Bytes> requests = Requests(fake.sent);

    ASSERT_EQ(3u, requests.size());

    // On AFP 2 the user's name follows the UAM, at an even offset.
    Bytes start = Cat({
        {AFP_CHANGE_PASSWORD, 0, 4, 'D', 'H', 'X', '2', 0, 5},
        Bytes{'c', 'a', 'r', 'o', 'l'}
    });

    EXPECT_EQ(Cat({
                  start, {0, 0}
    }),
              requests[0]);
    EXPECT_EQ(Cat({
                  start, {0x00, 0x07},
                   ma, Cbc(key, c2s_iv, client_nonce, true)
    }),
              requests[1]);
    EXPECT_EQ(Cat({
                  start, {0x00, 0x08}
    }),
              Bytes(requests[2].begin(), requests[2].end() - 528));
    EXPECT_EQ(Cat({PlusOne(server_nonce), Padded("newer", 256), Padded("old", 256)}),
              Cbc(key, c2s_iv, Tail(requests[2], 528), false));
}

// A DHX2 server whose answer does not hold the client's nonce plus one is not trusted with the password.
TEST(DhxChange, Dhx2WrongNonce)
{
    size_t         at   = DSI_HEADER_SIZE + login_v7_u6_received[11] + DSI_HEADER_SIZE;
    const uint8_t *data = login_v7_u6_received + at;
    size_t         len  = (size_t)data[6] << 8 | data[7];
    const Bytes    g(data + 2, data + 6), p(data + 8, data + 8 + len), rb(len, 0x33);
    Bytes          mb = Power(g, rb, p);

    FakeTransport fake;

    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0, (uint32_t)AFP_AUTH_CONTINUE,
                     Cat({
                         {               0x00,         0x07},
                         g, {(uint8_t)(len >> 8), (uint8_t)len},
                         p, mb
    }));
    fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 1, (uint32_t)AFP_AUTH_CONTINUE,
                     Cat({
                         {0x00, 0x08},
                         Bytes(32, 0)
    }));

    std::unique_ptr<uint8_t[]> buffer(new uint8_t[4096]);
    dsi_session                dsi;
    RandomBytes                random;
    afp_logon logon = {AFP_VERSION_3_3,   AFP_UAM_DHX2, nullptr, "carol", reinterpret_cast<const uint8_t *>("old"), 3,
                       RandomBytes::Fill, &random};

    dsi_init(&dsi, &fake.transport, buffer.get(), 4096, 0);
    EXPECT_EQ(AFP_E_SERVER_NOT_AUTHENTIC,
              afp_change_password(&dsi, &logon, reinterpret_cast<const uint8_t *>("newer"), 5, nullptr));
    EXPECT_EQ(2u, Requests(fake.sent).size());
}