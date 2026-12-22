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
 * @file wpa3_tests.cpp
 * @brief Tests of the 802.11 layer's station on WPA3-Personal: SAE's commit and confirm both ways, by hunting and
 * pecking and by hash-to-element, the anti-clogging token, a wrong password; the 4-way handshake of AKM 8 and of
 * PSK-SHA256; protected management frames, SA Query both ways and BIP.
 *
 * The test access point does its side of SAE with the layer's SAE, which sae_tests.cpp checks against Annex J's
 * vectors, and reckons the handshake's keys and MICs itself with mbedTLS: the KDF of SHA-256, AES-CMAC and AES's key
 * wrap.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <mbedtls/cmac.h>
#include <mbedtls/md.h>
#include <mbedtls/nist_kw.h>

#include "wifi_frames.h"
#include "wifi_test.h"

namespace
{

using bytes_t = std::vector<uint8_t>;

const uint8_t station[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
const uint8_t all[6]     = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
const char    password[] = "correct horse";

/** Random bytes, xorshift64 of the state at @p context: the same on every run. */
void random_bytes(void *context, uint8_t *buffer, size_t length)
{
    auto *state = static_cast<uint64_t *>(context);

    for(size_t i = 0; i < length; i++)
    {
        *state ^= *state << 13;
        *state ^= *state >> 7;
        *state ^= *state << 17;
        buffer[i] = uint8_t(*state >> 24);
    }
}

/** The station with the kernel's side played. */
struct Station
{
    wifi_sta                 sta;
    std::vector<bytes_t>     sent;
    std::vector<std::string> log;
    uint64_t                 next = 0x0123456789ABCDEFull;

    Station()
    {
        wifi_sta_ops ops = {this, send, nullptr, logged, random};

        wifi_sta_init(&sta, &ops, station, nullptr, 0);
    }

    static void send(void *context, const uint8_t *frame, size_t length, unsigned)
    { static_cast<Station *>(context)->sent.emplace_back(frame, frame + length); }

    static void logged(void *context, const char *line) { static_cast<Station *>(context)->log.emplace_back(line); }

    static void random(void *context, uint8_t *buffer, size_t length)
    { random_bytes(&static_cast<Station *>(context)->next, buffer, length); }

    void receive(bytes_t frame, uint64_t now) { wifi_sta_receive(&sta, frame.data(), frame.size(), -40, now); }

    bool logged_line(const std::string &part) const
    {
        for(const auto &line : log)
            if(line.find(part) != std::string::npos) return true;

        return false;
    }
};

const uint8_t rates[] = {0x82, 0x84, 0x8B, 0x96, 0x0C, 0x12, 0x18, 0x24, 0x30, 0x48, 0x60, 0x6C};

/** An RSN element of CCMP with @p akms and @p capabilities. */
bytes_t rsn_of(std::initializer_list<uint8_t> akms, uint16_t capabilities)
{
    auto e = rsn(akms);

    e[e.size() - 2] = uint8_t(capabilities);
    e[e.size() - 1] = uint8_t(capabilities >> 8);
    return e;
}

/** The test network, HomeNet, with its RSN element and RSN Extension element. */
wifi_bss network(uint16_t security, const bytes_t &rsn_element, const bytes_t &rsnx = {})
{
    wifi_bss b = {};

    std::memcpy(b.bssid, home, 6);
    std::memcpy(b.ssid, "HomeNet", 7);
    b.ssid_length  = 7;
    b.channel      = 6;
    b.interval     = 100;
    b.capabilities = 0x0411;
    b.security     = security;
    std::memcpy(b.rates, rates, sizeof(rates));
    b.rate_count = sizeof(rates);
    std::memcpy(b.rsn, rsn_element.data(), rsn_element.size());
    b.rsn_length = uint8_t(rsn_element.size());
    std::memcpy(b.rsnx, rsnx.data(), rsnx.size());
    b.rsnx_length = uint8_t(rsnx.size());
    return b;
}

const uint16_t wpa2_wpa3 = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK | DOS64_WIFI_SECURITY_SAE;
const uint16_t wpa3      = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_SAE;

bytes_t header(uint8_t fc0, const uint8_t *to)
{
    bytes_t f = {fc0, 0x00, 0x3A, 0x01};

    f.insert(f.end(), to, to + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), home, home + 6);
    f.insert(f.end(), {0x10, 0x00});
    return f;
}

bytes_t management(uint8_t subtype, const bytes_t &body, const uint8_t *to = station)
{ return header(uint8_t(subtype << 4), to) + body; }

bytes_t data_frame(const bytes_t &payload)
{
    bytes_t f = header(0x08, station);

    f[1] = 0x02;
    f.insert(f.end(), {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E});
    return f + payload;
}

/** The access point: its side of SAE, and of the 4-way handshake with the keys reckoned here. */
struct AccessPoint
{
    uint64_t next = 0xFEDCBA9876543210ull;
    wifi_sae sae  = {};
    bool     h2e  = false;
    uint8_t  pmk[32];
    uint8_t  anonce[32];
    uint8_t  kck[16], kek[16], tk[16];
    uint8_t  gtk[16], igtk[16];
    uint64_t tx_pn = 0;

    explicit AccessPoint(const char *pw, bool hash_to_element = false) : h2e(hash_to_element)
    {
        auto p = reinterpret_cast<const uint8_t *>(pw);

        if(h2e)
        {
            uint8_t pt[64];

            EXPECT_TRUE(
                wifi_sae_pt(reinterpret_cast<const uint8_t *>("HomeNet"), 7, p, std::strlen(pw), nullptr, 0, pt));
            EXPECT_TRUE(wifi_sae_pwe_h2e(pt, home, station, random_bytes, &next, sae.pwe));
        }
        else
            EXPECT_TRUE(wifi_sae_pwe_hnp(p, std::strlen(pw), home, station, random_bytes, &next, sae.pwe));

        EXPECT_TRUE(wifi_sae_commit(&sae, random_bytes, &next));

        for(int i = 0; i < 32; i++) anonce[i] = uint8_t(0xA0 + i);
        for(int i = 0; i < 16; i++) gtk[i] = uint8_t(0x30 + i);
        for(int i = 0; i < 16; i++) igtk[i] = uint8_t(0x50 + i);
    }

