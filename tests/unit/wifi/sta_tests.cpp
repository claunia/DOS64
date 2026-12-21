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
 * @file sta_tests.cpp
 * @brief Tests of the 802.11 layer's station: joining an open network and a WPA2-Personal one against a test access
 * point, which reckons its keys with mbedTLS itself; the 4-way and group key handshakes, the data path, and the
 * timeouts and failures of each step; and the keys given to a device that does CCMP itself (keys.c): its data frames
 * decrypted and encrypted by the device, the management frames by the station, a key the device refuses, the group
 * key handshake's new keys, and the keys taken out as the station leaves.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <dos64/driver.h>
#include <mbedtls/md.h>
#include <mbedtls/nist_kw.h>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
const uint8_t router[6]  = {0x00, 0x11, 0x22, 0x33, 0x44, 0x56};
const uint8_t all[6]     = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

using bytes_t = std::vector<uint8_t>;

/** The station with the kernel's side played: what it sends and delivers is kept. */
struct Station
{
    wifi_sta                 sta;
    std::vector<bytes_t>     sent;
    std::vector<bytes_t>     delivered;
    std::vector<std::string> log;
    uint8_t                  next_random = 0x40;

    Station()
    {
        wifi_sta_ops ops = {this, send, deliver, logged, random};

        wifi_sta_init(&sta, &ops, station, nullptr, 0);
    }

    static void send(void *context, const uint8_t *frame, size_t length, unsigned)
    { static_cast<Station *>(context)->sent.emplace_back(frame, frame + length); }

    static void deliver(void *context, const uint8_t *frame, size_t length)
    { static_cast<Station *>(context)->delivered.emplace_back(frame, frame + length); }

    static void logged(void *context, const char *line) { static_cast<Station *>(context)->log.emplace_back(line); }

    static void random(void *context, uint8_t *buffer, size_t length)
    {
        for(size_t i = 0; i < length; i++) buffer[i] = static_cast<Station *>(context)->next_random++;
    }

    void receive(bytes_t frame, uint64_t now) { wifi_sta_receive(&sta, frame.data(), frame.size(), -40, now); }

    bool logged_line(const std::string &part) const
    {
        for(const auto &line : log)
            if(line.find(part) != std::string::npos) return true;

        return false;
    }
};

const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};

/** The test network: HomeNet on channel 6, with @p security and its RSN element. */
wifi_bss network(uint16_t security, const bytes_t &rsn_element = {})
{
    wifi_bss b = {};

    std::memcpy(b.bssid, home, 6);
    std::memcpy(b.ssid, "HomeNet", 7);
    b.ssid_length  = 7;
    b.channel      = 6;
    b.signal       = -45;
    b.interval     = 100;
    b.capabilities = uint16_t(0x0401 | (security ? 0x0010 : 0));
    b.security     = security;
    std::memcpy(b.rates, rates, sizeof(rates));
    b.rate_count = sizeof(rates);
    std::memcpy(b.rsn, rsn_element.data(), rsn_element.size());
    b.rsn_length = uint8_t(rsn_element.size());
    return b;
}

/** The WPA2/WPA3 transition network's RSN element: PSK and SAE, management frame protection capable. */
bytes_t transition_rsn()
{
    auto e = rsn({2, 8});

    e[e.size() - 2] = 0x80;
    return e;
}

const uint16_t wpa2_wpa3 = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK | DOS64_WIFI_SECURITY_SAE;

/** A management frame from the access point to the station: its subtype and body. */
bytes_t management(uint8_t subtype, const bytes_t &body, const uint8_t *to = station)
{
    bytes_t f = {uint8_t(subtype << 4), 0x00, 0x3A, 0x01};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), {0x10, 0x00});
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

bytes_t auth_response(uint16_t status) { return management(11, {0, 0, 2, 0, uint8_t(status), uint8_t(status >> 8)}); }

bytes_t assoc_response(uint16_t status)
{ return management(1, {0x11, 0x04, uint8_t(status), uint8_t(status >> 8), 0x01, 0xC0, 0x01, 0x02, 0x82, 0x84}); }

bytes_t deauth(uint16_t reason, uint8_t subtype = 12) { return management(subtype, {uint8_t(reason), 0}); }

/** A data frame from the access point, From DS, with LLC/SNAP and @p type before @p payload. */
bytes_t data_frame(const uint8_t *to, const uint8_t *from, uint16_t type, const bytes_t &payload)
{
    bytes_t f = {0x08, 0x02, 0x00, 0x00};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), from, from + 6);
    f.insert(f.end(), {0x40, 0x02});
    f.insert(f.end(), {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, uint8_t(type >> 8), uint8_t(type)});
    f.insert(f.end(), payload.begin(), payload.end());
    return f;
}

/** Encrypts a data frame of 24 bytes of header with CCMP: the packet number and key ID given. */
bytes_t encrypt(bytes_t f, const uint8_t *tk, uint64_t pn, unsigned index)
{
    size_t plain = f.size() - 24;

    f.insert(f.begin() + 24, WIFI_CCMP_HEADER, 0);
    f.resize(f.size() + WIFI_CCMP_MIC);
    EXPECT_EQ(wifi_ccmp_encrypt(tk, pn, index, f.data(), 24, plain), f.size());
    return f;
}

/** The access point's side of WPA2-Personal, its keys reckoned with mbedTLS here rather than the layer's code. */
struct AccessPoint
{
    uint8_t pmk[32];
    uint8_t anonce[32];
    uint8_t kck[16], kek[16], tk[16];
    uint8_t gtk[16];

    static void hmac(const uint8_t *key, size_t key_length, const bytes_t &data, uint8_t out[20])
    {
        ASSERT_EQ(
            mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA1), key, key_length, data.data(), data.size(), out),
            0);
    }

    /** The PTK, PRF-384, of the station's SNonce. */
    void derive(const uint8_t *snonce)
    {
        const char label[] = "Pairwise key expansion";
        bytes_t    input(label, label + sizeof(label));  // With its null.
        bool       aa_first = std::memcmp(home, station, 6) < 0;
        bool       a_first  = std::memcmp(anonce, snonce, 32) < 0;

        input.insert(input.end(), aa_first ? home : station, (aa_first ? home : station) + 6);
        input.insert(input.end(), aa_first ? station : home, (aa_first ? station : home) + 6);
        input.insert(input.end(), a_first ? anonce : snonce, (a_first ? anonce : snonce) + 32);
        input.insert(input.end(), a_first ? snonce : anonce, (a_first ? snonce : anonce) + 32);
        input.push_back(0);

        uint8_t out[60];

        for(uint8_t i = 0; i < 3; i++)
        {
            input.back() = i;
            hmac(pmk, 32, input, out + 20 * i);
        }

        std::memcpy(kck, out, 16);
        std::memcpy(kek, out + 16, 16);
        std::memcpy(tk, out + 32, 16);
    }

    /** An EAPOL-Key frame of the authenticator, its MIC by the KCK when @p info asks for one. */
    bytes_t key_frame(uint16_t info, uint64_t replay, const uint8_t *nonce, const bytes_t &data, uint64_t rsc = 0)
    {
        bytes_t f = {2, 3, 0, 0, 2, uint8_t(info >> 8), uint8_t(info), 0, 16};

        for(int i = 7; i >= 0; i--) f.push_back(uint8_t(replay >> (8 * i)));

        f.insert(f.end(), nonce ? nonce : anonce, (nonce ? nonce : anonce) + 32);
        f.insert(f.end(), 16, 0);  // IV.

        for(int i = 0; i < 8; i++) f.push_back(uint8_t(rsc >> (8 * i)));

        f.insert(f.end(), 8 + 16, 0);  // Reserved, MIC.
        f.push_back(uint8_t(data.size() >> 8));
        f.push_back(uint8_t(data.size()));
        f.insert(f.end(), data.begin(), data.end());
        f[2] = uint8_t((f.size() - 4) >> 8);
        f[3] = uint8_t(f.size() - 4);

        if(info & WIFI_KEY_INFO_MIC)
        {
            uint8_t mic[20];

            hmac(kck, 16, f, mic);
            std::memcpy(f.data() + WIFI_EAPOL_MIC_AT, mic, 16);
        }

        return f;
    }

    /** Key data wrapped with the KEK: padded with 0xDD and zeros to 8 bytes, 16 at least. */
    bytes_t wrap(bytes_t data)
    {
        if(data.size() % 8 || data.size() < 16)
        {
            data.push_back(0xDD);

            while(data.size() % 8 || data.size() < 16) data.push_back(0);
        }

        mbedtls_nist_kw_context kw;
        bytes_t                 out(data.size() + 8);
        size_t                  written = 0;

        mbedtls_nist_kw_init(&kw);
        EXPECT_EQ(mbedtls_nist_kw_setkey(&kw, MBEDTLS_CIPHER_ID_AES, kek, 128, 1), 0);
        EXPECT_EQ(
            mbedtls_nist_kw_wrap(&kw, MBEDTLS_KW_MODE_KW, data.data(), data.size(), out.data(), &written, out.size()),
            0);
        mbedtls_nist_kw_free(&kw);
        return out;
    }

    /** The GTK KDE of key @p index. */
    bytes_t gtk_kde(unsigned index)
    {
        bytes_t kde = {0xDD, 22, 0x00, 0x0F, 0xAC, 1, uint8_t(index), 0};

        kde.insert(kde.end(), gtk, gtk + 16);
        return kde;
    }

    bool mic_ok(bytes_t eapol)
    {
        uint8_t given[16], mic[20];

        std::memcpy(given, eapol.data() + WIFI_EAPOL_MIC_AT, 16);
        std::memset(eapol.data() + WIFI_EAPOL_MIC_AT, 0, 16);
        hmac(kck, 16, eapol, mic);
        return std::memcmp(given, mic, 16) == 0;
    }
};

/** The EAPOL frame in a frame the station sent: its data frame checked, decrypted with @p tk when protected. */
bytes_t eapol_of(bytes_t frame, const uint8_t *tk = nullptr)
{
    EXPECT_GE(frame.size(), 32u);
    EXPECT_EQ(frame[0], 0x08);
    EXPECT_EQ(frame[1] & 0x01, 0x01);
    EXPECT_EQ(std::memcmp(frame.data() + 4, home, 6), 0);
    EXPECT_EQ(std::memcmp(frame.data() + 10, station, 6), 0);
    EXPECT_EQ(std::memcmp(frame.data() + 16, home, 6), 0);

    size_t at = 24;

    if(frame[1] & 0x40)
    {
        size_t plain = 0;

        EXPECT_NE(tk, nullptr);
        EXPECT_TRUE(tk && wifi_ccmp_decrypt(tk, frame.data(), frame.size(), 24, &plain));
        frame.resize(24 + WIFI_CCMP_HEADER + plain);
        at += WIFI_CCMP_HEADER;
    }
    else
        EXPECT_EQ(tk, nullptr);

    EXPECT_EQ(hex(frame.data() + at, 8), "aaaa03000000888e");
    return bytes_t(frame.begin() + long(at + 8), frame.end());
}

/** Joins the network up to its 4-way handshake, as the access point answers. */
void associate(Station &s, const wifi_bss &bss, const uint8_t *pmk)
{
    s.sent.clear();
    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, pmk, nullptr, 0, 0), DOS64_WIFI_FAIL_NONE);
    ASSERT_EQ(s.sent.size(), 1u);
    s.receive(auth_response(0), 10);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    ASSERT_EQ(s.sent.size(), 2u);
    s.receive(assoc_response(0), 20);
}

