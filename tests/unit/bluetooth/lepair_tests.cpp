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
 * @file lepair_tests.cpp
 * @brief Unit tests for LE pairing as the central (drivers/bluetooth/lepair.c), against a peripheral written here from
 * the Bluetooth Core Specification 5.4, volume 3, part H, and the sample data of its 2.2.3 and 2.2.4.
 *
 * The peripheral is the responder's half of 2.3.5.5 (LE legacy pairing) and 2.3.5.6 (LE Secure Connections), with its
 * own keys and nonces, built on smpcrypto.c's functions, which their own tests check against the specification's
 * sample data. Every method is run to its end, the keys compared on both sides, and the failures of 2.3.5 and 3.4
 * provoked. The addresses are made up.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <deque>
#include <string>
#include <vector>

#include "lepair.h"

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

    static void call(void *context, uint8_t *out, size_t length) { static_cast<Random *>(context)->fill(out, length); }
};

const uint8_t central_address[6]    = {0x01, 0x02, 0x03, 0x04, 0x05, 0x00};
const uint8_t peripheral_address[6] = {0x11, 0x12, 0x13, 0x14, 0x15, 0xC0};  // A static random address.
const uint8_t identity_address[6]   = {0x21, 0x22, 0x23, 0x24, 0x25, 0x26};

/** The responder: a peripheral as volume 3, part H, describes its side. */
struct Peripheral
{
    // What it is.
    uint8_t io        = SMP_IO_DISPLAY_YES_NO;
    uint8_t auth      = SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC;
    uint8_t key_size  = 16;
    uint8_t resp_dist = SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN;
    uint8_t init_dist = 0;
    bool    accept    = true;  ///< Its user's answer to Numeric Comparison.

    // What the test sets or reads.
    uint32_t passkey       = 0;  ///< Typed by its user, or shown by it.
    bool     passkey_shown = false;
    uint32_t number        = 0;  ///< Numeric Comparison's, as it computes it.
    Bytes    ltk;                ///< The key the link must be encrypted with.
    Bytes    distributed_ltk, irk;
    uint16_t ediv = 0x2468;
    uint8_t  rand[8]{1, 3, 5, 7, 9, 11, 13, 15};
    bool     tamper_check = false;  ///< Sends a wrong DHKey Check.
    bool     bad_key      = false;  ///< Sends a public key off the curve.
    bool     reflect_key  = false;  ///< Sends the central's own key back.
    bool     fail_request = false;  ///< Answers the Pairing Request with Pairing Failed.
    bool     silent       = false;  ///< Answers nothing.

    Random               random{77};
    std::deque<Bytes>    outbox;
    uint8_t              preq[7]{}, pres[7]{};
    smp_pairing          pairing{};
    uint8_t              private_key[32]{}, public_key[64]{}, peer_key[64]{}, dhkey[32]{};
    uint8_t              nonce[16]{}, peer_nonce[16]{}, peer_confirm[16]{}, tk[16]{}, mac_key[16]{};
    int                  round = 0;
    std::vector<uint8_t> got_codes;

    void send(const smp_packet &p)
    {
        uint8_t out[SMP_PACKET_MAX];
        size_t  length = smp_build(&p, out, sizeof(out));

        outbox.emplace_back(out, out + length);
    }

    void send_value(uint8_t code, const uint8_t *value)
    {
        smp_packet p{};

        p.code = code;
        memcpy(p.value, value, 16);
        send(p);
    }

    bool passkey_method() const
    {
        return pairing.method == SMP_METHOD_PASSKEY_INITIATOR_INPUTS ||
               pairing.method == SMP_METHOD_PASSKEY_RESPONDER_INPUTS || pairing.method == SMP_METHOD_PASSKEY_BOTH_INPUT;
    }

    uint8_t bit() const { return (uint8_t)(0x80 | ((passkey >> round) & 1)); }

