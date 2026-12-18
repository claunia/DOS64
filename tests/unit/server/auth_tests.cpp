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
 * @file auth_tests.cpp
 * @brief Tests of SERVER.EXE's logons (apps/server/auth.c) against SMB.SYS's client NTLM (lib/smb).
 */

extern "C"
{
#include "auth.h"

#include <smb/ntlm.h>
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
bool lookup(void *context, const char *user, uint8_t hash[16])
{
    if(strcasecmp(user, "alice")) return false;

    smb_nt_hash(static_cast<const char *>(context), hash);
    return true;
}

/** Runs a logon of @p user with @p password against a server whose alice's password is @p real. */
int logon(const char *user, const char *password, const char *real, bool spnego, auth_state *server, smb_ntlm *client)
{
    static const uint8_t random[8] = {1, 2, 3, 4, 5, 6, 7, 8}, client_random[8] = {9, 9, 9, 9, 9, 9, 9, 9};
    uint8_t              token[AUTH_TOKEN_MAX], answer[AUTH_TOKEN_MAX], message[SMB_NTLM_MESSAGE];
    size_t               n;
    const uint8_t       *found;
    size_t               found_length;
    int                  state;

    memset(client, 0, sizeof(*client));
    smb_ntlm_negotiate(client);
    n = spnego ? smb_spnego_init(client->negotiate, client->negotiate_length, token, sizeof(token))
               : (memcpy(token, client->negotiate, client->negotiate_length), client->negotiate_length);

    size_t answer_length =
        auth_challenge(server, token, n, random, "DOS64", "WORKGROUP", 133000000000000000ULL, answer, sizeof(answer));

    EXPECT_NE(answer_length, 0u);

    if(spnego)
    {
        EXPECT_TRUE(smb_spnego_token(answer, answer_length, &found, &found_length, &state));
        EXPECT_EQ(state, 1);
    }
    else
    {
        found        = answer;
        found_length = answer_length;
    }

    EXPECT_TRUE(smb_ntlm_challenge(client, found, found_length));

    n = smb_ntlm_authenticate(client, user, "WORKGROUP", password, "CLIENT", client_random, 0, message,
                              sizeof(message));
    EXPECT_NE(n, 0u);

    if(spnego)
        n = smb_spnego_response(message, n, token, sizeof(token));
    else
        memcpy(token, message, n);

    size_t written = 0;

    return auth_authenticate(server, token, n, lookup, const_cast<char *>(real), answer, sizeof(answer), &written);
}
}  // namespace

TEST(ServerAuth, HintOffersNtlmssp)
{
    uint8_t hint[64];
    size_t  n = auth_hint(hint, sizeof(hint));

    ASSERT_GT(n, 20u);
    EXPECT_EQ(hint[0], 0x60);
    // NTLMSSP's OID, 1.3.6.1.4.1.311.2.2.10, ends it.
    static const uint8_t oid_end[] = {0x82, 0x37, 0x02, 0x02, 0x0A};
    EXPECT_EQ(memcmp(hint + n - sizeof(oid_end), oid_end, sizeof(oid_end)), 0);
}

TEST(ServerAuth, LogonInSpnegoAgreesOnTheSessionKey)
{
    auth_state server;
    smb_ntlm   client;

    ASSERT_EQ(logon("alice", "secret", "secret", true, &server, &client), 1);
    EXPECT_STREQ(server.user, "alice");
    EXPECT_STREQ(server.domain, "WORKGROUP");
    EXPECT_EQ(memcmp(server.session_key, client.session_key, 16), 0);
}

TEST(ServerAuth, BareNtlmLogon)
{
    auth_state server;
    smb_ntlm   client;

    ASSERT_EQ(logon("ALICE", "secret", "secret", false, &server, &client), 1);
    EXPECT_EQ(memcmp(server.session_key, client.session_key, 16), 0);
}

TEST(ServerAuth, WrongPasswordUnknownUserAndAnonymousAreRefused)
{
    auth_state server;
    smb_ntlm   client;

    EXPECT_EQ(logon("alice", "wrong", "secret", true, &server, &client), 0);
    EXPECT_EQ(logon("bob", "secret", "secret", true, &server, &client), 0);
    EXPECT_EQ(logon("", "", "secret", true, &server, &client), 0);
}

TEST(ServerAuth, ATamperedMessageIsRefused)
{
    auth_state server;
    uint8_t    out[64];
    size_t     written;
    uint8_t    junk[40] = {'N', 'T', 'L', 'M', 'S', 'S', 'P', 0, 3};

    EXPECT_EQ(
        auth_authenticate(&server, junk, sizeof(junk), lookup, const_cast<char *>("x"), out, sizeof(out), &written),
        -1);
    EXPECT_EQ(auth_challenge(&server, junk, 4, junk, "S", "D", 0, out, sizeof(out)), 0u);
}