TEST(WifiStation, OpenNetwork)
{
    Station  s;
    wifi_bss bss = network(0);

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_NONE);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(s.sent[0][0], 0xB0);

    s.receive(auth_response(0), 10);
    ASSERT_EQ(s.sent.size(), 2u);

    // The association request: no privacy, no RSN element, the network's twelve rates.
    const bytes_t &assoc = s.sent[1];

    EXPECT_EQ(assoc[0], 0x00);
    EXPECT_EQ(hex(assoc.data() + 24, 4), "01040a00");
    EXPECT_EQ(assoc.size(), 24u + 4 + 9 + 10 + 6);

    s.receive(assoc_response(0), 20);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    EXPECT_TRUE(wifi_sta_connected(&s.sta));
    EXPECT_EQ(s.sta.aid, 1);
    EXPECT_EQ(s.sta.data_rate, 48);

    // Data both ways, in the clear.
    s.receive(data_frame(station, router, 0x0800, {0x45, 0x00}), 30);
    ASSERT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(hex(s.delivered[0].data(), s.delivered[0].size()), "020000000001001122334456080045"
                                                                 "00");

    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x06, 1, 2, 3});

    size_t n = wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out));

    ASSERT_EQ(n, 24u + 8 + 3);
    EXPECT_EQ(out[1], 0x01);
    EXPECT_EQ(hex(out + 24, 11), "aaaa0300000008060102"
                                 "03");
}

TEST(WifiStation, FourWayHandshakeAndData)
{
    Station     s;
    AccessPoint ap;
    wifi_bss    bss = network(wpa2_wpa3, transition_rsn());

    ASSERT_TRUE(wifi_pmk("correct horse", 13, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));

    for(int i = 0; i < 32; i++) ap.anonce[i] = uint8_t(0x90 + i);
    for(int i = 0; i < 16; i++) ap.gtk[i] = uint8_t(0x30 + i);

    associate(s, bss, ap.pmk);

    // The association request asked for CCMP and PSK, with privacy, and protected management frames, as the network
    // is capable of them.
    const bytes_t &assoc = s.sent[1];
    uint8_t        ours[WIFI_RSN_STA_MAX];

    ASSERT_EQ(wifi_rsn_build(ours, WIFI_AKM_PSK, WIFI_RSN_CAPABILITY_MFPC, false), 22u);
    EXPECT_EQ(hex(ours, 22), "30140100000fac040100000fac040100000fac028000");
    EXPECT_TRUE(s.sta.pmf);
    EXPECT_EQ(hex(assoc.data() + 24, 2), "1104");
    EXPECT_EQ(hex(assoc.data() + assoc.size() - 22, 22), hex(ours, 22));
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_HANDSHAKE);
    EXPECT_FALSE(wifi_sta_connected(&s.sta));

    // Message 1: the ANonce, no MIC.
    s.receive(
        data_frame(station, home, 0x888E,
                   ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1, nullptr, {})),
        30);
    ASSERT_EQ(s.sent.size(), 3u);

    bytes_t        m2 = eapol_of(s.sent[2]);
    wifi_eapol_key k2;

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    EXPECT_EQ(k2.info, 0x010A);
    EXPECT_EQ(k2.replay, 1u);
    EXPECT_EQ(k2.key_length, 0);
    ASSERT_EQ(k2.data_length, 22);
    EXPECT_EQ(std::memcmp(k2.data, ours, 22), 0);

    ap.derive(k2.nonce);
    EXPECT_TRUE(ap.mic_ok(m2));

    // Message 3: the RSN element the network beacons, and the GTK as key 1, wrapped.
    bytes_t key_data = transition_rsn() + ap.gtk_kde(1);
    bytes_t m3 =
        ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                         WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                     2, nullptr, ap.wrap(key_data), 5);

    s.receive(data_frame(station, home, 0x888E, m3), 40);
    ASSERT_EQ(s.sent.size(), 4u);

    // Message 4, in the clear: the keys were installed after it.
    bytes_t        m4 = eapol_of(s.sent[3]);
    wifi_eapol_key k4;

    ASSERT_TRUE(wifi_eapol_key_parse(m4.data(), m4.size(), &k4));
    EXPECT_EQ(k4.info, 0x030A);
    EXPECT_EQ(k4.replay, 2u);
    EXPECT_EQ(k4.data_length, 0);
    EXPECT_TRUE(ap.mic_ok(m4));

    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    EXPECT_TRUE(wifi_sta_connected(&s.sta));
    EXPECT_EQ(hex(s.sta.pairwise.tk, 16), hex(ap.tk, 16));
    ASSERT_TRUE(s.sta.group[1].valid);
    EXPECT_EQ(hex(s.sta.group[1].tk, 16), hex(ap.gtk, 16));
    EXPECT_TRUE(s.logged_line("keys installed"));

    // The passphrase's PMK and the keys are never in the log.
    for(const auto &line : s.log)
    {
        EXPECT_EQ(line.find(hex(ap.tk, 4)), std::string::npos);
        EXPECT_EQ(line.find("correct horse"), std::string::npos);
    }

    // A unicast frame, encrypted with the pairwise key, is delivered once: its replay is dropped.
    bytes_t unicast = encrypt(data_frame(station, router, 0x0800, {0x45, 0x00, 0x00}), ap.tk, 1, 0);

    s.receive(unicast, 50);
    ASSERT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(hex(s.delivered[0].data(), s.delivered[0].size()), "0200000000010011223344560800450000");
    s.receive(unicast, 51);
    EXPECT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(s.sta.replays, 1u);

    // A broadcast, with the group key: its packet numbers start after the RSC.
    s.receive(encrypt(data_frame(all, router, 0x0806, {1}), ap.gtk, 4, 1), 52);
    EXPECT_EQ(s.delivered.size(), 1u);
    s.receive(encrypt(data_frame(all, router, 0x0806, {1}), ap.gtk, 6, 1), 53);
    ASSERT_EQ(s.delivered.size(), 2u);
    EXPECT_EQ(hex(s.delivered[1].data(), 6), "ffffffffffff");

    // A frame in the clear, or with a wrong MIC, is not delivered.
    s.receive(data_frame(station, router, 0x0800, {0x45}), 54);
    bytes_t tampered = encrypt(data_frame(station, router, 0x0800, {0x45, 0x01}), ap.tk, 2, 0);

    tampered[35] ^= 1;
    s.receive(tampered, 55);
    EXPECT_EQ(s.delivered.size(), 2u);
    EXPECT_EQ(s.sta.rx_unprotected, 1u);
    EXPECT_EQ(s.sta.decrypt_errors, 1u);

    // The station's frames are encrypted with the pairwise key, from packet number 1.
    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x00, 0x45, 0x00});

    size_t   n = wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out));
    uint64_t pn;
    unsigned index;
    size_t   plain;

    ASSERT_EQ(n, 24u + 8 + 10 + 8);
    EXPECT_EQ(out[1], 0x41);
    ASSERT_TRUE(wifi_ccmp_read_header(out + 24, &pn, &index));
    EXPECT_EQ(pn, 1u);
    ASSERT_TRUE(wifi_ccmp_decrypt(ap.tk, out, n, 24, &plain));
    EXPECT_EQ(hex(out + 32, plain), "aaaa03000000080045"
                                    "00");

    // The group key handshake, encrypted with the pairwise key: key 2 replaces nothing, and is answered.
    for(int i = 0; i < 16; i++) ap.gtk[i] = uint8_t(0xC0 + i);

    bytes_t g1 = ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_ACK | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE |
                                  WIFI_KEY_INFO_ENCRYPTED,
                              3, nullptr, ap.wrap(ap.gtk_kde(2)), 0);

    s.receive(encrypt(data_frame(station, home, 0x888E, g1), ap.tk, 3, 0), 60);
    ASSERT_EQ(s.sent.size(), 5u);

    bytes_t        g2 = eapol_of(s.sent[4], ap.tk);
    wifi_eapol_key k;

    ASSERT_TRUE(wifi_eapol_key_parse(g2.data(), g2.size(), &k));
    EXPECT_EQ(k.info, 0x0302);
    EXPECT_EQ(k.replay, 3u);
    EXPECT_TRUE(ap.mic_ok(g2));
    ASSERT_TRUE(s.sta.group[2].valid);
    EXPECT_EQ(hex(s.sta.group[2].tk, 16), hex(ap.gtk, 16));
    EXPECT_TRUE(s.sta.group[1].valid);

    // Message 3 again, as if message 4 was lost: answered, the keys not installed again.
    uint64_t sent_pn = s.sta.tx_pn;
    bytes_t  again =
        ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                         WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                     4, nullptr, ap.wrap(transition_rsn() + ap.gtk_kde(2)), 0);

    s.receive(encrypt(data_frame(station, home, 0x888E, again), ap.tk, 4, 0), 70);
    ASSERT_EQ(s.sent.size(), 6u);
    EXPECT_GT(s.sta.tx_pn, sent_pn);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // Leaving: a deauthentication, protected with the pairwise key, and the keys forgotten.
    wifi_sta_leave(&s.sta);
    ASSERT_EQ(s.sent.size(), 7u);

    bytes_t leaving = s.sent[6];
    size_t  body    = 0;

    EXPECT_EQ(hex(leaving.data(), 2), "c040");
    ASSERT_TRUE(wifi_ccmp_decrypt(ap.tk, leaving.data(), leaving.size(), 24, &body));
    EXPECT_EQ(hex(leaving.data() + 32, body), "0300");
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_DISCONNECTED);
    EXPECT_FALSE(s.sta.pairwise.valid);
}

/// A device that does CCMP itself (keys.c).

/** A test device with set_key and delete_key: what it was given, and the keys it holds by slot. */
struct Device
{
    dos64_wifi_device           wifi         = {};
    unsigned                    generation   = 1;
    bool                        refuse_group = false;
    bool                        go_away      = false;
    std::vector<dos64_wifi_key> set, deleted;
    bool                        held[5] = {};  ///< The pairwise key, then group keys 0 to 3.

    Device()
    {
        wifi.size       = sizeof(wifi);
        wifi.context    = this;
        wifi.set_key    = set_key;
        wifi.delete_key = delete_key;
    }

    static unsigned slot(const dos64_wifi_key *key) { return key->group ? 1u + key->index : 0u; }

    static int set_key(void *context, const dos64_wifi_key *key)
    {
        auto *d = static_cast<Device *>(context);

        d->set.push_back(*key);

        if(d->go_away) d->generation++;

        if(key->group && d->refuse_group) return -DOS64_E_NOT_SUPPORTED;

        d->held[slot(key)] = true;
        return 0;
    }

    static void delete_key(void *context, const dos64_wifi_key *key)
    {
        auto *d = static_cast<Device *>(context);

        d->deleted.push_back(*key);
        d->held[slot(key)] = false;
    }

    bool install(Station &s) { return wifi_keys_install(&s.sta, &wifi, &generation); }
};

/** A data frame as a device that decrypted it hands it on: its CCMP header kept, its body in the clear, no MIC. */
bytes_t decrypted(bytes_t f, uint64_t pn, unsigned index)
{
    f.insert(f.begin() + 24, WIFI_CCMP_HEADER, 0);
    wifi_ccmp_header(f.data() + 24, pn, index);
    f[1] |= 0x40;
    return f;
}

/** A management frame of the access point's, protected with CCMP and @p tk. */
bytes_t protect(bytes_t f, const uint8_t *tk, uint64_t pn)
{
    size_t body = f.size() - 24;

    f.insert(f.begin() + 24, WIFI_CCMP_HEADER, 0);
    f.resize(f.size() + WIFI_CCMP_MIC);
    EXPECT_EQ(wifi_ccmp_encrypt(tk, pn, 0, f.data(), 24, body), f.size());
    return f;
}

