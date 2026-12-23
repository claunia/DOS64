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
 * @file leresp_tests.cpp
 * @brief Unit tests for LE pairing as the peripheral (drivers/bluetooth/leresp.c), paired with the central's session
 * of drivers/bluetooth/lepair.c, and against the sample data of the Bluetooth Core Specification 5.4, volume 3, part H,
 * 2.2.3 and 2.2.4.
 *
 * Every method is run to its end with the two state machines talking to each other, the keys compared on both sides,
 * and the failures provoked: numbers refused, a wrong passkey, a tampered DHKey check, a public key off the curve, a
 * wrong LTK request, the timeout. The addresses are made up.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "leresp.h"

namespace
{
using Bytes = std::vector<uint8_t>;

/** A number written most significant byte first, kept least significant byte first. */
Bytes le(const std::string &hex)
{
    Bytes out;

    for(size_t i = 0; i + 1 < hex.size(); i += 2) out.insert(out.begin(), (uint8_t)std::stoul(hex.substr(i, 2), 0, 16));

    return out;
}

/** Random bytes: those queued first, then a counter's, so that each run is the same. */
struct Random
{
    std::deque<uint8_t> queued;
    uint32_t            counter;

    explicit Random(uint32_t seed) : counter(seed) {}

    void fill(uint8_t *out, size_t length)
    {
        for(size_t i = 0; i < length; i++)
        {
            if(!queued.empty())
            {
                out[i] = queued.front();
                queued.pop_front();
                continue;
            }

            counter = counter * 1103515245u + 12345u;
            out[i]  = (uint8_t)(counter >> 16);
        }
    }

    void queue(const Bytes &b) { queued.insert(queued.end(), b.begin(), b.end()); }
};

const uint8_t central_address[6] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x76};  // A resolvable private address.
const uint8_t dos64_address[6]   = {0x01, 0x02, 0x03, 0x04, 0x05, 0x00};  // DOS64's public address.

/** One side's events and the PDUs it sent. */
struct Side
{
    Random                                random;
    std::vector<std::pair<int, uint32_t>> events;
    std::deque<Bytes>                     outbox;
    std::vector<Bytes>                    sent;

    explicit Side(uint32_t seed) : random(seed) {}

    static void send(void *context, const uint8_t *pdu, size_t length)
    {
        auto *s = static_cast<Side *>(context);

        s->outbox.emplace_back(pdu, pdu + length);
        s->sent.emplace_back(pdu, pdu + length);
    }

    static void event(void *context, int what, uint32_t value)
    { static_cast<Side *>(context)->events.emplace_back(what, value); }

    static void random_call(void *context, uint8_t *out, size_t length)
    { static_cast<Side *>(context)->random.fill(out, length); }

    int last_event() const { return events.empty() ? 0 : events.back().first; }

    uint32_t value_of(int what) const
    {
        for(auto i = events.rbegin(); i != events.rend(); ++i)
            if(i->first == what) return i->second;

        return 0xFFFFFFFF;
    }

    uint8_t last_failure_sent() const
    {
        for(auto i = sent.rbegin(); i != sent.rend(); ++i)
            if((*i)[0] == SMP_PAIRING_FAILED) return (*i)[1];

        return 0;
    }
};

/** The central that asks to pair (lepair.c, as a phone would) and DOS64's peripheral (leresp.c). */
struct Responder : ::testing::Test
{
    Side     central_side{11}, peripheral_side{23};
    lepair   central{};
    leresp   s{};
    uint64_t now = 1000;

    bool     encrypt_asked = false;
    Bytes    encrypt_key;
    uint16_t encrypt_ediv = 0;
    uint8_t  encrypt_rand[8]{};
    bool     tamper_check = false;  ///< The central's DHKey Check is changed on its way.
    bool     bad_key      = false;  ///< The central's public key is changed off the curve on its way.

    static Responder *self;  ///< The test running, which the central's encrypt reaches.

    Responder() { self = this; }

