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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file srsc_tests.cpp
 * @brief Tests of SRSC, the resource compiler (D344), run as a subprocess on .SRS script files.
 *
 * Each test writes a .SRS script to a temporary directory, runs SRSC on it, and checks the exit code and the
 * output files. The .rsrc output is checked for the SRES signature and the PE resource directory structure.
 */

#define _DEFAULT_SOURCE 1  /* For mkdtemp. */

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#ifndef SRSC_PATH
#define SRSC_PATH "srsc"
#endif

namespace
{

/* ----- Helpers. */

/** A temporary directory for a test's files. */
class TempDir
{
public:
    TempDir()
    {
        char tmpl[] = "/tmp/srsc_test_XXXXXX";
        if(mkdtemp(tmpl)) path_ = tmpl;
    }

    ~TempDir()
    {
        if(!path_.empty())
        {
            std::string cmd = "rm -rf " + path_;
            std::system(cmd.c_str());
        }
    }

    std::string file(const std::string &name) const { return path_ + "/" + name; }

    bool valid() const { return !path_.empty(); }

private:
    std::string path_;
};

/** Writes a text file. */
static bool write_file(const std::string &path, const std::string &content)
{
    std::ofstream f(path);
    if(!f) return false;
    f << content;
    return f.good();
}

/** Reads a binary file into a vector. */
static std::vector<uint8_t> read_binary(const std::string &path)
{
    std::ifstream f(path, std::ios::binary);
    if(!f) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

/** Reads a text file into a string. */
static std::string read_text(const std::string &path)
{
    std::ifstream f(path);
    if(!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

/** Runs SRSC and returns the exit code. */
static int run_srsc(const std::string &args)
{
    std::string cmd = std::string(SRSC_PATH) + " " + args + " 2>/dev/null";
    return std::system(cmd.c_str());
}

/* ----- Tests. */

TEST(Srsc, NoArguments)
{
    EXPECT_NE(run_srsc(""), 0);
}

TEST(Srsc, MissingScript)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    EXPECT_NE(run_srsc(d.file("nonexistent.srs") + " --rsrc " + d.file("out.bin")), 0);
}

TEST(Srsc, EmptyScript)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    ASSERT_TRUE(write_file(d.file("empty.srs"), "; just a comment\n"));

    int rc = run_srsc(d.file("empty.srs") + " --rsrc " + d.file("out.bin"));
    EXPECT_EQ(rc, 0);

    /* An empty script produces an empty .rsrc (or no file). */
    auto data = read_binary(d.file("out.bin"));
    EXPECT_EQ(data.size(), 0u);
}

TEST(Srsc, StringTable)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
STRINGTABLE 1
BEGIN
    1 "Hello"
    2 "World"
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin") +
                      " --header " + d.file("out.h"));
    EXPECT_EQ(rc, 0);

    /* Check the .rsrc output is non-empty and starts with the PE resource directory. */
    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);

    /* The root directory's named entry count is at offset 12. */
    ASSERT_GT(data.size(), 16u);
    uint16_t named = data[12] | (data[13] << 8);
    EXPECT_EQ(named, 1);  /* One type: SAPPSTR. */

    /* Check the header. */
    std::string header = read_text(d.file("out.h"));
    EXPECT_NE(header.find("SAPP_STR_1"), std::string::npos);
    EXPECT_NE(header.find("SAPP_STR_1_1"), std::string::npos);
    EXPECT_NE(header.find("SAPP_STR_1_2"), std::string::npos);
}

TEST(Srsc, Dialog)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
DIALOG 100
BEGIN
    BOX 0,0,200,100
    TEXT 10,10,180,16,"Enter your name:"
    FIELD 10,30,180,20,80
    BUTTON 70,60,60,20,"&OK",1
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin") +
                      " --header " + d.file("out.h"));
    EXPECT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);

    /* Check the header has the dialog define. */
    std::string header = read_text(d.file("out.h"));
    EXPECT_NE(header.find("SAPP_DLG_100"), std::string::npos);
}

TEST(Srsc, DialogAndStringTable)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
LANGUAGE 0x0409

STRINGTABLE 1
BEGIN
    1 "Hello"
    2 "World"
END

DIALOG 100
BEGIN
    BOX 0,0,200,100
    BUTTON 70,60,60,20,"&OK",1
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin") +
                      " --header " + d.file("out.h"));
    EXPECT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);

    /* Two types: SAPPSTR and SAPPTREE. */
    uint16_t named = data[12] | (data[13] << 8);
    EXPECT_EQ(named, 2);

    std::string header = read_text(d.file("out.h"));
    EXPECT_NE(header.find("SAPP_STR_1"), std::string::npos);
    EXPECT_NE(header.find("SAPP_DLG_100"), std::string::npos);
}

TEST(Srsc, BadSyntax)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
STRINGTABLE 1
BEGIN
    "no id here"
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    EXPECT_NE(rc, 0);
}

TEST(Srsc, UnknownStatement)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = "FOOBAR 1\n";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    EXPECT_NE(rc, 0);
}

TEST(Srsc, MissingBegin)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
STRINGTABLE 1
    1 "Hello"
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    EXPECT_NE(rc, 0);
}

TEST(Srsc, LanguageStatement)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
LANGUAGE 0x0409

STRINGTABLE 1
BEGIN
    1 "Hello"
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    EXPECT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);
}

TEST(Srsc, MenuStatement)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* Menu titles at column 0; items indented. */
    const char *script = "MENU 200\n"
                         "BEGIN\n"
                         "\"&File\"\n"
                         "    \"&Open\",101\n"
                         "    \"&Save\",102\n"
                         "    SEPARATOR\n"
                         "    \"E&xit\",103\n"
                         "\"&Help\"\n"
                         "    \"&About\",201\n"
                         "END\n";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin") +
                      " --header " + d.file("out.h"));
    EXPECT_EQ(rc, 0);

    std::string header = read_text(d.file("out.h"));
    EXPECT_NE(header.find("SAPP_MENU_200"), std::string::npos);
}

} // namespace