    void receive(const Bytes &pdu)
    {
        smp_packet p{};

        if(silent) return;

        ASSERT_EQ(smp_parse(pdu.data(), pdu.size(), &p), SMP_PARSE_OK);
        got_codes.push_back(p.code);

        switch(p.code)
        {
            case SMP_PAIRING_REQUEST:
            {
                if(fail_request)
                {
                    smp_packet f{};

                    f.code   = SMP_PAIRING_FAILED;
                    f.reason = SMP_ERR_PAIRING_NOT_SUPPORTED;
                    send(f);
                    return;
                }

                memcpy(preq, pdu.data(), 7);

                smp_packet r{};

                r.code     = SMP_PAIRING_RESPONSE;
                r.features = {io,
                              0,
                              auth,
                              key_size,
                              (uint8_t)(init_dist & p.features.init_dist),
                              (uint8_t)(resp_dist & p.features.resp_dist)};
                send(r);
                memcpy(pres, outbox.back().data(), 7);
                ASSERT_EQ(smp_negotiate(&p.features, &r.features, 7, &pairing), SMP_PARSE_OK);

                // Legacy pairing: TK is 0 for Just Works, else the passkey, which this side shows when it is the one
                // with a display (the central types it).
                if(!pairing.secure_connections && passkey_method())
                {
                    if(pairing.method == SMP_METHOD_PASSKEY_INITIATOR_INPUTS) passkey_shown = true;

                    smp_passkey_value(passkey, tk);
                }

                if(pairing.secure_connections && pairing.method == SMP_METHOD_PASSKEY_INITIATOR_INPUTS)
                    passkey_shown = true;

                break;
            }
            case SMP_PAIRING_PUBLIC_KEY:
            {
                memcpy(peer_key, p.public_key, 64);
                ASSERT_TRUE(smp_p256_generate(Random::call, &random, private_key, public_key));
                ASSERT_TRUE(smp_p256_dhkey(private_key, peer_key, Random::call, &random, dhkey));

                smp_packet k{};

                k.code = SMP_PAIRING_PUBLIC_KEY;
                memcpy(k.public_key, public_key, 64);

                if(bad_key) k.public_key[40] ^= 1;  // Y no longer on the curve.
                if(reflect_key) memcpy(k.public_key, peer_key, 64);

                send(k);

                if(!passkey_method())
                {
                    uint8_t confirm[16];

                    random.fill(nonce, 16);
                    ASSERT_TRUE(smp_f4(public_key, peer_key, nonce, 0, confirm));
                    send_value(SMP_PAIRING_CONFIRM, confirm);
                }

                break;
            }
            case SMP_PAIRING_CONFIRM:
            {
                memcpy(peer_confirm, p.value, 16);

                uint8_t confirm[16];

                random.fill(nonce, 16);

                if(pairing.secure_connections)
                    ASSERT_TRUE(smp_f4(public_key, peer_key, nonce, bit(), confirm));
                else
                    ASSERT_TRUE(
                        smp_c1(tk, nonce, preq, pres, false, central_address, true, peripheral_address, confirm));

                send_value(SMP_PAIRING_CONFIRM, confirm);
                break;
            }
            case SMP_PAIRING_RANDOM:
            {
                uint8_t expected[16];

                memcpy(peer_nonce, p.value, 16);

                if(!pairing.secure_connections)
                {
                    ASSERT_TRUE(
                        smp_c1(tk, peer_nonce, preq, pres, false, central_address, true, peripheral_address, expected));
                    ASSERT_EQ(Bytes(expected, expected + 16), Bytes(peer_confirm, peer_confirm + 16));
                    send_value(SMP_PAIRING_RANDOM, nonce);

                    uint8_t stk[16];

                    ASSERT_TRUE(smp_s1(tk, nonce, peer_nonce, stk));

                    for(int i = pairing.key_size; i < 16; i++) stk[i] = 0;

                    ltk.assign(stk, stk + 16);
                    break;
                }

                if(passkey_method())
                {
                    ASSERT_TRUE(smp_f4(peer_key, public_key, peer_nonce, bit(), expected));

                    if(Bytes(expected, expected + 16) != Bytes(peer_confirm, peer_confirm + 16))
                    {
                        smp_packet f{};

                        f.code   = SMP_PAIRING_FAILED;
                        f.reason = SMP_ERR_CONFIRM_VALUE_FAILED;
                        send(f);
                        return;
                    }

                    round++;
                }
                else
                    ASSERT_TRUE(smp_g2(peer_key, public_key, peer_nonce, nonce, &number));

                send_value(SMP_PAIRING_RANDOM, nonce);
                break;
            }
            case SMP_PAIRING_DHKEY_CHECK:
            {
                uint8_t r[16]{}, expected[16], ltk_out[16];

                if(passkey_method()) smp_passkey_value(passkey, r);

                number %= 1000000;
                ASSERT_TRUE(smp_f5(dhkey, peer_nonce, nonce, false, central_address, true, peripheral_address, mac_key,
                                   ltk_out));
                ASSERT_TRUE(smp_f6(mac_key, peer_nonce, nonce, r, preq + 1, false, central_address, true,
                                   peripheral_address, expected));
                ASSERT_EQ(Bytes(expected, expected + 16), Bytes(p.value, p.value + 16));

                if(pairing.method == SMP_METHOD_NUMERIC_COMPARISON && !accept)
                {
                    smp_packet f{};

                    f.code   = SMP_PAIRING_FAILED;
                    f.reason = SMP_ERR_NUMERIC_COMPARISON_FAILED;
                    send(f);
                    return;
                }

                ASSERT_TRUE(smp_f6(mac_key, nonce, peer_nonce, r, pres + 1, true, peripheral_address, false,
                                   central_address, expected));

                if(tamper_check) expected[3] ^= 0x40;

                send_value(SMP_PAIRING_DHKEY_CHECK, expected);

                for(int i = pairing.key_size; i < 16; i++) ltk_out[i] = 0;

                ltk.assign(ltk_out, ltk_out + 16);
                break;
            }
            default:
                break;
        }
    }