    static void encrypt(void *, const uint8_t ltk[16], uint16_t ediv, const uint8_t rand[8])
    {
        Responder *t = self;

        t->encrypt_asked = true;
        t->encrypt_key.assign(ltk, ltk + 16);
        t->encrypt_ediv = ediv;
        memcpy(t->encrypt_rand, rand, 8);
    }

    lepair_ops central_ops{Side::send, encrypt, Side::event, Side::random_call};
    lepair_ops peripheral_ops{Side::send, nullptr, Side::event, Side::random_call};

    /** DOS64's features, as security.c gives them with a user who answers. */
    smp_features own{
        SMP_IO_DISPLAY_YES_NO,     0, SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC | SMP_AUTH_CT2, 16, SMP_DIST_ID,
        SMP_DIST_ENC | SMP_DIST_ID};

    /** The central sends its Pairing Request; DOS64's session starts with it. */
    void start(uint8_t io = SMP_IO_KEYBOARD_DISPLAY, uint8_t auth = SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC,
               uint8_t init_dist = SMP_DIST_ENC | SMP_DIST_ID, uint8_t resp_dist = SMP_DIST_ENC | SMP_DIST_ID)
    {
        smp_features request = {io, 0, auth, 16, init_dist, resp_dist};

        lepair_init(&central, &central_ops, &central_side, central_address, true, dos64_address, false);
        leresp_init(&s, &peripheral_ops, &peripheral_side, dos64_address, false, central_address, true);
        lepair_start(&central, now, &request);

        Bytes pdu = central_side.outbox.front();

        central_side.outbox.pop_front();
        leresp_start(&s, now, &own, pdu.data(), pdu.size());
    }

    /** Carries the PDUs both ways until neither has more, answering the LTK request when the central encrypts. */
    void run()
    {
        for(int guard = 0; guard < 1000; guard++)
        {
            if(!central_side.outbox.empty())
            {
                Bytes pdu = central_side.outbox.front();

                central_side.outbox.pop_front();

                if(tamper_check && pdu[0] == SMP_PAIRING_DHKEY_CHECK) pdu[5] ^= 0x10;
                if(bad_key && pdu[0] == SMP_PAIRING_PUBLIC_KEY) pdu[40] ^= 1;

                now += 10;
                leresp_receive(&s, now, pdu.data(), pdu.size());
                continue;
            }

            if(!peripheral_side.outbox.empty())
            {
                Bytes pdu = peripheral_side.outbox.front();

                peripheral_side.outbox.pop_front();
                now += 10;
                lepair_receive(&central, now, pdu.data(), pdu.size());
                continue;
            }

            if(encrypt_asked)
            {
                uint8_t ltk[16];

                encrypt_asked = false;

                // The controller asks DOS64's host for the key the central encrypts with.
                if(!leresp_ltk(&s, now, encrypt_ediv, encrypt_rand, ltk))
                {
                    lepair_encrypted(&central, now, 0x06, false);
                    continue;
                }

                ASSERT_EQ(Bytes(ltk, ltk + 16), encrypt_key);
                leresp_encrypted(&s, now, 0, true);
                lepair_encrypted(&central, now, 0, true);
                continue;
            }

            return;
        }

        FAIL() << "the PDUs never stopped";
    }
};

Responder *Responder::self;
}  // namespace

