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

/* An error after a block names its own line: the block's lines are counted too. */
TEST(Srsc, AnErrorAfterABlockNamesItsLine)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = "STRINGTABLE 1\n"
                         "BEGIN\n"
                         "    1 \"One\"\n"
                         "    2 \"Two\"\n"
                         "END\n"
                         "BOGUS\n";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    std::string cmd = std::string(SRSC_PATH) + " " + d.file("test.srs") + " --rsrc " + d.file("out.bin") + " 2>" +
                      d.file("err.txt");
    EXPECT_NE(std::system(cmd.c_str()), 0);

    auto err = read_binary(d.file("err.txt"));
    EXPECT_NE(std::string(err.begin(), err.end()).find("line 6:"), std::string::npos);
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

/* ----- COFF object output (D344). */

struct CoffSection
{
    std::string name;
    uint32_t size = 0;
    uint32_t raw_ptr = 0;
    uint32_t characteristics = 0;
    std::vector<uint8_t> data;
};

static uint16_t rd16(const std::vector<uint8_t> &d, size_t o)
{
    return (uint16_t)(d[o] | (d[o + 1] << 8));
}

static uint32_t rd32(const std::vector<uint8_t> &d, size_t o)
{
    return (uint32_t)rd16(d, o) | ((uint32_t)rd16(d, o + 2) << 16);
}

/** Parses the COFF object header and sections; returns false when malformed. */
static bool parse_coff(const std::vector<uint8_t> &d, uint16_t &machine, uint32_t &num_symbols,
                       uint32_t &string_table_size, std::vector<CoffSection> &sections)
{
    if(d.size() < 20) return false;

    machine = rd16(d, 0);
    uint16_t count = rd16(d, 2);
    uint32_t symtab = rd32(d, 8);
    num_symbols = rd32(d, 12);

    if(d.size() < 20u + (size_t)count * 40u) return false;

    for(uint16_t i = 0; i < count; i++)
    {
        size_t        o = 20u + (size_t)i * 40u;
        CoffSection   sec;
        const char   *name = (const char *)&d[o];
        size_t        len = 0;
        while(len < 8 && name[len]) len++;
        sec.name = std::string(name, len);
        sec.size = rd32(d, o + 16);
        sec.raw_ptr = rd32(d, o + 20);
        sec.characteristics = rd32(d, o + 36);

        if(sec.size > 0)
        {
            if(sec.raw_ptr + sec.size > d.size()) return false;
            sec.data.assign(d.begin() + sec.raw_ptr, d.begin() + sec.raw_ptr + sec.size);
        }
        sections.push_back(sec);
    }

    if((size_t)symtab + (size_t)num_symbols * 18u + 4u > d.size()) return false;
    string_table_size = rd32(d, symtab + num_symbols * 18u);
    return true;
}

TEST(Srsc, CoffObjectWithIcon)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* The icon file is embedded raw; its content does not need to be a real SVG. */
    ASSERT_TRUE(write_file(d.file("icon.svg"), "<svg xmlns=\"http://www.w3.org/2000/svg\"/>\n"));

    std::string script = "STRINGTABLE 1\n"
                         "BEGIN\n"
                         "    1 \"Hello\"\n"
                         "END\n"
                         "\n"
                         "DIALOG 100\n"
                         "BEGIN\n"
                         "    BOX 0,0,200,100\n"
                         "    BUTTON 70,60,60,20,\"&OK\",1\n"
                         "END\n"
                         "\n"
                         "ICON 1 \"" + d.file("icon.svg") + "\"\n";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    /* The COFF run alone: --rsrc is not required when --coff is given. */
    int rc = run_srsc(d.file("test.srs") + " --coff " + d.file("out.obj"));
    ASSERT_EQ(rc, 0);

    /* A second run produces the raw section binaries to compare against. */
    rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("rsrc.bin") +
                  " --icon " + d.file("icon.bin"));
    ASSERT_EQ(rc, 0);

    auto obj = read_binary(d.file("out.obj"));
    auto rsrc = read_binary(d.file("rsrc.bin"));
    auto icon = read_binary(d.file("icon.bin"));
    ASSERT_GT(obj.size(), 0u);
    ASSERT_GT(rsrc.size(), 0u);
    ASSERT_GT(icon.size(), 0u);

    uint16_t machine = 0;
    uint32_t num_symbols = 1, string_table_size = 0;
    std::vector<CoffSection> sections;
    ASSERT_TRUE(parse_coff(obj, machine, num_symbols, string_table_size, sections));

    EXPECT_EQ(machine, 0x8664u);           /* AMD64. */
    EXPECT_EQ(num_symbols, 0u);
    EXPECT_EQ(string_table_size, 4u);
    ASSERT_EQ(sections.size(), 2u);

    EXPECT_EQ(sections[0].name, ".rsrc");
    EXPECT_EQ(sections[1].name, ".icon");

    for(const auto &sec : sections)
    {
        EXPECT_EQ(sec.characteristics, 0x40500040u);  /* ALLOC_16 | INITIALIZED_DATA | MEM_READ. */
        EXPECT_EQ(sec.raw_ptr % 16u, 0u);             /* Section data is 16-byte aligned. */
    }

    /* The sections carry exactly what --rsrc/--icon write. */
    EXPECT_EQ(sections[0].data, rsrc);
    EXPECT_EQ(sections[1].data, icon);
}

