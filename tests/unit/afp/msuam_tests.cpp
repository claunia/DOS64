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
 * @file msuam_tests.cpp
 * @brief Tests of Microsoft's UAMs (Microsoft V1.0, MS2.0, MS3.0) on exchanges with Services for Macintosh: a Mac OS
 * client's, captured, and drivers/afp's own, recorded with Windows 2000 Server and Windows Server 2003.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <vector>

#include "afpproto.h"
#include "fake_transport.h"
#include "logon.h"
#include "sfm_exchanges.h"

namespace
{
/** The tests' random bytes: byte n is (n + 1) * 37 + 11; after @p counted bytes, zeros, where given. */
struct RandomBytes
{
    uint8_t next    = 1;
    size_t  given   = 0;
    size_t  counted = SIZE_MAX;

    static void Fill(void *context, void *data, size_t length)
    {
        auto *self = static_cast<RandomBytes *>(context);

        for(size_t i = 0; i < length; i++, self->given++)
            static_cast<uint8_t *>(data)[i] = self->given < self->counted ? (uint8_t)(self->next++ * 37 + 11) : 0;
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
    Recorded(const uint8_t (&sent)[S], const uint8_t (&received)[R], uint16_t first)
        : expected(sent), expected_length(S)
    {
        fake.Give(received);
        dsi_init(&dsi, &fake.transport, buffer.get(), 70000, first);
    }

    afp_logon Logon(afp_uam uam, const char *workstation, const char *password)
    {
        return {AFP_VERSION_2_2,
                uam,
                nullptr,
                "macuser",
                reinterpret_cast<const uint8_t *>(password),
                strlen(password),
                RandomBytes::Fill,
                &random,
                workstation,
                "macuser",
                password};
    }

    /** Everything went out as recorded, and every byte the server sent was read. */
    void CheckAsRecorded() const
    {
        ASSERT_EQ(expected_length, fake.sent.size());
        for(size_t i = 0; i < expected_length; i++)
            if(expected[i] != fake.sent[i])
            {
                ADD_FAILURE() << "byte " << i << " sent " << (int)fake.sent[i] << " recorded " << (int)expected[i];
                break;
            }
        EXPECT_EQ(fake.incoming.size(), fake.read);
    }
};

const char *const mac         = "PowerPC G4 512.0MB";
const uint32_t    mac_quantum = 4;  ///< The attention quantum Mac OS 9.2.2's DSIOpenSession gave.

/** A logon recorded by drivers/afp, then FPLogout when it succeeds, and DSICloseSession. */
template <size_t S, size_t R>
void CheckLogon(const uint8_t (&sent)[S], const uint8_t (&received)[R], afp_uam uam, const char *password,
                int32_t result)
{
    Recorded  session(sent, received, 0);
    afp_logon logon = session.Logon(uam, "DOS64", password);

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    EXPECT_EQ(result, afp_login(&session.dsi, &logon)) << afp_uam_string(uam);

    if(result == AFP_NO_ERR) EXPECT_EQ(AFP_NO_ERR, afp_logout(&session.dsi));

    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}

/** A password change recorded by drivers/afp: the logon and FPChangePassword, then FPLogout when it succeeds. */
template <size_t S, size_t R>
void CheckChange(const uint8_t (&sent)[S], const uint8_t (&received)[R], afp_uam uam, const char *old_password,
                 const char *new_password, int32_t result)
{
    Recorded  session(sent, received, 0);
    afp_logon logon = session.Logon(uam, "DOS64", old_password);

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, 1024));
    EXPECT_EQ(result, afp_change_password(&session.dsi, &logon, reinterpret_cast<const uint8_t *>(new_password),
                                          strlen(new_password), new_password))
        << afp_uam_string(uam);

    if(result == AFP_NO_ERR) EXPECT_EQ(AFP_NO_ERR, afp_logout(&session.dsi));

    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}
}  // namespace

// Mac OS 9.2.2's sessions with Windows 2000 Server: FPLogin as the Macintosh sent it, the computer's name after the
// user's, and FPLoginCont with LMv2's response alone.
TEST(MicrosoftUam, MacLogon)
{
    Recorded  session(mac_logon_sent, mac_logon_received, 1);
    afp_logon logon = session.Logon(AFP_UAM_MS2, mac, "Mac54321");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, mac_quantum));
    EXPECT_EQ(AFP_NO_ERR, afp_login(&session.dsi, &logon));
    session.CheckAsRecorded();
}

TEST(MicrosoftUam, MacWrongPassword)
{
    Recorded  session(mac_bad_sent, mac_bad_received, 1);
    afp_logon logon = session.Logon(AFP_UAM_MS2, mac, "Wrong999");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, mac_quantum));
    EXPECT_EQ(AFP_USER_NOT_AUTH, afp_login(&session.dsi, &logon));
    session.CheckAsRecorded();
}

// MS2.0's change: logged on, then FPChangePassword byte for byte as the Macintosh sent it, its 504 bytes before the
// new password zeros as the Macintosh's were.
TEST(MicrosoftUam, MacPasswordChange)
{
    Recorded session(mac_change_sent, mac_change_received, 1);

    session.random.counted = 8;  // LMv2's random bytes; the encrypted password's padding zeros.

    afp_logon logon = session.Logon(AFP_UAM_MS2, mac, "Mac12345");

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, mac_quantum));
    EXPECT_EQ(AFP_NO_ERR,
              afp_change_password(&session.dsi, &logon, reinterpret_cast<const uint8_t *>("Mac54321"), 8, "Mac54321"));
    EXPECT_EQ(AFP_NO_ERR, afp_logout(&session.dsi));
    EXPECT_EQ(DSI_OK, dsi_close_session(&session.dsi));
    session.CheckAsRecorded();
}