TEST_F(Responder, SecureConnectionsNumericComparison)
{
    start();
    run();

    // Both show the same six digits: DOS64 first, as it has the initiator's nonce first.
    ASSERT_EQ(s.state, LERESP_USER_CONFIRM);
    ASSERT_EQ(central.state, LEPAIR_USER_CONFIRM);
    EXPECT_EQ(peripheral_side.last_event(), LEPAIR_EVENT_COMPARE);
    EXPECT_EQ(peripheral_side.value_of(LEPAIR_EVENT_COMPARE), central_side.value_of(LEPAIR_EVENT_COMPARE));
    EXPECT_LT(peripheral_side.value_of(LEPAIR_EVENT_COMPARE), 1000000u);
    EXPECT_EQ(s.pairing.method, SMP_METHOD_NUMERIC_COMPARISON);

    // DOS64's user answers first; then the phone's.
    leresp_confirm(&s, now, true);
    run();
    EXPECT_EQ(s.state, LERESP_DHKEY_CHECK);
    lepair_confirm(&central, now, true);
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
    EXPECT_EQ(peripheral_side.last_event(), LEPAIR_EVENT_DONE);

    // One LTK both ways, with EDIV and Rand 0; each side has the other's identity.
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), Bytes(central.bond.ltk, central.bond.ltk + 16));
    EXPECT_EQ(s.bond.ediv, 0);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_SECURE);
    EXPECT_EQ(s.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(Bytes(s.bond.identity, s.bond.identity + 6), Bytes(central_address, central_address + 6));
    EXPECT_TRUE(s.bond.identity_random);
    EXPECT_EQ(central.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(Bytes(central.bond.identity, central.bond.identity + 6), Bytes(dos64_address, dos64_address + 6));
    EXPECT_FALSE(central.bond.identity_random);
    EXPECT_EQ(peripheral_side.last_failure_sent(), 0);
    EXPECT_EQ(Bytes(s.dhkey, s.dhkey + 32), Bytes(32, 0));
}

TEST_F(Responder, DhkeyCheckBeforeTheUserAnswers)
{
    start();
    run();

    // The phone's user answers first: its DHKey check waits for DOS64's user, whose answer sends DOS64's own.
    lepair_confirm(&central, now, true);
    run();
    ASSERT_EQ(s.state, LERESP_USER_CONFIRM);
    EXPECT_TRUE(s.have_check);
    EXPECT_EQ(central.state, LEPAIR_DHKEY_CHECK);

    leresp_confirm(&s, now, true);
    run();

    EXPECT_EQ(s.state, LERESP_DONE);
    EXPECT_EQ(central.state, LEPAIR_DONE);
}

TEST_F(Responder, NumericComparisonRefusedByDos64)
{
    start();
    run();
    leresp_confirm(&s, now, false);
    run();

    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_NUMERIC_COMPARISON_FAILED);
    EXPECT_EQ(central.state, LEPAIR_FAILED);
    EXPECT_EQ(central_side.value_of(LEPAIR_EVENT_FAILED),
              (uint32_t)(LEPAIR_FAILED_PEER | SMP_ERR_NUMERIC_COMPARISON_FAILED));
}

TEST_F(Responder, NumericComparisonRefusedByThePhone)
{
    start();
    run();
    lepair_confirm(&central, now, false);
    run();

    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.value_of(LEPAIR_EVENT_FAILED),
              (uint32_t)(LEPAIR_FAILED_PEER | SMP_ERR_NUMERIC_COMPARISON_FAILED));
}

TEST_F(Responder, SecureConnectionsJustWorks)
{
    // Nobody asks for MITM protection: Just Works, whatever the IO capabilities.
    own.auth = SMP_AUTH_BONDING | SMP_AUTH_SC;
    start(SMP_IO_NO_INPUT_OUTPUT, SMP_AUTH_BONDING | SMP_AUTH_SC);
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
    EXPECT_EQ(s.pairing.method, SMP_METHOD_JUST_WORKS);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_SECURE);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), Bytes(central.bond.ltk, central.bond.ltk + 16));
    EXPECT_EQ(peripheral_side.events.size(), 1u);  // Nothing shown: DONE only.
}

TEST_F(Responder, SecureConnectionsPasskeyShownByDos64)
{
    // DOS64 shows the passkey, the keyboard (the initiator) types it.
    own.io = SMP_IO_DISPLAY_ONLY;
    start(SMP_IO_KEYBOARD_ONLY);
    run();

    ASSERT_EQ(s.pairing.method, SMP_METHOD_PASSKEY_INITIATOR_INPUTS);
    ASSERT_EQ(peripheral_side.events.front().first, LEPAIR_EVENT_DISPLAY);
    ASSERT_EQ(central.state, LEPAIR_USER_PASSKEY);

    uint32_t passkey = peripheral_side.events.front().second;

    EXPECT_LT(passkey, 1000000u);
    lepair_passkey(&central, now, passkey);
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_SECURE);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), Bytes(central.bond.ltk, central.bond.ltk + 16));
}