/* A PNG icon's entry carries the PNG's size, from its IHDR chunk; an SVG's has none. */
TEST(Srsc, IconEntriesCarryThePngsSize)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* The signature and the IHDR chunk of a 32 by 48 picture: all the entry needs. */
    const unsigned char png[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 13, 'I', 'H', 'D', 'R',
                                 0,    0,   0,   32,  0,    0,    0,    48,   8, 6, 0, 0,  0,   0,   0,   0, 0};
    ASSERT_TRUE(write_file(d.file("icon.png"), std::string((const char *)png, sizeof(png))));
    ASSERT_TRUE(write_file(d.file("icon.svg"), "<svg xmlns=\"http://www.w3.org/2000/svg\"/>\n"));
    ASSERT_TRUE(write_file(d.file("test.srs"), "ICON 1 \"" + d.file("icon.png") + "\"\nICON 1 \"" +
                                                   d.file("icon.svg") + "\"\n"));

    ASSERT_EQ(run_srsc(d.file("test.srs") + " --rsrc " + d.file("rsrc.bin") + " --icon " + d.file("icon.bin")), 0);

    auto icon = read_binary(d.file("icon.bin"));
    ASSERT_GE(icon.size(), 8u + 2 * 16u);

    auto at16 = [&](size_t at) { return (unsigned)(icon[at] | icon[at + 1] << 8); };

    /* Each entry by its kind: 2 for the PNG, 1 for the SVG. */
    for(size_t entry = 8; entry < 8 + 2 * 16; entry += 16)
    {
        if(at16(entry + 2) == 2)
        {
            EXPECT_EQ(at16(entry + 4), 32u);
            EXPECT_EQ(at16(entry + 6), 48u);
        }
        else
        {
            EXPECT_EQ(at16(entry + 2), 1u);
            EXPECT_EQ(at16(entry + 4), 0u);
            EXPECT_EQ(at16(entry + 6), 0u);
        }
    }
}

/* FONT makes a SAPPFONT resource: the SRES header with type 7, then the file's bytes. */
TEST(Srsc, FontStatementMakesAFontResource)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    ASSERT_TRUE(write_file(d.file("f.ttf"), "TTFBYTES"));
    ASSERT_TRUE(write_file(d.file("test.srs"), "FONT 1 \"" + d.file("f.ttf") + "\"\n"));
    ASSERT_EQ(run_srsc(d.file("test.srs") + " --rsrc " + d.file("rsrc.bin")), 0);

    auto        rsrc = read_binary(d.file("rsrc.bin"));
    std::string text(rsrc.begin(), rsrc.end());
    const char  header[] = {'S', 'R', 'E', 'S', 1, 0, 7, 0, 8, 0, 0, 0, 0, 0, 0, 0};

    EXPECT_NE(text.find(std::string(header, sizeof(header)) + "TTFBYTES"), std::string::npos);

    const char name[] = {'S', 0, 'A', 0, 'P', 0, 'P', 0, 'F', 0, 'O', 0, 'N', 0, 'T', 0};

    EXPECT_NE(text.find(std::string(name, sizeof(name))), std::string::npos);
}

TEST(Srsc, CoffObjectWithoutIcon)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
STRINGTABLE 1
BEGIN
    1 "Hello"
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --coff " + d.file("out.obj"));
    ASSERT_EQ(rc, 0);

    rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("rsrc.bin"));
    ASSERT_EQ(rc, 0);

    auto obj = read_binary(d.file("out.obj"));
    auto rsrc = read_binary(d.file("rsrc.bin"));
    ASSERT_GT(obj.size(), 0u);
    ASSERT_GT(rsrc.size(), 0u);

    uint16_t machine = 0;
    uint32_t num_symbols = 1, string_table_size = 0;
    std::vector<CoffSection> sections;
    ASSERT_TRUE(parse_coff(obj, machine, num_symbols, string_table_size, sections));

    /* A script without ICON statements yields only the .rsrc section. */
    ASSERT_EQ(sections.size(), 1u);
    EXPECT_EQ(sections[0].name, ".rsrc");
    EXPECT_EQ(sections[0].data, rsrc);
}