    /** Takes the station's commit; its own, answering. */
    bytes_t commit(const bytes_t &frame)
    {
        EXPECT_EQ(hex(frame.data() + 24, 4), "03000100");
        EXPECT_EQ(frame[28] | frame[29] << 8, h2e ? WIFI_STATUS_SAE_H2E : 0);
        EXPECT_EQ(hex(frame.data() + 30, 2), "1300");
        EXPECT_EQ(wifi_sae_process(&sae, frame.data() + 32, frame.data() + 64, random_bytes, &next), WIFI_SAE_OK);

        bytes_t body = {3, 0, 1, 0, uint8_t(h2e ? 126 : 0), 0, 19, 0};

        body.insert(body.end(), sae.scalar, sae.scalar + 32);
        body.insert(body.end(), sae.element, sae.element + 64);
        return management(11, body);
    }

    /** Checks the station's confirm: its own, or nothing when wrong. */
    bytes_t confirm(const bytes_t &frame)
    {
        EXPECT_EQ(hex(frame.data() + 24, 6), "030002000000");

        if(!wifi_sae_confirm_ok(&sae, uint16_t(frame[30] | frame[31] << 8), frame.data() + 32)) return {};

        uint8_t c[32];

        EXPECT_TRUE(wifi_sae_confirm(&sae, 1, c));

        bytes_t body = {3, 0, 2, 0, 0, 0, 1, 0};

        body.insert(body.end(), c, c + 32);
        std::memcpy(pmk, sae.pmk, 32);
        return management(11, body);
    }

    static void hmac256(const uint8_t *key, size_t length, const bytes_t &data, uint8_t out[32])
    {
        ASSERT_EQ(
            mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), key, length, data.data(), data.size(), out),
            0);
    }

    /** The PTK, KDF-SHA256-384 (12.7.1.7.2), of the station's SNonce. */
    void derive(const uint8_t *snonce)
    {
        const char label[]  = "Pairwise key expansion";
        bool       aa_first = std::memcmp(home, station, 6) < 0;
        bool       a_first  = std::memcmp(anonce, snonce, 32) < 0;
        bytes_t    context;

        context.insert(context.end(), aa_first ? home : station, (aa_first ? home : station) + 6);
        context.insert(context.end(), aa_first ? station : home, (aa_first ? station : home) + 6);
        context.insert(context.end(), a_first ? anonce : snonce, (a_first ? anonce : snonce) + 32);
        context.insert(context.end(), a_first ? snonce : anonce, (a_first ? snonce : anonce) + 32);

        uint8_t out[64];

        for(uint8_t i = 1; i <= 2; i++)
        {
            bytes_t input = {i, 0};

            input.insert(input.end(), label, label + sizeof(label) - 1);
            input.insert(input.end(), context.begin(), context.end());
            input.insert(input.end(), {0x80, 0x01});  // 384.
            hmac256(pmk, 32, input, out + 32 * (i - 1));
        }

        std::memcpy(kck, out, 16);
        std::memcpy(kek, out + 16, 16);
        std::memcpy(tk, out + 32, 16);
    }

    void cmac(const uint8_t *key, const bytes_t &data, uint8_t out[16])
    {
        ASSERT_EQ(mbedtls_cipher_cmac(mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB), key, 128, data.data(),
                                      data.size(), out),
                  0);
    }

    bytes_t key_frame(uint16_t info, uint64_t replay, const bytes_t &data)
    {
        bytes_t f = {2, 3, 0, 0, 2, uint8_t(info >> 8), uint8_t(info), 0, 16};

        for(int i = 7; i >= 0; i--) f.push_back(uint8_t(replay >> (8 * i)));

        f.insert(f.end(), anonce, anonce + 32);
        f.insert(f.end(), 16 + 8 + 8 + 16, 0);  // IV, RSC, reserved, MIC.
        f.push_back(uint8_t(data.size() >> 8));
        f.push_back(uint8_t(data.size()));
        f.insert(f.end(), data.begin(), data.end());
        f[2] = uint8_t((f.size() - 4) >> 8);
        f[3] = uint8_t(f.size() - 4);

        if(info & WIFI_KEY_INFO_MIC)
        {
            uint8_t mic[16];

            cmac(kck, f, mic);
            std::memcpy(f.data() + WIFI_EAPOL_MIC_AT, mic, 16);
        }

        return f;
    }

    bool mic_ok(bytes_t eapol)
    {
        uint8_t given[16], mic[16];

        std::memcpy(given, eapol.data() + WIFI_EAPOL_MIC_AT, 16);
        std::memset(eapol.data() + WIFI_EAPOL_MIC_AT, 0, 16);
        cmac(kck, eapol, mic);
        return std::memcmp(given, mic, 16) == 0;
    }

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

    bytes_t gtk_kde() { return bytes_t{0xDD, 22, 0x00, 0x0F, 0xAC, 1, 1, 0} + bytes_t(gtk, gtk + 16); }

    bytes_t igtk_kde()
    { return bytes_t{0xDD, 28, 0x00, 0x0F, 0xAC, 9, 4, 0, 3, 0, 0, 0, 0, 0} + bytes_t(igtk, igtk + 16); }

    /** A management frame to the station, protected with CCMP and the TK. */
    bytes_t protect(bytes_t frame)
    {
        size_t body = frame.size() - 24;

        frame.insert(frame.begin() + 24, WIFI_CCMP_HEADER, 0);
        frame.resize(frame.size() + WIFI_CCMP_MIC);
        EXPECT_EQ(wifi_ccmp_encrypt(tk, ++tx_pn, 0, frame.data(), 24, body), frame.size());
        return frame;
    }

    /** A protected frame the station sent, decrypted: its header and body. */
    bytes_t unprotect(bytes_t frame)
    {
        size_t plain = 0;

        EXPECT_TRUE(frame[1] & 0x40);
        EXPECT_TRUE(wifi_ccmp_decrypt(tk, frame.data(), frame.size(), 24, &plain));

        bytes_t out(frame.begin(), frame.begin() + 24);

        out.insert(out.end(), frame.begin() + 32, frame.begin() + 32 + long(plain));
        return out;
    }
};

