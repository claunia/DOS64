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
 * @file manifest_tests.cpp
 * @brief Tests of packages' manifests, dependencies, versions and SHA-256.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include <pkg/manifest.h>

namespace
{
const char sample[] = "; DOS64 package\r\n"
                      "[Package]\r\n"
                      "Name=SDK\r\n"
                      "Version=0.01\r\n"
                      "Title = DOS64 SDK \r\n"
                      "Description=clang, lld and the libraries\r\n"
                      "Group=Development\r\n"
                      "Licenses=Apache-2.0 WITH LLVM-exception, BSD-3-Clause\r\n"
                      "Depends=DOS64 >= 0.01, NASM\r\n"
                      "Conflicts=OLDSDK < 2\r\n"
                      "Repository=https://example.org/dos64.git\r\n"
                      "Commit=0123456789abcdef0123456789abcdef01234567\r\n"
                      "Later=a key a later version adds\r\n"
                      "\r\n"
                      "[Sources]\r\n"
                      "third_party/llvm-project=89abcdef0123456789abcdef0123456789abcdef\r\n"
                      "\r\n"
                      "[Files]\r\n"
                      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad 3 - DEV\\BIN\\CLANG.EXE\r\n"
                      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855 0 c DEV\\My settings.INI\r\n";
}  // namespace

TEST(PkgManifest, Parse)
{
    pkg_manifest m;
    char         error[128];

    ASSERT_TRUE(pkg_manifest_parse(sample, &m, error, sizeof(error))) << error;
    EXPECT_STREQ(m.name, "SDK");
    EXPECT_STREQ(m.version, "0.01");
    EXPECT_STREQ(m.title, "DOS64 SDK");
    EXPECT_STREQ(m.licenses, "Apache-2.0 WITH LLVM-exception, BSD-3-Clause");
    ASSERT_EQ(m.depend_count, 2u);
    EXPECT_STREQ(m.depends[0].name, "DOS64");
    EXPECT_EQ(m.depends[0].relation, PKG_GREATER_EQUAL);
    EXPECT_STREQ(m.depends[0].version, "0.01");
    EXPECT_EQ(m.depends[1].relation, PKG_ANY);
    ASSERT_EQ(m.conflict_count, 1u);
    EXPECT_EQ(m.conflicts[0].relation, PKG_LESS);
    ASSERT_EQ(m.source_count, 1u);
    EXPECT_STREQ(m.sources[0].path, "third_party/llvm-project");
    ASSERT_EQ(m.file_count, 2u);
    EXPECT_EQ(m.files[0].size, 3u);
    EXPECT_EQ(m.files[0].sha256[0], 0xBA);
    EXPECT_FALSE(m.files[0].config);
    EXPECT_STREQ(m.files[1].path, "DEV\\My settings.INI");
    EXPECT_TRUE(m.files[1].config);
    EXPECT_EQ(pkg_manifest_find_file(&m, "dev\\bin\\clang.exe"), &m.files[0]);
    EXPECT_EQ(pkg_manifest_find_file(&m, "DEV\\BIN\\LLD.EXE"), nullptr);
    pkg_manifest_free(&m);
}

TEST(PkgManifest, FormatReadsBack)
{
    pkg_manifest m, again;

    ASSERT_TRUE(pkg_manifest_parse(sample, &m, nullptr, 0));

    char *text = pkg_manifest_format(&m);

    ASSERT_NE(text, nullptr);
    ASSERT_TRUE(pkg_manifest_parse(text, &again, nullptr, 0)) << text;
    EXPECT_STREQ(again.description, m.description);
    EXPECT_STREQ(again.commit, m.commit);
    EXPECT_EQ(again.depend_count, 2u);
    EXPECT_STREQ(again.conflicts[0].version, "2");
    ASSERT_EQ(again.file_count, m.file_count);

    for(uint32_t i = 0; i < m.file_count; i++)
    {
        EXPECT_STREQ(again.files[i].path, m.files[i].path);
        EXPECT_EQ(std::memcmp(again.files[i].sha256, m.files[i].sha256, 32), 0);
        EXPECT_EQ(again.files[i].config, m.files[i].config);
    }

    std::free(text);
    pkg_manifest_free(&m);
    pkg_manifest_free(&again);
}