TEST(Srsc, CoffRejectsMissingScript)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    EXPECT_NE(run_srsc(d.file("nonexistent.srs") + " --coff " + d.file("out.obj")), 0);
}

/** Finds the SRES data blob of resource type @p type in a .rsrc section binary: the "SRES" signature,
 *  version 1, the type, and a payload size that fits. Returns its offset, or -1. */
static int find_sres(const std::vector<uint8_t> &d, uint16_t type)
{
    for(size_t i = 0; i + 16 <= d.size(); i++)
    {
        if(d[i] != 'S' || d[i + 1] != 'R' || d[i + 2] != 'E' || d[i + 3] != 'S') continue;
        if(rd16(d, i + 4) != 1 || rd16(d, i + 6) != type) continue;
        if((uint64_t)i + 16 + rd32(d, i + 8) > d.size()) continue;
        return (int)i;
    }

    return -1;
}

TEST(Srsc, DialogCombo)
{
    /* A COMBO is a selectable object of kind 11, and with EDITABLE one that is typed in (D490). */
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
DIALOG 100
BEGIN
    BOX 0,0,220,120,"Combo"
    COMBO 16,14,120,20
    COMBO 16,40,120,20,SELECTABLE|EDITABLE
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    ASSERT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    int  sres = find_sres(data, 1 /* RESTYPE_TREE */);
    ASSERT_GE(sres, 0);

    size_t payload = (size_t)sres + 16;
    ASSERT_EQ(rd32(data, payload), 3u);

    size_t first = payload + 4 + 40, second = first + 40;

    EXPECT_EQ(rd16(data, first + 6), 11u);
    EXPECT_EQ(rd16(data, first + 8), 0x01u);
    EXPECT_EQ(rd16(data, second + 6), 11u);
    EXPECT_EQ(rd16(data, second + 8), 0x01u | 0x08u);
}

TEST(Srsc, DialogFrameAndFlags)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
DIALOG 100
BEGIN
    BOX 0,0,220,120,"Set Preferences"
    FRAME 8,6,204,40,"Group"
    TEXT 16,14,180,16,"A label",42
    FIELD 16,36,180,20,80,SELECTABLE|EDITABLE
    BUTTON 30,80,70,24,"&OK",1,SELECTABLE|DEFAULT|EXIT
    BUTTON 120,80,70,24,"&Cancel",2,SELECTABLE|EXIT
    RADIO 16,60,100,20,"One",3,SELECTABLE|RADIO_GROUP
    RADIO 16,82,100,20,"Two",4
    LIST 16,104,180,60
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    ASSERT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);

    int sres = find_sres(data, 1 /* RESTYPE_TREE */);
    ASSERT_GE(sres, 0) << "no DIALOG data blob in the .rsrc output";

    /* The payload: a count, then 40-byte objects (links, kind, flags, state, x, y, w, h, text, value). */
    size_t payload = (size_t)sres + 16;
    ASSERT_EQ(rd32(data, payload), 9u);

    struct
    {
        uint16_t kind, flags;
    } expected[] = {
        {0, 0},                                 /* BOX */
        {9, 0},                                 /* FRAME */
        {1, 0},                                 /* TEXT */
        {2, 0x01 | 0x08},                       /* FIELD: SELECTABLE|EDITABLE */
        {3, 0x01 | 0x02 | 0x04},                /* BUTTON: SELECTABLE|DEFAULT|EXIT */
        {3, 0x01 | 0x04},                       /* BUTTON: SELECTABLE|EXIT */
        {5, 0x01 | 0x10},                       /* RADIO: SELECTABLE|RADIO_GROUP */
        {5, 0x01},                              /* RADIO: no flags given, the statement's default */
        {6, 0x01},                              /* LIST: the statement's default flags */
    };

    for(size_t i = 0; i < 9; i++)
    {
        size_t obj = payload + 4 + i * 40;
        EXPECT_EQ(rd16(data, obj + 6), expected[i].kind) << "object " << i << " kind";
        EXPECT_EQ(rd16(data, obj + 8), expected[i].flags) << "object " << i << " flags";
    }

    /* The text's optional value. */
    EXPECT_EQ(rd32(data, payload + 4 + 2 * 40 + 24), 42u);

    /* The root box's label: a text offset into the payload, reading "Set Preferences". */
    uint32_t text_off = rd32(data, payload + 4 + 20);
    ASSERT_NE(text_off, 0xFFFFFFFFu);
    ASSERT_LT((uint64_t)payload + text_off, data.size());
    EXPECT_STREQ((const char *)data.data() + payload + text_off, "Set Preferences");
}

