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
 * @brief Tests of AFP's volume, directory, file and fork calls and of the names of AFP 3 and AFP 2, on sessions
 * recorded with real servers (afpcall_scenarios.h) and on replies made up to break them.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>

#include "afp2_exchanges.h"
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

/** Who a recorded session logged on as, and its code page. */
struct Who
{
    afp_version version;
    afp_uam     uam;
    const char *uam_name;  ///< As the server spelled it.
    const char *user, *password;
    uint16_t    codepage;  ///< 0: none set, the names' hint 0.
};

const Who NETATALK_3_3  = {AFP_VERSION_3_3, AFP_UAM_CLEARTEXT, nullptr, "alice", "Alice123", 0};
const Who NETATALK_3_0  = {AFP_VERSION_3_0, AFP_UAM_CLEARTEXT, nullptr, "alice", "Alice123", 0};
const Who NETATALK_2_2  = {AFP_VERSION_2_2, AFP_UAM_CLEARTEXT, nullptr, "alice", "Alice123", 850};
const Who SFM           = {AFP_VERSION_2_2, AFP_UAM_RANDNUM, "Randnum Exchange", "macuser", "Mac12345", 850};
const Who MAC_OWNER_850 = {AFP_VERSION_2_2, AFP_UAM_TWO_WAY, "2-Way Randnum exchange", "macuser", "Mac12345", 850};
const Who MAC_GUEST_850 = {AFP_VERSION_2_2, AFP_UAM_GUEST, "No User Authent", "", "", 850};
const Who MAC_OWNER_932 = {AFP_VERSION_2_2, AFP_UAM_TWO_WAY, "2-Way Randnum exchange", "macuser", "Mac12345", 932};
const Who MAC_GUEST_932 = {AFP_VERSION_2_2, AFP_UAM_GUEST, "No User Authent", "", "", 932};

/** The pairs of a double-byte code page, from the DBCS.SYS the build makes. */
const nls_dbcs *Pairs(uint16_t codepage)
{
    static std::vector<uint8_t> file;
    static nls_dbcs             found;

    if(file.empty())
    {
        std::ifstream in(DOS64_DBCS_SYS, std::ios::binary);

        file.assign(std::istreambuf_iterator<char>(in), {});
    }
    return nls_dbcs_find(file.data(), file.size(), codepage, &found) ? &found : nullptr;
}

