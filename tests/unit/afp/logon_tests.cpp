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
 * @file logon_tests.cpp
 * @brief Tests of AFP's logons and password changes on exchanges recorded with Netatalk, and of DES on FIPS's
 * vectors, as Randnum Exchange uses it.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>

#include <smb/crypto.h>
#include "afpproto.h"
#include "fake_transport.h"
#include "logon.h"
#include "netatalk_exchanges.h"

namespace
{
/** The recordings' random bytes: byte n of a session is (n + 1) * 37 + 11. */
struct RandomBytes
{
    uint8_t next = 1;

    static void Fill(void *context, void *data, size_t length)
    {
        auto *self = static_cast<RandomBytes *>(context);

        for(size_t i = 0; i < length; i++) static_cast<uint8_t *>(data)[i] = (uint8_t)(self->next++ * 37 + 11);
    }
};

/** A recorded session: the server's bytes given, the client's checked. */
struct Recorded
{
    FakeTransport              fake;
    std::unique_ptr<uint8_t[]> buffer{new uint8_t[70000]};
    dsi_session                dsi;
    RandomBytes                random;
    const uint8_t             *expected;
    size_t                     expected_length;

    template <size_t S, size_t R>
    Recorded(const uint8_t (&sent)[S], const uint8_t (&received)[R]) : expected(sent), expected_length(S)
    {
        fake.Give(received);
        dsi_init(&dsi, &fake.transport, buffer.get(), 70000, 0);
    }

    afp_logon Logon(afp_version version, afp_uam uam, const char *uam_name, const char *user, const char *password)
    {
        return {
            version,           uam,    uam_name, user, reinterpret_cast<const uint8_t *>(password), strlen(password),
            RandomBytes::Fill, &random};
    }

    /** Everything went out as recorded, and every byte the server sent was read. */
    void CheckAsRecorded() const
    {
        ASSERT_EQ(expected_length, fake.sent.size());
        EXPECT_EQ(0, memcmp(expected, fake.sent.data(), expected_length));
        EXPECT_EQ(fake.incoming.size(), fake.read);
    }
};

/** The server's spelling of each UAM, as the recordings sent it. */
const char *ServerName(afp_uam uam)
{
    switch(uam)
    {
        case AFP_UAM_RANDNUM:
            return "Randnum exchange";
        case AFP_UAM_TWO_WAY:
            return "2-Way Randnum exchange";
        default:
            return nullptr;
    }
}

template <size_t S, size_t R>
void CheckLogon(const uint8_t (&sent)[S], const uint8_t (&received)[R], afp_version version, afp_uam uam)
{
    Recorded  session(sent, received);
    afp_logon logon = session.Logon(version, uam, ServerName(uam), "alice", "Secret12");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    EXPECT_EQ(0x107000u, session.dsi.server_quantum);
    EXPECT_EQ(AFP_NO_ERR, afp_login(&session.dsi, &logon)) << afp_uam_string(uam);
    EXPECT_EQ(AFP_NO_ERR, afp_logout(&session.dsi));
    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}

template <size_t S, size_t R>
void CheckChange(const uint8_t (&sent)[S], const uint8_t (&received)[R], afp_version version, afp_uam uam)
{
    Recorded  session(sent, received);
    afp_logon logon = session.Logon(version, uam, ServerName(uam), "bob", "pw");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    ASSERT_EQ(AFP_NO_ERR, afp_login(&session.dsi, &logon));
    EXPECT_EQ(AFP_NO_ERR,
              afp_change_password(&session.dsi, &logon, reinterpret_cast<const uint8_t *>("pw2"), 3, nullptr));
    EXPECT_EQ(AFP_NO_ERR, afp_logout(&session.dsi));
    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}
}  // namespace