/** Joins the transition network with WPA2-Personal, management frames protected: the keys in the station. */
void connect(Station &s, AccessPoint &ap)
{
    wifi_bss bss = network(wpa2_wpa3, transition_rsn());

    ASSERT_TRUE(wifi_pmk("correct horse", 13, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));

    for(int i = 0; i < 32; i++) ap.anonce[i] = uint8_t(0x90 + i);
    for(int i = 0; i < 16; i++) ap.gtk[i] = uint8_t(0x30 + i);

    associate(s, bss, ap.pmk);
    s.receive(
        data_frame(station, home, 0x888E,
                   ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1, nullptr, {})),
        30);
    ASSERT_EQ(s.sent.size(), 3u);

    wifi_eapol_key k2;
    bytes_t        m2 = eapol_of(s.sent[2]);

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    ap.derive(k2.nonce);
    s.receive(data_frame(station, home, 0x888E,
                         ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL |
                                          WIFI_KEY_INFO_ACK | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE |
                                          WIFI_KEY_INFO_ENCRYPTED,
                                      2, nullptr, ap.wrap(transition_rsn() + ap.gtk_kde(1)), 0)),
              40);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    ASSERT_TRUE(s.sta.pmf);
    s.sent.clear();
}

/** An Ethernet frame of the station's to the router. */
bytes_t outgoing()
{
    bytes_t ethernet(router, router + 6);

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x00, 0x45, 0x00});
    return ethernet;
}

TEST(WifiDeviceKeys, DataByTheDeviceManagementByTheStation)
{
    Station     s;
    AccessPoint ap;
    Device      d;

    connect(s, ap);

    // The new pairwise key waits for the device: a data frame built now would be encrypted twice.
    EXPECT_TRUE(wifi_keys_waiting(&s.sta, &d.wifi));
    ASSERT_TRUE(d.install(s));
    EXPECT_FALSE(wifi_keys_waiting(&s.sta, &d.wifi));

    // The pairwise key for the access point, then group key 1 for every group address, with their bytes.
    ASSERT_EQ(d.set.size(), 2u);
    EXPECT_EQ(d.set[0].cipher, DOS64_WIFI_CIPHER_CCMP);
    EXPECT_EQ(d.set[0].index, 0);
    EXPECT_EQ(d.set[0].group, 0);
    EXPECT_EQ(d.set[0].length, 16);
    EXPECT_EQ(hex(d.set[0].peer, 6), hex(home, 6));
    EXPECT_EQ(hex(d.set[0].key, 16), hex(ap.tk, 16));
    EXPECT_EQ(d.set[1].index, 1);
    EXPECT_EQ(d.set[1].group, 1);
    EXPECT_EQ(hex(d.set[1].peer, 6), "ffffffffffff");
    EXPECT_EQ(hex(d.set[1].key, 16), hex(ap.gtk, 16));
    EXPECT_TRUE(s.sta.pairwise.hardware);
    EXPECT_TRUE(s.sta.group[1].hardware);
    EXPECT_TRUE(s.logged_line("pairwise key 0: installed in the device"));
    EXPECT_TRUE(s.logged_line("group key 1: installed in the device"));

    // Offered once only.
    ASSERT_TRUE(d.install(s));
    EXPECT_EQ(d.set.size(), 2u);

    for(const auto &line : s.log) EXPECT_EQ(line.find(hex(ap.tk, 4)), std::string::npos);

    // Data frames as the device decrypted them: delivered, packet numbers still checked by the station.
    s.receive(decrypted(data_frame(station, router, 0x0800, {0x45, 0x00, 0x00}), 1, 0), 50);
    ASSERT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(hex(s.delivered[0].data(), s.delivered[0].size()), "0200000000010011223344560800450000");
    s.receive(decrypted(data_frame(station, router, 0x0800, {0x45, 0x00, 0x00}), 1, 0), 51);
    EXPECT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(s.sta.replays, 1u);
    s.receive(decrypted(data_frame(all, router, 0x0806, {1}), 1, 1), 52);
    ASSERT_EQ(s.delivered.size(), 2u);
    EXPECT_EQ(hex(s.delivered[1].data(), 6), "ffffffffffff");

    // The station's data frames go with their CCMP header and Protected bit, in the clear and without a MIC, for the
    // device to encrypt.
    bytes_t  ethernet = outgoing();
    uint8_t  out[WIFI_FRAME_MAX];
    size_t   n = wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out));
    uint64_t pn;
    unsigned index;

    ASSERT_EQ(n, 24u + 8 + 10);
    EXPECT_EQ(out[1], 0x41);
    ASSERT_TRUE(wifi_ccmp_read_header(out + 24, &pn, &index));
    EXPECT_EQ(pn, 1u);
    EXPECT_EQ(index, 0u);
    EXPECT_EQ(hex(out + 32, 10), "aaaa0300000008004500");

    // The access point's SA Query request, protected: the device hands management frames on as they came, and the
    // station decrypts it and protects its response itself.
    s.receive(protect(management(13, {8, 0, 0xAB, 0xCD}), ap.tk, 2), 60);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(s.sta.mgmt_protected_rx, 1u);

    bytes_t response = s.sent[0];
    size_t  body     = 0;

    EXPECT_EQ(hex(response.data(), 2), "d040");
    ASSERT_TRUE(wifi_ccmp_decrypt(ap.tk, response.data(), response.size(), 24, &body));
    EXPECT_EQ(hex(response.data() + 32, body), "0801abcd");

    // A management frame as if the device had decrypted it is not taken: its MIC is the station's to check.
    s.receive(decrypted(management(13, {8, 0, 0x12, 0x34}), 3, 0), 70);
    EXPECT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(s.sta.mgmt_protected_rx, 1u);
}

TEST(WifiDeviceKeys, RefusedKeyInSoftware)
{
    Station     s;
    AccessPoint ap;
    Device      d;

    d.refuse_group = true;
    connect(s, ap);
    ASSERT_TRUE(d.install(s));
    ASSERT_EQ(d.set.size(), 2u);
    EXPECT_TRUE(s.sta.pairwise.hardware);
    EXPECT_FALSE(s.sta.group[1].hardware);
    EXPECT_TRUE(s.logged_line("group key 1: the device takes it not (error"));

    // Unicast frames come decrypted by the device; group frames as they were sent, which the station decrypts.
    s.receive(decrypted(data_frame(station, router, 0x0800, {0x45}), 1, 0), 50);
    s.receive(encrypt(data_frame(all, router, 0x0806, {1}), ap.gtk, 1, 1), 51);
    ASSERT_EQ(s.delivered.size(), 2u);

    // One the device would have decrypted, with the group key it does not have, is not taken.
    s.receive(decrypted(data_frame(all, router, 0x0806, {2}), 2, 1), 52);
    EXPECT_EQ(s.delivered.size(), 2u);
    EXPECT_EQ(s.sta.decrypt_errors, 1u);
}

TEST(WifiDeviceKeys, GroupKeyHandshakeReplacesTheDevicesKey)
{
    Station     s;
    AccessPoint ap;
    Device      d;

    connect(s, ap);
    ASSERT_TRUE(d.install(s));
    ASSERT_EQ(d.set.size(), 2u);

    // The group key handshake, decrypted by the device: a new key 1, which replaces the one the device has.
    for(int i = 0; i < 16; i++) ap.gtk[i] = uint8_t(0xC0 + i);

    bytes_t g1 = ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_ACK | WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE |
                                  WIFI_KEY_INFO_ENCRYPTED,
                              3, nullptr, ap.wrap(ap.gtk_kde(1)), 0);

    s.receive(decrypted(data_frame(station, home, 0x888E, g1), 1, 0), 60);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_FALSE(s.sta.group[1].hardware);
    EXPECT_FALSE(wifi_keys_waiting(&s.sta, &d.wifi));

    // Message 2 of 2, for the device to encrypt with the pairwise key: its header and Protected bit, no MIC.
    const bytes_t &g2 = s.sent[0];
    wifi_eapol_key k;

    EXPECT_EQ(g2[1], 0x41);
    EXPECT_EQ(hex(g2.data() + 32, 8), "aaaa03000000888e");
    ASSERT_TRUE(wifi_eapol_key_parse(g2.data() + 40, g2.size() - 40, &k));
    EXPECT_EQ(k.replay, 3u);
    EXPECT_TRUE(ap.mic_ok(bytes_t(g2.begin() + 40, g2.end())));

    // At the next tick, the new key goes to the device, and only it.
    ASSERT_TRUE(d.install(s));
    ASSERT_EQ(d.set.size(), 3u);
    EXPECT_EQ(d.set[2].index, 1);
    EXPECT_EQ(d.set[2].group, 1);
    EXPECT_EQ(hex(d.set[2].key, 16), hex(ap.gtk, 16));
    EXPECT_TRUE(s.sta.group[1].hardware);

    // Its packet numbers start again, from the RSC.
    s.receive(decrypted(data_frame(all, router, 0x0806, {1}), 1, 1), 70);
    EXPECT_EQ(s.delivered.size(), 1u);
}

TEST(WifiDeviceKeys, LeavingTakesTheKeysOut)
{
    Station     s;
    AccessPoint ap;
    Device      d;

    connect(s, ap);
    ASSERT_TRUE(d.install(s));

    // The deauthentication is protected by the station, the device having the pairwise key or not.
    wifi_sta_leave(&s.sta);
    ASSERT_EQ(s.sent.size(), 1u);

    bytes_t leaving = s.sent[0];
    size_t  body    = 0;

    EXPECT_EQ(hex(leaving.data(), 2), "c040");
    ASSERT_TRUE(wifi_ccmp_decrypt(ap.tk, leaving.data(), leaving.size(), 24, &body));

    // Every key is taken out, the pairwise key and group keys 0 to 3, without their bytes.
    ASSERT_TRUE(wifi_keys_delete(&s.sta, &d.wifi, &d.generation));
    ASSERT_EQ(d.deleted.size(), 5u);
    EXPECT_EQ(d.deleted[0].group, 0);
    EXPECT_EQ(hex(d.deleted[0].peer, 6), hex(home, 6));

    for(unsigned i = 1; i < 5; i++)
    {
        EXPECT_EQ(d.deleted[i].group, 1);
        EXPECT_EQ(d.deleted[i].index, i - 1);
        EXPECT_EQ(hex(d.deleted[i].peer, 6), "ffffffffffff");
    }

    for(const auto &key : d.deleted) EXPECT_EQ(hex(key.key, 16), std::string(32, '0'));
    for(bool held : d.held) EXPECT_FALSE(held);
}

TEST(WifiDeviceKeys, DeviceGoneWhileItWaited)
{
    Station     s;
    AccessPoint ap;
    Device      d;

    connect(s, ap);
    d.go_away = true;
    EXPECT_FALSE(d.install(s));
    EXPECT_EQ(d.set.size(), 1u);

    // Without set_key, nothing is offered and the station does CCMP.
    Device none;

    none.wifi.set_key    = nullptr;
    none.wifi.delete_key = nullptr;
    EXPECT_FALSE(wifi_keys_waiting(&s.sta, &none.wifi));
    EXPECT_TRUE(none.install(s));
    EXPECT_TRUE(wifi_keys_delete(&s.sta, &none.wifi, &none.generation));
}