/** The EAPOL frame in a data frame the station sent in the clear. */
bytes_t eapol_of(const bytes_t &frame)
{
    // A data frame, or with QoS a QoS data frame, with its QoS Control.
    size_t at = frame[0] == 0x88 ? 26 : 24;

    EXPECT_TRUE(frame[0] == 0x08 || frame[0] == 0x88);
    EXPECT_EQ(frame[1] & 0x40, 0);
    EXPECT_EQ(hex(frame.data() + at, 8), "aaaa03000000888e");
    return bytes_t(frame.begin() + long(at) + 8, frame.end());
}

/** SAE up to the association request, the access point answering. */
void authenticate(Station &s, AccessPoint &ap, const wifi_bss &bss)
{
    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);
    EXPECT_EQ(s.sta.akm, WIFI_AKM_SAE);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(s.sent[0][0], 0xB0);

    s.receive(ap.commit(s.sent[0]), 10);
    ASSERT_EQ(s.sent.size(), 2u);
    EXPECT_EQ(s.sta.sae_step, WIFI_SAE_CONFIRMED);

    bytes_t confirm = ap.confirm(s.sent[1]);

    ASSERT_FALSE(confirm.empty());
    s.receive(confirm, 20);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_EQ(hex(s.sta.pmkid, 16), hex(ap.sae.pmkid, 16));
}

/** The 4-way handshake of a connection the access point protects management frames of. */
void handshake(Station &s, AccessPoint &ap, const bytes_t &ap_rsn, const bytes_t &ap_rsnx, uint16_t version,
               const bytes_t &ours)
{
    s.receive(management(1, {0x11, 0x04, 0, 0, 0x01, 0xC0, 0x01, 0x02, 0x82, 0x84}), 30);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_HANDSHAKE);

    size_t before = s.sent.size();

    // Message 1, with SAE's PMKID.
    bytes_t pmkid = {0xDD, 20, 0x00, 0x0F, 0xAC, 4};

    pmkid.insert(pmkid.end(), ap.sae.pmkid, ap.sae.pmkid + 16);
    s.receive(data_frame(ap.key_frame(version | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1,
                                      version == WIFI_KEY_INFO_VERSION_AKM ? pmkid : bytes_t{})),
              40);
    ASSERT_EQ(s.sent.size(), before + 1);

    bytes_t        m2 = eapol_of(s.sent.back());
    wifi_eapol_key k2;

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    EXPECT_EQ(k2.info, 0x0108 | version);
    EXPECT_EQ(hex(k2.data, k2.data_length), hex(ours.data(), ours.size()));
    ap.derive(k2.nonce);
    EXPECT_TRUE(ap.mic_ok(m2));

    // Message 3: the beacon's elements, the GTK and the IGTK.
    bytes_t m3 = ap.key_frame(version | WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                                  WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                              2, ap.wrap(ap_rsn + ap_rsnx + ap.gtk_kde() + ap.igtk_kde()));

    s.receive(data_frame(m3), 50);
    ASSERT_EQ(s.sent.size(), before + 2);

    bytes_t        m4 = eapol_of(s.sent.back());
    wifi_eapol_key k4;

    ASSERT_TRUE(wifi_eapol_key_parse(m4.data(), m4.size(), &k4));
    EXPECT_EQ(k4.info, 0x0308 | version);
    EXPECT_TRUE(ap.mic_ok(m4));
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    EXPECT_EQ(hex(s.sta.pairwise.tk, 16), hex(ap.tk, 16));
    ASSERT_TRUE(s.sta.igtk[0].valid);
    EXPECT_EQ(hex(s.sta.igtk[0].key, 16), hex(ap.igtk, 16));
    EXPECT_EQ(s.sta.igtk[0].ipn, 2u);
}

/** The association request's RSN element and RSN Extension element, which message 2 repeats. */
bytes_t assoc_elements(const bytes_t &assoc)
{
    // After the SSID's 9 bytes and the 12 rates' 10 and 6.
    return bytes_t(assoc.begin() + 24 + 4 + 9 + 10 + 6, assoc.end());
}

void transition_join(bool h2e)
{
    Station     s;
    AccessPoint ap(password, h2e);
    auto        ap_rsn  = rsn_of({2, 8}, 0x008C);
    bytes_t     ap_rsnx = h2e ? bytes_t{244, 1, 0x20} : bytes_t{};
    wifi_bss    bss     = network(wpa2_wpa3, ap_rsn, ap_rsnx);

    authenticate(s, ap, bss);
    EXPECT_EQ(s.sta.sae_h2e, h2e);
    EXPECT_TRUE(s.logged_line(h2e ? "SAE commit sent to 02:11:22:33:44:55: group 19, hash-to-element, status 126"
                                  : "SAE commit sent to 02:11:22:33:44:55: group 19, hunting and pecking, status 0"));
    EXPECT_TRUE(s.logged_line("SAE confirm received: send-confirm 1, verified"));

    // The association request: SAE, MFPC, and the RSN Extension of hash-to-element.
    uint8_t ours[WIFI_RSN_STA_MAX];
    size_t  n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);
    bytes_t expected(ours, ours + n);

    if(h2e) expected = expected + bytes_t{244, 1, 0x20};

    EXPECT_EQ(hex(assoc_elements(s.sent[2]).data(), expected.size()), hex(expected.data(), expected.size()));
    EXPECT_EQ(assoc_elements(s.sent[2]).size(), expected.size());

    handshake(s, ap, ap_rsn, ap_rsnx, WIFI_KEY_INFO_VERSION_AKM, expected);
    EXPECT_EQ(s.sta.security, wpa3);
    EXPECT_TRUE(s.logged_line("PMKID the same as SAE's"));

    for(const auto &line : s.log)
    {
        EXPECT_EQ(line.find(password), std::string::npos);
        EXPECT_EQ(line.find(hex(ap.tk, 4)), std::string::npos);
        EXPECT_EQ(line.find(hex(ap.pmk, 4)), std::string::npos);
    }
}