    /** The link encrypted: the keys asked for, distributed (3.6.1). */
    void encrypted()
    {
        smp_packet p{};

        if(pairing.resp_dist & SMP_DIST_ENC && !pairing.secure_connections)
        {
            distributed_ltk = le("0102030405060708090A0B0C0D0E0F10");
            p.code          = SMP_ENCRYPTION_INFO;
            memcpy(p.value, distributed_ltk.data(), 16);
            send(p);
            p                 = {};
            p.code            = SMP_CENTRAL_ID;
            p.central_id.ediv = ediv;
            memcpy(p.central_id.rand, rand, 8);
            send(p);
        }

        if(pairing.resp_dist & SMP_DIST_ID)
        {
            irk    = le("ec0234a357c8ad05341010a60a397d9b");
            p      = {};
            p.code = SMP_IDENTITY_INFO;
            memcpy(p.value, irk.data(), 16);
            send(p);
            p                 = {};
            p.code            = SMP_IDENTITY_ADDRESS;
            p.identity.random = 0;
            memcpy(p.identity.address, identity_address, 6);
            send(p);
        }

        if(pairing.resp_dist & SMP_DIST_SIGN)
        {
            p      = {};
            p.code = SMP_SIGNING_INFO;
            memset(p.value, 0x5A, 16);
            send(p);
        }
    }
};

void fixture_random(void *context, uint8_t *out, size_t length);

/** The central's session, its events and the PDUs between the two. */
struct Pairing : ::testing::Test
{
    lepair                                s{};
    Peripheral                            peripheral;
    Random                                random{5};
    uint64_t                              now = 1000;
    std::vector<std::pair<int, uint32_t>> events;
    std::deque<Bytes>                     to_peripheral;
    std::vector<Bytes>                    sent;  ///< Every PDU the central sent.
    bool                                  encrypt_asked = false;
    Bytes                                 encrypt_key;
    uint16_t                              encrypt_ediv     = 0xFFFF;
    bool                                  encryption_fails = false;
    bool keys_before_event = false;  ///< The peer's keys handed over before the controller's Encryption Change.

    static void send(void *context, const uint8_t *pdu, size_t length)
    {
        auto *t = static_cast<Pairing *>(context);

        t->to_peripheral.emplace_back(pdu, pdu + length);
        t->sent.emplace_back(pdu, pdu + length);
    }

    static void encrypt(void *context, const uint8_t ltk[16], uint16_t ediv, const uint8_t[8])
    {
        auto *t = static_cast<Pairing *>(context);

        t->encrypt_asked = true;
        t->encrypt_key.assign(ltk, ltk + 16);
        t->encrypt_ediv = ediv;
    }

    static void event(void *context, int what, uint32_t value)
    { static_cast<Pairing *>(context)->events.emplace_back(what, value); }

    lepair_ops ops{send, encrypt, event, fixture_random};