TEST(WifiStation, WrongPassphrase)
{
    // The access point cannot check message 2's MIC, and deauthenticates the station after its retries.
    Station     s;
    AccessPoint ap;
    uint8_t     wrong[32];
    wifi_bss    bss = network(wpa2_wpa3, transition_rsn());

    ASSERT_TRUE(wifi_pmk("correct horse", 13, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));
    ASSERT_TRUE(wifi_pmk("wrong horse!", 12, reinterpret_cast<const uint8_t *>("HomeNet"), 7, wrong));
    std::memset(ap.anonce, 0x77, 32);
    associate(s, bss, wrong);

    for(uint64_t replay = 1; replay <= 3; replay++)
        s.receive(data_frame(station, home, 0x888E,
                             ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, replay,
                                          nullptr, {})),
                  100 * replay);

    ASSERT_EQ(s.sent.size(), 5u);

    bytes_t        m2 = eapol_of(s.sent[2]);
    wifi_eapol_key k2;

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    ap.derive(k2.nonce);
    EXPECT_FALSE(ap.mic_ok(m2));

    s.receive(deauth(15), 1000);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_WRONG_PASSPHRASE);
    EXPECT_EQ(s.sta.reason, 15);
}

TEST(WifiStation, HandshakeTimesOut)
{
    Station  s;
    uint8_t  pmk[32] = {1};
    wifi_bss bss     = network(wpa2_wpa3, transition_rsn());

    associate(s, bss, pmk);

    // Heard all along, as its beacons come.
    s.receive(management(8, bytes_t(12, 0), all), 20 + WIFI_HANDSHAKE_MS - 1);
    wifi_sta_tick(&s.sta, 20 + WIFI_HANDSHAKE_MS - 1);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_HANDSHAKE);
    wifi_sta_tick(&s.sta, 20 + WIFI_HANDSHAKE_MS);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_HANDSHAKE);
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(s.sent[2][0], 0xC0);
}

TEST(WifiStation, Message3WithAnotherRsnElement)
{
    Station     s;
    AccessPoint ap;
    wifi_bss    bss = network(wpa2_wpa3, transition_rsn());

    ASSERT_TRUE(wifi_pmk("correct horse", 13, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));
    std::memset(ap.anonce, 0x55, 32);
    std::memset(ap.gtk, 0x66, 16);
    associate(s, bss, ap.pmk);
    s.receive(
        data_frame(station, home, 0x888E,
                   ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1, nullptr, {})),
        30);

    bytes_t        m2 = eapol_of(s.sent[2]);
    wifi_eapol_key k2;

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    ap.derive(k2.nonce);

    // PSK only: not what the beacons said, as an attacker downgrading the network would make it.
    bytes_t m3 =
        ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                         WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                     2, nullptr, ap.wrap(rsn({2}) + ap.gtk_kde(1)), 0);

    s.receive(data_frame(station, home, 0x888E, m3), 40);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_HANDSHAKE);
    ASSERT_EQ(s.sent.size(), 4u);
    EXPECT_EQ(hex(s.sent[3].data(), 1), "c0");
    EXPECT_EQ(hex(s.sent[3].data() + 24, 2), "1100");
    EXPECT_FALSE(s.sta.pairwise.valid);
}

TEST(WifiStation, Message3WithAWrongMicIsIgnored)
{
    Station     s;
    AccessPoint ap;
    wifi_bss    bss = network(wpa2_wpa3, transition_rsn());

    ASSERT_TRUE(wifi_pmk("correct horse", 13, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));
    std::memset(ap.anonce, 0x55, 32);
    associate(s, bss, ap.pmk);
    s.receive(
        data_frame(station, home, 0x888E,
                   ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1, nullptr, {})),
        30);
    std::memset(ap.kck, 0, 16);

    bytes_t m3 =
        ap.key_frame(WIFI_KEY_INFO_VERSION_2 | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                         WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                     2, nullptr, bytes_t(32, 0), 0);

    s.receive(data_frame(station, home, 0x888E, m3), 40);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_HANDSHAKE);
    EXPECT_EQ(s.sent.size(), 3u);
    EXPECT_TRUE(s.logged_line("MIC wrong"));

    // Then the handshake times out after message 2: the passphrase is wrong.
    s.receive(management(8, bytes_t(12, 0), all), 20 + WIFI_HANDSHAKE_MS);
    wifi_sta_tick(&s.sta, 20 + WIFI_HANDSHAKE_MS);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_WRONG_PASSPHRASE);
}

TEST(WifiStation, AuthenticationRetriesThenGivesUp)
{
    Station  s;
    wifi_bss bss = network(0);

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 1000), DOS64_WIFI_FAIL_NONE);
    wifi_sta_tick(&s.sta, 1000 + WIFI_TRY_MS - 1);
    EXPECT_EQ(s.sent.size(), 1u);
    wifi_sta_tick(&s.sta, 1000 + WIFI_TRY_MS);
    EXPECT_EQ(s.sent.size(), 2u);
    wifi_sta_tick(&s.sta, 1000 + 2 * WIFI_TRY_MS);
    EXPECT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);
    wifi_sta_tick(&s.sta, 1000 + 3 * WIFI_TRY_MS);
    EXPECT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_NO_ANSWER);

    for(const auto &f : s.sent) EXPECT_EQ(f[0], 0xB0);
}

TEST(WifiStation, AssociationRetriesThenGivesUp)
{
    Station  s;
    wifi_bss bss = network(0);

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(auth_response(0), 50);

    for(uint64_t t = 50 + WIFI_TRY_MS; t <= 50 + 3 * WIFI_TRY_MS; t += WIFI_TRY_MS) wifi_sta_tick(&s.sta, t);

    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_NO_ANSWER);
    ASSERT_EQ(s.sent.size(), 5u);  // One authentication, three associations, and a deauthentication.
    EXPECT_EQ(s.sent[3][0], 0x00);
    EXPECT_EQ(s.sent[4][0], 0xC0);
}

TEST(WifiStation, Refusals)
{
    Station  s;
    wifi_bss bss = network(0);

    wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0);
    s.receive(auth_response(1), 10);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_REFUSED);
    EXPECT_EQ(s.sta.status, 1);

    wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0);
    s.receive(auth_response(0), 10);
    s.receive(assoc_response(17), 20);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_REFUSED);
    EXPECT_EQ(s.sta.status, 17);
}

TEST(WifiStation, UnsupportedNetworks)
{
    Station s;
    uint8_t pmk[32] = {};

    wifi_bss wep = network(DOS64_WIFI_SECURITY_WEP);
    EXPECT_EQ(wifi_sta_join(&s.sta, &wep, pmk, nullptr, 0, 0), DOS64_WIFI_FAIL_UNSUPPORTED);

    // WPA3 alone with a passphrase PSK takes but no password for SAE: the passphrase does not suit it.
    wifi_bss sae = network(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE, rsn({8}));
    EXPECT_EQ(wifi_sta_join(&s.sta, &sae, pmk, nullptr, 0, 0), DOS64_WIFI_FAIL_PASSPHRASE);

    // 802.1X alone.
    wifi_bss enterprise = network(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_ENTERPRISE, rsn({1}));
    EXPECT_EQ(wifi_sta_join(&s.sta, &enterprise, pmk, "password", 8, 0), DOS64_WIFI_FAIL_UNSUPPORTED);

    // Protected management frames required, with a group management cipher other than BIP-CMAC-128.
    auto gmac = rsn({2});

    gmac[gmac.size() - 2] = 0xC0;
    gmac.insert(gmac.end(), {0, 0, 0x00, 0x0F, 0xAC, 11});
    gmac[1]      = uint8_t(gmac.size() - 2);
    wifi_bss pmf = network(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK, gmac);
    EXPECT_EQ(wifi_sta_join(&s.sta, &pmf, pmk, nullptr, 0, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
    EXPECT_TRUE(s.logged_line("protected management frames"));

    wifi_bss ht               = network(0);
    ht.rates[ht.rate_count++] = 0xFF;
    EXPECT_EQ(wifi_sta_join(&s.sta, &ht, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_UNSUPPORTED);

    wifi_bss secured = network(wpa2_wpa3, transition_rsn());
    EXPECT_EQ(wifi_sta_join(&s.sta, &secured, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_PASSPHRASE);

    wifi_bss open = network(0);
    EXPECT_EQ(wifi_sta_join(&s.sta, &open, pmk, nullptr, 0, 0), DOS64_WIFI_FAIL_PASSPHRASE);

    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_TRUE(s.sent.empty());
}

TEST(WifiStation, EndedByTheAccessPoint)
{
    Station  s;
    wifi_bss bss = network(0);

    associate(s, bss, nullptr);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // Frames of another network, and to another station, change nothing.
    auto other_deauth = deauth(1);

    std::memcpy(other_deauth.data() + 10, other, 6);
    s.receive(other_deauth, 30);
    s.receive(management(12, {1, 0}, other), 30);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    s.receive(deauth(7, 10), 40);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DISASSOCIATED);
    EXPECT_EQ(s.sta.reason, 7);

    associate(s, bss, nullptr);
    s.receive(deauth(3), 40);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DEAUTHENTICATED);
    EXPECT_EQ(s.sta.reason, 3);
}

TEST(WifiStation, SilentAccessPointIsLost)
{
    Station  s;
    wifi_bss bss = network(0);

    associate(s, bss, nullptr);

    // Ten beacon intervals, 1024 ms: a probe request to the access point.
    wifi_sta_tick(&s.sta, 20 + 1024);
    EXPECT_EQ(s.sent.size(), 2u);
    wifi_sta_tick(&s.sta, 20 + 1025);
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(s.sent[2][0], 0x40);
    EXPECT_EQ(std::memcmp(s.sent[2].data() + 4, home, 6), 0);

    // It answers; then nothing for twenty intervals.
    s.receive(management(5, bytes_t(12, 0)), 1100);
    wifi_sta_tick(&s.sta, 1100 + 2048);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    wifi_sta_tick(&s.sta, 1100 + 2049);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_LOST);
}

/// 802.11n and QoS (D297).

/** The HT Capabilities element's body of a device of two streams: 20/40 MHz, short GI at both, the layer's to mask. */
bytes_t device_ht()
{
    const uint8_t mcs[16] = {0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
    bytes_t       ht(WIFI_HT_CAP);

    wifi_ht_capabilities(ht.data(), 0x11EE, 0x17, mcs);
    return ht;
}

/** HomeNet as an 802.11n network with WMM: its HT elements, WMM's EDCA parameters, its HT selector basic. */
wifi_bss ht_network()
{
    wifi_bss    b = network(0);
    wifi_beacon parsed;
    auto        f =
        beacon(home, 0x0401, ssid("HomeNet") + ds(6) + tim(2) + ht_capabilities() + ht_operation(6) + wmm_parameters());

    EXPECT_TRUE(wifi_parse_beacon(f.data(), f.size(), &parsed));
    b.mhz         = 2437;
    b.ht          = true;
    b.ht_op_valid = true;
    b.wmm         = true;
    b.dtim_period = 2;
    std::memcpy(b.ht_cap, parsed.ht_cap, WIFI_HT_CAP);
    std::memcpy(b.ht_op, parsed.ht_op, WIFI_HT_OP);
    std::memcpy(b.edca, parsed.edca, sizeof(b.edca));
    b.rates[b.rate_count++] = 0xFF;
    return b;
}

/** A QoS data frame from the access point, From DS, TID @p tid, its QoS Control's A-MSDU bit when @p amsdu. */
bytes_t qos_data_frame(const uint8_t *to, uint8_t tid, bool amsdu, const bytes_t &body)
{
    bytes_t f = {0x88, 0x02, 0x00, 0x00};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), router, router + 6);
    f.insert(f.end(), {0x50, 0x02, uint8_t(tid | (amsdu ? 0x80 : 0)), 0x00});
    f.insert(f.end(), body.begin(), body.end());
    return f;
}