TEST(WifiWpa3, TransitionNetworkJoinedWithSae) { transition_join(false); }

TEST(WifiWpa3, HashToElement) { transition_join(true); }

TEST(WifiWpa3, ProtectedManagementFrames)
{
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({2, 8}, 0x008C);
    wifi_bss    bss    = network(wpa2_wpa3, ap_rsn);
    uint8_t     ours[WIFI_RSN_STA_MAX];
    size_t      n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);

    authenticate(s, ap, bss);
    handshake(s, ap, ap_rsn, {}, WIFI_KEY_INFO_VERSION_AKM, bytes_t(ours, ours + n));

    // The access point's SA Query request, protected: a protected response of the same transaction.
    size_t sent = s.sent.size();

    s.receive(ap.protect(management(13, {8, 0, 0xAB, 0xCD})), 100);
    ASSERT_EQ(s.sent.size(), sent + 1);

    bytes_t response = ap.unprotect(s.sent.back());

    EXPECT_EQ(hex(response.data(), 1), "d0");
    EXPECT_EQ(hex(response.data() + 24, 4), "0801abcd");
    EXPECT_EQ(s.sta.mgmt_protected_rx, 1u);

    // The same request again, a replay: not answered.
    ap.tx_pn--;
    s.receive(ap.protect(management(13, {8, 0, 0xAB, 0xCD})), 110);
    EXPECT_EQ(s.sent.size(), sent + 1);

    // An SA Query request in the clear: not answered.
    s.receive(management(13, {8, 0, 0x11, 0x22}), 120);
    EXPECT_EQ(s.sent.size(), sent + 1);

    // An unprotected deauthentication, as anyone could forge: ignored, and the station asks with an SA Query, which
    // the access point answers: the connection goes on.
    s.receive(management(12, {7, 0}), 200);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);
    ASSERT_EQ(s.sent.size(), sent + 2);

    bytes_t query = ap.unprotect(s.sent.back());

    ASSERT_EQ(hex(query.data() + 24, 2), "0800");
    s.receive(ap.protect(management(13, {8, 1, query[26], query[27]})), 210);
    EXPECT_FALSE(s.sta.sa_query);
    wifi_sta_tick(&s.sta, 2000);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // Again, but the access point lost the association and cannot answer: after the SA Query's tries, the
    // connection ends with the unprotected frame's reason.
    s.receive(management(10, {4, 0}), 2100);

    for(uint64_t t = 2100; t <= 2100 + (WIFI_SA_QUERY_TRIES + 1) * WIFI_SA_QUERY_MS; t += WIFI_SA_QUERY_MS)
    {
        s.receive(management(8, bytes_t(12, 0), all), t);
        wifi_sta_tick(&s.sta, t);
    }

    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DISASSOCIATED);
    EXPECT_EQ(s.sta.reason, 4);
}

/** What a device of DOS64_WIFI_DEVICE_MGMT_DECRYPT hands on of a protected frame: CCMP header kept, body decrypted. */
bytes_t decrypted_by_device(const bytes_t &plain, const bytes_t &protected_frame)
{
    bytes_t out(protected_frame.begin(), protected_frame.begin() + 24 + WIFI_CCMP_HEADER);

    out.insert(out.end(), plain.begin() + 24, plain.end());
    return out;
}

TEST(WifiWpa3, ManagementFramesTheDeviceDecrypted)
{
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({2, 8}, 0x008C);
    wifi_bss    bss    = network(wpa2_wpa3, ap_rsn);
    uint8_t     ours[WIFI_RSN_STA_MAX];
    size_t      n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);

    authenticate(s, ap, bss);
    handshake(s, ap, ap_rsn, {}, WIFI_KEY_INFO_VERSION_AKM, bytes_t(ours, ours + n));

    // The pairwise key in a device that decrypts management frames too, as the AX210's firmware does (D342).
    s.sta.pairwise.hardware = true;
    s.sta.device_flags |= WIFI_DEVICE_MGMT_DECRYPT;

    // The access point's SA Query request, decrypted by the device: answered, protected.
    size_t  sent  = s.sent.size();
    bytes_t query = management(13, {8, 0, 0xAB, 0xCD});

    s.receive(decrypted_by_device(query, ap.protect(query)), 100);
    ASSERT_EQ(s.sent.size(), sent + 1);
    EXPECT_EQ(hex(ap.unprotect(s.sent.back()).data() + 24, 4), "0801abcd");
    EXPECT_EQ(s.sta.mgmt_protected_rx, 1u);

    // Its ADDBA request, which the AX210's firmware decrypted and IWX.SYS dropped, the access point asking again and
    // again: a station without A-MPDUs declines it, protected.
    bytes_t addba = management(13, {3, 0, 7, 0x03, 0x10, 0, 0, 0x10, 0});

    s.receive(decrypted_by_device(addba, ap.protect(addba)), 110);
    ASSERT_EQ(s.sent.size(), sent + 2);

    bytes_t answer = ap.unprotect(s.sent.back());

    EXPECT_EQ(hex(answer.data() + 24, 3), "030107");  // Block Ack, ADDBA response, its dialog token.
    EXPECT_EQ(s.sta.addba_declined, 1u);

    // A replay of the device's frames is refused as any other's.
    ap.tx_pn--;
    s.receive(decrypted_by_device(query, ap.protect(query)), 120);
    EXPECT_EQ(s.sent.size(), sent + 2);

    // Without the flag, such a frame is no CCMP frame: its MIC is wrong, and it is not taken.
    s.sta.device_flags &= ~(uint32_t)WIFI_DEVICE_MGMT_DECRYPT;
    s.receive(decrypted_by_device(query, ap.protect(query)), 130);
    EXPECT_EQ(s.sent.size(), sent + 2);
    EXPECT_EQ(s.sta.mgmt_protected_rx, 2u);
}