    void start(uint8_t io   = SMP_IO_DISPLAY_YES_NO,
               uint8_t auth = SMP_AUTH_BONDING | SMP_AUTH_MITM | SMP_AUTH_SC | SMP_AUTH_CT2, uint8_t init_dist = 0)
    {
        smp_features request = {io, 0, auth, 16, init_dist, SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN};

        lepair_init(&s, &ops, this, central_address, false, peripheral_address, true);
        lepair_start(&s, now, &request);
    }

    /** Carries the PDUs both ways until neither has more, encrypting when asked. */
    void run()
    {
        for(int guard = 0; guard < 1000; guard++)
        {
            if(!to_peripheral.empty())
            {
                Bytes pdu = to_peripheral.front();

                to_peripheral.pop_front();
                peripheral.receive(pdu);
                continue;
            }

            if(!peripheral.outbox.empty())
            {
                Bytes pdu = peripheral.outbox.front();

                peripheral.outbox.pop_front();
                now += 10;
                lepair_receive(&s, now, pdu.data(), pdu.size());
                continue;
            }

            if(encrypt_asked)
            {
                encrypt_asked = false;

                if(encryption_fails)
                {
                    lepair_encrypted(&s, now, 0x06, false);
                    continue;
                }

                ASSERT_EQ(encrypt_key, peripheral.ltk);
                peripheral.encrypted();

                // As with an iPhone: its keys, sent once the link is encrypted, come before the controller's event.
                while(keys_before_event && !peripheral.outbox.empty())
                {
                    Bytes pdu = peripheral.outbox.front();

                    peripheral.outbox.pop_front();
                    lepair_receive(&s, now, pdu.data(), pdu.size());
                }

                lepair_encrypted(&s, now, 0, true);
                continue;
            }

            return;
        }

        FAIL() << "the PDUs never stopped";
    }

    int last_event() const { return events.empty() ? 0 : events.back().first; }

    uint8_t last_failure_sent() const
    {
        for(auto i = sent.rbegin(); i != sent.rend(); ++i)
            if((*i)[0] == SMP_PAIRING_FAILED) return (*i)[1];

        return 0;
    }
};

// The session draws its random numbers from its context: the fixture, whose own source is random.
void fixture_random(void *context, uint8_t *out, size_t length)
{ static_cast<Pairing *>(context)->random.fill(out, length); }
}  // namespace

TEST_F(Pairing, SecureConnectionsNumericComparison)
{
    start();
    run();

    ASSERT_EQ(s.state, LEPAIR_USER_CONFIRM);
    ASSERT_EQ(last_event(), LEPAIR_EVENT_COMPARE);
    // Both sides show the same six digits.
    EXPECT_EQ(events.back().second, peripheral.number % 1000000);
    EXPECT_LT(events.back().second, 1000000u);
    EXPECT_TRUE(s.pairing.secure_connections);
    EXPECT_TRUE(s.pairing.ct2 == false);  // The peripheral did not set CT2.

    lepair_confirm(&s, now, true);
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(last_event(), LEPAIR_EVENT_DONE);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), peripheral.ltk);
    EXPECT_EQ(s.bond.ediv, 0);
    EXPECT_EQ(s.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_SECURE);
    EXPECT_EQ(s.bond.key_size, 16);
    EXPECT_EQ(Bytes(s.bond.irk, s.bond.irk + 16), peripheral.irk);
    EXPECT_EQ(Bytes(s.bond.identity, s.bond.identity + 6), Bytes(identity_address, identity_address + 6));
    EXPECT_FALSE(s.bond.identity_random);
    EXPECT_EQ(last_failure_sent(), 0);

    // The secrets are forgotten once done.
    EXPECT_EQ(Bytes(s.dhkey, s.dhkey + 32), Bytes(32, 0));
}