// FIPS 46-3's examples: the classic key and block, and the all-zero key.
TEST(Des, Vectors)
{
    const uint8_t key[8]   = {0x13, 0x34, 0x57, 0x79, 0x9B, 0xBC, 0xDF, 0xF1};
    const uint8_t plain[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    const uint8_t want[8]  = {0x85, 0xE8, 0x13, 0x54, 0x0F, 0x0A, 0xB4, 0x05};
    uint8_t       out[8];

    smb_des_encrypt(key, plain, out);
    EXPECT_EQ(0, memcmp(out, want, 8));

    const uint8_t zero[8]      = {0};
    const uint8_t zero_want[8] = {0x8C, 0xA6, 0x4D, 0xE9, 0xC1, 0xB1, 0x23, 0xA7};

    smb_des_encrypt(zero, zero, out);
    EXPECT_EQ(0, memcmp(out, zero_want, 8));
}

TEST(Logon, GuestOnAfp3) { CheckLogon(login_v7_u1_sent, login_v7_u1_received, AFP_VERSION_3_3, AFP_UAM_GUEST); }

TEST(Logon, CleartextOnAfp3) { CheckLogon(login_v7_u2_sent, login_v7_u2_received, AFP_VERSION_3_3, AFP_UAM_CLEARTEXT); }

TEST(Logon, RandnumOnAfp3) { CheckLogon(login_v7_u3_sent, login_v7_u3_received, AFP_VERSION_3_3, AFP_UAM_RANDNUM); }

TEST(Logon, TwoWayRandnumOnAfp3)
{ CheckLogon(login_v7_u4_sent, login_v7_u4_received, AFP_VERSION_3_3, AFP_UAM_TWO_WAY); }

TEST(Logon, Dhcast128OnAfp3) { CheckLogon(login_v7_u5_sent, login_v7_u5_received, AFP_VERSION_3_3, AFP_UAM_DHCAST128); }

TEST(Logon, Dhx2OnAfp3) { CheckLogon(login_v7_u6_sent, login_v7_u6_received, AFP_VERSION_3_3, AFP_UAM_DHX2); }

TEST(Logon, GuestOnAfp2) { CheckLogon(login_v2_u1_sent, login_v2_u1_received, AFP_VERSION_2_2, AFP_UAM_GUEST); }

TEST(Logon, CleartextOnAfp2) { CheckLogon(login_v2_u2_sent, login_v2_u2_received, AFP_VERSION_2_2, AFP_UAM_CLEARTEXT); }

TEST(Logon, RandnumOnAfp2) { CheckLogon(login_v2_u3_sent, login_v2_u3_received, AFP_VERSION_2_2, AFP_UAM_RANDNUM); }

TEST(Logon, TwoWayRandnumOnAfp2)
{ CheckLogon(login_v2_u4_sent, login_v2_u4_received, AFP_VERSION_2_2, AFP_UAM_TWO_WAY); }

TEST(Logon, Dhcast128OnAfp2) { CheckLogon(login_v2_u5_sent, login_v2_u5_received, AFP_VERSION_2_2, AFP_UAM_DHCAST128); }

TEST(Logon, Dhx2OnAfp2) { CheckLogon(login_v2_u6_sent, login_v2_u6_received, AFP_VERSION_2_2, AFP_UAM_DHX2); }

// A wrong password: kFPUserNotAuth after DHX2's last message.
TEST(Logon, WrongPasswordIsRefused)
{
    Recorded  session(bad_sent, bad_received);
    afp_logon logon = session.Logon(AFP_VERSION_3_3, AFP_UAM_DHX2, nullptr, "alice", "Wrong123");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    EXPECT_EQ(AFP_USER_NOT_AUTH, afp_login(&session.dsi, &logon));
    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}

// 2-Way Randnum checks the server's answer: a server that does not know the password is found out.
TEST(Logon, TwoWayRandnumFindsAServerWithoutThePassword)
{
    uint8_t received[sizeof(login_v7_u4_received)];

    std::memcpy(received, login_v7_u4_received, sizeof(received));

    // The second reply (FPLoginCont's) is the third message the server sent: its data, 8 bytes, follow its header.
    size_t at = 0;

    for(int message = 0; message < 3; message++)
    {
        size_t length = (size_t)received[at + 8] << 24 | (size_t)received[at + 9] << 16 |
                        (size_t)received[at + 10] << 8 | received[at + 11];

        if(message == 2)
        {
            ASSERT_EQ(8u, length);
            received[at + DSI_HEADER_SIZE] ^= 1;
        }

        at += DSI_HEADER_SIZE + length;
    }

    Recorded  session(login_v7_u4_sent, received);
    afp_logon logon = session.Logon(AFP_VERSION_3_3, AFP_UAM_TWO_WAY, ServerName(AFP_UAM_TWO_WAY), "alice", "Secret12");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    EXPECT_EQ(AFP_E_SERVER_NOT_AUTHENTIC, afp_login(&session.dsi, &logon));
}

TEST(Logon, PasswordTooLongForTheUam)
{
    Recorded  session(login_v7_u3_sent, login_v7_u3_received);
    afp_logon logon = session.Logon(AFP_VERSION_3_3, AFP_UAM_RANDNUM, nullptr, "alice", "123456789");

    EXPECT_EQ(AFP_E_PASSWORD_TOO_LONG, afp_login(&session.dsi, &logon));
    EXPECT_TRUE(session.fake.sent.empty());
}

TEST(ChangePassword, RandnumOnAfp3)
{ CheckChange(change_v7_u3_sent, change_v7_u3_received, AFP_VERSION_3_3, AFP_UAM_RANDNUM); }

TEST(ChangePassword, AfterTwoWayRandnumOnAfp3)
{ CheckChange(change_v7_u4_sent, change_v7_u4_received, AFP_VERSION_3_3, AFP_UAM_TWO_WAY); }

TEST(ChangePassword, RandnumOnAfp2)
{ CheckChange(change_v2_u3_sent, change_v2_u3_received, AFP_VERSION_2_2, AFP_UAM_RANDNUM); }

TEST(ChangePassword, AfterTwoWayRandnumOnAfp2)
{ CheckChange(change_v2_u4_sent, change_v2_u4_received, AFP_VERSION_2_2, AFP_UAM_TWO_WAY); }