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
 * @file afpcall_tests.cpp
 * @brief Tests of AFP's volume, directory, file and fork calls and of AFP 3's names, on sessions recorded with real
 * servers (afpcall_scenarios.h) and on replies made up to break them.
 */

#include <gtest/gtest.h>

#include <memory>

#include "afpcall.h"
#include "afpcall_exchanges.h"
#include "afpcall_scenarios.h"
#include "afpname.h"
#include "afpproto.h"
#include "fake_transport.h"
#include "logon.h"

namespace
{
/** A scenario's checks, as gtest's. */
struct GtestChecker : Checker
{
    void Check(bool ok, const char *what, const char *detail) override
    { EXPECT_TRUE(ok) << what << " (" << detail << ")"; }
};

/** No random bytes: the recordings log on with Cleartxt Passwrd. */
void NoRandom(void *, void *data, size_t length) { memset(data, 0, length); }

/** A recorded session: the server's bytes given, the client's checked. */
struct Recorded
{
    FakeTransport               fake;
    std::unique_ptr<uint8_t[]>  buffer{new uint8_t[scenario::BUFFER_SIZE]};
    dsi_session                 dsi;
    std::unique_ptr<afp_client> client{new afp_client()};
    const uint8_t              *expected;
    size_t                      expected_length;

    template <size_t S, size_t R>
    Recorded(const uint8_t (&sent)[S], const uint8_t (&received)[R]) : expected(sent), expected_length(S)
    {
        fake.Give(received);
        dsi_init(&dsi, &fake.transport, buffer.get(), scenario::BUFFER_SIZE, 0);
    }

    /** Opens the session and logs on as the recorder did, runs @p run, and logs off. */
    template <typename Run>
    void Session(afp_version version, uint32_t encoding_hint, Run run)
    {
        const char *password = "Alice123";
        afp_logon   logon = {version, AFP_UAM_CLEARTEXT, nullptr, "alice", reinterpret_cast<const uint8_t *>(password),
                             8,       NoRandom,          nullptr};

        ASSERT_EQ(DSI_OK, dsi_open_session(&dsi, 1024));
        ASSERT_EQ(AFP_NO_ERR, afp_login(&dsi, &logon));
        client->dsi           = &dsi;
        client->version       = version;
        client->encoding_hint = encoding_hint;

        GtestChecker checker;

        run(client.get(), checker);
        EXPECT_EQ(AFP_NO_ERR, afp_logout(&dsi));
        EXPECT_EQ(DSI_OK, dsi_close_session(&dsi));
    }

    /** Everything went out as recorded, and every byte the server sent was read. */
    void CheckAsRecorded() const
    {
        ASSERT_EQ(expected_length, fake.sent.size());
        for(size_t i = 0; i < expected_length; i++) ASSERT_EQ(expected[i], fake.sent[i]) << "byte " << i;
        EXPECT_EQ(fake.incoming.size(), fake.read);
    }
};

/** A client on a session that is given @p reply to its one request. */
struct Faked
{
    FakeTransport               fake;
    std::unique_ptr<uint8_t[]>  buffer{new uint8_t[scenario::BUFFER_SIZE]};
    dsi_session                 dsi;
    std::unique_ptr<afp_client> client{new afp_client()};

    explicit Faked(afp_version version, int32_t error = 0, const std::vector<uint8_t> &reply = {})
    {
        fake.GiveMessage(DSI_FLAG_REPLY, DSI_COMMAND, 0, (uint32_t)error, reply);
        dsi_init(&dsi, &fake.transport, buffer.get(), scenario::BUFFER_SIZE, 0);
        dsi.server_quantum = 0x100000;
        client->dsi        = &dsi;
        client->version    = version;
    }

    /** The AFP request the client sent, past DSI's header. */
    std::vector<uint8_t> Request() const { return {fake.sent.begin() + DSI_HEADER_SIZE, fake.sent.end()}; }
};
}  // namespace

// Netatalk on AFP 3.3: volumes, listings, files and forks, by decomposed names.
TEST(AfpCall, NetatalkAfp33)
{
    Recorded session(netatalk_afp33_sent, netatalk_afp33_received);

    session.Session(AFP_VERSION_3_3, 0, scenario::NetatalkAfp3);
    session.CheckAsRecorded();
}

// Netatalk on AFP 3.0: FPEnumerateExt, 16-bit start index and reply size.
TEST(AfpCall, NetatalkAfp30)
{
    Recorded session(netatalk_afp30_sent, netatalk_afp30_received);

    session.Session(AFP_VERSION_3_0, 0, scenario::NetatalkAfp30);
    session.CheckAsRecorded();
}

// A volume's own password: the caller is told to ask for it.
TEST(AfpCall, NetatalkVolumePassword)
{
    Recorded session(netatalk_volpw_sent, netatalk_volpw_received);

    session.Session(AFP_VERSION_3_3, 0, scenario::NetatalkVolumePassword);
    session.CheckAsRecorded();
}

// The pathnames of each version: AFP 3's AFPName with the encoding hint, AFP 2's Long Name.
TEST(AfpCall, Pathnames)
{
    Faked afp3(AFP_VERSION_3_1);

    afp3.client->encoding_hint = 1;
    EXPECT_EQ(AFP_NO_ERR, afp_delete(afp3.client.get(), 5, 99, "ab", 2));
    EXPECT_EQ((std::vector<uint8_t>{AFP_DELETE, 0, 0, 5, 0, 0, 0, 99, 3, 0, 0, 0, 1, 0, 2, 'a', 'b'}), afp3.Request());

    Faked afp2(AFP_VERSION_2_2);

    EXPECT_EQ(AFP_NO_ERR, afp_delete(afp2.client.get(), 5, 99, "ab", 2));
    EXPECT_EQ((std::vector<uint8_t>{AFP_DELETE, 0, 0, 5, 0, 0, 0, 99, 2, 2, 'a', 'b'}), afp2.Request());

    // A Long Name longer than 31 bytes is never sent.
    Faked long_name(AFP_VERSION_2_2);

    EXPECT_EQ(AFP_E_NAME_TOO_LONG, afp_delete(long_name.client.get(), 5, 2, "A name longer than thirty-one by", 32));
    EXPECT_TRUE(long_name.fake.sent.empty());
}