TEST(WifiWpa3, ProtectedDeauthenticationAndBip)
{
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({8}, 0x00CC);
    wifi_bss    bss    = network(wpa3, ap_rsn);
    uint8_t     ours[WIFI_RSN_STA_MAX];
    size_t      n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC | WIFI_RSN_CAPABILITY_MFPR, false);

    // WPA3 alone, which requires protected management frames: MFPR in the station's element too.
    authenticate(s, ap, bss);
    handshake(s, ap, ap_rsn, {}, WIFI_KEY_INFO_VERSION_AKM, bytes_t(ours, ours + n));

    // A broadcast deauthentication without an MMIE, or a wrong one, or replayed: ignored.
    s.receive(management(12, {3, 0}, all), 100);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    uint8_t frame[64];
    bytes_t plain = management(12, {3, 0}, all);

    std::memcpy(frame, plain.data(), plain.size());

    size_t length = wifi_bip_protect(ap.igtk, 4, 2, frame, plain.size());

    s.receive(bytes_t(frame, frame + length), 110);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    std::memcpy(frame, plain.data(), plain.size());
    length = wifi_bip_protect(ap.igtk, 4, 3, frame, plain.size());
    frame[length - 1] ^= 1;
    s.receive(bytes_t(frame, frame + length), 120);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // Right, and new: the connection ends.
    std::memcpy(frame, plain.data(), plain.size());
    length = wifi_bip_protect(ap.igtk, 4, 3, frame, plain.size());
    s.receive(bytes_t(frame, frame + length), 130);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DEAUTHENTICATED);
    EXPECT_EQ(s.sta.reason, 3);
}

TEST(WifiWpa3, ProtectedDeauthenticationEnds)
{
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({2, 8}, 0x008C);
    wifi_bss    bss    = network(wpa2_wpa3, ap_rsn);
    uint8_t     ours[WIFI_RSN_STA_MAX];
    size_t      n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);

    authenticate(s, ap, bss);
    handshake(s, ap, ap_rsn, {}, WIFI_KEY_INFO_VERSION_AKM, bytes_t(ours, ours + n));
    s.receive(ap.protect(management(12, {2, 0})), 100);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DEAUTHENTICATED);
    EXPECT_EQ(s.sta.reason, 2);
}

// An access point that still had the station's last association drops the new authentication with it, and says so
// to the association request: the station authenticates again, once.
TEST(WifiWpa3, AuthenticatesAgainWhenTheAccessPointForgotIt)
{
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({2, 8}, 0x008C);
    wifi_bss    bss    = network(wpa2_wpa3, ap_rsn);
    uint8_t     ours[WIFI_RSN_STA_MAX];
    size_t      n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC, false);

    authenticate(s, ap, bss);
    s.receive(management(12, {9, 0}), 25);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);
    ASSERT_EQ(s.sent.size(), 4u);
    EXPECT_EQ(s.sent[3][0], 0xB0);
    EXPECT_TRUE(s.logged_line("authenticating again"));

    // The access point's answer to the association's second try comes now: no news while authenticating.
    s.receive(management(12, {9, 0}), 25);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);
    EXPECT_TRUE(s.logged_line("while authenticating: of an earlier frame, ignored"));

    // A new commit, another scalar, and the exchange again.
    AccessPoint again(password);

    s.receive(again.commit(s.sent[3]), 26);
    ASSERT_EQ(s.sent.size(), 5u);
    s.receive(again.confirm(s.sent[4]), 27);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    EXPECT_EQ(hex(s.sta.pmkid, 16), hex(again.sae.pmkid, 16));
    handshake(s, again, ap_rsn, {}, WIFI_KEY_INFO_VERSION_AKM, bytes_t(ours, ours + n));
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_CONNECTED);

    // Connected, nothing of SAE is kept, its password element neither.
    const uint8_t *sae = reinterpret_cast<const uint8_t *>(&s.sta.sae);

    EXPECT_TRUE(std::all_of(sae, sae + sizeof(s.sta.sae), [](uint8_t b) { return b == 0; }));
}

// An access point that starts SAE over after the station's commit, with a commit of another scalar: the station takes
// it, its own commit as it was, and confirms the new keys, which the access point accepts.
TEST(WifiWpa3, AccessPointStartingSaeOver)
{
    Station     s;
    AccessPoint first(password);
    wifi_bss    bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    ASSERT_EQ(s.sent.size(), 1u);
    s.receive(first.commit(s.sent[0]), 10);
    ASSERT_EQ(s.sent.size(), 2u);
    ASSERT_EQ(s.sta.sae_step, WIFI_SAE_CONFIRMED);

    // The access point starts over: a new commit, of another scalar, to the station's same commit.
    AccessPoint again(password);

    again.next = 0x0123456789ABCDEFull;
    ASSERT_TRUE(wifi_sae_commit(&again.sae, random_bytes, &again.next));

    s.receive(again.commit(s.sent[0]), 20);
    ASSERT_EQ(s.sent.size(), 3u);
    EXPECT_TRUE(s.logged_line("the access point started over"));

    bytes_t confirm = again.confirm(s.sent[2]);

    ASSERT_FALSE(confirm.empty());
    s.receive(confirm, 30);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    EXPECT_EQ(hex(s.sta.pmkid, 16), hex(again.sae.pmkid, 16));
}

// Only once: the same refusal again ends the join.
TEST(WifiWpa3, AuthenticatesAgainOnlyOnce)
{
    Station     s;
    AccessPoint ap(password);
    wifi_bss    bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    authenticate(s, ap, bss);
    s.receive(management(12, {9, 0}), 25);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_AUTHENTICATING);

    AccessPoint again(password);

    s.receive(again.commit(s.sent[3]), 26);
    s.receive(again.confirm(s.sent[4]), 27);
    ASSERT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    s.receive(management(12, {9, 0}), 28);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_DEAUTHENTICATED);
    EXPECT_EQ(s.sta.reason, 9);
}