TEST(MicrosoftUam, Windows2003Logons)
{
    CheckLogon(w2003_ms3_sent, w2003_ms3_received, AFP_UAM_MS3, "Mac12345", AFP_NO_ERR);
    CheckLogon(w2003_ms3_bad_sent, w2003_ms3_bad_received, AFP_UAM_MS3, "Wrong999", AFP_USER_NOT_AUTH);
    CheckLogon(w2003_ms2_sent, w2003_ms2_received, AFP_UAM_MS2, "Mac12345", AFP_NO_ERR);
    CheckLogon(w2003_ms1_sent, w2003_ms1_received, AFP_UAM_MS1, "Mac12345", AFP_NO_ERR);
    CheckLogon(w2003_ms3_new_sent, w2003_ms3_new_received, AFP_UAM_MS3, "Mac67890", AFP_NO_ERR);
}

TEST(MicrosoftUam, Windows2000Logons)
{
    CheckLogon(w2000_ms2_sent, w2000_ms2_received, AFP_UAM_MS2, "Mac12345", AFP_NO_ERR);
    CheckLogon(w2000_ms1_sent, w2000_ms1_received, AFP_UAM_MS1, "Mac12345", AFP_NO_ERR);
}

// MS3.0's change is SAMR's Unicode one, MS2.0's its OEM one; both servers refuse Microsoft V1.0's.
TEST(MicrosoftUam, PasswordChanges)
{
    CheckChange(w2003_ms3_change_sent, w2003_ms3_change_received, AFP_UAM_MS3, "Mac12345", "Mac67890", AFP_NO_ERR);
    CheckChange(w2003_ms2_change_sent, w2003_ms2_change_received, AFP_UAM_MS2, "Mac67890", "Mac12345", AFP_NO_ERR);
    CheckChange(w2003_ms1_change_sent, w2003_ms1_change_received, AFP_UAM_MS1, "Mac12345", "Mac67890", AFP_MISC_ERR);
    CheckChange(w2000_ms2_change_sent, w2000_ms2_change_received, AFP_UAM_MS2, "Mac12345", "Mac67890", AFP_NO_ERR);
    CheckChange(w2000_ms2_back_sent, w2000_ms2_back_received, AFP_UAM_MS2, "Mac67890", "Mac12345", AFP_NO_ERR);
}

// Microsoft V1.0 upper-cases the password, Mac Roman's letters too, and gives each byte from 80h through the server's
// table: "Café" is LM's "CAF" and code page 850's É (90h). The response was computed in Python.
TEST(MicrosoftUam, OemPassword)
{
    static const uint8_t want[24] = {0xB4, 0xFE, 0x47, 0x5C, 0xD0, 0x20, 0x5D, 0x24, 0xF0, 0x91, 0x87, 0x19,
                                     0x0C, 0x9E, 0xD3, 0xF8, 0x8B, 0x31, 0xB4, 0x78, 0xC7, 0x41, 0xE4, 0xD4};
    static const char    cafe[]   = {'C', 'a', 'f', (char)0x8E, 0};

    Recorded session(mac_logon_sent, mac_logon_received, 1);

    session.fake.incoming.resize(session.fake.incoming.size() - (DSI_HEADER_SIZE + 4));  // Its FPLoginCont's reply.
    session.fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 3, 0, {});

    afp_logon logon = session.Logon(AFP_UAM_MS1, nullptr, cafe);

    ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, mac_quantum));
    ASSERT_EQ(AFP_NO_ERR, afp_login(&session.dsi, &logon));
    ASSERT_GE(session.fake.sent.size(), 24u);
    EXPECT_EQ(0, memcmp(want, session.fake.sent.data() + session.fake.sent.size() - 24, 24));

    // Without the computer's name, two zero bytes follow the user's.
    static const uint8_t login[] = {AFP_LOGIN, 6,   'A', 'F', 'P', '2', '.', '2', 14,  'M', 'i', 'c',
                                    'r',       'o', 's', 'o', 'f', 't', ' ', 'V', '1', '.', '0', 7,
                                    'm',       'a', 'c', 'u', 's', 'e', 'r', 0,   0,   0};
    const uint8_t       *sent    = session.fake.sent.data() + 2 * DSI_HEADER_SIZE + 6;

    EXPECT_EQ(0, memcmp(login, sent, sizeof(login)));
}

// A character the server's table lacks (FFh: Windows 2000's has none for Mac Roman's CAh), or a password longer than
// Microsoft V1.0 takes, ends the logon without an answer.
TEST(MicrosoftUam, PasswordsRefused)
{
    static const char nbsp[] = {'a', (char)0xCA, 0};

    {
        Recorded  session(mac_logon_sent, mac_logon_received, 1);
        afp_logon logon = session.Logon(AFP_UAM_MS1, mac, nbsp);

        ASSERT_EQ(DSI_OK, dsi_open_session(&session.dsi, mac_quantum));
        EXPECT_EQ(AFP_E_PASSWORD_CHARACTER, afp_login(&session.dsi, &logon));
    }

    Recorded  session(mac_logon_sent, mac_logon_received, 1);
    afp_logon logon = session.Logon(AFP_UAM_MS1, mac, "Fifteen-letters");

    EXPECT_EQ(AFP_E_PASSWORD_TOO_LONG, afp_login(&session.dsi, &logon));
    EXPECT_TRUE(session.fake.sent.empty());
}