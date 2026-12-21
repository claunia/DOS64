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
 * timeouts and failures of each step.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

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

}  // namespace