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
 * @file json_tests.cpp
 * @brief Tests of QEMUGA's JSON parser and writer.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "json.h"

namespace
{

struct Parsed
{
    std::vector<json_value> values  = std::vector<json_value>(256);
    std::vector<char>       strings = std::vector<char>(4096);
    json_document           doc{};

    const json_value *parse(const std::string &text)
    {
        json_document_init(&doc, values.data(), values.size(), strings.data(), strings.size());
        return json_parse(&doc, text.data(), text.size());
    }
};

std::string write(const json_value *v)
{
    char        buffer[4096];
    json_writer w;

    json_writer_init(&w, buffer, sizeof(buffer));
    json_value_write(&w, v);
    return std::string(buffer, w.length);
}

}  // namespace

TEST(JsonTest, ParsesAQmpRequest)
{
    Parsed            p;
    const json_value *v = p.parse(R"( {"execute": "guest-sync", "arguments": {"id": 12345}, "id": "a"} )");

    ASSERT_NE(v, nullptr);
    ASSERT_EQ(v->type, JSON_OBJECT);
    EXPECT_TRUE(json_is(json_member(v, "execute"), "guest-sync"));

    const json_value *id = json_member(json_member(v, "arguments"), "id");

    ASSERT_NE(id, nullptr);
    EXPECT_TRUE(id->integer);
    EXPECT_EQ(id->number, 12345);
    EXPECT_EQ(json_member(v, "missing"), nullptr);
}

TEST(JsonTest, ParsesEveryKindOfValue)
{
    Parsed            p;
    const json_value *v = p.parse(R"([null, true, false, -0, 1.5e3, "x", [], {}])");

    ASSERT_NE(v, nullptr);

    json_type expected[] = {JSON_NULL,   JSON_TRUE,   JSON_FALSE, JSON_NUMBER,
                            JSON_NUMBER, JSON_STRING, JSON_ARRAY, JSON_OBJECT};
    int       i          = 0;

    for(const json_value *e = v->child; e; e = e->next) EXPECT_EQ(e->type, expected[i++]);

    EXPECT_EQ(i, 8);
    EXPECT_FALSE(v->child->next->next->next->next->integer);
    EXPECT_DOUBLE_EQ(v->child->next->next->next->next->real, 1500.0);
}

TEST(JsonTest, KeepsLargeIntegersExactly)
{
    Parsed p;

    const json_value *v = p.parse("[1766620800123456789, -9223372036854775808, 9223372036854775808]");

    ASSERT_NE(v, nullptr);
    EXPECT_TRUE(v->child->integer);
    EXPECT_EQ(v->child->number, 1766620800123456789LL);
    EXPECT_TRUE(v->child->next->integer);
    EXPECT_EQ(v->child->next->number, INT64_MIN);
    EXPECT_FALSE(v->child->next->next->integer);
}

TEST(JsonTest, DecodesEscapesAndSurrogatePairs)
{
    Parsed            p;
    const json_value *v = p.parse(R"("a\"b\\c\/d\n\u00e9\ud83d\ude00\u0000z")");

    ASSERT_NE(v, nullptr);
    ASSERT_EQ(v->type, JSON_STRING);
    EXPECT_EQ(std::string(v->string, v->length), std::string("a\"b\\c/d\n\xC3\xA9\xF0\x9F\x98\x80\0z", 16));
}

TEST(JsonTest, RefusesMalformedTexts)
{
    const char *bad[] = {"{",  "{\"a\"}", "{\"a\":1,}", "[1 2]", "tru",        "01",
                         "1.", "\"abc",   "\"\\x\"",    "{} {}", "[\"\x01\"]", ""};

    for(const char *text : bad)
    {
        Parsed p;

        EXPECT_EQ(p.parse(text), nullptr) << text;
        EXPECT_NE(p.doc.error, nullptr) << text;
    }
}

TEST(JsonTest, RefusesTextsTooDeep)
{
    Parsed p;

    EXPECT_EQ(p.parse(std::string(40, '[') + std::string(40, ']')), nullptr);
    EXPECT_NE(p.parse(std::string(20, '[') + std::string(20, ']')), nullptr);
}

TEST(JsonTest, RefusesTextsLargerThanTheDocument)
{
    std::vector<json_value> values(4);
    std::vector<char>       strings(8);
    json_document           doc;

    json_document_init(&doc, values.data(), values.size(), strings.data(), strings.size());
    EXPECT_EQ(json_parse(&doc, "[1,2,3,4,5]", 11), nullptr);
    EXPECT_EQ(json_parse(&doc, "\"a long string\"", 15), nullptr);
}

TEST(JsonTest, WritesWhatItParsedTheSame)
{
    Parsed      p;
    std::string text = R"({"a":[1,-2,true,false,null,"x\"y"],"b":{"c":{}},"d":[]})";

    EXPECT_EQ(write(p.parse(text)), text);
}

TEST(JsonTest, WritesObjectsAndArraysWithCommas)
{
    char        buffer[256];
    json_writer w;

    json_writer_init(&w, buffer, sizeof(buffer));
    json_begin_object(&w);
    json_key(&w, "return");
    json_begin_array(&w);
    json_integer(&w, 1);
    json_string(&w, "tab\there\x01");
    json_begin_object(&w);
    json_end_object(&w);
    json_end_array(&w);
    json_key(&w, "ok");
    json_bool(&w, true);
    json_end_object(&w);

    EXPECT_EQ(std::string(buffer, w.length), R"({"return":[1,"tab\there\u0001",{}],"ok":true})");
    EXPECT_FALSE(w.overflow);
}

TEST(JsonTest, RemembersItRanOutOfRoom)
{
    char        buffer[8];
    json_writer w;

    json_writer_init(&w, buffer, sizeof(buffer));
    json_string(&w, "longer than eight");
    EXPECT_TRUE(w.overflow);
    EXPECT_LE(w.length, sizeof(buffer));
}

TEST(JsonTest, Base64BothWays)
{
    const char *cases[][2] = {
        {      "",         ""},
        {     "f",     "Zg=="},
        {    "fo",     "Zm8="},
        {   "foo",     "Zm9v"},
        {"foobar", "Zm9vYmFy"}
    };

    for(auto &c : cases)
    {
        char        buffer[64];
        json_writer w;

        json_writer_init(&w, buffer, sizeof(buffer));
        json_base64(&w, (const uint8_t *)c[0], std::strlen(c[0]));
        EXPECT_EQ(std::string(buffer, w.length), std::string("\"") + c[1] + "\"");

        uint8_t out[16];
        int64_t n = json_base64_decode(c[1], std::strlen(c[1]), out, sizeof(out));

        ASSERT_EQ(n, (int64_t)std::strlen(c[0]));
        EXPECT_EQ(std::memcmp(out, c[0], (size_t)n), 0);
    }
}

TEST(JsonTest, Base64DecodingSkipsBlanksAndRefusesWhatIsNot)
{
    uint8_t out[16];

    EXPECT_EQ(json_base64_decode("Zm9v\nYmFy", 9, out, sizeof(out)), 6);
    EXPECT_EQ(json_base64_decode("Zm9vYmE", 7, out, sizeof(out)), 5);
    EXPECT_EQ(json_base64_decode("Zm*v", 4, out, sizeof(out)), -1);
    EXPECT_EQ(json_base64_decode("Zg==Zg", 6, out, sizeof(out)), -1);
    EXPECT_EQ(json_base64_decode("Z", 1, out, sizeof(out)), -1);
    EXPECT_EQ(json_base64_decode("Zm9vYmFy", 8, out, 3), -1);
}