TEST_F(Responder, SecureConnectionsPasskeyTypedOnDos64)
{
    // The initiator shows the passkey; DOS64's user types it, after the initiator's first confirm value came.
    own.io = SMP_IO_KEYBOARD_ONLY;
    start(SMP_IO_DISPLAY_ONLY);
    run();

    ASSERT_EQ(s.pairing.method, SMP_METHOD_PASSKEY_RESPONDER_INPUTS);
    ASSERT_EQ(s.state, LERESP_USER_PASSKEY);
    EXPECT_EQ(peripheral_side.last_event(), LEPAIR_EVENT_ENTER);
    EXPECT_TRUE(s.have_confirm);

    leresp_passkey(&s, now, central_side.value_of(LEPAIR_EVENT_DISPLAY));
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), Bytes(central.bond.ltk, central.bond.ltk + 16));
}

TEST_F(Responder, SecureConnectionsWrongPasskey)
{
    own.io = SMP_IO_KEYBOARD_ONLY;
    start(SMP_IO_DISPLAY_ONLY);
    run();
    leresp_passkey(&s, now, (central_side.value_of(LEPAIR_EVENT_DISPLAY) + 1) % 1000000);
    run();

    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(central.state, LEPAIR_FAILED);
    EXPECT_EQ(central_side.value_of(LEPAIR_EVENT_FAILED) & 0xFF, SMP_ERR_CONFIRM_VALUE_FAILED);
}

TEST_F(Responder, TamperedDhkeyCheck)
{
    tamper_check = true;
    start();
    run();
    leresp_confirm(&s, now, true);
    lepair_confirm(&central, now, true);
    run();

    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_DHKEY_CHECK_FAILED);
}

TEST_F(Responder, PublicKeyOffTheCurve)
{
    bad_key = true;
    start();
    run();

    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_DHKEY_CHECK_FAILED);
}

TEST_F(Responder, LegacyJustWorks)
{
    // A central without Secure Connections: DOS64 distributes its own LTK, kept as the peripheral's.
    own.auth = SMP_AUTH_BONDING | SMP_AUTH_SC;
    start(SMP_IO_NO_INPUT_OUTPUT, SMP_AUTH_BONDING);
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
    EXPECT_FALSE(s.pairing.secure_connections);
    EXPECT_EQ(s.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_PERIPHERAL);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), Bytes(central.bond.ltk, central.bond.ltk + 16));
    EXPECT_EQ(s.bond.ediv, central.bond.ediv);
    EXPECT_EQ(Bytes(s.bond.rand, s.bond.rand + 8), Bytes(central.bond.rand, central.bond.rand + 8));

    // The central's own LTK was not asked for: DOS64 keeps one.
    EXPECT_EQ(s.pairing.init_dist, SMP_DIST_ID);
}

TEST_F(Responder, LegacyPasskeyShownByDos64)
{
    own.io = SMP_IO_DISPLAY_ONLY;
    start(SMP_IO_KEYBOARD_ONLY, SMP_AUTH_BONDING | SMP_AUTH_MITM);
    run();

    ASSERT_EQ(s.pairing.method, SMP_METHOD_PASSKEY_INITIATOR_INPUTS);
    ASSERT_EQ(central.state, LEPAIR_USER_PASSKEY);
    lepair_passkey(&central, now, peripheral_side.value_of(LEPAIR_EVENT_DISPLAY));
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_PERIPHERAL);
}

TEST_F(Responder, LegacyPasskeyTypedOnDos64)
{
    own.io = SMP_IO_KEYBOARD_ONLY;
    start(SMP_IO_DISPLAY_ONLY, SMP_AUTH_BONDING | SMP_AUTH_MITM);
    run();

    ASSERT_EQ(s.state, LERESP_USER_PASSKEY);
    EXPECT_TRUE(s.have_confirm);
    leresp_passkey(&s, now, central_side.value_of(LEPAIR_EVENT_DISPLAY));
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    ASSERT_EQ(central.state, LEPAIR_DONE);
}