TEST_F(Pairing, KeysBeforeTheEncryptionEvent)
{
    keys_before_event = true;
    start();
    run();
    ASSERT_EQ(s.state, LEPAIR_USER_CONFIRM);
    lepair_confirm(&s, now, true);
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(last_failure_sent(), 0);
    EXPECT_EQ(s.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
    EXPECT_EQ(Bytes(s.bond.irk, s.bond.irk + 16), peripheral.irk);
    EXPECT_EQ(Bytes(s.bond.identity, s.bond.identity + 6), Bytes(identity_address, identity_address + 6));
    EXPECT_EQ(s.early_count, 0);
}

TEST_F(Pairing, SecureConnectionsJustWorks)
{
    peripheral.io        = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.auth      = SMP_AUTH_BONDING | SMP_AUTH_SC;
    peripheral.resp_dist = SMP_DIST_ID;
    start();
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    ASSERT_EQ(events.size(), 1u);  // Nothing for the user to do.
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_SECURE);
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), peripheral.ltk);
}

TEST_F(Pairing, SecureConnectionsPasskeyShown)
{
    // A keyboard: DOS64 shows the passkey, the keyboard's user types it.
    peripheral.io = SMP_IO_KEYBOARD_ONLY;
    start();
    ASSERT_EQ(to_peripheral.size(), 1u);
    peripheral.receive(to_peripheral.front());
    to_peripheral.pop_front();
    // The Pairing Response goes to the central, which sends its public key.
    lepair_receive(&s, now, peripheral.outbox.front().data(), peripheral.outbox.front().size());
    peripheral.outbox.pop_front();
    ASSERT_EQ(s.state, LEPAIR_PUBLIC_KEY);
    EXPECT_EQ(s.pairing.method, SMP_METHOD_PASSKEY_RESPONDER_INPUTS);
    peripheral.receive(to_peripheral.front());
    to_peripheral.pop_front();
    lepair_receive(&s, now, peripheral.outbox.front().data(), peripheral.outbox.front().size());
    peripheral.outbox.pop_front();

    ASSERT_EQ(last_event(), LEPAIR_EVENT_DISPLAY);
    EXPECT_LT(events.back().second, 1000000u);
    peripheral.passkey = events.back().second;
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_SECURE);
    EXPECT_EQ(peripheral.round, 20);  // Twenty rounds, a bit each.
}

TEST_F(Pairing, SecureConnectionsPasskeyTyped)
{
    // A device with a display only: it shows the passkey, which DOS64's user types, DOS64 having a keyboard and a
    // display (with DisplayYesNo, neither side could type, and it would be Just Works).
    peripheral.io      = SMP_IO_DISPLAY_ONLY;
    peripheral.passkey = 654321;
    start(SMP_IO_KEYBOARD_DISPLAY);
    run();

    ASSERT_EQ(s.state, LEPAIR_USER_PASSKEY);
    ASSERT_EQ(last_event(), LEPAIR_EVENT_ENTER);
    lepair_passkey(&s, now, 654321);
    run();
    ASSERT_EQ(s.state, LEPAIR_DONE);
}

TEST_F(Pairing, SecureConnectionsWrongPasskey)
{
    peripheral.io      = SMP_IO_DISPLAY_ONLY;
    peripheral.passkey = 654321;
    start(SMP_IO_KEYBOARD_DISPLAY);
    run();
    lepair_passkey(&s, now, 123456);
    run();

    ASSERT_EQ(s.state, LEPAIR_FAILED);
    // The peripheral saw the first round's confirm value fail.
    EXPECT_EQ(events.back().first, LEPAIR_EVENT_FAILED);
    EXPECT_EQ(events.back().second, LEPAIR_FAILED_PEER | SMP_ERR_CONFIRM_VALUE_FAILED);
}

TEST_F(Pairing, NumericComparisonRefused)
{
    start();
    run();
    lepair_confirm(&s, now, false);

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(last_failure_sent(), SMP_ERR_NUMERIC_COMPARISON_FAILED);
    EXPECT_EQ(events.back().second, (uint32_t)SMP_ERR_NUMERIC_COMPARISON_FAILED);

    // The peripheral's user refusing: it fails the pairing at the DHKey check.
    Pairing::events.clear();
}

TEST_F(Pairing, NumericComparisonRefusedByPeer)
{
    peripheral.accept = false;
    start();
    run();
    lepair_confirm(&s, now, true);
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(events.back().second, LEPAIR_FAILED_PEER | SMP_ERR_NUMERIC_COMPARISON_FAILED);
}

TEST_F(Pairing, WrongDhkeyCheck)
{
    peripheral.io           = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.tamper_check = true;
    start();
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(last_failure_sent(), SMP_ERR_DHKEY_CHECK_FAILED);
    EXPECT_FALSE(encrypt_asked);
}

