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
 * @file lockdown_tests.cpp
 * @brief Tests of IPHETH.SYS's lockdown messages: the requests it writes, and the answers it reads.
 */

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include "lockdown.h"

namespace
{

/** The iPhone's lockdown: what the host sent, and what it was told. */
struct Lockdownd
{
    std::vector<std::string> sent;  // Each request's property list, without its length.
    std::string              request, error, type, value;
    int                      answers = 0;
    bool                     fail    = false;

    std::unique_ptr<lockdown> client = std::make_unique<lockdown>();

    Lockdownd()
    {
        lockdown_host h{};

        h.context = this;
        h.send    = [](void *c, const uint8_t *data, uint32_t n)
        {
            auto *d = static_cast<Lockdownd *>(c);

            if(d->fail) return false;

            uint32_t length = uint32_t(data[0]) << 24 | uint32_t(data[1]) << 16 | uint32_t(data[2]) << 8 | data[3];

            EXPECT_EQ(length + 4, n);
            d->sent.emplace_back(reinterpret_cast<const char *>(data) + 4, n - 4);
            return true;
        };
        h.answered = [](void *c, const char *request, const plist_node *reply, const char *error)
        {
            auto *d = static_cast<Lockdownd *>(c);

            d->answers++;
            d->request = request;
            d->error   = error ? error : "";

            const char *type = reply ? plist_get_string(reply, "Type") : nullptr;
            const char *v    = reply ? plist_get_string(reply, "Value") : nullptr;

            d->type  = type ? type : "";
            d->value = v ? v : "";
        };
        lockdown_init(client.get(), &h, "DOS64");
    }

    /** An answer, with its length. */
    static std::string message(const std::string &dict)
    {
        std::string plist = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n" + dict +
                            "</dict>\n</plist>\n";
        uint32_t    n     = uint32_t(plist.size());
        std::string m     = {char(n >> 24), char(n >> 16), char(n >> 8), char(n)};

        return m + plist;
    }

    void give(const std::string &bytes)
    { lockdown_input(client.get(), reinterpret_cast<const uint8_t *>(bytes.data()), uint32_t(bytes.size())); }
};

}  // namespace

TEST(Lockdown, QueryType)
{
    Lockdownd d;

    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    ASSERT_EQ(d.sent.size(), 1u);
    EXPECT_NE(d.sent[0].find("<key>Label</key>\n\t<string>DOS64</string>"), std::string::npos);
    EXPECT_NE(d.sent[0].find("<key>Request</key>\n\t<string>QueryType</string>"), std::string::npos);
    EXPECT_EQ(d.sent[0].rfind("<?xml", 0), 0u);

    // One request at a time.
    EXPECT_FALSE(lockdown_query_type(d.client.get()));

    d.give(Lockdownd::message("<key>Request</key><string>QueryType</string>"
                              "<key>Type</key><string>com.apple.mobile.lockdown</string>"));
    EXPECT_EQ(d.answers, 1);
    EXPECT_EQ(d.request, "QueryType");
    EXPECT_EQ(d.error, "");
    EXPECT_EQ(d.type, "com.apple.mobile.lockdown");
    EXPECT_TRUE(lockdown_query_type(d.client.get()));
}

TEST(Lockdown, GetValue)
{
    Lockdownd d;

    ASSERT_TRUE(lockdown_get_value(d.client.get(), nullptr, "UniqueDeviceID"));
    EXPECT_NE(d.sent[0].find("<key>Key</key>\n\t<string>UniqueDeviceID</string>"), std::string::npos);
    EXPECT_EQ(d.sent[0].find("<key>Domain</key>"), std::string::npos);

    d.give(Lockdownd::message("<key>Key</key><string>UniqueDeviceID</string><key>Request</key><string>GetValue</string>"
                              "<key>Value</key><string>00008140-000969093A84801C</string>"));
    EXPECT_EQ(d.value, "00008140-000969093A84801C");

    ASSERT_TRUE(lockdown_get_value(d.client.get(), "com.apple.mobile.battery", "BatteryCurrentCapacity"));
    EXPECT_NE(d.sent[1].find("<key>Domain</key>\n\t<string>com.apple.mobile.battery</string>"), std::string::npos);
}