TEST(WifiWpa3, AntiCloggingToken)
{
    for(bool h2e : {false, true})
    {
        Station     s;
        AccessPoint ap(password, h2e);
        bytes_t     rsnx = h2e ? bytes_t{244, 1, 0x20} : bytes_t{};
        wifi_bss    bss  = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C), rsnx);

        ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);

        // Status 76: the group, then the token, in its container for hash-to-element.
        bytes_t body = {3, 0, 1, 0, 76, 0, 19, 0};

        if(h2e) body = body + bytes_t{255, 5, 93};

        body = body + bytes_t{0xDE, 0xAD, 0xBE, 0xEF};
        s.receive(management(11, body), 10);
        ASSERT_EQ(s.sent.size(), 2u);

        const bytes_t &again = s.sent[1];

        if(h2e)
        {
            EXPECT_EQ(again.size(), 24u + 8 + 96 + 3 + 4);
            EXPECT_EQ(hex(again.data() + again.size() - 7, 7), "ff055ddeadbeef");
        }
        else
        {
            EXPECT_EQ(again.size(), 24u + 8 + 4 + 96);
            EXPECT_EQ(hex(again.data() + 32, 4), "deadbeef");
        }

        EXPECT_TRUE(s.logged_line("anti-clogging token, 4 bytes"));

        // The same commit, with the token: the exchange goes on.
        bytes_t stripped = again;

        if(h2e)
            stripped.resize(stripped.size() - 7);
        else
            stripped.erase(stripped.begin() + 32, stripped.begin() + 36);

        s.receive(ap.commit(stripped), 20);
        ASSERT_EQ(s.sent.size(), 3u);
        s.receive(ap.confirm(s.sent[2]), 30);
        EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);
    }
}

TEST(WifiWpa3, WrongPassword)
{
    // The access point cannot check the confirm, of another password, and says nothing: after the tries, the
    // passphrase is wrong.
    Station     s;
    AccessPoint ap("not the right one");
    wifi_bss    bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(ap.commit(s.sent[0]), 10);
    ASSERT_EQ(s.sent.size(), 2u);
    EXPECT_TRUE(ap.confirm(s.sent[1]).empty());

    for(uint64_t t = 10; t <= 10 + (WIFI_SAE_TRIES + 1) * WIFI_SAE_TRY_MS; t += WIFI_SAE_TRY_MS)
    {
        s.receive(management(8, bytes_t(12, 0), all), t);
        wifi_sta_tick(&s.sta, t);
    }

    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_WRONG_PASSPHRASE);

    // The confirms sent, of send-confirm 1 up.
    unsigned confirms = 0;

    for(const auto &f : s.sent)
        if(f.size() == 64 && f[26] == 2) confirms++;

    EXPECT_EQ(confirms, WIFI_SAE_TRIES);
}

// An access point that answers the station's confirm with status 15: the password is wrong, as NET tells it.
TEST(WifiWpa3, ConfirmRefusedForTheWrongPassword)
{
    Station     s;
    AccessPoint ap(password);
    wifi_bss    bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(ap.commit(s.sent[0]), 10);
    ASSERT_EQ(s.sta.sae_step, WIFI_SAE_CONFIRMED);
    s.receive(management(11, {3, 0, 2, 0, 15, 0}), 20);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_WRONG_PASSPHRASE);
    EXPECT_EQ(s.sta.status, 15);
}

TEST(WifiWpa3, CommitRefused)
{
    Station  s;
    wifi_bss bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(management(11, {3, 0, 1, 0, 77, 0, 19, 0}), 10);
    EXPECT_EQ(s.sta.failure, DOS64_WIFI_FAIL_REFUSED);
    EXPECT_EQ(s.sta.status, 77);
}

TEST(WifiWpa3, ShortPasswordOnlySae)
{
    // A WPA3 network takes a password PSK would not: 4 characters.
    Station     s;
    AccessPoint ap("abcd");
    wifi_bss    bss = network(wpa3, rsn_of({8}, 0x00C0));

    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, "abcd", 4, 0), DOS64_WIFI_FAIL_NONE);
    s.receive(ap.commit(s.sent[0]), 10);
    bytes_t confirm = ap.confirm(s.sent[1]);

    ASSERT_FALSE(confirm.empty());
    s.receive(confirm, 20);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_ASSOCIATING);

    // A WPA2 network does not take it without the PMK PSK needs.
    Station  t;
    wifi_bss wpa2 = network(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK, rsn_of({2}, 0));

    EXPECT_EQ(wifi_sta_join(&t.sta, &wpa2, nullptr, "abcd", 4, 0), DOS64_WIFI_FAIL_PASSPHRASE);
}

TEST(WifiWpa3, Wpa2RequiringProtectionWithPskSha256)
{
    // PSK-SHA256 and protection required: the KDF of SHA-256, key descriptor version 3's AES-CMAC.
    Station     s;
    AccessPoint ap(password);
    auto        ap_rsn = rsn_of({6}, 0x00C0);
    wifi_bss    bss    = network(DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK, ap_rsn);

    ASSERT_TRUE(wifi_pmk(password, sizeof(password) - 1, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));
    std::memset(ap.sae.pmkid, 0, 16);
    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, ap.pmk, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    EXPECT_EQ(s.sta.akm, WIFI_AKM_PSK_SHA256);
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 6), "000001000000");
    s.receive(management(11, {0, 0, 2, 0, 0, 0}), 10);

    uint8_t ours[WIFI_RSN_STA_MAX];
    size_t  n = wifi_rsn_build(ours, WIFI_AKM_PSK_SHA256, WIFI_RSN_CAPABILITY_MFPC | WIFI_RSN_CAPABILITY_MFPR, false);

    EXPECT_EQ(hex(assoc_elements(s.sent[1]).data(), n), hex(ours, n));
    handshake(s, ap, ap_rsn, {}, WIFI_KEY_INFO_VERSION_3, bytes_t(ours, ours + n));
    EXPECT_EQ(s.sta.security, DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK);
}