TEST(Srsc, DialogFieldLabel)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
DIALOG 100
BEGIN
    BOX 0,0,220,120
    FIELD 16,16,180,20,28,"&File to find:",SELECTABLE
    FIELD 16,42,180,20,3,"&Drive:"
    FIELD 16,68,180,20,40,SELECTABLE
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    int rc = run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin"));
    ASSERT_EQ(rc, 0);

    auto data = read_binary(d.file("out.bin"));
    ASSERT_GT(data.size(), 0u);

    int sres = find_sres(data, 1 /* RESTYPE_TREE */);
    ASSERT_GE(sres, 0) << "no DIALOG data blob in the .rsrc output";

    size_t payload = (size_t)sres + 16;
    ASSERT_EQ(rd32(data, payload), 4u);

    /* The first field: its maximum in value, its label as a text offset into the payload. */
    size_t obj = payload + 4 + 1 * 40;
    EXPECT_EQ(rd16(data, obj + 6), 2u); /* FIELD */
    EXPECT_EQ(rd32(data, obj + 24), 28u);
    EXPECT_EQ(rd16(data, obj + 8), 0x01u); /* SELECTABLE, as given */

    uint32_t text_off = rd32(data, obj + 20);
    ASSERT_NE(text_off, 0xFFFFFFFFu);
    ASSERT_LT((uint64_t)payload + text_off, data.size());
    EXPECT_STREQ((const char *)data.data() + payload + text_off, "&File to find:");

    /* The second field: label and no flags, so the statement's default. */
    obj = payload + 4 + 2 * 40;
    EXPECT_EQ(rd32(data, obj + 24), 3u);
    EXPECT_EQ(rd16(data, obj + 8), (uint16_t)(0x01 | 0x08)); /* SELECTABLE|EDITABLE */

    text_off = rd32(data, obj + 20);
    ASSERT_NE(text_off, 0xFFFFFFFFu);
    EXPECT_STREQ((const char *)data.data() + payload + text_off, "&Drive:");

    /* The third field: flags but no label, as the older scripts write — no text offset. */
    obj = payload + 4 + 3 * 40;
    EXPECT_EQ(rd32(data, obj + 24), 40u);
    EXPECT_EQ(rd16(data, obj + 8), 0x01u);
    EXPECT_EQ(rd32(data, obj + 20), 0xFFFFFFFFu);
}

/* The payload grows, and may move, while the texts are added: every record keeps its text, wherever the
 * buffer's capacity ran out. */
TEST(Srsc, DialogTextsSurviveTheBufferGrowing)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const int count = 200;

    std::string script = "DIALOG 100\nBEGIN\n    BOX 0,0,220,120\n";

    for(int i = 0; i < count; i++)
        script += "    BUTTON 30,80,70,24,\"Button number " + std::to_string(i) + "\"," + std::to_string(i + 1) + "\n";

    script += "END\n";
    ASSERT_TRUE(write_file(d.file("test.srs"), script.c_str()));
    ASSERT_EQ(run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin")), 0);

    auto data = read_binary(d.file("out.bin"));
    int  sres = find_sres(data, 1 /* RESTYPE_TREE */);
    ASSERT_GE(sres, 0);

    size_t payload = (size_t)sres + 16;
    ASSERT_EQ(rd32(data, payload), (uint32_t)count + 1);

    for(int i = 0; i < count; i++)
    {
        size_t   obj  = payload + 4 + (size_t)(i + 1) * 40;
        uint32_t text = rd32(data, obj + 20);

        ASSERT_LT((uint64_t)payload + text, data.size());
        EXPECT_EQ(std::string((const char *)data.data() + payload + text), "Button number " + std::to_string(i));
        EXPECT_EQ(rd32(data, obj + 24), (uint32_t)i + 1);
    }
}

TEST(Srsc, DialogBadFlags)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    const char *script = R"(
DIALOG 100
BEGIN
    BOX 0,0,220,120
    BUTTON 30,80,70,24,"&OK",1,SELECTABLE|NOPE
END
)";
    ASSERT_TRUE(write_file(d.file("test.srs"), script));

    EXPECT_NE(run_srsc(d.file("test.srs") + " --rsrc " + d.file("out.bin")), 0);
}

} // namespace