TEST_F(Pairing, PublicKeyOffTheCurve)
{
    peripheral.bad_key = true;
    start();
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(last_failure_sent(), SMP_ERR_DHKEY_CHECK_FAILED);
}

TEST_F(Pairing, PublicKeyReflected)
{
    peripheral.reflect_key = true;
    start();
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(last_failure_sent(), SMP_ERR_DHKEY_CHECK_FAILED);
}

TEST_F(Pairing, LegacyJustWorks)
{
    peripheral.io       = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.auth     = SMP_AUTH_BONDING;  // No Secure Connections: legacy pairing.
    peripheral.key_size = 10;
    start();
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_FALSE(s.pairing.secure_connections);
    // The STK, cut to ten bytes, encrypted the link; the LTK kept is the one distributed.
    EXPECT_EQ(Bytes(encrypt_key.begin() + 10, encrypt_key.end()), Bytes(6, 0));
    EXPECT_EQ(Bytes(s.bond.ltk, s.bond.ltk + 16), peripheral.distributed_ltk);
    EXPECT_EQ(s.bond.ediv, 0x2468);
    EXPECT_EQ(Bytes(s.bond.rand, s.bond.rand + 8), Bytes(peripheral.rand, peripheral.rand + 8));
    EXPECT_EQ(s.bond.key_size, 10);
    EXPECT_EQ(s.bond.ltk_flags, 0);
    EXPECT_EQ(s.bond.keys, BT_BOND_LTK | BT_BOND_IRK | BT_BOND_IDENTITY);
}

TEST_F(Pairing, LegacyPasskeyShown)
{
    peripheral.io   = SMP_IO_KEYBOARD_ONLY;
    peripheral.auth = SMP_AUTH_BONDING | SMP_AUTH_MITM;
    // The peripheral learns the passkey from the event, before its confirm value: the test gives it in its receive.
    start();
    peripheral.receive(to_peripheral.front());
    to_peripheral.pop_front();
    lepair_receive(&s, now, peripheral.outbox.front().data(), peripheral.outbox.front().size());
    peripheral.outbox.pop_front();

    ASSERT_EQ(events.front().first, LEPAIR_EVENT_DISPLAY);
    peripheral.passkey = events.front().second;
    smp_passkey_value(peripheral.passkey, peripheral.tk);
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(s.bond.ltk_flags, BT_LTK_AUTHENTICATED);
}

TEST_F(Pairing, LegacyPasskeyTyped)
{
    peripheral.io      = SMP_IO_DISPLAY_ONLY;
    peripheral.auth    = SMP_AUTH_BONDING | SMP_AUTH_MITM;
    peripheral.passkey = 1;
    start(SMP_IO_KEYBOARD_DISPLAY);
    run();

    ASSERT_EQ(s.state, LEPAIR_USER_PASSKEY);
    EXPECT_TRUE(peripheral.passkey_shown);
    lepair_passkey(&s, now, 1);
    run();
    ASSERT_EQ(s.state, LEPAIR_DONE);
}

TEST_F(Pairing, LegacyConfirmFromSampleData)
{
    // 2.2.3's example: the Pairing Request 0x07071000000101 and Response 0x05000800000302 (legacy, no MITM: Just
    // Works, TK 0), the initiator's address A1A2A3A4A5A6 random and the responder's B1B2B3B4B5B6 public, and the
    // Mrand 5783D52156AD6F0E6388274EC6702EE0: the Mconfirm sent is c1's 1E1E3FEF878988EAD2A74DC5BEF13B86.
    const Bytes ia = le("A1A2A3A4A5A6"), ra = le("B1B2B3B4B5B6");
    const Bytes response = le("05000800000302");

    random.queue(le("5783D52156AD6F0E6388274EC6702EE0"));
    lepair_init(&s, &ops, this, ia.data(), true, ra.data(), false);

    smp_features request = {SMP_IO_DISPLAY_YES_NO, 0, 0, 16, 7, 7};

    lepair_start(&s, now, &request);
    ASSERT_EQ(sent.back(), le("07071000000101"));
    lepair_receive(&s, now, response.data(), response.size());

    ASSERT_EQ(s.state, LEPAIR_CONFIRM);
    Bytes expected = le("1E1E3FEF878988EAD2A74DC5BEF13B86");

    expected.insert(expected.begin(), SMP_PAIRING_CONFIRM);
    EXPECT_EQ(sent.back(), expected);
}