TEST(WifiWpa3, TransitionNetworkJoinedWithAPskOfHexadecimalDigits)
{
    // 64 hexadecimal digits are WPA2's PSK, never SAE's password: a WPA2/WPA3 network is joined with PSK (D355).
    Station     s;
    AccessPoint ap(password);
    wifi_bss    bss = network(wpa2_wpa3, rsn_of({2, 8}, 0x008C));

    ASSERT_TRUE(wifi_pmk(password, sizeof(password) - 1, reinterpret_cast<const uint8_t *>("HomeNet"), 7, ap.pmk));

    std::string psk = hex(ap.pmk, WIFI_PMK_LENGTH);
    uint8_t     pmk[WIFI_PMK_LENGTH];

    ASSERT_EQ(psk.size(), 64u);
    ASSERT_TRUE(wifi_pmk(psk.c_str(), psk.size(), nullptr, 0, pmk));
    ASSERT_EQ(wifi_sta_join(&s.sta, &bss, pmk, psk.c_str(), psk.size(), 0), DOS64_WIFI_FAIL_NONE);
    EXPECT_EQ(s.sta.akm, WIFI_AKM_PSK);
    EXPECT_TRUE(s.logged_line(
        "joining with PSK, WPA2-Personal of a WPA2/WPA3 network, with a PSK of 64 hexadecimal digits; management "
        "frames protected"));
    ASSERT_EQ(s.sent.size(), 1u);
    EXPECT_EQ(hex(s.sent[0].data() + 24, 6), "000001000000");
    s.receive(management(11, {0, 0, 2, 0, 0, 0}), 10);

    uint8_t ours[WIFI_RSN_STA_MAX];
    size_t  n = wifi_rsn_build(ours, WIFI_AKM_PSK, WIFI_RSN_CAPABILITY_MFPC, false);

    // The association request asks for PSK; its 4-way handshake is WPA2's, which wpa_tests.cpp tries.
    EXPECT_EQ(hex(assoc_elements(s.sent[1]).data(), n), hex(ours, n));

    // A passphrase of the same network is SAE's.
    Station t;

    ASSERT_EQ(wifi_sta_join(&t.sta, &bss, ap.pmk, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_NONE);
    EXPECT_EQ(t.sta.akm, WIFI_AKM_SAE);
}

TEST(WifiWpa3, Message3WithoutTheRsnExtension)
{
    // The beacons said hash-to-element; message 3 does not: a downgrade, refused.
    Station     s;
    AccessPoint ap(password, true);
    auto        ap_rsn = rsn_of({2, 8}, 0x008C);
    wifi_bss    bss    = network(wpa2_wpa3, ap_rsn, {244, 1, 0x20});

    authenticate(s, ap, bss);
    s.receive(management(1, {0x11, 0x04, 0, 0, 0x01, 0xC0, 0x01, 0x02, 0x82, 0x84}), 30);
    s.receive(data_frame(ap.key_frame(WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_ACK, 1, {})), 40);

    bytes_t        m2 = eapol_of(s.sent.back());
    wifi_eapol_key k2;

    ASSERT_TRUE(wifi_eapol_key_parse(m2.data(), m2.size(), &k2));
    ap.derive(k2.nonce);
    s.receive(data_frame(ap.key_frame(WIFI_KEY_INFO_PAIRWISE | WIFI_KEY_INFO_INSTALL | WIFI_KEY_INFO_ACK |
                                          WIFI_KEY_INFO_MIC | WIFI_KEY_INFO_SECURE | WIFI_KEY_INFO_ENCRYPTED,
                                      2, ap.wrap(ap_rsn + ap.gtk_kde()))),
              50);
    EXPECT_EQ(s.sta.state, DOS64_WIFI_STATE_FAILED);
    EXPECT_TRUE(s.logged_line("RSN Extension element of EAPOL-Key 3 of 4"));
}

/// 6 GHz and 802.11ax (D306).

/** The device's HE capabilities: 40, 80 and 160 MHz, LDPC, 1x HE-LTF with 0.8 us, RX STBC, 16 us of packet padding,
 *  HE-MCS 0 to 11 of two streams; at 6 GHz, 4 us between MPDUs, A-MPDUs of 64 KiB, 3895-byte MPDUs, SMPS off. */
wifi_he device_he()
{
    wifi_he he = {};

    he.phy[0] = WIFI_HE_PHY0_40MHZ_24GHZ | WIFI_HE_PHY0_80MHZ | WIFI_HE_PHY0_160MHZ;
    he.phy[1] = 0x60;
    he.phy[2] = WIFI_HE_PHY2_STBC_RX;
    he.phy[9] = 0x80;

    for(auto &m : he.mcs) m = 0xFFFA;

    he.band_6ghz = 0x061D;
    return he;
}

/** HomeNet on 6 GHz's channel 37, 160 MHz wide: WPA3 alone, with protection required and hash-to-element. */
wifi_bss six_ghz_network(const bytes_t &ap_rsn, const bytes_t &ap_rsnx)
{
    wifi_bss    b = network(wpa3, ap_rsn, ap_rsnx);
    wifi_beacon parsed;
    auto f = beacon(home, 0x0411,
                    ssid("HomeNet") + bytes_t{1, 8, 0x8C, 0x12, 0x98, 0x24, 0xB0, 0x48, 0x60, 0x6C} + ap_rsn + ap_rsnx +
                        he_capabilities() + he_operation_6ghz(37, 3, 39, 47) + he_6ghz_capabilities(0x063D) +
                        wmm_parameters());
    bss_table table;

    EXPECT_TRUE(wifi_parse_beacon(f.data(), f.size(), &parsed));
    EXPECT_EQ(wifi_bss_add(&table, &parsed, 6135, -55, 0), 0);
    b         = table.entries[0];
    b.channel = 37;
    return b;
}

TEST(WifiWpa3, SixGhzJoinWithHeOn160Mhz)
{
    Station     s;
    AccessPoint ap(password, true);
    auto        ap_rsn  = rsn_of({8}, 0x00CC);
    bytes_t     ap_rsnx = {244, 1, 0x20};
    wifi_bss    bss     = six_ghz_network(ap_rsn, ap_rsnx);
    wifi_he     he      = device_he();
    const char *why     = nullptr;

    EXPECT_EQ(bss.mhz, 6135);
    EXPECT_TRUE(bss.he);
    EXPECT_TRUE(wifi_6ghz_security(&bss, &why)) << why;

    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS | WIFI_DEVICE_RATE_CONTROL, nullptr);
    wifi_sta_device_wide(&s.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80 | WIFI_WIDTH_160, nullptr);
    wifi_sta_device_he(&s.sta, &he);
    authenticate(s, ap, bss);
    EXPECT_TRUE(s.sta.sae_h2e);
    EXPECT_TRUE(s.sta.he);
    EXPECT_FALSE(s.sta.ht);
    EXPECT_TRUE(s.sta.qos);
    EXPECT_TRUE(s.sta.pmf);
    EXPECT_EQ(s.sta.width, 160);
    EXPECT_EQ(s.sta.center_mhz, 6185);
    EXPECT_TRUE(s.logged_line("6 GHz: the network is on 160 MHz, the device takes 160: 160 MHz centred on 6185 MHz "
                              "(channel 47)"));
    EXPECT_TRUE(s.logged_line("802.11ax: yes"));
    EXPECT_TRUE(s.logged_line("802.11n: no, the network has none"));
    EXPECT_TRUE(s.logged_line("the channel: 160 MHz centred on 6185 MHz, channel 47 of 6 GHz"));

    // The association request, byte for byte after its fixed fields: the SSID, 6 GHz's eight OFDM rates, the RSN
    // element of SAE with MFPC and MFPR, the RSN Extension of hash-to-element, HE Capabilities, HE 6 GHz Band
    // Capabilities, and WMM's Information element; no HT Capabilities.
    const bytes_t &assoc = s.sent[2];
    uint8_t        ours[WIFI_RSN_STA_MAX];
    size_t         n = wifi_rsn_build(ours, WIFI_AKM_SAE, WIFI_RSN_CAPABILITY_MFPC | WIFI_RSN_CAPABILITY_MFPR, false);

    EXPECT_EQ(hex(assoc.data() + 24, 4), "11040a00");
    EXPECT_EQ(hex(assoc.data() + 28, assoc.size() - 28), "0007486f6d654e6574"
                                                         "01088c129824b048606c" +
                                                             hex(ours, n) +
                                                             "f40120"
                                                             "ff1a23000000000000"
                                                             "0e6008000000000000800"
                                                             "0faff"
                                                             "faff"
                                                             "faff"
                                                             "faff"
                                                             "ff033b1d06"
                                                             "dd070050f202000100");

    // The handshake, then connected, on 6 GHz.
    bytes_t expected(ours, ours + n);

    handshake(s, ap, ap_rsn, ap_rsnx, WIFI_KEY_INFO_VERSION_AKM, expected + bytes_t{244, 1, 0x20});
    EXPECT_TRUE(s.logged_line("connected to \"HomeNet\", 02:11:22:33:44:55, channel 37 of 6 GHz, 160 MHz wide, "
                              "802.11ax, WPA3-Personal, management frames protected"));
}