TEST_F(Responder, LegacyWrongPasskey)
{
    own.io = SMP_IO_KEYBOARD_ONLY;
    start(SMP_IO_DISPLAY_ONLY, SMP_AUTH_BONDING | SMP_AUTH_MITM);
    run();
    leresp_passkey(&s, now, (central_side.value_of(LEPAIR_EVENT_DISPLAY) + 7) % 1000000);
    run();

    // In legacy pairing the responder checks first: the central's Mconfirm is wrong for DOS64's TK.
    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_CONFIRM_VALUE_FAILED);
    EXPECT_EQ(central.state, LEPAIR_FAILED);
    EXPECT_EQ(central_side.value_of(LEPAIR_EVENT_FAILED),
              (uint32_t)(LEPAIR_FAILED_PEER | SMP_ERR_CONFIRM_VALUE_FAILED));
}

TEST_F(Responder, LegacyConfirmFromSampleData)
{
    // 2.2.3's example from the responder's side: the Pairing Request 0x07071000000101 answered with the Response
    // 0x05000800000302 (legacy, no MITM: Just Works, TK 0), the initiator's address A1A2A3A4A5A6 random and the
    // responder's B1B2B3B4B5B6 public; with 5783D52156AD6F0E6388274EC6702EE0 as the random, the confirm value sent is
    // c1's 1E1E3FEF878988EAD2A74DC5BEF13B86.
    const Bytes  ia = le("A1A2A3A4A5A6"), ra = le("B1B2B3B4B5B6");
    const Bytes  request = le("07071000000101");
    smp_features sample  = {SMP_IO_NO_INPUT_OUTPUT, 0, 0, 8, 0, SMP_DIST_ENC | SMP_DIST_SIGN};
    Bytes        mconfirm(17, 0x55);

    mconfirm[0] = SMP_PAIRING_CONFIRM;
    peripheral_side.random.queue(le("5783D52156AD6F0E6388274EC6702EE0"));
    leresp_init(&s, &peripheral_ops, &peripheral_side, ra.data(), false, ia.data(), true);
    leresp_start(&s, now, &sample, request.data(), request.size());

    ASSERT_EQ(peripheral_side.sent.back(), le("05000800000302"));
    ASSERT_EQ(s.state, LERESP_CONFIRM);
    leresp_receive(&s, now, mconfirm.data(), mconfirm.size());

    Bytes expected = le("1E1E3FEF878988EAD2A74DC5BEF13B86");

    expected.insert(expected.begin(), SMP_PAIRING_CONFIRM);
    EXPECT_EQ(peripheral_side.sent.back(), expected);
    EXPECT_EQ(s.state, LERESP_RANDOM);
}

TEST_F(Responder, LegacyStkFromSampleData)
{
    // 2.2.4's example: s1 of TK 0, r1 000F0E0D0C0B0A091122334455667788 (Srand, DOS64's) and r2
    // 010203040506070899AABBCCDDEEFF00 (Mrand) is 9a1fe1f0e8b0f49b5b4216ae796da062, the key DOS64 answers the
    // controller's LTK request with.
    own.auth = SMP_AUTH_BONDING;
    central_side.random.queue(le("010203040506070899AABBCCDDEEFF00"));
    peripheral_side.random.queue(le("000F0E0D0C0B0A091122334455667788"));
    start(SMP_IO_NO_INPUT_OUTPUT, SMP_AUTH_BONDING);
    run();

    ASSERT_EQ(s.state, LERESP_DONE);
    EXPECT_EQ(encrypt_key, le("9a1fe1f0e8b0f49b5b4216ae796da062"));
}