TEST_F(Pairing, LegacyStkFromSampleData)
{
    // 2.2.4's example: s1 of TK 0, r1 000F0E0D0C0B0A091122334455667788 (Srand) and r2
    // 010203040506070899AABBCCDDEEFF00 (Mrand) is 9a1fe1f0e8b0f49b5b4216ae796da062, the key the link is encrypted with.
    peripheral.io   = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.auth = SMP_AUTH_BONDING;
    random.queue(le("010203040506070899AABBCCDDEEFF00"));
    peripheral.random.queue(le("000F0E0D0C0B0A091122334455667788"));
    start();
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(encrypt_key, le("9a1fe1f0e8b0f49b5b4216ae796da062"));
    EXPECT_EQ(encrypt_ediv, 0);
}

TEST_F(Pairing, CentralDistributesWhatIsAsked)
{
    // Asked for its keys, DOS64 sends them after the peripheral's (3.6.1): EncKey's two, IdKey's two, SignKey's one.
    peripheral.io        = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.auth      = SMP_AUTH_BONDING;
    peripheral.init_dist = SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN;
    start(SMP_IO_DISPLAY_YES_NO, SMP_AUTH_BONDING | SMP_AUTH_SC, SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN);
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);

    std::vector<uint8_t> last;

    for(size_t i = sent.size() - 5; i < sent.size(); i++) last.push_back(sent[i][0]);

    EXPECT_EQ(last, (std::vector<uint8_t>{SMP_ENCRYPTION_INFO, SMP_CENTRAL_ID, SMP_IDENTITY_INFO, SMP_IDENTITY_ADDRESS,
                                          SMP_SIGNING_INFO}));
    // Its identity address is its public one.
    EXPECT_EQ(Bytes(sent[sent.size() - 2].begin() + 2, sent[sent.size() - 2].end()),
              Bytes(central_address, central_address + 6));
}

TEST_F(Pairing, PeerRefuses)
{
    peripheral.fail_request = true;
    start();
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(events.back().second, LEPAIR_FAILED_PEER | SMP_ERR_PAIRING_NOT_SUPPORTED);
    // Nothing answers a Pairing Failed.
    EXPECT_EQ(sent.size(), 1u);
}

TEST_F(Pairing, Timeout)
{
    peripheral.silent = true;
    start();
    run();

    lepair_tick(&s, now + LEPAIR_TIMEOUT - 1);
    EXPECT_EQ(s.state, LEPAIR_FEATURES);
    lepair_tick(&s, now + LEPAIR_TIMEOUT);
    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(events.back().second, (uint32_t)LEPAIR_FAILED_TIMEOUT);
    // No command goes after a timeout.
    EXPECT_EQ(sent.size(), 1u);

    // A PDU coming late is not taken.
    const Bytes response = {SMP_PAIRING_RESPONSE, 3, 0, 1, 16, 0, 3};

    lepair_receive(&s, now, response.data(), response.size());
    EXPECT_EQ(sent.size(), 1u);
}

TEST_F(Pairing, EncryptionFails)
{
    peripheral.io    = SMP_IO_NO_INPUT_OUTPUT;
    encryption_fails = true;
    start();
    run();

    EXPECT_EQ(s.state, LEPAIR_FAILED);
    EXPECT_EQ(events.back().second, LEPAIR_FAILED_ENCRYPTION | 0x06u);
}

TEST_F(Pairing, LegacyJustWorksWithKeysNotAskedFor)
{
    // As a Razer Kraken Kitty V2 BT's LE side answers: no input or output, bonding without Secure Connections, and keys
    // both ways though the central asked for none of its own.
    peripheral.io        = SMP_IO_NO_INPUT_OUTPUT;
    peripheral.auth      = SMP_AUTH_BONDING;
    peripheral.init_dist = SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN;
    start();
    run();

    ASSERT_EQ(s.state, LEPAIR_DONE);
    EXPECT_EQ(last_failure_sent(), 0);
    EXPECT_FALSE(s.pairing.secure_connections);
    EXPECT_EQ(s.pairing.init_dist, 0);
    EXPECT_TRUE(s.bond.keys & BT_BOND_LTK);
}