// AFP 2's 32-bit offsets: locks and lengths beyond them are refused before anything is sent.
TEST(AfpCall, Afp2Limits)
{
    Faked lock(AFP_VERSION_2_2);

    EXPECT_EQ(AFP_E_OUT_OF_RANGE, afp_byte_range_lock(lock.client.get(), 1, false, 0x80000000ull, 1));
    EXPECT_EQ(AFP_E_OUT_OF_RANGE, afp_set_fork_length(lock.client.get(), 1, 0x100000000ull));
    EXPECT_TRUE(lock.fake.sent.empty());

    Faked ok(AFP_VERSION_2_2);

    EXPECT_EQ(AFP_NO_ERR, afp_byte_range_lock(ok.client.get(), 7, true, 16, 32));
    EXPECT_EQ((std::vector<uint8_t>{AFP_BYTE_RANGE_LOCK, AFP_LOCK_UNLOCK, 0, 7, 0, 0, 0, 16, 0, 0, 0, 32}),
              ok.Request());
}

// FPOpenVol's password: eight bytes padded with zeros, at an even offset; a refusal of a volume without one is
// the server's.
TEST(AfpCall, OpenVolPassword)
{
    afp_volume_name name   = {AFP_SRVR_VOLUME_HAS_PASSWORD, 3, "Vol"};
    afp_volume      volume = {};
    Faked           refused(AFP_VERSION_2_2, AFP_ACCESS_DENIED);

    EXPECT_EQ(AFP_E_VOLUME_PASSWORD, afp_open_vol(refused.client.get(), &name, AFP_VOL_ID,
                                                  reinterpret_cast<const uint8_t *>("pw"), 2, &volume));
    EXPECT_EQ((std::vector<uint8_t>{AFP_OPEN_VOL, 0, 0, AFP_VOL_ID, 3, 'V', 'o', 'l', 'p', 'w', 0, 0, 0, 0, 0, 0}),
              refused.Request());

    afp_volume_name plain = {0, 3, "Vol"};
    Faked           denied(AFP_VERSION_2_2, AFP_ACCESS_DENIED);

    EXPECT_EQ(AFP_ACCESS_DENIED, afp_open_vol(denied.client.get(), &plain, AFP_VOL_ID, nullptr, 0, &volume));

    Faked too_long(AFP_VERSION_2_2);

    EXPECT_EQ(AFP_E_PASSWORD_TOO_LONG, afp_open_vol(too_long.client.get(), &name, AFP_VOL_ID,
                                                    reinterpret_cast<const uint8_t *>("123456789"), 9, &volume));
}

// Replies that break the protocol are refused, never read past their end.
TEST(AfpCall, BrokenReplies)
{
    afp_entry entry;

    // A UTF-8 name whose length runs past the parameters.
    Faked name(AFP_VERSION_3_3, 0, {0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x40});

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_file_dir_parms(name.client.get(), 1, 2, "", 0, AFP_FD_UTF8_NAME, 0, &entry));

    // A listing whose entry is longer than the reply.
    Faked    listing(AFP_VERSION_3_3, 0, {0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x00, 0x40, 0x00, 0x00});
    uint16_t got = 0;

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_enumerate(
                                   listing.client.get(), 1, 2, 1, 10, AFP_FD_ATTRIBUTES, AFP_FD_ATTRIBUTES,
                                   [](void *, const afp_entry *) { return true; }, nullptr, &got));

    // FPGetSrvrParms with more volumes than it holds.
    Faked           parms(AFP_VERSION_3_3, 0, {0, 0, 0, 1, 2, 0, 3, 'V', 'o', 'l'});
    int32_t         time;
    afp_volume_name volumes[4];
    size_t          count;

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_srvr_parms(parms.client.get(), &time, volumes, 4, &count));
}

// AFP 3's names: decomposed going out, at most 255 characters; composed coming in.
TEST(AfpName, Afp3)
{
    afp_client client = {};
    char       out[AFP_NAME_MAX + 1];
    size_t     length = 0;

    client.version = AFP_VERSION_3_3;
    ASSERT_EQ(AFP_NO_ERR, afp_name_from_utf8(&client, "CAF\xC3\x89.TXT", 9, out, sizeof(out), &length));
    EXPECT_EQ(std::string("CAFE\xCC\x81.TXT"), std::string(out, length));
    ASSERT_EQ(AFP_NO_ERR, afp_name_to_utf8(&client, out, length, out, sizeof(out)));
    EXPECT_STREQ("CAF\xC3\x89.TXT", out);

    std::string longest(255, 'x'), too_long(256, 'x');

    EXPECT_EQ(AFP_NO_ERR, afp_name_from_utf8(&client, longest.data(), longest.size(), out, sizeof(out), &length));
    EXPECT_EQ(AFP_E_NAME_TOO_LONG,
              afp_name_from_utf8(&client, too_long.data(), too_long.size(), out, sizeof(out), &length));
    EXPECT_EQ(AFP_E_BAD_NAME, afp_name_from_utf8(&client, "\xC3", 1, out, sizeof(out), &length));
}