TEST(WifiStation, JoinsAnHtNetworkWithQos)
{
    Station s;
    auto    ht = device_ht();

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());

    wifi_bss bss = ht_network();

    associate(s, bss, nullptr);
    EXPECT_TRUE(s.sta.ht);
    EXPECT_TRUE(s.sta.qos);
    EXPECT_TRUE(s.sta.ht_40mhz);
    EXPECT_EQ(s.sta.dtim_period, 2);
    EXPECT_EQ(s.sta.edca[2].txop, 94);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    EXPECT_TRUE(s.logged_line("802.11n: yes, on 20 MHz of the network's 40"));
    EXPECT_TRUE(s.logged_line("its WMM VI: AIFSN 1, CW 7 to 15, TXOP 3008 us"));

    // The association request: the twelve rates, the HT selector left out, the device's HT capabilities without
    // 40 MHz (11EEh less 1042h: 01ACh), and WMM's Information element.
    const bytes_t &assoc = s.sent[1];

    ASSERT_EQ(assoc.size(), 24u + 4 + 9 + 10 + 6 + 28 + 9);
    EXPECT_EQ(hex(assoc.data() + 53, 37), "2d1aac0117ffff000000000000000000000100000000000000000000"
                                          "dd070050f202000100");

    // Data out: QoS data of TID 0, numbered by the station.
    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x06, 1, 2, 3});

    ASSERT_EQ(wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out)), 26u + 8 + 3);
    EXPECT_EQ(hex(out, 26), "88010000021122334455020000000001001122334456"
                            "0000"
                            "0000");
    ASSERT_EQ(wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out)), 26u + 8 + 3);
    EXPECT_EQ(hex(out + 22, 4), "10000000");

    // Data in, QoS, of any TID.
    s.receive(qos_data_frame(station, 5, false, {0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00, 0x45, 0x00}), 30);
    ASSERT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(hex(s.delivered[0].data(), s.delivered[0].size()), "020000000001001122334456080045"
                                                                 "00");

    // An A-MSDU of two subframes, the second to everyone, from another station; 24 bytes each, no padding needed.
    auto amsdu = bytes("020000000001001122334456000a"
                       "aaaa0300000008004501"
                       "ffffffffffff001122334457000a"
                       "aaaa0300000008064502");

    s.receive(qos_data_frame(station, 0, true, amsdu), 40);
    ASSERT_EQ(s.delivered.size(), 3u);
    EXPECT_EQ(hex(s.delivered[1].data(), s.delivered[1].size()), "020000000001001122334456080045"
                                                                 "01");
    EXPECT_EQ(hex(s.delivered[2].data(), s.delivered[2].size()), "ffffffffffff001122334457080645"
                                                                 "02");
    EXPECT_EQ(s.sta.amsdu_rx, 1u);
}

/// Protection that follows the network (D317).

TEST(WifiStation, FollowsTheProtectionOfItsNetworksBeacons)
{
    Station s;
    auto    ht = device_ht();

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());

    wifi_bss bss = ht_network();

    associate(s, bss, nullptr);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    uint8_t     ht_op[WIFI_HT_OP] = {};
    wifi_beacon b                 = {};

    memcpy(ht_op, s.sta.ap_ht_op, WIFI_HT_OP);
    b.bssid                  = bss.bssid;
    b.ht_op                  = ht_op;
    s.sta.ap_erp_valid       = false;
    s.sta.protection_changed = false;

    // The same as the station has: nothing to tell.
    wifi_sta_beacon(&s.sta, &b);
    EXPECT_FALSE(s.sta.protection_changed);

    // A station of 802.11b came: the ERP element asks for protection, the HT Operation tells of stations without HT.
    b.erp_valid = true;
    b.erp       = 0x03;
    ht_op[2]    = uint8_t((ht_op[2] & ~0x17) | 0x13);
    wifi_sta_beacon(&s.sta, &b);
    EXPECT_TRUE(s.sta.protection_changed);
    EXPECT_TRUE(s.sta.ap_erp_valid);
    EXPECT_EQ(s.sta.ap_erp, 0x03);
    EXPECT_EQ(s.sta.ap_ht_op[2] & 0x17, 0x13);
    EXPECT_TRUE(
        s.logged_line("the network's protection changed: ERP element 03 (was none), HT protection 13 (was 04)"));

    // The HT Operation's other bits, its channel and width, are not the beacon's to change.
    uint8_t primary = s.sta.ap_ht_op[0];

    s.sta.protection_changed = false;
    ht_op[0]                 = uint8_t(primary + 4);
    wifi_sta_beacon(&s.sta, &b);
    EXPECT_FALSE(s.sta.protection_changed);
    EXPECT_EQ(s.sta.ap_ht_op[0], primary);

    // Another network's beacon is not looked at.
    uint8_t other[6] = {2, 9, 9, 9, 9, 9};

    b.bssid  = other;
    b.erp    = 0x00;
    ht_op[2] = 0;
    wifi_sta_beacon(&s.sta, &b);
    EXPECT_FALSE(s.sta.protection_changed);

    // The station of 802.11b went: back, and told again.
    b.bssid = bss.bssid;
    wifi_sta_beacon(&s.sta, &b);
    EXPECT_TRUE(s.sta.protection_changed);
    EXPECT_EQ(s.sta.ap_erp, 0x00);
    EXPECT_EQ(s.sta.ap_ht_op[2] & 0x17, 0);
    EXPECT_EQ(s.sta.protection_changes, 2u);
}

/// The rates of each band (D314).

TEST(WifiStation, JoinsAt5GhzWithOfdmRatesAlone)
{
    // A network at 5 GHz on channel 44 that lists CCK's rates beside OFDM's, none of CCK's basic.
    const uint8_t listed[] = {0x02, 0x04, 0x0B, 0x16, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C};
    wifi_bss      bss      = network(0);

    bss.channel = 44;
    bss.mhz     = 5220;
    std::memcpy(bss.rates, listed, sizeof(listed));

    {
        Station s;

        associate(s, bss, nullptr);
        EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
        EXPECT_EQ(s.sta.rate_count, 8);
        EXPECT_EQ(hex(s.sta.rates, 8), "8c129824b048606c");

        // Data at 24 Mbit/s, the fastest the layer fixes, never one of CCK's.
        EXPECT_EQ(s.sta.data_rate, 48);

        // The association request: after the capabilities, the listen interval and the SSID, OFDM's eight rates in
        // Supported Rates, and no Extended Supported Rates.
        const bytes_t &assoc = s.sent[1];

        ASSERT_EQ(assoc.size(), 24u + 4 + 9 + 10);
        EXPECT_EQ(hex(assoc.data() + 37, 10), "01088c129824b048606c");
    }

    // The same list at 2.4 GHz: the twelve, CCK's in Supported Rates.
    {
        Station s;

        bss.channel = 6;
        bss.mhz     = 2437;
        associate(s, bss, nullptr);
        EXPECT_EQ(s.sta.rate_count, 12);

        const bytes_t &assoc = s.sent[1];

        ASSERT_EQ(assoc.size(), 24u + 4 + 9 + 10 + 6);
        EXPECT_EQ(hex(assoc.data() + 37, 16), "010802040b168c12982432"
                                              "04b048606c");
    }

    // A 5 GHz network that makes a CCK rate basic asks for what no station has there.
    {
        Station s;

        bss.channel  = 44;
        bss.mhz      = 5220;
        bss.rates[0] = 0x82;
        EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
        EXPECT_TRUE(s.sent.empty());
    }
}

/// Wider channels and 802.11ac (D304).

/**
 * HomeNet at 5 GHz on channel 44: 40 MHz with 48 above, and with VHT Operation of @p vht_width, 80 MHz of 36 to 48,
 * centred on 42, for 1.
 */
wifi_bss vht_network(uint8_t vht_width, uint8_t segment0 = 42)
{
    wifi_bss    b = network(0);
    wifi_beacon parsed;
    auto f = beacon(home, 0x0401,
                    ssid("HomeNet") + ds(44) + tim(2) + ht_capabilities() + ht_operation(44) + vht_capabilities() +
                        vht_operation(vht_width, segment0) + wmm_parameters());

    EXPECT_TRUE(wifi_parse_beacon(f.data(), f.size(), &parsed));
    EXPECT_NE(parsed.vht_cap, nullptr);
    EXPECT_NE(parsed.vht_op, nullptr);
    b.channel      = 44;
    b.ht           = true;
    b.ht_op_valid  = true;
    b.wmm          = true;
    b.vht          = true;
    b.vht_op_valid = true;
    b.dtim_period  = 2;
    std::memcpy(b.ht_cap, parsed.ht_cap, WIFI_HT_CAP);
    std::memcpy(b.ht_op, parsed.ht_op, WIFI_HT_OP);
    std::memcpy(b.vht_cap, parsed.vht_cap, WIFI_VHT_CAP);
    std::memcpy(b.vht_op, parsed.vht_op, WIFI_VHT_OP);
    std::memcpy(b.edca, parsed.edca, sizeof(b.edca));

    // The OFDM rates, and the HT and VHT selectors basic.
    const uint8_t ofdm[] = {0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C, 0xFF, 0xFE};

    std::memcpy(b.rates, ofdm, sizeof(ofdm));
    b.rate_count = sizeof(ofdm);
    return b;
}

/** The VHT Capabilities element's body of a device of one stream: VHT-MCS 0 to 9, MPDUs of 11454 bytes to mask. */
bytes_t device_vht()
{
    bytes_t vht(WIFI_VHT_CAP);

    wifi_vht_capabilities(vht.data(), 0x03800122, 0xFFFE, 390, 0xFFFE, 390);
    return vht;
}

TEST(WifiStation, ChoosesTheChannelWidth)
{
    uint8_t width, center;

    // 80 MHz of 36 to 48: from any of its channels, but for one whose 40 MHz is not the network's.
    wifi_bss bss = vht_network(1);

    wifi_sta_width(&bss, 44, WIFI_WIDTH_40 | WIFI_WIDTH_80, true, &width, &center);
    EXPECT_EQ(width, 80);
    EXPECT_EQ(center, 42);
    wifi_sta_width(&bss, 44, WIFI_WIDTH_40 | WIFI_WIDTH_80, false, &width, &center);
    EXPECT_EQ(width, 40);
    EXPECT_EQ(center, 46);
    wifi_sta_width(&bss, 44, WIFI_WIDTH_40, true, &width, &center);
    EXPECT_EQ(width, 40);
    wifi_sta_width(&bss, 44, 0, true, &width, &center);
    EXPECT_EQ(width, 20);
    EXPECT_EQ(center, 44);

    // The old signalling of 160 MHz, segment 0 at the centre of 36 to 64: the primary's 80 MHz is 36 to 48.
    bss = vht_network(2, 50);
    wifi_sta_width(&bss, 44, WIFI_WIDTH_40 | WIFI_WIDTH_80, true, &width, &center);
    EXPECT_EQ(width, 80);
    EXPECT_EQ(center, 42);

    // A segment the primary channel is not in: 40 MHz.
    bss = vht_network(1, 58);
    wifi_sta_width(&bss, 44, WIFI_WIDTH_40 | WIFI_WIDTH_80, true, &width, &center);
    EXPECT_EQ(width, 40);

    // The secondary channel below, at 2.4 GHz.
    bss          = ht_network();
    bss.ht_op[1] = 0x07;
    wifi_sta_width(&bss, 6, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 40);
    EXPECT_EQ(center, 4);

    // A network of 20 MHz stations, or no secondary channel.
    bss.ht_op[1] = 0x03;
    wifi_sta_width(&bss, 6, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 20);
    bss.ht_op[1] = 0x04;
    wifi_sta_width(&bss, 6, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 20);

    // A 40 MHz intolerant access point, as 20/40 MHz coexistence asks at 2.4 GHz.
    bss.ht_op[1] = 0x07;
    bss.ht_cap[1] |= 0x40;
    wifi_sta_width(&bss, 6, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 20);
    bss.ht_cap[1] &= (uint8_t)~0x40;

    // A secondary channel that is not one of 2.4 GHz's: below channel 1, or above channel 13.
    wifi_sta_width(&bss, 3, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 20);
    bss.ht_op[1] = 0x05;
    wifi_sta_width(&bss, 11, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 20);
    wifi_sta_width(&bss, 9, WIFI_WIDTH_40, false, &width, &center);
    EXPECT_EQ(width, 40);
    EXPECT_EQ(center, 11);
}

