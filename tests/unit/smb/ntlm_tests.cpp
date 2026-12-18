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
 * @file ntlm_tests.cpp
 * @brief Tests of SMB.SYS's NTLMv2 against MS-NLMP's worked example (4.2.4), and of its messages and SPNEGO.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include <smb/crypto.h>
#include <smb/ntlm.h>

namespace
{
std::string Hex(const uint8_t *data, size_t length)
{
    static const char digits[] = "0123456789abcdef";
    std::string       text;

    for(size_t i = 0; i < length; i++)
    {
        text += digits[data[i] >> 4];
        text += digits[data[i] & 15];
    }

    return text;
}

const uint8_t kServerChallenge[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
const uint8_t kClientChallenge[8] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA};

/** MS-NLMP 4.2.4's AV pairs: MsvAvNbDomainName "Domain", MsvAvNbComputerName "Server", MsvAvEOL. */
std::vector<uint8_t> AvPairs()
{
    std::vector<uint8_t> av = {2, 0, 12, 0};

    for(char c : std::string("Domain")) av.insert(av.end(), {(uint8_t)c, 0});

    av.insert(av.end(), {1, 0, 12, 0});

    for(char c : std::string("Server")) av.insert(av.end(), {(uint8_t)c, 0});

    av.insert(av.end(), {0, 0, 0, 0});
    return av;
}

uint16_t Get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

uint32_t Get32(const uint8_t *p) { return (uint32_t)(Get16(p) | Get16(p + 2) << 16); }

/** A CHALLENGE_MESSAGE with @p av as its target information. */
std::vector<uint8_t> Challenge(const std::vector<uint8_t> &av, uint32_t flags)
{
    std::vector<uint8_t> m(56);

    std::memcpy(m.data(), "NTLMSSP", 8);
    m[8] = 2;
    std::memcpy(m.data() + 20, &flags, 4);
    std::memcpy(m.data() + 24, kServerChallenge, 8);

    uint16_t length = (uint16_t)av.size();
    uint32_t offset = 56;

    std::memcpy(m.data() + 40, &length, 2);
    std::memcpy(m.data() + 42, &length, 2);
    std::memcpy(m.data() + 44, &offset, 4);
    m.insert(m.end(), av.begin(), av.end());
    return m;
}

/** A security buffer's bytes in @p m. */
std::vector<uint8_t> Field(const uint8_t *m, size_t field)
{ return std::vector<uint8_t>(m + Get32(m + field + 4), m + Get32(m + field + 4) + Get16(m + field)); }
}  // namespace

