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
 * @file smp_tests.cpp
 * @brief Unit tests for SMP's commands and the pairing method (drivers/bluetooth/smp.c), against the Bluetooth Core
 * Specification 5.4, volume 3, part H, 2.3.5.1 and 3.
 */

#include <gtest/gtest.h>

#include <vector>

#include "smp.h"

namespace
{
smp_features features(uint8_t io, uint8_t oob, uint8_t auth)
{ return {io, oob, auth, 16, SMP_DIST_ENC | SMP_DIST_ID, SMP_DIST_ENC | SMP_DIST_ID}; }

std::vector<uint8_t> build(const smp_packet &p)
{
    uint8_t out[SMP_PACKET_MAX];
    size_t  length = smp_build(&p, out, sizeof(out));

    return {out, out + length};
}
}  // namespace

TEST(Smp, PairingRequest)
{
    // c1's example of 2.2.3: the Pairing Request 0x07071000000101, its code its least significant byte.
    smp_packet p{};

    p.code     = SMP_PAIRING_REQUEST;
    p.features = {SMP_IO_DISPLAY_YES_NO,
                  0,
                  0,
                  16,
                  SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN,
                  SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN};
    EXPECT_EQ(build(p), (std::vector<uint8_t>{0x01, 0x01, 0x00, 0x00, 0x10, 0x07, 0x07}));

    smp_packet                 parsed{};
    const std::vector<uint8_t> response = {0x02, 0x03, 0x00, 0x00, 0x08, 0x00, 0x05};

    ASSERT_EQ(smp_parse(response.data(), response.size(), &parsed), SMP_PARSE_OK);
    EXPECT_EQ(parsed.code, SMP_PAIRING_RESPONSE);
    EXPECT_EQ(parsed.features.io, SMP_IO_NO_INPUT_OUTPUT);
    EXPECT_EQ(parsed.features.key_size, 8);
    EXPECT_EQ(parsed.features.init_dist, 0);
    EXPECT_EQ(parsed.features.resp_dist, 5);
}

TEST(Smp, EveryCommandRoundTrips)
{
    const uint8_t codes[]   = {SMP_PAIRING_REQUEST,     SMP_PAIRING_RESPONSE,     SMP_PAIRING_CONFIRM,
                               SMP_PAIRING_RANDOM,      SMP_PAIRING_FAILED,       SMP_ENCRYPTION_INFO,
                               SMP_CENTRAL_ID,          SMP_IDENTITY_INFO,        SMP_IDENTITY_ADDRESS,
                               SMP_SIGNING_INFO,        SMP_SECURITY_REQUEST,     SMP_PAIRING_PUBLIC_KEY,
                               SMP_PAIRING_DHKEY_CHECK, SMP_KEYPRESS_NOTIFICATION};
    const size_t  lengths[] = {7, 7, 17, 17, 2, 17, 11, 17, 8, 17, 2, 65, 17, 2};

    for(size_t i = 0; i < sizeof(codes); i++)
    {
        smp_packet p{};

        p.code = codes[i];

        for(size_t b = 0; b < sizeof(p.public_key); b++) p.public_key[b] = (uint8_t)(b + 1);

        // Values in their ranges where the command has ranges.
        if(p.code == SMP_PAIRING_REQUEST || p.code == SMP_PAIRING_RESPONSE)
            p.features = features(SMP_IO_DISPLAY_YES_NO, 1, SMP_AUTH_BONDING | SMP_AUTH_SC);
        else if(p.code == SMP_IDENTITY_ADDRESS)
            p.identity.random = 1;
        else if(p.code == SMP_KEYPRESS_NOTIFICATION)
            p.keypress = SMP_KEYPRESS_COMPLETED;
        else if(p.code == SMP_CENTRAL_ID)
            p.central_id.ediv = 0xBEEF;

        std::vector<uint8_t> packet = build(p);

        ASSERT_EQ(packet.size(), lengths[i]) << (int)p.code;

        smp_packet back{};

        ASSERT_EQ(smp_parse(packet.data(), packet.size(), &back), SMP_PARSE_OK) << (int)p.code;
        EXPECT_EQ(build(back), packet) << (int)p.code;

        // One byte more or less is Invalid Parameters.
        packet.push_back(0);
        EXPECT_EQ(smp_parse(packet.data(), packet.size(), &back), SMP_ERR_INVALID_PARAMETERS);
        packet.resize(packet.size() - 2);
        EXPECT_EQ(smp_parse(packet.data(), packet.size(), &back), SMP_ERR_INVALID_PARAMETERS);
    }
}