TEST(WifiStation, JoinsAVhtNetworkOn80Mhz)
{
    Station s;
    auto    ht  = device_ht();
    auto    vht = device_vht();

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());
    wifi_sta_device_wide(&s.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80, vht.data());

    wifi_bss bss = vht_network(1);

    associate(s, bss, nullptr);
    EXPECT_TRUE(s.sta.ht);
    EXPECT_TRUE(s.sta.vht);
    EXPECT_EQ(s.sta.width, 80);
    EXPECT_EQ(s.sta.center, 42);
    EXPECT_EQ(s.sta.rate_count, 8);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    EXPECT_TRUE(s.logged_line("802.11n: yes, on its wider channel; QoS: yes, WMM's, data frames of TID 0"));
    EXPECT_TRUE(s.logged_line("channel: 80 MHz, centred on channel 42; 802.11ac: yes"));
    EXPECT_EQ(hex(s.sta.ap_vht_op, WIFI_VHT_OP), "012a00fcff");

    // The association request: the device's HT capabilities with 40 MHz, then its VHT capabilities, MPDUs of 3895
    // bytes, and WMM's element.
    const bytes_t &assoc = s.sent[1];

    ASSERT_EQ(assoc.size(), 24u + 4 + 9 + 10 + 28 + 14 + 9);
    EXPECT_EQ(hex(assoc.data() + 47, 28 + 14), "2d1aee1117ffff000000000000000000000100000000000000000000"
                                               "bf0c20018003feff8601feff8601");
}

TEST(WifiStation, JoinsAnHeNetworkAt5GhzWithVht)
{
    Station s;
    auto    ht  = device_ht();
    auto    vht = device_vht();
    wifi_he he  = {};

    // A device of 802.11ax too: 40 and 80 MHz at 5 GHz, 160 MHz, HE-MCS 0 to 11 of two streams.
    he.phy[0] = WIFI_HE_PHY0_80MHZ | WIFI_HE_PHY0_160MHZ;
    he.phy[1] = WIFI_HE_PHY1_LDPC;

    for(auto &m : he.mcs) m = 0xFFFA;

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());
    wifi_sta_device_wide(&s.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80 | WIFI_WIDTH_160, vht.data());
    wifi_sta_device_he(&s.sta, &he);

    // The network of 80 MHz on 5 GHz's 44, with HE capabilities and operation.
    wifi_bss    bss = vht_network(1);
    wifi_beacon parsed;
    auto f = beacon(home, 0x0401, ssid("HomeNet") + he_capabilities() + bytes_t{255, 7, 36, 0, 0, 0, 5, 0xFC, 0xFF});

    ASSERT_TRUE(wifi_parse_beacon(f.data(), f.size(), &parsed));
    ASSERT_TRUE(wifi_he_parse(parsed.he_cap, parsed.he_cap_length, &bss.he_cap));
    bss.he           = true;
    bss.mhz          = 5220;
    bss.he_op_length = parsed.he_op_length;
    std::memcpy(bss.he_op, parsed.he_op, parsed.he_op_length);

    associate(s, bss, nullptr);
    EXPECT_TRUE(s.sta.vht);
    EXPECT_TRUE(s.sta.he);
    EXPECT_EQ(s.sta.width, 80);
    EXPECT_EQ(s.sta.center_mhz, 5210);
    EXPECT_TRUE(s.logged_line("802.11ax: yes"));

    // HT and VHT Capabilities, then HE Capabilities without 160 MHz, on 80: no map of 160 MHz.
    const bytes_t &assoc = s.sent[1];

    ASSERT_EQ(assoc.size(), 24u + 4 + 9 + 10 + 28 + 14 + 24 + 9);
    EXPECT_EQ(hex(assoc.data() + 47 + 28 + 14, 24), "ff1623000000000000"
                                                    "0420000000000000000000"
                                                    "faff"
                                                    "faff");

    // Without VHT, no HE at 5 GHz: a network that does not require VHT's selector is joined with HT alone.
    Station t;

    bss.rate_count--;

    wifi_sta_device(&t.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());
    wifi_sta_device_wide(&t.sta, WIFI_WIDTH_40, nullptr);
    wifi_sta_device_he(&t.sta, &he);
    associate(t, bss, nullptr);
    EXPECT_FALSE(t.sta.he);
    EXPECT_TRUE(t.logged_line("802.11ax: no: at 5 GHz an HE station is a VHT one"));
}

TEST(WifiStation, JoinsWithHtWhereItsWidthIsNotTheNetworks)
{
    Station s;
    auto    ht  = device_ht();
    auto    vht = device_vht();

    // A device of 40 MHz alone takes no 802.11ac, which needs 80 MHz: HT on 40 MHz.
    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());
    wifi_sta_device_wide(&s.sta, WIFI_WIDTH_40, vht.data());

    wifi_bss bss = vht_network(1);

    bss.rate_count--;  // Without the VHT selector, which it could not take.
    associate(s, bss, nullptr);
    EXPECT_TRUE(s.sta.ht);
    EXPECT_FALSE(s.sta.vht);
    EXPECT_EQ(s.sta.width, 40);
    EXPECT_EQ(s.sta.center, 46);
    EXPECT_TRUE(
        s.logged_line("channel: 40 MHz, centred on channel 46; 802.11ac: no, the device has no 80 MHz channels"));
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // An 80 MHz network whose segment is not the station's: HT alone, on 40 MHz, as VHT stations get 80 MHz frames.
    Station t;

    wifi_sta_device(&t.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, ht.data());
    wifi_sta_device_wide(&t.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80, vht.data());
    bss = vht_network(1, 58);
    bss.rate_count--;  // Without the VHT selector, which it could not take.
    associate(t, bss, nullptr);
    EXPECT_FALSE(t.sta.vht);
    EXPECT_EQ(t.sta.width, 40);
    EXPECT_EQ(t.sta.state, DOS64_WIFI_STATE_CONNECTED);
}

TEST(WifiStation, QosDataWithCcmp)
{
    Station s;

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);

    wifi_bss bss = ht_network();

    // A network that does not require HT: the device without HT joins it with QoS alone.
    bss.rate_count--;
    associate(s, bss, nullptr);
    EXPECT_FALSE(s.sta.ht);
    EXPECT_TRUE(s.sta.qos);

    // The association request: no HT Capabilities, WMM's element.
    EXPECT_EQ(s.sent[1].size(), 24u + 4 + 9 + 10 + 6 + 9);

    // A pairwise key, as the handshake installs it.
    auto tk = bytes("c97c1f67ce371185514a8a19f2bdd52f");

    std::memcpy(s.sta.pairwise.tk, tk.data(), 16);
    s.sta.pairwise.valid = true;

    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x00, 1, 2, 3});

    // CCMP's header after QoS Control; the frame decrypts with its TID in the nonce.
    size_t n = wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out));

    ASSERT_EQ(n, 26u + 8 + 8 + 3 + 8);
    EXPECT_EQ(out[0], 0x88);
    EXPECT_EQ(out[1], 0x41);
    EXPECT_EQ(hex(out + 26, 8), "0100002000000000");

    size_t plain;

    ASSERT_TRUE(wifi_ccmp_decrypt(tk.data(), out, n, 26, &plain));
    EXPECT_EQ(hex(out + 34, plain), "aaaa030000000800010203");

    // A protected QoS frame of TID 3 in, and its replay.
    bytes_t in   = qos_data_frame(station, 3, false, {});
    bytes_t body = {0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00, 0x45, 0x00};

    in.insert(in.end(), WIFI_CCMP_HEADER, 0);
    in.insert(in.end(), body.begin(), body.end());
    in.resize(in.size() + WIFI_CCMP_MIC);
    ASSERT_EQ(wifi_ccmp_encrypt(tk.data(), 9, 0, in.data(), 26, body.size()), in.size());
    s.receive(in, 30);
    ASSERT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(s.sta.pairwise.rx_pn[3], 9u);
    s.receive(in, 31);
    EXPECT_EQ(s.delivered.size(), 1u);
    EXPECT_EQ(s.sta.replays, 1u);
}

TEST(WifiStation, WithoutQosTheDeviceJoinsAsBefore)
{
    Station  s;
    wifi_bss bss = ht_network();

    // A device without QoS nor HT: an 802.11n network that requires HT is refused, one that does not is joined
    // without HT Capabilities nor WMM, with data frames that are not QoS ones.
    EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_UNSUPPORTED);

    bss.rate_count--;
    associate(s, bss, nullptr);
    EXPECT_FALSE(s.sta.ht);
    EXPECT_FALSE(s.sta.qos);
    EXPECT_EQ(s.sent[1].size(), 24u + 4 + 9 + 10 + 6);
    EXPECT_TRUE(s.logged_line("802.11n: no, the device has none; QoS: no, the device sends no QoS data frames"));

    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x06, 1, 2, 3});
    ASSERT_EQ(wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out)), 24u + 8 + 3);
    EXPECT_EQ(out[0], 0x08);
}

TEST(WifiStation, DeclinesBlockAckSessions)
{
    Station s;
    auto    ht = device_ht();

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, ht.data());

    wifi_bss bss = ht_network();

    // Before the association, nothing is answered.
    s.sent.clear();
    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, nullptr, 0, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(management(13, {3, 0, 9, 0x02, 0x10, 0, 0, 0x50, 0}), 5);
    EXPECT_EQ(s.sent.size(), 1u);

    s.receive(auth_response(0), 10);
    s.receive(assoc_response(0), 20);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // An ADDBA request: dialog token 9, immediate Block Ack of TID 0 for 64 frames, no timeout, starting at 5.
    s.sent.clear();
    s.receive(management(13, {3, 0, 9, 0x02, 0x10, 0, 0, 0x50, 0}), 30);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data(), s.sent[0].size()), "d0000000"
                                                       "021122334455"
                                                       "020000000001"
                                                       "021122334455"
                                                       "2000"
                                                       "0301092500021000"
                                                       "00");
    EXPECT_EQ(s.sta.addba_declined, 1u);
    EXPECT_TRUE(s.logged_line("Block Ack session asked for, TID 0, 64 frames, immediate, starting at 5"));

    EXPECT_TRUE(s.logged_line("declined (status 37), no A-MPDU"));

    // A DELBA of no session changes nothing; a request too short is not answered.
    s.receive(management(13, {3, 2, 0x00, 0x00, 0x27, 0x00}), 40);
    s.receive(management(13, {3, 2, 0x00, 0x08, 0x27, 0x00}), 40);
    s.receive(management(13, {3, 0, 9, 0x02}), 41);
    EXPECT_EQ(s.sent.size(), 1u);

    // Nor does the station ask for a session to send in, however many frames it sends.
    bytes_t ethernet(router, router + 6);
    uint8_t out[WIFI_FRAME_MAX];

    ethernet.insert(ethernet.end(), station, station + 6);
    ethernet.insert(ethernet.end(), {0x08, 0x00, 1, 2, 3});

    for(int n = 0; n < 20; n++) wifi_sta_encapsulate(&s.sta, ethernet.data(), ethernet.size(), out, sizeof(out));

    wifi_sta_tick(&s.sta, 50);
    EXPECT_EQ(s.sent.size(), 1u);
}