/** A recorded session: the server's bytes given, the client's checked. */
struct Recorded
{
    FakeTransport               fake;
    std::unique_ptr<uint8_t[]>  buffer{new uint8_t[scenario::BUFFER_SIZE]};
    dsi_session                 dsi;
    std::unique_ptr<afp_client> client{new afp_client()};
    RandomBytes                 random;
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
    void Session(const Who &who, Run run)
    {
        afp_logon logon = {who.version,
                           who.uam,
                           who.uam_name,
                           who.user,
                           reinterpret_cast<const uint8_t *>(who.password),
                           strlen(who.password),
                           RandomBytes::Fill,
                           &random};

        ASSERT_EQ(DSI_OK, dsi_open_session(&dsi, 1024));
        ASSERT_EQ(AFP_NO_ERR, afp_login(&dsi, &logon));
        client->dsi     = &dsi;
        client->version = who.version;
        if(who.codepage) afp_client_set_codepage(client.get(), who.codepage, Pairs(who.codepage));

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

    session.Session(NETATALK_3_3, scenario::NetatalkAfp3);
    session.CheckAsRecorded();
}

// Netatalk on AFP 3.0: FPEnumerateExt, 16-bit start index and reply size.
TEST(AfpCall, NetatalkAfp30)
{
    Recorded session(netatalk_afp30_sent, netatalk_afp30_received);

    session.Session(NETATALK_3_0, scenario::NetatalkAfp30);
    session.CheckAsRecorded();
}

// A volume's own password: the caller is told to ask for it.
TEST(AfpCall, NetatalkVolumePassword)
{
    Recorded session(netatalk_volpw_sent, netatalk_volpw_received);

    session.Session(NETATALK_3_3, scenario::NetatalkVolumePassword);
    session.CheckAsRecorded();
}

/** Runs the AFP 2 scenario on @p server, as recorded. */
template <size_t S, size_t R>
void CheckAfp2(const uint8_t (&sent)[S], const uint8_t (&received)[R], const Who &who,
               const scenario::Afp2Server &server)
{
    Recorded session(sent, received);

    session.Session(who, [&](afp_client *client, Checker &checker) { scenario::Afp2(client, checker, server); });
    session.CheckAsRecorded();
}

// Netatalk on AFP 2.2: Long Names in Mac Roman, FPEnumerate, FPRead and FPWrite.
TEST(Afp2, Netatalk) { CheckAfp2(netatalk_afp22_sent, netatalk_afp22_received, NETATALK_2_2, scenario::NETATALK_22); }

// Services for Macintosh of Windows 2000 Server and Windows Server 2003, with Randnum Exchange.
TEST(Afp2, ServicesForMacintosh2000) { CheckAfp2(sfm_2000_sent, sfm_2000_received, SFM, scenario::SFM_2000); }

TEST(Afp2, ServicesForMacintosh2003) { CheckAfp2(sfm_2003_sent, sfm_2003_received, SFM, scenario::SFM_2003); }

// Mac OS 9.1's File Sharing in Spanish and Italian: Mac Roman's accented names with code page 850.
TEST(Afp2, MacOs9SpanishOwner)
{ CheckAfp2(mac_es_owner_sent, mac_es_owner_received, MAC_OWNER_850, scenario::MAC_ES_OWNER); }

TEST(Afp2, MacOs9SpanishGuest)
{ CheckAfp2(mac_es_guest_sent, mac_es_guest_received, MAC_GUEST_850, scenario::MAC_ES_GUEST); }

TEST(Afp2, MacOs9ItalianOwner)
{ CheckAfp2(mac_it_owner_sent, mac_it_owner_received, MAC_OWNER_850, scenario::MAC_IT_OWNER); }

TEST(Afp2, MacOs9ItalianGuest)
{ CheckAfp2(mac_it_guest_sent, mac_it_guest_received, MAC_GUEST_850, scenario::MAC_IT_GUEST); }

// Mac OS 9.1's File Sharing in Japanese: Mac Japanese names, volumes and files, with code page 932.
TEST(Afp2, MacOs9JapaneseOwner)
{ CheckAfp2(mac_ja_owner_sent, mac_ja_owner_received, MAC_OWNER_932, scenario::MAC_JA_OWNER); }

TEST(Afp2, MacOs9JapaneseGuest)
{ CheckAfp2(mac_ja_guest_sent, mac_ja_guest_received, MAC_GUEST_932, scenario::MAC_JA_GUEST); }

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

// FPGetUserInfo of the user logged on: its ID.
TEST(AfpCall, GetUserInfo)
{
    Faked    info(AFP_VERSION_3_3, 0, {0x00, 0x01, 0x00, 0x00, 0x03, 0xE8});
    uint32_t user = 0;

    EXPECT_EQ(AFP_NO_ERR, afp_get_user_info(info.client.get(), &user));
    EXPECT_EQ(1000u, user);
    EXPECT_EQ((std::vector<uint8_t>{AFP_GET_USER_INFO, 0x01, 0, 0, 0, 0, 0x00, 0x01}), info.Request());

    // An expired password is the server's answer, as it is.
    Faked expired(AFP_VERSION_3_3, AFP_PWD_EXPIRED_ERR);

    EXPECT_EQ(AFP_PWD_EXPIRED_ERR, afp_get_user_info(expired.client.get(), &user));

    // A reply without the ID asked for.
    Faked broken(AFP_VERSION_3_3, 0, {0x00, 0x00});

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_user_info(broken.client.get(), &user));
}

// FPGetSessionToken with the time and the client's ID, and FPDisconnectOldSession with the token it gave.
TEST(AfpCall, SessionTokens)
{
    Faked         get(AFP_VERSION_3_3, 0, {0, 0, 0, 4, 0xDE, 0xAD, 0xBE, 0xEF});
    const uint8_t id[] = {'D', '6', '4', 1};
    uint8_t       token[AFP_TOKEN_MAX];
    size_t        length = 0;

    EXPECT_EQ(AFP_NO_ERR, afp_get_session_token(get.client.get(), id, sizeof(id), 0x01020304, token, &length));
    EXPECT_EQ(4u, length);
    EXPECT_EQ(0, std::memcmp(token, "\xDE\xAD\xBE\xEF", 4));
    EXPECT_EQ((std::vector<uint8_t>{AFP_GET_SESSION_TOKEN, 0, 0, 3, 0, 0, 0, 4, 1, 2, 3, 4, 'D', '6', '4', 1}),
              get.Request());

    Faked disconnect(AFP_VERSION_3_3);

    EXPECT_EQ(AFP_NO_ERR, afp_disconnect_old_session(disconnect.client.get(), token, length));
    EXPECT_EQ((std::vector<uint8_t>{AFP_DISCONNECT_OLD_SESSION, 0, 0, 0, 0, 0, 0, 4, 0xDE, 0xAD, 0xBE, 0xEF}),
              disconnect.Request());

    // A token longer than the reply, or than a token may be.
    Faked broken(AFP_VERSION_3_3, 0, {0, 0, 0, 9, 1, 2});

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_session_token(broken.client.get(), id, sizeof(id), 0, token, &length));

    Faked huge(AFP_VERSION_3_3, 0, {0, 0, 1, 0});

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_session_token(huge.client.get(), id, sizeof(id), 0, token, &length));
}