TEST(Lockdown, Errors)
{
    Lockdownd d;

    ASSERT_TRUE(lockdown_request(d.client.get(), "Pair", nullptr, nullptr));
    d.give(Lockdownd::message("<key>Error</key><string>PairingDialogResponsePending</string>"
                              "<key>Request</key><string>Pair</string>"));
    EXPECT_EQ(d.request, "Pair");
    EXPECT_EQ(d.error, "PairingDialogResponsePending");

    ASSERT_TRUE(lockdown_request(d.client.get(), "StartSession", nullptr, nullptr));
    d.give(
        Lockdownd::message("<key>Request</key><string>StartSession</string><key>Result</key><string>Failure</string>"));
    EXPECT_EQ(d.error, "Failure");

    // An answer to another request.
    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    d.give(Lockdownd::message("<key>Request</key><string>GetValue</string>"));
    EXPECT_EQ(d.error, "BadReply");

    // Unpair's answer may name no request.
    ASSERT_TRUE(lockdown_request(d.client.get(), "Unpair", nullptr, nullptr));
    d.give(Lockdownd::message("<key>Result</key><string>Success</string>"));
    EXPECT_EQ(d.error, "");

    // Not a property list.
    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    d.give(std::string("\0\0\0\5hello", 9));
    EXPECT_EQ(d.error, "BadReply");
}

TEST(Lockdown, PiecesAndJoined)
{
    Lockdownd d;

    std::string first  = Lockdownd::message("<key>Request</key><string>QueryType</string>"
                                            "<key>Type</key><string>com.apple.mobile.lockdown</string>");
    std::string second = Lockdownd::message("<key>Request</key><string>GetValue</string>"
                                            "<key>Value</key><string>iPhone</string>");

    // A byte at a time.
    ASSERT_TRUE(lockdown_query_type(d.client.get()));

    for(char c : first) d.give(std::string(1, c));

    EXPECT_EQ(d.answers, 1);
    EXPECT_EQ(d.type, "com.apple.mobile.lockdown");

    // The next answer split across its length.
    ASSERT_TRUE(lockdown_get_value(d.client.get(), nullptr, "DeviceName"));
    d.give(second.substr(0, 2));
    d.give(second.substr(2));
    EXPECT_EQ(d.answers, 2);
    EXPECT_EQ(d.value, "iPhone");
}

TEST(Lockdown, TooLongOrEmpty)
{
    Lockdownd d;

    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    d.give(std::string("\x7f\0\0\0", 4));
    EXPECT_EQ(d.error, "BadReply");
    EXPECT_EQ(d.answers, 1);

    // An empty message does not hang it, and the next answer reads.
    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    d.give(std::string("\0\0\0\0", 4));
    EXPECT_EQ(d.error, "BadReply");
    ASSERT_TRUE(lockdown_query_type(d.client.get()));
    d.give(Lockdownd::message("<key>Request</key><string>QueryType</string><key>Type</key><string>x</string>"));
    EXPECT_EQ(d.type, "x");
}

TEST(Lockdown, SendFails)
{
    Lockdownd d;

    d.fail = true;
    EXPECT_FALSE(lockdown_query_type(d.client.get()));
    d.fail = false;
    EXPECT_TRUE(lockdown_query_type(d.client.get()));
}

TEST(Lockdown, Fields)
{
    Lockdownd d;

    auto fields = [](plist_writer *w, void *)
    {
        plist_key(w, "HostID");
        plist_string(w, "1234");
        plist_key(w, "SystemBUID");
        plist_string(w, "ABCD");
    };

    ASSERT_TRUE(lockdown_request(d.client.get(), "StartSession", fields, nullptr));
    EXPECT_NE(d.sent[0].find("<key>HostID</key>\n\t<string>1234</string>\n\t<key>SystemBUID</key>"), std::string::npos);
}