/// Block Ack sessions (blockack.c, D309).

/** A test device with block_ack: what it was told, and what it answers a session it is to receive or send in. */
struct AmpduDevice
{
    dos64_wifi_device                 wifi       = {};
    unsigned                          generation = 1;
    int                               rx_result = 0, tx_result = 0;
    bool                              go_away = false;
    std::vector<dos64_wifi_block_ack> told;

    AmpduDevice()
    {
        wifi.size      = sizeof(wifi);
        wifi.context   = this;
        wifi.block_ack = block_ack;
    }

    static int block_ack(void *context, const dos64_wifi_block_ack *session)
    {
        auto *d = static_cast<AmpduDevice *>(context);

        EXPECT_EQ(session->size, sizeof(*session));
        d->told.push_back(*session);

        if(d->go_away) d->generation++;

        return session->action == DOS64_WIFI_BA_RX_START   ? d->rx_result
               : session->action == DOS64_WIFI_BA_TX_START ? d->tx_result
                                                           : 0;
    }

    bool service(Station &s) { return wifi_ba_service(&s.sta, &wifi, &generation); }
};

/** A station of a device with @p flags and the HT capabilities, joined to the 802.11n network, with a pool. */
struct AmpduStation : Station
{
    std::unique_ptr<wifi_reorder_pool> pool = std::make_unique<wifi_reorder_pool>();

    explicit AmpduStation(uint32_t flags, bool with_pool = true)
    {
        auto ht = device_ht();

        pool->used = 0;
        wifi_sta_device(&sta, WIFI_DEVICE_QOS | flags, ht.data());

        if(with_pool) wifi_sta_reorder_pool(&sta, pool.get());

        wifi_bss bss = ht_network();

        associate(*this, bss, nullptr);
        EXPECT_EQ(sta.state, DOS64_WIFI_STATE_CONNECTED);
        sent.clear();
    }

    /** A QoS data frame of TID @p tid and sequence number @p sequence from the access point, its last byte @p mark. */
    void data(unsigned sequence, uint8_t mark, uint64_t now, uint8_t tid = 0, bool retry = false)
    {
        bytes_t f = qos_data_frame(station, tid, false, {0xAA, 0xAA, 0x03, 0, 0, 0, 0x08, 0x00, 0x45, mark});

        f[1] |= retry ? 0x08 : 0;
        f[22] = uint8_t(sequence << 4);
        f[23] = uint8_t(sequence >> 4);
        receive(f, now);
    }

    /** The last bytes of the frames delivered, in their order. */
    bytes_t marks() const
    {
        bytes_t out;

        for(const auto &f : delivered) out.push_back(f.back());

        return out;
    }

    /** Sends @p count data frames to the network. */
    void send_data(unsigned count)
    {
        bytes_t ethernet(router, router + 6);
        uint8_t out[WIFI_FRAME_MAX];

        ethernet.insert(ethernet.end(), station, station + 6);
        ethernet.insert(ethernet.end(), {0x08, 0x00, 1, 2, 3});

        for(unsigned n = 0; n < count; n++)
            EXPECT_NE(wifi_sta_encapsulate(&sta, ethernet.data(), ethernet.size(), out, sizeof(out)), 0u);
    }
};

/** An ADDBA request of the access point's: its dialog token, TID, buffer, timeout and starting sequence number. */
bytes_t addba_request(uint8_t dialog, unsigned tid, unsigned buffer, unsigned timeout, unsigned start,
                      bool immediate = true, bool amsdu = false)
{
    unsigned parameters = (amsdu ? 1u : 0u) | (immediate ? 2u : 0u) | tid << 2 | buffer << 6;

    return management(13, {3, 0, dialog, uint8_t(parameters), uint8_t(parameters >> 8), uint8_t(timeout),
                           uint8_t(timeout >> 8), uint8_t(start << 4), uint8_t(start >> 4)});
}

/** A DELBA of the access point's: of a session it sends in with @p initiator, else of one it receives in. */
bytes_t delba(unsigned tid, bool initiator, unsigned reason)
{ return management(13, {3, 2, 0x00, uint8_t(tid << 4 | (initiator ? 0x08 : 0)), uint8_t(reason), 0x00}); }

/** A compressed Block Ack Request of the access point's for @p tid, the window from @p start on. */
bytes_t block_ack_request(unsigned tid, unsigned start, const uint8_t *to = station)
{
    bytes_t f = {0x84, 0x00, 0x00, 0x00};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), {0x04, uint8_t(tid << 4), uint8_t(start << 4), uint8_t(start >> 4)});
    return f;
}

TEST(WifiBlockAck, AcceptsASessionOnceTheDeviceIsTold)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    // Dialog token 9, immediate Block Ack of TID 0 for 64 frames with A-MSDUs, timeout 0, starting at 5: not
    // answered until the device took it.
    s.receive(addba_request(9, 0, 64, 0, 5, true, true), 30);
    EXPECT_TRUE(s.sent.empty());
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_ASKED);

    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(d.told.size(), 1u);
    EXPECT_EQ(d.told[0].action, DOS64_WIFI_BA_RX_START);
    EXPECT_EQ(d.told[0].tid, 0);
    EXPECT_EQ(d.told[0].amsdu, 1);
    EXPECT_EQ(d.told[0].buffer, 64);
    EXPECT_EQ(d.told[0].start, 5);
    EXPECT_EQ(d.told[0].timeout, 0);

    // The answer: success, the parameters asked for, the timeout.
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data(), s.sent[0].size()), "d0000000"
                                                       "021122334455"
                                                       "020000000001"
                                                       "021122334455"
                                                       "2000"
                                                       "0301090000031000"
                                                       "00");
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_ACTIVE);
    EXPECT_EQ(s.sta.ba_rx_sessions, 1u);
    EXPECT_EQ(s.sta.addba_declined, 0u);
    EXPECT_TRUE(s.logged_line("Block Ack session of TID 0 accepted: A-MPDUs received, a window of 64 frames from "
                              "sequence number 5, A-MSDUs in it, timeout 0 TU, frames put in order by the layer"));

    // Told once: nothing more waits.
    ASSERT_TRUE(d.service(s));
    EXPECT_EQ(d.told.size(), 1u);
    EXPECT_EQ(s.sent.size(), 1u);
}

TEST(WifiBlockAck, AWindowLargerThanTheLayersIsCutAndOneOfAnySizeTaken)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    // 256 frames asked for: 64 granted. A buffer of 0 leaves the size to the station: 64 too.
    s.receive(addba_request(1, 0, 256, 100, 0), 30);
    s.receive(addba_request(2, 5, 0, 0, 7), 30);
    s.receive(addba_request(3, 6, 16, 0, 9), 30);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 9), "030101000002106400");
    EXPECT_EQ(hex(s.sent[1].data() + 24, 9), "030102000016100000");
    EXPECT_EQ(hex(s.sent[2].data() + 24, 9), "03010300001a040000");
    EXPECT_EQ(s.sta.ba_rx[0].reorder.size, 64);
    EXPECT_EQ(s.sta.ba_rx[5].reorder.start, 7);
    EXPECT_EQ(s.sta.ba_rx[6].reorder.size, 16);
}

TEST(WifiBlockAck, DeclinesWhatItCannotTake)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    // Delayed Block Ack, and a TID past the user priorities: declined at once, the device not asked.
    s.receive(addba_request(4, 0, 64, 0, 0, false), 30);
    s.receive(addba_request(5, 9, 64, 0, 0), 31);
    ASSERT_EQ(s.sent.size(), 2u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 5), "0301042500");
    EXPECT_EQ(hex(s.sent[1].data() + 24, 5), "0301052500");
    EXPECT_TRUE(s.logged_line("delayed Block Ack is not done"));
    EXPECT_TRUE(s.logged_line("not a TID sessions are kept for"));
    ASSERT_TRUE(d.service(s));
    EXPECT_TRUE(d.told.empty());

    // A device that refuses the session: declined, and its frames taken as they come.
    d.rx_result = -DOS64_E_NOT_SUPPORTED;
    s.receive(addba_request(6, 0, 64, 0, 10), 40);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(hex(s.sent[2].data() + 24, 5), "0301062500");
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_NONE);
    EXPECT_EQ(s.sta.addba_declined, 3u);
    s.data(12, 1, 50);
    s.data(11, 2, 51);
    EXPECT_EQ(s.marks(), (bytes_t{1, 2}));

    // Without memory to hold frames in, and without a device that receives A-MPDUs: declined.
    AmpduStation t(WIFI_DEVICE_AMPDU_RX, false);

    t.receive(addba_request(7, 0, 64, 0, 0), 30);
    ASSERT_EQ(t.sent.size(), 1u);
    EXPECT_EQ(hex(t.sent[0].data() + 24, 5), "0301072500");
}

TEST(WifiBlockAck, PutsTheFramesOfASessionInOrder)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    s.receive(addba_request(1, 0, 64, 0, 100), 30);
    ASSERT_TRUE(d.service(s));

    // 100, then 103 and 102 before 101, and each again: delivered once, in order.
    s.data(100, 0, 40);
    s.data(103, 3, 41);
    s.data(102, 2, 41);
    EXPECT_EQ(s.marks(), (bytes_t{0}));
    s.data(103, 3, 42, 0, true);
    s.data(100, 0, 42, 0, true);
    s.data(101, 1, 43);
    s.data(101, 1, 43, 0, true);
    EXPECT_EQ(s.marks(), (bytes_t{0, 1, 2, 3}));
    EXPECT_EQ(s.sta.rx_data, 4u);
    EXPECT_EQ(s.sta.ba_in_order, 2u);
    EXPECT_EQ(s.sta.ba_held, 2u);
    EXPECT_EQ(s.sta.ba_duplicates, 1u);
    EXPECT_EQ(s.sta.ba_old, 2u);
    EXPECT_TRUE(s.logged_line("frame 103 of TID 0 came before 101: held, 1 in the window"));

    // Another TID has no session: its frames go as they come, and a group's frames too.
    s.data(9, 20, 44, 3);
    s.data(8, 21, 44, 3);
    EXPECT_EQ(s.marks(), (bytes_t{0, 1, 2, 3, 20, 21}));

    // A frame missing is given up after a while, at the tick.
    s.data(105, 5, 50);
    s.data(106, 6, 51);
    wifi_sta_tick(&s.sta, 50 + WIFI_BA_HOLE_MS - 1);
    EXPECT_EQ(s.marks().size(), 6u);
    wifi_sta_tick(&s.sta, 50 + WIFI_BA_HOLE_MS);
    EXPECT_EQ(s.marks(), (bytes_t{0, 1, 2, 3, 20, 21, 5, 6}));
    EXPECT_EQ(s.sta.ba_given_up, 1u);
    EXPECT_TRUE(
        s.logged_line("TID 0: 1 frames missing given up after 100 ms, the window now from sequence number 107"));

    // The one given up, come late, is dropped.
    s.data(104, 4, 200);
    EXPECT_EQ(s.marks().size(), 8u);
    EXPECT_EQ(s.sta.ba_old, 3u);
    EXPECT_EQ(s.pool->used, 0u);
}