TEST(Smp, CentralIdentification)
{
    const std::vector<uint8_t> packet = {0x07, 0x34, 0x12, 1, 2, 3, 4, 5, 6, 7, 8};
    smp_packet                 p{};

    ASSERT_EQ(smp_parse(packet.data(), packet.size(), &p), SMP_PARSE_OK);
    EXPECT_EQ(p.central_id.ediv, 0x1234);
    EXPECT_EQ(p.central_id.rand[0], 1);
    EXPECT_EQ(p.central_id.rand[7], 8);
}

TEST(Smp, RangesAndReservedCodes)
{
    smp_packet p{};

    const std::vector<uint8_t> reserved = {0x0F, 0x00};
    EXPECT_EQ(smp_parse(reserved.data(), reserved.size(), &p), SMP_PARSE_IGNORE);
    EXPECT_EQ(smp_parse(reserved.data(), 0, &p), SMP_ERR_INVALID_PARAMETERS);

    const std::vector<uint8_t> io    = {0x01, 0x05, 0x00, 0x00, 0x10, 0x00, 0x00};
    const std::vector<uint8_t> oob   = {0x01, 0x00, 0x02, 0x00, 0x10, 0x00, 0x00};
    const std::vector<uint8_t> small = {0x01, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00};
    const std::vector<uint8_t> large = {0x01, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00};
    const std::vector<uint8_t> type  = {0x09, 0x02, 1, 2, 3, 4, 5, 6};
    const std::vector<uint8_t> press = {0x0E, 0x05};
    const std::vector<uint8_t> least = {0x01, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00};

    EXPECT_EQ(smp_parse(io.data(), io.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(oob.data(), oob.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(small.data(), small.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(large.data(), large.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(type.data(), type.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(press.data(), press.size(), &p), SMP_ERR_INVALID_PARAMETERS);
    EXPECT_EQ(smp_parse(least.data(), least.size(), &p), SMP_PARSE_OK);

    p.code = 0x0F;
    uint8_t out[SMP_PACKET_MAX];
    EXPECT_EQ(smp_build(&p, out, sizeof(out)), 0u);
    p.code = SMP_PAIRING_PUBLIC_KEY;
    EXPECT_EQ(smp_build(&p, out, 64), 0u);
}

TEST(Smp, IoCapabilityTable)
{
    // Table 2.8, by the responder's capability (rows) and the initiator's (columns), legacy pairing then LE Secure
    // Connections. J Just Works, I the initiator inputs, R the responder inputs, B both input, N Numeric Comparison.
    const char *legacy[5] = {"JJIJI", "JJIJI", "RRBJR", "JJJJJ", "RRIJR"};
    const char *secure[5] = {"JJIJI", "JNIJN", "RRBJR", "JJJJJ", "RNIJN"};

    auto letter = [](smp_method m)
    {
        switch(m)
        {
            case SMP_METHOD_JUST_WORKS:
                return 'J';
            case SMP_METHOD_PASSKEY_INITIATOR_INPUTS:
                return 'I';
            case SMP_METHOD_PASSKEY_RESPONDER_INPUTS:
                return 'R';
            case SMP_METHOD_PASSKEY_BOTH_INPUT:
                return 'B';
            case SMP_METHOD_NUMERIC_COMPARISON:
                return 'N';
            default:
                return 'O';
        }
    };

    for(uint8_t responder = 0; responder < 5; responder++)
        for(uint8_t initiator = 0; initiator < 5; initiator++)
        {
            EXPECT_EQ(letter(smp_io_method(initiator, responder, false)), legacy[responder][initiator])
                << (int)initiator << " " << (int)responder;
            EXPECT_EQ(letter(smp_io_method(initiator, responder, true)), secure[responder][initiator])
                << (int)initiator << " " << (int)responder;
        }
}

TEST(Smp, OobAndMitmFlags)
{
    // Tables 2.6 and 2.7: two KeyboardDisplay devices, so that the IO capabilities give Passkey Entry (legacy) or
    // Numeric Comparison (Secure Connections) when they are used.
    smp_pairing pairing;

    for(int sc = 0; sc < 2; sc++)
    {
        const uint8_t    extra = sc ? SMP_AUTH_SC : 0;
        const smp_method io    = sc ? SMP_METHOD_NUMERIC_COMPARISON : SMP_METHOD_PASSKEY_RESPONDER_INPUTS;

        for(int init_oob = 0; init_oob < 2; init_oob++)
            for(int init_mitm = 0; init_mitm < 2; init_mitm++)
                for(int resp_oob = 0; resp_oob < 2; resp_oob++)
                    for(int resp_mitm = 0; resp_mitm < 2; resp_mitm++)
                    {
                        smp_features request  = features(SMP_IO_KEYBOARD_DISPLAY, (uint8_t)init_oob,
                                                         (uint8_t)(extra | (init_mitm ? SMP_AUTH_MITM : 0)));
                        smp_features response = features(SMP_IO_KEYBOARD_DISPLAY, (uint8_t)resp_oob,
                                                         (uint8_t)(extra | (resp_mitm ? SMP_AUTH_MITM : 0)));
                        bool         oob      = sc ? init_oob || resp_oob : init_oob && resp_oob;
                        smp_method   expected = oob                      ? SMP_METHOD_OOB
                                                : init_mitm || resp_mitm ? io
                                                                         : SMP_METHOD_JUST_WORKS;

                        ASSERT_EQ(smp_negotiate(&request, &response, 7, &pairing), SMP_PARSE_OK);
                        EXPECT_EQ(pairing.method, expected) << sc << init_oob << init_mitm << resp_oob << resp_mitm;
                        EXPECT_EQ(pairing.secure_connections, sc == 1);
                        EXPECT_EQ(pairing.authenticated, expected != SMP_METHOD_JUST_WORKS);
                    }
    }
}

TEST(Smp, Negotiation)
{
    smp_features request  = features(SMP_IO_KEYBOARD_DISPLAY, 0,
                                     SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC | SMP_AUTH_KEYPRESS | SMP_AUTH_CT2);
    smp_features response = features(SMP_IO_KEYBOARD_ONLY, 0, SMP_AUTH_BONDING | SMP_AUTH_SC | SMP_AUTH_KEYPRESS);
    smp_pairing  pairing;

    response.key_size  = 12;
    response.init_dist = SMP_DIST_ID | SMP_DIST_SIGN;  // SIGN not asked for: dropped.
    response.resp_dist = SMP_DIST_ENC;

    ASSERT_EQ(smp_negotiate(&request, &response, 7, &pairing), SMP_PARSE_OK);
    EXPECT_TRUE(pairing.secure_connections);
    EXPECT_TRUE(pairing.bonding);
    EXPECT_TRUE(pairing.keypress);
    EXPECT_FALSE(pairing.ct2);
    EXPECT_EQ(pairing.key_size, 12);
    EXPECT_EQ(pairing.init_dist, SMP_DIST_ID);
    EXPECT_EQ(pairing.resp_dist, SMP_DIST_ENC);
    EXPECT_EQ(pairing.method, SMP_METHOD_PASSKEY_RESPONDER_INPUTS);  // A keyboard types what DOS64 shows.

    EXPECT_EQ(smp_negotiate(&request, &response, 16, &pairing), SMP_ERR_ENCRYPTION_KEY_SIZE);

    // A keyboard that does not ask for bonding: no bonding, nothing kept.
    response.auth = SMP_AUTH_SC;
    ASSERT_EQ(smp_negotiate(&request, &response, 7, &pairing), SMP_PARSE_OK);
    EXPECT_FALSE(pairing.bonding);
}

TEST(Smp, PasskeyValue)
{
    // 2.2.8's example: 131313 as 0x...0200f1.
    uint8_t out[16];

    smp_passkey_value(131313, out);
    EXPECT_EQ(out[0], 0xF1);
    EXPECT_EQ(out[1], 0x00);
    EXPECT_EQ(out[2], 0x02);

    for(int i = 3; i < 16; i++) EXPECT_EQ(out[i], 0);
}