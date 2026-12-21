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
 * @file plist_tests.cpp
 * @brief Tests of IPHETH.SYS's XML property lists: reading lockdown's answers, and writing its requests.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "plist.h"

namespace
{

/** Reads @p text with an arena of @p size bytes. */
struct Parsed
{
    std::vector<uint8_t> memory;
    plist_arena          arena{};
    plist_node          *root;

    explicit Parsed(const std::string &text, size_t size = 65536) : memory(size)
    {
        arena = {memory.data(), memory.size(), 0};
        root  = plist_parse(text.data(), text.size(), &arena);
    }
};

const char header[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                      "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n";

std::string wrap(const std::string &value)
{ return header + std::string("<plist version=\"1.0\">\n") + value + "</plist>\n"; }

}  // namespace

TEST(Plist, LockdownAnswer)
{
    Parsed p(wrap("<dict>\n\t<key>Request</key>\n\t<string>QueryType</string>\n\t<key>Type</key>\n"
                  "\t<string>com.apple.mobile.lockdown</string>\n</dict>\n"));

    ASSERT_NE(p.root, nullptr);
    EXPECT_EQ(p.root->type, PLIST_DICT);
    EXPECT_STREQ(plist_get_string(p.root, "Request"), "QueryType");
    EXPECT_STREQ(plist_get_string(p.root, "Type"), "com.apple.mobile.lockdown");
    EXPECT_EQ(plist_get(p.root, "Missing"), nullptr);
    EXPECT_EQ(plist_get_string(p.root, "missing"), nullptr);
}

TEST(Plist, Values)
{
    Parsed p(wrap("<dict><key>Data</key><data>\n\tSGVs\n\tbG8=\n\t</data><key>Count</key><integer>-42</integer>"
                  "<key>Big</key><integer>9007199254740993</integer><key>Yes</key><true/><key>No</key><false/>"
                  "<key>Real</key><real>1.5</real><key>When</key><date>2026-12-21T12:00:00Z</date>"
                  "<key>Empty</key><string/><key>List</key><array><string>a</string><integer>2</integer>"
                  "<dict/></array></dict>"));

    ASSERT_NE(p.root, nullptr);

    size_t         n    = 0;
    const uint8_t *data = plist_get_data(p.root, "Data", &n);

    ASSERT_NE(data, nullptr);
    EXPECT_EQ(std::string(reinterpret_cast<const char *>(data), n), "Hello");
    EXPECT_EQ(plist_get(p.root, "Count")->integer, -42);
    EXPECT_EQ(plist_get(p.root, "Big")->integer, 9007199254740993);
    EXPECT_TRUE(plist_get_boolean(p.root, "Yes", false));
    EXPECT_FALSE(plist_get_boolean(p.root, "No", true));
    EXPECT_TRUE(plist_get_boolean(p.root, "Missing", true));
    EXPECT_EQ(plist_get(p.root, "Real")->type, PLIST_REAL);
    EXPECT_STREQ(plist_get(p.root, "Real")->string, "1.5");
    EXPECT_STREQ(plist_get(p.root, "When")->string, "2026-12-21T12:00:00Z");
    EXPECT_STREQ(plist_get_string(p.root, "Empty"), "");

    const plist_node *list = plist_get(p.root, "List");

    ASSERT_NE(list, nullptr);
    ASSERT_EQ(list->type, PLIST_ARRAY);
    ASSERT_NE(list->first, nullptr);
    EXPECT_STREQ(list->first->string, "a");
    EXPECT_EQ(list->first->next->integer, 2);
    EXPECT_EQ(list->first->next->next->type, PLIST_DICT);
    EXPECT_EQ(list->first->next->next->first, nullptr);
    EXPECT_EQ(list->first->next->next->next, nullptr);
}

TEST(Plist, Entities)
{
    Parsed p(wrap("<dict><key>a&amp;b</key><string>&lt;x&gt; &quot;y&quot; &apos;z&apos; &#65;&#x42;&#xe9;&#x20AC;"
                  "</string></dict>"));

    ASSERT_NE(p.root, nullptr);
    EXPECT_STREQ(plist_get_string(p.root, "a&b"), "<x> \"y\" 'z' AB\xc3\xa9\xe2\x82\xac");
}

TEST(Plist, Comments)
{
    Parsed p(std::string(header) + "<!-- a comment -->\n<plist version=\"1.0\">\n<!-- another -->\n"
                                   "<dict><key>K</key><string>v</string></dict></plist>");

    ASSERT_NE(p.root, nullptr);
    EXPECT_STREQ(plist_get_string(p.root, "K"), "v");
}

TEST(Plist, Malformed)
{
    const char *bad[] = {
        "<dict><key>K</key><string>v</string>",                      // Not closed.
        "<dict><key>K</key><string>v</integer></dict>",              // Closed by another tag.
        "<dict><string>v</string></dict>",                           // No key.
        "<dict><key>K</key></dict>",                                 // No value.
        "<dict><key>K</key><data>!!!!</data></dict>",                // Not base64.
        "<dict><key>K</key><integer>12a</integer></dict>",           // Not a number.
        "<dict><key>K</key><thing>1</thing></dict>",                 // No such type.
        "<dict><key>K</key><string>&bogus;</string></dict>",         // No such entity.
        "<dict><key>K</key><string>&#x110000;</string></dict>",      // Past Unicode.
        "<array><array><array><array><array><array><array><array>",  // Not closed, and deep.
        "",
    };

    for(const char *text : bad)
    {
        Parsed p(wrap(text));

        EXPECT_EQ(p.root, nullptr) << text;
    }

    // Too deep: 40 arrays.
    std::string deep;

    for(int i = 0; i < 40; i++) deep += "<array>";

    for(int i = 0; i < 40; i++) deep += "</array>";

    EXPECT_EQ(Parsed(wrap(deep)).root, nullptr);
}

TEST(Plist, ArenaTooSmall)
{
    std::string text = wrap("<dict><key>Key</key><string>a long value that needs room</string></dict>");

    EXPECT_EQ(Parsed(text, 64).root, nullptr);
    EXPECT_NE(Parsed(text, 4096).root, nullptr);
}

TEST(Plist, Write)
{
    char         buffer[1024];
    plist_writer w;
    uint8_t      data[] = {'H', 'e', 'l', 'l', 'o', 0xFF};

    plist_begin(&w, buffer, sizeof(buffer));
    plist_dict_begin(&w);
    plist_key(&w, "Label");
    plist_string(&w, "DOS64 <&>");
    plist_key(&w, "Request");
    plist_string(&w, "QueryType");
    plist_key(&w, "Data");
    plist_data(&w, data, sizeof(data));
    plist_key(&w, "Number");
    plist_integer(&w, -9);
    plist_key(&w, "Flag");
    plist_boolean(&w, true);
    plist_key(&w, "List");
    plist_array_begin(&w);
    plist_integer(&w, 0);
    plist_array_end(&w);
    plist_dict_end(&w);

    size_t n = plist_end(&w);

    EXPECT_EQ(std::string(buffer, n), std::string(header) +
                                          "<plist version=\"1.0\">\n<dict>\n"
                                          "\t<key>Label</key>\n\t<string>DOS64 &lt;&amp;&gt;</string>\n"
                                          "\t<key>Request</key>\n\t<string>QueryType</string>\n"
                                          "\t<key>Data</key>\n\t<data>SGVsbG//</data>\n"
                                          "\t<key>Number</key>\n\t<integer>-9</integer>\n"
                                          "\t<key>Flag</key>\n\t<true/>\n"
                                          "\t<key>List</key>\n\t<array>\n\t\t<integer>0</integer>\n"
                                          "\t</array>\n</dict>\n</plist>\n");

    // What was written reads back.
    Parsed p(std::string(buffer, n));

    ASSERT_NE(p.root, nullptr);
    EXPECT_STREQ(plist_get_string(p.root, "Label"), "DOS64 <&>");

    size_t         length = 0;
    const uint8_t *back   = plist_get_data(p.root, "Data", &length);

    ASSERT_EQ(length, sizeof(data));
    EXPECT_EQ(std::vector<uint8_t>(back, back + length), std::vector<uint8_t>(data, data + sizeof(data)));
}

TEST(Plist, Base64Lengths)
{
    // Every length of a last group: none, one byte and two.
    for(size_t length = 0; length < 8; length++)
    {
        std::vector<uint8_t> data(length);

        for(size_t i = 0; i < length; i++) data[i] = uint8_t(i * 37 + 1);

        char         buffer[512];
        plist_writer w;

        plist_begin(&w, buffer, sizeof(buffer));
        plist_data(&w, data.data(), data.size());

        Parsed p(std::string(buffer, plist_end(&w)));

        ASSERT_NE(p.root, nullptr) << length;
        ASSERT_EQ(p.root->type, PLIST_DATA);
        EXPECT_EQ(std::vector<uint8_t>(p.root->data, p.root->data + p.root->length), data) << length;
    }
}

TEST(Plist, CopyNode)
{
    Parsed p(wrap("<dict><key>Record</key><dict><key>HostID</key><string>ABC</string><key>Cert</key>"
                  "<data>AAEC</data><key>Flag</key><false/></dict></dict>"));

    ASSERT_NE(p.root, nullptr);

    char         buffer[1024];
    plist_writer w;

    plist_begin(&w, buffer, sizeof(buffer));
    plist_dict_begin(&w);
    plist_key(&w, "PairRecord");
    plist_node_write(&w, plist_get(p.root, "Record"));
    plist_dict_end(&w);

    Parsed q(std::string(buffer, plist_end(&w)));

    ASSERT_NE(q.root, nullptr);

    const plist_node *record = plist_get(q.root, "PairRecord");

    EXPECT_STREQ(plist_get_string(record, "HostID"), "ABC");

    size_t n = 0;

    ASSERT_NE(plist_get_data(record, "Cert", &n), nullptr);
    EXPECT_EQ(n, 3u);
    EXPECT_FALSE(plist_get_boolean(record, "Flag", true));
}

TEST(Plist, WriterOverflow)
{
    char         buffer[100];
    plist_writer w;

    plist_begin(&w, buffer, sizeof(buffer));
    plist_dict_begin(&w);
    plist_key(&w, "Key");
    plist_string(&w, "value");
    plist_dict_end(&w);
    EXPECT_EQ(plist_end(&w), 0u);
    EXPECT_TRUE(w.overflow);
}