TEST(WifiBlockAck, ABlockAckRequestMovesTheWindow)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    s.receive(addba_request(1, 0, 64, 0, 10), 30);
    ASSERT_TRUE(d.service(s));
    s.data(12, 2, 40);
    s.data(14, 4, 40);

    // Of another station's, of a TID without a session, and too short: nothing.
    s.receive(block_ack_request(0, 13, router), 41);
    s.receive(block_ack_request(4, 13), 41);
    s.receive(bytes_t{0x84, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x11, 0x22, 0x33, 0x44, 0x55},
              41);
    EXPECT_TRUE(s.marks().empty());

    // To 13: 12 is released, 10 and 11 given up; then 13 comes, and 14 follows.
    s.receive(block_ack_request(0, 13), 42);
    EXPECT_EQ(s.marks(), (bytes_t{2}));
    EXPECT_EQ(s.sta.ba_bars, 1u);
    EXPECT_EQ(s.sta.ba_given_up, 2u);
    s.data(13, 3, 43);
    EXPECT_EQ(s.marks(), (bytes_t{2, 3, 4}));
    EXPECT_TRUE(s.logged_line("Block Ack Request of TID 0: the window moves from sequence number 10 to 13, 2 frames "
                              "given up"));
}

TEST(WifiBlockAck, ASessionEndsWithADelbaItsTimeoutAndTheConnection)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_RX);
    AmpduDevice  d;

    s.receive(addba_request(1, 0, 64, 0, 10), 30);
    s.receive(addba_request(2, 1, 64, 50, 0), 30);
    ASSERT_TRUE(d.service(s));
    s.sent.clear();
    s.data(11, 1, 40);

    // The access point ends TID 0's: what its window holds is released, and the device told.
    s.receive(delba(0, true, 37), 45);
    EXPECT_EQ(s.marks(), (bytes_t{1}));
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_ENDING);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(d.told.size(), 3u);
    EXPECT_EQ(d.told[2].action, DOS64_WIFI_BA_RX_STOP);
    EXPECT_EQ(d.told[2].tid, 0);
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_NONE);
    EXPECT_TRUE(s.logged_line("Block Ack session of TID 0, A-MPDUs received, ended by the access point, reason 37"));

    // From then on its frames go as they come.
    s.data(13, 3, 46);
    s.data(12, 2, 46);
    EXPECT_EQ(s.marks(), (bytes_t{1, 3, 2}));

    // TID 1's has a timeout of 50 TU, 51.2 ms: a frame at 60 keeps it until 111.
    s.data(0, 9, 60, 1);
    wifi_sta_tick(&s.sta, 111);
    EXPECT_TRUE(s.sent.empty());
    wifi_sta_tick(&s.sta, 112);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 6), "030200102700");
    EXPECT_EQ(s.sta.ba_rx[1].state, WIFI_BA_ENDING);
    ASSERT_TRUE(d.service(s));
    EXPECT_EQ(d.told.back().action, DOS64_WIFI_BA_RX_STOP);
    EXPECT_EQ(d.told.back().tid, 1);

    // Leaving the network forgets every session, the frames held dropped, without a word to the device, which
    // learns of the connection's end.
    s.receive(addba_request(3, 2, 64, 0, 0), 120);
    ASSERT_TRUE(d.service(s));
    s.data(5, 5, 121, 2);
    EXPECT_NE(s.pool->used, 0u);

    size_t told = d.told.size();

    wifi_sta_leave(&s.sta);
    EXPECT_EQ(s.sta.ba_rx[2].state, WIFI_BA_NONE);
    EXPECT_EQ(s.pool->used, 0u);
    ASSERT_TRUE(d.service(s));
    EXPECT_EQ(d.told.size(), told);
    EXPECT_EQ(s.marks().size(), 4u);
}

TEST(WifiBlockAck, ADeviceThatReordersGetsNoWindow)
{
    // No pool is needed, and the frames of the session go as the device hands them on.
    AmpduStation s(WIFI_DEVICE_AMPDU_RX | WIFI_DEVICE_REORDER, false);
    AmpduDevice  d;

    s.receive(addba_request(1, 0, 64, 0, 10), 30);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 5), "0301010000");
    EXPECT_TRUE(s.logged_line("frames put in order by the device"));
    s.data(12, 2, 40);
    s.data(11, 1, 40);
    EXPECT_EQ(s.marks(), (bytes_t{2, 1}));
    s.receive(block_ack_request(0, 20), 41);
    EXPECT_EQ(s.sta.ba_bars, 0u);
}

TEST(WifiBlockAck, AFrameSentAgainOutsideASessionIsDropped)
{
    AmpduStation s(0);

    // The same sequence number with the Retry bit: the access point missed the acknowledgement.
    s.data(7, 1, 40);
    s.data(7, 1, 41, 0, true);
    EXPECT_EQ(s.marks(), (bytes_t{1}));
    EXPECT_EQ(s.sta.rx_retries, 1u);

    // Without the bit, or of another TID, it is another frame.
    s.data(7, 2, 42);
    s.data(7, 3, 43, 5, true);
    s.data(8, 4, 44, 0, true);
    EXPECT_EQ(s.marks(), (bytes_t{1, 2, 3, 4}));
    EXPECT_EQ(s.sta.rx_retries, 1u);
}

TEST(WifiBlockAck, AsksForASessionToSendIn)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_TX);
    AmpduDevice  d;

    // Not before data frames went.
    s.send_data(WIFI_BA_AFTER - 1);
    wifi_sta_tick(&s.sta, 100);
    EXPECT_TRUE(s.sent.empty());
    s.send_data(1);
    wifi_sta_tick(&s.sta, 110);

    // The request: dialog token 1, immediate Block Ack of TID 0 for 64 frames, no A-MSDU, no timeout, from the
    // next sequence number, 8.
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data(), s.sent[0].size()), "d0000000"
                                                       "021122334455"
                                                       "020000000001"
                                                       "021122334455"
                                                       "2000"
                                                       "030001021000008000");
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_ASKED);
    ASSERT_TRUE(d.service(s));
    EXPECT_TRUE(d.told.empty());

    // An answer of another dialog token is not it. The access point agrees, to 32 frames: the device is told.
    s.receive(management(13, {3, 1, 7, 0, 0, 0x02, 0x08, 0, 0}), 120);
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_ASKED);
    s.receive(management(13, {3, 1, 1, 0, 0, 0x02, 0x08, 0, 0}), 121);
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_AGREED);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(d.told.size(), 1u);
    EXPECT_EQ(d.told[0].action, DOS64_WIFI_BA_TX_START);
    EXPECT_EQ(d.told[0].tid, 0);
    EXPECT_EQ(d.told[0].buffer, 32);
    EXPECT_EQ(d.told[0].start, 8);
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_ACTIVE);
    EXPECT_EQ(s.sta.ba_tx_sessions, 1u);
    EXPECT_TRUE(s.logged_line("Block Ack session of TID 0 agreed by the access point: A-MPDUs sent by the device, of "
                              "up to 32 frames, from sequence number 8"));

    // Nothing more is asked while it is on.
    s.receive(beacon(home, 0x0401, ssid("HomeNet")), 5000);
    wifi_sta_tick(&s.sta, 5000);
    EXPECT_EQ(s.sent.size(), 1u);

    // The access point ends it: the device is told, and the session asked for again later.
    s.receive(delba(0, false, 37), 6000);
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_ENDING);
    ASSERT_TRUE(d.service(s));
    ASSERT_EQ(d.told.size(), 2u);
    EXPECT_EQ(d.told[1].action, DOS64_WIFI_BA_TX_STOP);
    s.receive(beacon(home, 0x0401, ssid("HomeNet")), 6000 + WIFI_BA_AGAIN - 1);
    wifi_sta_tick(&s.sta, 6000 + WIFI_BA_AGAIN - 1);
    EXPECT_EQ(s.sent.size(), 1u);
    s.receive(beacon(home, 0x0401, ssid("HomeNet")), 6000 + WIFI_BA_AGAIN);
    wifi_sta_tick(&s.sta, 6000 + WIFI_BA_AGAIN);
    ASSERT_EQ(s.sent.size(), 2u);
    EXPECT_EQ(hex(s.sent[1].data() + 24, 9), "030002021000008000");
}

TEST(WifiBlockAck, GivesUpASessionToSendInThatIsRefusedOrNotAnswered)
{
    AmpduStation s(WIFI_DEVICE_AMPDU_TX);
    AmpduDevice  d;

    // No answer: asked three times, a second apart, then not again.
    s.send_data(WIFI_BA_AFTER);

    for(uint64_t now = 100; now <= 100 + 5 * WIFI_BA_TRY_MS; now += WIFI_BA_TRY_MS / 2)
    {
        s.receive(beacon(home, 0x0401, ssid("HomeNet")), now);
        wifi_sta_tick(&s.sta, now);
    }

    EXPECT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_REFUSED);
    EXPECT_TRUE(s.logged_line("no answer after 3 requests"));

    // Refused by the access point, status 37.
    AmpduStation t(WIFI_DEVICE_AMPDU_TX);

    t.send_data(WIFI_BA_AFTER);
    wifi_sta_tick(&t.sta, 100);
    t.receive(management(13, {3, 1, 1, 37, 0, 0x02, 0x10, 0, 0}), 110);
    EXPECT_EQ(t.sta.ba_tx[0].state, WIFI_BA_REFUSED);
    ASSERT_TRUE(d.service(t));
    EXPECT_TRUE(d.told.empty());
    EXPECT_TRUE(t.logged_line("refused by the access point, status 37"));

    // Agreed, but the device does not take it: the access point is told the session is over.
    AmpduStation u(WIFI_DEVICE_AMPDU_TX);

    d.tx_result = -DOS64_E_NOT_SUPPORTED;
    u.send_data(WIFI_BA_AFTER);
    wifi_sta_tick(&u.sta, 100);
    u.receive(management(13, {3, 1, 1, 0, 0, 0x02, 0x10, 0, 0}), 110);
    ASSERT_TRUE(d.service(u));
    ASSERT_EQ(u.sent.size(), 2u);
    EXPECT_EQ(hex(u.sent[1].data() + 24, 6), "030200082500");
    EXPECT_EQ(u.sta.ba_tx[0].state, WIFI_BA_REFUSED);

    // A device that goes away while it is told: the service says so.
    AmpduStation v(WIFI_DEVICE_AMPDU_RX);

    d.go_away = true;
    v.receive(addba_request(1, 0, 64, 0, 0), 30);
    EXPECT_FALSE(d.service(v));
}

TEST(WifiBlockAck, ADeviceWithoutBlockAckTakesEverySession)
{
    AmpduStation      s(WIFI_DEVICE_AMPDU_RX | WIFI_DEVICE_AMPDU_TX);
    dos64_wifi_device device     = {};
    unsigned          generation = 1;

    // A driver built before block_ack, and one built after it that has none.
    device.size = offsetof(dos64_wifi_device, block_ack);
    s.receive(addba_request(1, 0, 64, 0, 0), 30);
    ASSERT_TRUE(wifi_ba_service(&s.sta, &device, &generation));
    EXPECT_EQ(s.sta.ba_rx[0].state, WIFI_BA_ACTIVE);

    device.size = sizeof(device);
    s.send_data(WIFI_BA_AFTER);
    wifi_sta_tick(&s.sta, 100);
    s.receive(management(13, {3, 1, 1, 0, 0, 0x02, 0x10, 0, 0}), 110);
    ASSERT_TRUE(wifi_ba_service(&s.sta, &device, &generation));
    EXPECT_EQ(s.sta.ba_tx[0].state, WIFI_BA_ACTIVE);
}

}  // namespace