TEST(PkgManifest, Errors)
{
    pkg_manifest m;
    char         error[128];

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nVersion=1\n", &m, error, sizeof(error)));
    EXPECT_NE(std::strstr(error, "Name"), nullptr) << error;
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A B\nVersion=1\n", &m, error, sizeof(error)));
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\n", &m, error, sizeof(error)));
    EXPECT_NE(std::strstr(error, "Version"), nullptr) << error;
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\nDepends=B >=\n", &m, error, sizeof(error)));
    EXPECT_STREQ(error, "line 4: a dependency is not NAME, or NAME followed by =, <, <=, > or >= and a version");
    pkg_manifest_free(&m);

    EXPECT_FALSE(
        pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Files]\nnot a hash 3 - X\n", &m, error, sizeof(error)));
    EXPECT_EQ(std::strncmp(error, "line 5:", 7), 0) << error;
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("Name=A\n", &m, error, sizeof(error)));
    pkg_manifest_free(&m);

    // Sections it does not know are passed over, whatever their lines are.
    EXPECT_TRUE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Later]\nnot a key\n", &m, error, sizeof(error)))
        << error;
    pkg_manifest_free(&m);
}

TEST(PkgManifest, Names)
{
    EXPECT_TRUE(pkg_name_valid("DOS64"));
    EXPECT_TRUE(pkg_name_valid("turbo-c_2"));
    EXPECT_FALSE(pkg_name_valid(""));
    EXPECT_FALSE(pkg_name_valid("A.B"));
    EXPECT_FALSE(pkg_name_valid("0123456789012345678901234567890123"));
    EXPECT_EQ(pkg_name_compare("dos64", "DOS64"), 0);
    EXPECT_LT(pkg_name_compare("DEMOS", "DOS64"), 0);
}

TEST(PkgManifest, Dependencies)
{
    pkg_dependency *list;
    uint32_t        count;
    char            text[256];

    ASSERT_TRUE(pkg_dependencies_parse(" A ,B>=1.2 , C= 3 ,D<4,E>5, F<=6, G==7 ", &list, &count));
    ASSERT_EQ(count, 7u);
    EXPECT_EQ(list[1].relation, PKG_GREATER_EQUAL);
    EXPECT_STREQ(list[1].version, "1.2");
    EXPECT_EQ(list[2].relation, PKG_EQUAL);
    EXPECT_EQ(list[6].relation, PKG_EQUAL);
    pkg_dependencies_format(list, count, text, sizeof(text));
    EXPECT_STREQ(text, "A, B >= 1.2, C = 3, D < 4, E > 5, F <= 6, G = 7");
    std::free(list);

    ASSERT_TRUE(pkg_dependencies_parse("", &list, &count));
    EXPECT_EQ(count, 0u);
    std::free(list);

    EXPECT_FALSE(pkg_dependencies_parse("A,,B", &list, &count));
    std::free(list);
    EXPECT_FALSE(pkg_dependencies_parse("A >= ", &list, &count));
    std::free(list);
}

TEST(PkgManifest, Versions)
{
    struct
    {
        const char *a, *b;
        int         order;
    } cases[] = {
        {     "1.0",      "1.0",  0},
        {    "0.01",      "0.1",  0},
        {    "1.10",      "1.9",  1},
        {   "1.04a",     "1.04",  1},
        {   "1.04a",    "1.04b", -1},
        {     "2.0",     "1.99",  1},
        { "1.0~rc1",      "1.0", -1},
        { "1.0~rc1",  "1.0~rc2", -1},
        {     "1.0",    "1.0.1", -1},
        {  "1.0-r2",   "1.0-r1",  1},
        {     "1.A",      "1.a",  0},
        {"20210102", "20201231",  1},
        {       "2",        "a",  1},
    };

    for(auto &c : cases)
    {
        int result = pkg_version_compare(c.a, c.b);

        EXPECT_EQ(result < 0 ? -1 : result > 0, c.order) << c.a << " vs " << c.b;
        EXPECT_EQ(-(result < 0 ? -1 : result > 0),
                  (pkg_version_compare(c.b, c.a) < 0 ? -1 : pkg_version_compare(c.b, c.a) > 0))
            << c.b << " vs " << c.a;
    }

    pkg_dependency at_least{"A", PKG_GREATER_EQUAL, "1.2"}, below{"A", PKG_LESS, "2"}, any{"A", PKG_ANY, ""};

    EXPECT_TRUE(pkg_version_satisfies("1.2", &at_least));
    EXPECT_TRUE(pkg_version_satisfies("1.10", &at_least));
    EXPECT_FALSE(pkg_version_satisfies("1.1", &at_least));
    EXPECT_TRUE(pkg_version_satisfies("1.99", &below));
    EXPECT_FALSE(pkg_version_satisfies("2.0", &below));
    EXPECT_TRUE(pkg_version_satisfies("anything", &any));
}