TEST_F(Responder, LtkRequestWithEdiv)
{
    start();
    run();
    leresp_confirm(&s, now, true);
    lepair_confirm(&central, now, true);

    // The DHKey checks pass, then the controller asks for a key of EDIV and Rand not 0: none, and the pairing fails.
    for(int i = 0; i < 100 && !encrypt_asked; i++)
    {
        if(!central_side.outbox.empty())
        {
            Bytes pdu = central_side.outbox.front();

            central_side.outbox.pop_front();
            leresp_receive(&s, now, pdu.data(), pdu.size());
        }
        else if(!peripheral_side.outbox.empty())
        {
            Bytes pdu = peripheral_side.outbox.front();

            peripheral_side.outbox.pop_front();
            lepair_receive(&central, now, pdu.data(), pdu.size());
        }
    }

    ASSERT_EQ(s.state, LERESP_ENCRYPTING);

    uint8_t       ltk[16];
    const uint8_t rand[8] = {1};

    EXPECT_FALSE(leresp_ltk(&s, now, 0x1234, rand, ltk));
    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.value_of(LEPAIR_EVENT_FAILED), (uint32_t)(LEPAIR_FAILED_ENCRYPTION | 0xFF));
}

TEST_F(Responder, Timeout)
{
    start();
    run();

    // Nobody answers the numbers: 30 s after DOS64's last command, it gives up and sends nothing more.
    size_t sent = peripheral_side.sent.size();

    leresp_tick(&s, now + LEPAIR_TIMEOUT - 100);
    EXPECT_EQ(s.state, LERESP_USER_CONFIRM);
    leresp_tick(&s, now + LEPAIR_TIMEOUT);
    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.value_of(LEPAIR_EVENT_FAILED), (uint32_t)LEPAIR_FAILED_TIMEOUT);
    EXPECT_EQ(peripheral_side.sent.size(), sent);
}

TEST_F(Responder, OutOfPlaceAndShortKeys)
{
    // A Pairing Confirm before the public keys is out of its place.
    start();

    const uint8_t confirm[17] = {SMP_PAIRING_CONFIRM};

    leresp_receive(&s, now, confirm, sizeof(confirm));
    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_UNSPECIFIED);

    // A key size below 7 is refused at once.
    leresp_init(&s, &peripheral_ops, &peripheral_side, dos64_address, false, central_address, true);

    const uint8_t request[7] = {SMP_PAIRING_REQUEST, SMP_IO_NO_INPUT_OUTPUT, 0, SMP_AUTH_BONDING, 7, 0, 0};

    own.key_size = 7;
    leresp_start(&s, now, &own, request, sizeof(request));
    EXPECT_EQ(s.state, LERESP_CONFIRM);
    EXPECT_EQ(s.pairing.key_size, 7);

    const uint8_t small[7] = {SMP_PAIRING_REQUEST, SMP_IO_NO_INPUT_OUTPUT, 0, SMP_AUTH_BONDING, 6, 0, 0};

    leresp_init(&s, &peripheral_ops, &peripheral_side, dos64_address, false, central_address, true);
    leresp_start(&s, now, &own, small, sizeof(small));
    EXPECT_EQ(s.state, LERESP_FAILED);
    EXPECT_EQ(peripheral_side.last_failure_sent(), SMP_ERR_INVALID_PARAMETERS);
}

TEST_F(Responder, KeysKeptInTheFile)
{
    // A legacy bond made as the peripheral keeps its mark through BLUETOOTH.INI.
    own.auth = SMP_AUTH_BONDING;
    start(SMP_IO_NO_INPUT_OUTPUT, SMP_AUTH_BONDING);
    run();
    ASSERT_EQ(s.state, LERESP_DONE);

    bt_bond bond = s.bond;

    memcpy(bond.address, s.bond.identity, 6);
    memcpy(bond.controller, dos64_address, 6);

    char   text[2048];
    size_t length = bt_keys_write(&bond, 1, text, sizeof(text));

    ASSERT_LT(length, sizeof(text));
    EXPECT_NE(std::string(text, length).find("PeripheralKey=Yes\r\n"), std::string::npos);

    bt_bond back[2];

    ASSERT_EQ(bt_keys_parse(text, length, back, 2), 1);
    EXPECT_EQ(back[0].ltk_flags, BT_LTK_PERIPHERAL);
    EXPECT_EQ(Bytes(back[0].ltk, back[0].ltk + 16), Bytes(bond.ltk, bond.ltk + 16));
}