TEST_F(Pairing, UnaskedKeysAndOutOfPlaceCommands)
{
    start();

    // A Pairing Response that answers keys it was not asked for: those of both the request and the response are kept.
    const Bytes greedy = {SMP_PAIRING_RESPONSE, SMP_IO_NO_INPUT_OUTPUT, 0, SMP_AUTH_BONDING, 16, 0x08, 0x07};

    lepair_receive(&s, now, greedy.data(), greedy.size());
    EXPECT_EQ(last_failure_sent(), 0);
    EXPECT_NE(s.state, LEPAIR_FAILED);
    EXPECT_EQ(s.pairing.init_dist, 0);
    EXPECT_EQ(s.pairing.resp_dist, SMP_DIST_ENC | SMP_DIST_ID | SMP_DIST_SIGN);

    // A Pairing Random where the Response was waited for.
    sent.clear();
    start();

    const Bytes random_pdu(17, SMP_PAIRING_RANDOM);

    lepair_receive(&s, now, random_pdu.data(), random_pdu.size());
    EXPECT_EQ(last_failure_sent(), SMP_ERR_UNSPECIFIED);

    // A malformed command is answered with Invalid Parameters; a Security Request during pairing is passed over.
    sent.clear();
    start();

    const Bytes security  = {SMP_SECURITY_REQUEST, SMP_AUTH_BONDING};
    const Bytes short_pdu = {SMP_PAIRING_RESPONSE, 3, 0};

    lepair_receive(&s, now, security.data(), security.size());
    EXPECT_EQ(s.state, LEPAIR_FEATURES);
    lepair_receive(&s, now, short_pdu.data(), short_pdu.size());
    EXPECT_EQ(last_failure_sent(), SMP_ERR_INVALID_PARAMETERS);
}

TEST_F(Pairing, KeysKeptInTheFileAndAddressesResolved)
{
    // The keys of a pairing go into BLUETOOTH.INI as the kernel keeps them, come back the same, and recognise the
    // device under a resolvable private address made from its IRK, as it advertises after.
    start();
    run();
    lepair_confirm(&s, now, true);
    run();
    ASSERT_EQ(s.state, LEPAIR_DONE);

    bt_bond bond = s.bond;

    memcpy(bond.address, bond.identity, 6);
    memcpy(bond.controller, central_address, 6);
    strcpy(bond.name, "Find Me");
    bond.kind = 2;  // A phone.

    size_t      size = bt_keys_write(&bond, 1, nullptr, 0);
    std::string text(size, '\0');

    ASSERT_EQ(bt_keys_write(&bond, 1, text.data(), size), size);

    bt_bond read[2]{};

    ASSERT_EQ(bt_keys_parse(text.data(), text.size(), read, 2), 1);
    EXPECT_EQ(Bytes(read[0].ltk, read[0].ltk + 16), Bytes(bond.ltk, bond.ltk + 16));
    EXPECT_EQ(Bytes(read[0].irk, read[0].irk + 16), peripheral.irk);
    EXPECT_EQ(read[0].keys, bond.keys);
    EXPECT_EQ(read[0].ltk_flags, BT_LTK_AUTHENTICATED | BT_LTK_SECURE);
    EXPECT_EQ(read[0].key_size, 16);
    EXPECT_STREQ(read[0].name, "Find Me");

    // An RPA: prand's two top bits 01, its hash ah(IRK, prand) below it.
    uint8_t rpa[6] = {0, 0, 0, 0x5A, 0x3C, 0x4F};

    ASSERT_TRUE(smp_ah(read[0].irk, rpa + 3, rpa));
    EXPECT_TRUE(bt_address_resolvable(rpa));
    EXPECT_EQ(bt_keys_resolve(read, 1, central_address, rpa), 0);
    EXPECT_EQ(bt_keys_find(read, 1, central_address, identity_address), 0);

    // Another controller's bond is not this one's.
    const uint8_t other[6] = {9, 9, 9, 9, 9, 9};

    EXPECT_EQ(bt_keys_resolve(read, 1, other, rpa), -1);
    rpa[0] ^= 1;
    EXPECT_EQ(bt_keys_resolve(read, 1, central_address, rpa), -1);
}