TEST(SmbNtlm, MatchesMsNlmpsExample)
{
    uint8_t key[16], response[24], proof[16], session[16];

    smb_ntowfv2("User", "Domain", "Password", key);
    EXPECT_EQ("0c868a403bfd7a93a3001ef22ef02e3f", Hex(key, 16));

    smb_lmv2_response(key, kServerChallenge, kClientChallenge, response);
    EXPECT_EQ("86c35097ac9cec102554764a57cccc19aaaaaaaaaaaaaaaa", Hex(response, 24));

    // The temp of MS-NLMP 4.2.4.1.3: version 1, time 0, the client's challenge and the AV pairs.
    std::vector<uint8_t> temp = {1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    temp.insert(temp.end(), kClientChallenge, kClientChallenge + 8);
    temp.insert(temp.end(), {0, 0, 0, 0});

    auto av = AvPairs();

    temp.insert(temp.end(), av.begin(), av.end());
    temp.insert(temp.end(), {0, 0, 0, 0});

    smb_ntlmv2_response(key, kServerChallenge, temp.data(), temp.size(), proof, session);
    EXPECT_EQ("68cd0ab851e51c96aabc927bebef6a1c", Hex(proof, 16));
    EXPECT_EQ("8de40ccadbc14a82f15cb0ad0de95ca3", Hex(session, 16));
}

TEST(SmbNtlm, ConvertsUtf16)
{
    uint8_t out[32];

    ASSERT_EQ(10u, smb_utf16("Añ€\xF0\x9F\x98\x80", out, sizeof(out)));  // A, ñ, €, and U+1F600 in two units.
    EXPECT_EQ("4100f100ac203dd800de", Hex(out, 10));

    char back[32];

    ASSERT_TRUE(smb_utf8(out, 10, back, sizeof(back)));
    EXPECT_STREQ("Añ€\xF0\x9F\x98\x80", back);
    EXPECT_FALSE(smb_utf8(out, 10, back, 4));
    EXPECT_EQ(0u, smb_utf16("long", out, 6));
}

TEST(SmbNtlm, NegotiatesWithoutKeyExchangeOrSigning)
{
    smb_ntlm ntlm;

    smb_ntlm_negotiate(&ntlm);
    ASSERT_EQ(32u, ntlm.negotiate_length);
    EXPECT_EQ(0, std::memcmp(ntlm.negotiate, "NTLMSSP", 8));
    EXPECT_EQ(1u, Get32(ntlm.negotiate + 8));

    uint32_t flags = Get32(ntlm.negotiate + 12);

    EXPECT_TRUE(flags & NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY);
    EXPECT_TRUE(flags & NTLMSSP_NEGOTIATE_UNICODE);
    EXPECT_FALSE(flags & NTLMSSP_NEGOTIATE_KEY_EXCH);
    EXPECT_FALSE(flags & NTLMSSP_NEGOTIATE_SIGN);
}

TEST(SmbNtlm, AuthenticatesWithNtlmv2AndAMic)
{
    smb_ntlm ntlm;
    uint8_t  out[SMB_NTLM_MESSAGE];

    smb_ntlm_negotiate(&ntlm);

    // The server's information with a timestamp: the LM response is zeros and the time is the server's.
    auto av = AvPairs();

    av.resize(av.size() - 4);
    av.insert(av.end(), {7, 0, 8, 0, 1, 2, 3, 4, 5, 6, 7, 8, 0, 0, 0, 0});

    auto challenge = Challenge(av, NTLMSSP_NEGOTIATE_UNICODE | NTLMSSP_NEGOTIATE_NTLM | NTLMSSP_NEGOTIATE_TARGET_INFO |
                                       NTLMSSP_NEGOTIATE_EXTENDED_SESSIONSECURITY | NTLMSSP_NEGOTIATE_KEY_EXCH);

    ASSERT_TRUE(smb_ntlm_challenge(&ntlm, challenge.data(), challenge.size()));

    size_t n =
        smb_ntlm_authenticate(&ntlm, "User", "Domain", "Password", "COMPUTER", kClientChallenge, 0, out, sizeof(out));

    ASSERT_GT(n, 88u);
    EXPECT_EQ(3u, Get32(out + 8));
    EXPECT_FALSE(Get32(out + 60) & NTLMSSP_NEGOTIATE_KEY_EXCH);  // Not asked for: not used.
    EXPECT_EQ(std::vector<uint8_t>(24, 0), Field(out, 12));

    auto user = Field(out, 36);

    EXPECT_EQ((std::vector<uint8_t>{'U', 0, 's', 0, 'e', 0, 'r', 0}), user);

    // The NT response is the proof, then the blob: its time is the server's, and the MIC is announced.
    auto nt = Field(out, 20);

    ASSERT_GT(nt.size(), 44u);
    EXPECT_EQ((std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}), std::vector<uint8_t>(nt.begin() + 24, nt.begin() + 32));

    std::vector<uint8_t> blob(nt.begin() + 16, nt.end());
    bool                 mic_flag = false;

    for(size_t at = 28; at + 4 <= blob.size();)
    {
        uint16_t id = Get16(&blob[at]), length = Get16(&blob[at + 2]);

        if(id == 0) break;

        if(id == 6) mic_flag = Get32(&blob[at + 4]) & 2;

        at += 4 + length;
    }

    EXPECT_TRUE(mic_flag);

    uint8_t key[16], proof[16], session[16];

    smb_ntowfv2("User", "Domain", "Password", key);
    smb_ntlmv2_response(key, kServerChallenge, blob.data(), blob.size(), proof, session);
    EXPECT_EQ(Hex(proof, 16), Hex(nt.data(), 16));
    EXPECT_EQ(Hex(session, 16), Hex(ntlm.session_key, 16));

    // The MIC is HMAC-MD5 of the three messages, with its own place zeroed.
    std::vector<uint8_t> all(ntlm.negotiate, ntlm.negotiate + ntlm.negotiate_length);

    all.insert(all.end(), challenge.begin(), challenge.end());

    std::vector<uint8_t> authenticate(out, out + n);

    std::memset(&authenticate[72], 0, 16);
    all.insert(all.end(), authenticate.begin(), authenticate.end());

    uint8_t mic[16];

    smb_hmac_md5(session, 16, all.data(), all.size(), mic);
    EXPECT_EQ(Hex(mic, 16), Hex(out + 72, 16));
}

