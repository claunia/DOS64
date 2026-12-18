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

extern "C"
{
#include "store.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
void sequence(uint8_t *fingerprint, uint8_t first)
{
    for(int i = 0; i < TLS_STORE_FINGERPRINT; i++) fingerprint[i] = (uint8_t)(first + i);
}

std::string set(const std::string &text, const char *host, unsigned port, const uint8_t *fingerprint)
{
    char   out[1024];
    size_t length = tls_store_set(text.data(), text.size(), host, port, fingerprint, out, sizeof(out));

    EXPECT_NE(length, 0u);
    return std::string(out, length);
}
}  // namespace

TEST(TlsStore, HexHasColons)
{
    uint8_t fingerprint[TLS_STORE_FINGERPRINT];
    char    hex[96];

    sequence(fingerprint, 0xE0);
    tls_store_hex(fingerprint, hex, sizeof(hex));
    EXPECT_STREQ(hex,
                 "E0:E1:E2:E3:E4:E5:E6:E7:E8:E9:EA:EB:EC:ED:EE:EF:F0:F1:F2:F3:F4:F5:F6:F7:F8:F9:FA:FB:FC:FD:FE:FF");
}

TEST(TlsStore, FindsByHostAndPort)
{
    const std::string text = "; accepted certificates\r\n"
                             "files.example:990 "
                             "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\r\n"
                             "\r\n"
                             "# another\n"
                             "FILES.example:21 E0:E1:E2:E3:E4:E5:E6:E7:E8:E9:EA:EB:EC:ED:EE:EF:"
                             "F0:F1:F2:F3:F4:F5:F6:F7:F8:F9:FA:FB:FC:FD:FE:FF";
    uint8_t           found[TLS_STORE_FINGERPRINT], wanted[TLS_STORE_FINGERPRINT];

    ASSERT_EQ(tls_store_find(text.data(), text.size(), "files.example", 990, found), 1);
    sequence(wanted, 0);
    EXPECT_EQ(memcmp(found, wanted, sizeof(found)), 0);

    ASSERT_EQ(tls_store_find(text.data(), text.size(), "Files.Example", 21, found), 1);
    sequence(wanted, 0xE0);
    EXPECT_EQ(memcmp(found, wanted, sizeof(found)), 0);

    EXPECT_EQ(tls_store_find(text.data(), text.size(), "files.example", 443, found), 0);
    EXPECT_EQ(tls_store_find(text.data(), text.size(), "files", 990, found), 0);
}

TEST(TlsStore, IgnoresShortAndBadFingerprints)
{
    const std::string text = "a.example:443 0001020304\r\n"
                             "b.example:443 zz0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\r\n";
    uint8_t           found[TLS_STORE_FINGERPRINT];

    EXPECT_EQ(tls_store_find(text.data(), text.size(), "a.example", 443, found), 0);
    EXPECT_EQ(tls_store_find(text.data(), text.size(), "b.example", 443, found), 0);
}

TEST(TlsStore, SetAddsAndReplaces)
{
    uint8_t first[TLS_STORE_FINGERPRINT], second[TLS_STORE_FINGERPRINT], found[TLS_STORE_FINGERPRINT];

    sequence(first, 0);
    sequence(second, 0x40);

    std::string text = set("; mine\r\nother.example:443 " + std::string(64, 'a') + "\r\n", "nas.local", 445, first);

    ASSERT_EQ(tls_store_find(text.data(), text.size(), "nas.local", 445, found), 1);
    EXPECT_EQ(memcmp(found, first, sizeof(found)), 0);

    text = set(text, "NAS.local", 445, second);
    ASSERT_EQ(tls_store_find(text.data(), text.size(), "nas.local", 445, found), 1);
    EXPECT_EQ(memcmp(found, second, sizeof(found)), 0);

    // The comment and the other server stay; the earlier acceptance is gone.
    EXPECT_EQ(text.find("; mine\r\n"), 0u);
    EXPECT_NE(text.find("other.example:443 "), std::string::npos);
    EXPECT_EQ(text.find("nas.local:445"), std::string::npos);
    EXPECT_NE(text.find("NAS.local:445 40:41:"), std::string::npos);
}

TEST(TlsStore, SetRefusesASmallBuffer)
{
    uint8_t fingerprint[TLS_STORE_FINGERPRINT];
    char    out[40];

    sequence(fingerprint, 0);
    EXPECT_EQ(tls_store_set("", 0, "host", 1, fingerprint, out, sizeof(out)), 0u);
}