// FPGetSrvrMsg: UTF-8 with a 16-bit length on AFP 3, a Pascal string on AFP 2.
TEST(AfpCall, ServerMessages)
{
    char  message[AFP_MESSAGE_MAX + 1];
    Faked utf8(AFP_VERSION_3_3, 0, {0, 1, 0, 3, 0, 5, 'H', 'e', 'l', 'l', 'o'});

    EXPECT_EQ(AFP_NO_ERR, afp_get_srvr_msg(utf8.client.get(), true, message, sizeof(message)));
    EXPECT_STREQ("Hello", message);
    EXPECT_EQ((std::vector<uint8_t>{AFP_GET_SRVR_MSG, 0, 0, 1, 0, 3}), utf8.Request());

    Faked pascal(AFP_VERSION_2_2, 0, {0, 0, 0, 1, 3, 'B', 'y', 'e'});

    EXPECT_EQ(AFP_NO_ERR, afp_get_srvr_msg(pascal.client.get(), false, message, sizeof(message)));
    EXPECT_STREQ("Bye", message);
    EXPECT_EQ((std::vector<uint8_t>{AFP_GET_SRVR_MSG, 0, 0, 0, 0, 1}), pascal.Request());

    // A message cut to what the caller holds; one longer than the reply refused.
    char  small[3];
    Faked cut(AFP_VERSION_2_2, 0, {0, 1, 0, 1, 3, 'B', 'y', 'e'});

    EXPECT_EQ(AFP_NO_ERR, afp_get_srvr_msg(cut.client.get(), true, small, sizeof(small)));
    EXPECT_STREQ("By", small);

    Faked broken(AFP_VERSION_2_2, 0, {0, 1, 0, 1, 9, 'B'});

    EXPECT_EQ(AFP_E_BAD_REPLY, afp_get_srvr_msg(broken.client.get(), true, message, sizeof(message)));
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

// AFP 2's names: the Macintosh encoding nearest the code page, at most 31 bytes; a character it lacks refused.
TEST(AfpName, Afp2)
{
    afp_client client = {};
    char       out[AFP_NAME_MAX + 1];
    size_t     length = 0;

    client.version = AFP_VERSION_2_2;
    afp_client_set_codepage(&client, 866, nullptr);
    EXPECT_EQ(7u, client.encoding_hint);
    ASSERT_EQ(AFP_NO_ERR, afp_name_from_utf8(&client, "\xD0\xA0\xD1\x83\xD1\x81", 6, out, sizeof(out), &length));
    EXPECT_EQ(std::string("\x90\xF3\xF1"), std::string(out, length));
    ASSERT_EQ(AFP_NO_ERR, afp_name_to_utf8(&client, "\x90\xF3\xF1", 3, out, sizeof(out)));
    EXPECT_STREQ("\xD0\xA0\xD1\x83\xD1\x81", out);
    EXPECT_EQ(AFP_E_BAD_NAME, afp_name_from_utf8(&client, "\xC3\xA9\xE6\x97\xA5", 5, out, sizeof(out), &length));

    // 31 bytes of two-byte characters and ASCII.
    afp_client_set_codepage(&client, 932, Pairs(932));
    std::string fifteen;

    for(int i = 0; i < 15; i++) fifteen += "\xE6\x97\xA5";
    EXPECT_EQ(AFP_NO_ERR,
              afp_name_from_utf8(&client, (fifteen + "x").data(), fifteen.size() + 1, out, sizeof(out), &length));
    EXPECT_EQ(31u, length);
    EXPECT_EQ(AFP_E_NAME_TOO_LONG,
              afp_name_from_utf8(&client, (fifteen + "xy").data(), fifteen.size() + 2, out, sizeof(out), &length));

    // A byte Mac Roman leaves undefined cannot be given back to the server as it was.
    afp_client_set_codepage(&client, 437, nullptr);
    EXPECT_EQ(0u, client.encoding_hint);
    EXPECT_EQ(AFP_E_BAD_NAME, afp_name_to_utf8(&client, "a\0b", 3, out, sizeof(out)));
}