TEST(SmbNtlm, LogsOnAnonymously)
{
    smb_ntlm ntlm;
    uint8_t  out[SMB_NTLM_MESSAGE];

    smb_ntlm_negotiate(&ntlm);

    auto challenge = Challenge(AvPairs(), NTLMSSP_NEGOTIATE_UNICODE | NTLMSSP_NEGOTIATE_TARGET_INFO);

    ASSERT_TRUE(smb_ntlm_challenge(&ntlm, challenge.data(), challenge.size()));

    size_t n = smb_ntlm_authenticate(&ntlm, "", "", "", "DOS64", kClientChallenge, 0, out, sizeof(out));

    ASSERT_GT(n, 0u);
    EXPECT_TRUE(Get32(out + 60) & 0x800);
    EXPECT_EQ(std::vector<uint8_t>{0}, Field(out, 12));
    EXPECT_TRUE(Field(out, 20).empty());
}

TEST(SmbSpnego, WrapsAndFindsTokens)
{
    const uint8_t token[] = {'N', 'T', 'L', 'M', 'S', 'S', 'P', 0, 1, 0, 0, 0};
    uint8_t       out[256];
    size_t        n = smb_spnego_init(token, sizeof(token), out, sizeof(out));

    // [APPLICATION 0] { 1.3.6.1.5.5.2, [0] { SEQUENCE { [0] { SEQUENCE { NTLMSSP's OID } }, [2] { token } } } }.
    const uint8_t expected[] = {0x60, 0x2C, 0x06, 0x06, 0x2B, 0x06, 0x01, 0x05, 0x05, 0x02, 0xA0, 0x22,
                                0x30, 0x20, 0xA0, 0x0E, 0x30, 0x0C, 0x06, 0x0A, 0x2B, 0x06, 0x01, 0x04,
                                0x01, 0x82, 0x37, 0x02, 0x02, 0x0A, 0xA2, 0x0E, 0x04, 0x0C};

    ASSERT_EQ(sizeof(expected) + sizeof(token), n);
    EXPECT_EQ(0, std::memcmp(expected, out, sizeof(expected)));
    EXPECT_EQ(0, std::memcmp(token, out + sizeof(expected), sizeof(token)));

    // A server's NegTokenResp: accept-incomplete, NTLMSSP, and its token of 40 bytes.
    std::vector<uint8_t> resp = {0xA1, 0x41, 0x30, 0x3F, 0xA0, 0x03, 0x0A, 0x01, 0x01, 0xA1, 0x0C, 0x06, 0x0A, 0x2B,
                                 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x02, 0x0A, 0xA2, 0x2A, 0x04, 0x28};
    std::vector<uint8_t> challenge(40, 0x5A);

    resp.insert(resp.end(), challenge.begin(), challenge.end());
    ASSERT_EQ(0x43u, resp.size());

    const uint8_t *found;
    size_t         found_length;
    int            state;

    ASSERT_TRUE(smb_spnego_token(resp.data(), resp.size(), &found, &found_length, &state));
    EXPECT_EQ(1, state);
    EXPECT_EQ(challenge.size(), found_length);
    EXPECT_EQ(0x5A, found[0]);

    n = smb_spnego_response(token, sizeof(token), out, sizeof(out));
    ASSERT_EQ(sizeof(token) + 8, n);
    EXPECT_EQ(0xA1, out[0]);
    EXPECT_FALSE(smb_spnego_token(out, n - 1, &found, &found_length, &state));  // Cut short.
}

TEST(Ntlm, NtHashAndNtowfv2FromIt)
{
    // MS-NLMP 4.2.2.1.2: NTOWFv1 of "Password", the NT hash.
    static const uint8_t expected[16] = {0xA4, 0xF4, 0x9C, 0x40, 0x65, 0x10, 0xBD, 0xCA,
                                         0xB6, 0x82, 0x4E, 0xE7, 0xC3, 0x0F, 0xD8, 0x52};
    uint8_t              hash[16], from_hash[16], from_password[16];

    smb_nt_hash("Password", hash);
    EXPECT_EQ(memcmp(hash, expected, 16), 0);

    smb_ntowfv2_hash(hash, "User", "Domain", from_hash);
    smb_ntowfv2("User", "Domain", "Password", from_password);
    EXPECT_EQ(memcmp(from_hash, from_password, 16), 0);
}