TEST(PkgManifest, Sha256)
{
    uint8_t digest[32], again[32];
    char    hex[65];

    pkg_sha256("abc", 3, digest);
    pkg_hex(digest, hex);
    EXPECT_STREQ(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    void *state = pkg_sha256_start();

    pkg_sha256_add(state, "a", 1);
    pkg_sha256_add(state, "bc", 2);
    pkg_sha256_finish(state, again);
    EXPECT_EQ(std::memcmp(digest, again, 32), 0);

    ASSERT_TRUE(pkg_unhex("BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD", again));
    EXPECT_EQ(std::memcmp(digest, again, 32), 0);
    EXPECT_FALSE(pkg_unhex("zz7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", again));
}
TEST(PkgManifest, Groups)
{
    pkg_manifest m;
    char         error[128];

    const char text[] = "[Package]\r\n"
                        "Name=PAINT\r\n"
                        "Version=0.01\r\n"
                        "\r\n"
                        "[Groups]\r\n"
                        "Shortcut=Main|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n"
                        "Shortcut=Accessories|Clock|C:\\DOS64\\SAPPHIRE\\CLOCK.ACC\r\n"
                        "\r\n"
                        "[Files]\r\n";

    ASSERT_TRUE(pkg_manifest_parse(text, &m, error, sizeof(error))) << error;
    ASSERT_EQ(m.shortcut_count, 2u);
    EXPECT_STREQ(m.shortcuts[0].group, "Main");
    EXPECT_STREQ(m.shortcuts[0].label, "Sapphire Paint");
    EXPECT_STREQ(m.shortcuts[0].command, "C:\\APPS\\PAINT\\PAINT.APP");
    EXPECT_STREQ(m.shortcuts[1].group, "Accessories");
    EXPECT_STREQ(m.shortcuts[1].command, "C:\\DOS64\\SAPPHIRE\\CLOCK.ACC");

    // The format reads back with its groups.
    char *formatted = pkg_manifest_format(&m);

    ASSERT_NE(formatted, nullptr);
    EXPECT_NE(std::strstr(formatted, "[Groups]"), nullptr);

    pkg_manifest again;

    ASSERT_TRUE(pkg_manifest_parse(formatted, &again, error, sizeof(error))) << error;
    ASSERT_EQ(again.shortcut_count, 2u);
    EXPECT_STREQ(again.shortcuts[0].group, "Main");
    EXPECT_STREQ(again.shortcuts[0].label, "Sapphire Paint");
    EXPECT_STREQ(again.shortcuts[0].command, m.shortcuts[0].command);
    EXPECT_STREQ(again.shortcuts[1].command, m.shortcuts[1].command);

    std::free(formatted);
    pkg_manifest_free(&again);
    pkg_manifest_free(&m);

    // Wrong group lines are refused.
    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Groups]\nShortcut=Main|Only two\n", &m, error,
                                     sizeof(error)));
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Groups]\nOther=x\n", &m, error, sizeof(error)));
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Groups]\nShortcut=A|B|C|D\n", &m, error,
                                     sizeof(error)));
    pkg_manifest_free(&m);

    EXPECT_FALSE(pkg_manifest_parse("[Package]\nName=A\nVersion=1\n[Groups]\nShortcut=|B|C\n", &m, error,
                                     sizeof(error)));
    pkg_manifest_free(&m);
}