TEST(WifiWpa3, SixGhzNarrowerDevice)
{
    // A device of 80 MHz on the network's 160: the primary 80 MHz, channel 39's.
    Station     s;
    AccessPoint ap(password, true);
    auto        ap_rsn  = rsn_of({8}, 0x00CC);
    bytes_t     ap_rsnx = {244, 1, 0x20};
    wifi_bss    bss     = six_ghz_network(ap_rsn, ap_rsnx);
    wifi_he     he      = device_he();

    he.phy[0] &= uint8_t(~WIFI_HE_PHY0_160MHZ);
    wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);
    wifi_sta_device_wide(&s.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80 | WIFI_WIDTH_160, nullptr);
    wifi_sta_device_he(&s.sta, &he);
    authenticate(s, ap, bss);
    EXPECT_EQ(s.sta.width, 80);
    EXPECT_EQ(s.sta.center_mhz, 6145);

    // A device that tunes no 160 MHz channel itself, though its HE capabilities have them: 80 MHz too.
    Station     t;
    AccessPoint ap2(password, true);

    he.phy[0] |= WIFI_HE_PHY0_160MHZ;
    wifi_sta_device(&t.sta, WIFI_DEVICE_QOS, nullptr);
    wifi_sta_device_wide(&t.sta, WIFI_WIDTH_40 | WIFI_WIDTH_80, nullptr);
    wifi_sta_device_he(&t.sta, &he);
    authenticate(t, ap2, bss);
    EXPECT_EQ(t.sta.width, 80);
}

TEST(WifiWpa3, SixGhzRefusals)
{
    wifi_he he = device_he();

    // Hunting and pecking alone: not at 6 GHz, nothing sent.
    {
        Station  s;
        wifi_bss bss = six_ghz_network(rsn_of({8}, 0x00CC), {});

        wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);
        wifi_sta_device_he(&s.sta, &he);
        EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
        EXPECT_TRUE(s.sent.empty());
        EXPECT_TRUE(s.logged_line("6 GHz takes SAE's hash-to-element alone"));
    }

    // Protection not required.
    {
        Station  s;
        wifi_bss bss = six_ghz_network(rsn_of({8}, 0x0080), {244, 1, 0x20});

        wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);
        wifi_sta_device_he(&s.sta, &he);
        EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
        EXPECT_TRUE(s.sent.empty());
    }

    // WPA2 only.
    {
        Station  s;
        wifi_bss bss = six_ghz_network(rsn_of({2}, 0x00CC), {});

        bss.security = DOS64_WIFI_SECURITY_RSN | DOS64_WIFI_SECURITY_PSK;
        wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);
        wifi_sta_device_he(&s.sta, &he);
        EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
        EXPECT_TRUE(s.logged_line("it does not offer SAE"));
    }

    // A device without 802.11ax.
    {
        Station  s;
        wifi_bss bss = six_ghz_network(rsn_of({8}, 0x00CC), {244, 1, 0x20});

        wifi_sta_device(&s.sta, WIFI_DEVICE_QOS, nullptr);
        EXPECT_EQ(wifi_sta_join(&s.sta, &bss, nullptr, password, sizeof(password) - 1, 0), DOS64_WIFI_FAIL_UNSUPPORTED);
        EXPECT_TRUE(s.logged_line("6 GHz takes 802.11ax's stations alone"));
        EXPECT_TRUE(s.sent.empty());
    }
}

}  // namespace