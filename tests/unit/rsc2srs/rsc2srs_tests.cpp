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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file rsc2srs_tests.cpp
 * @brief Tests of rsc2srs, the GEM .RSC to .SRS converter (D344), run as a subprocess.
 *
 * Each test builds a small PC GEM .RSC file in memory (little-endian, root-relative
 * links, circular sibling lists, packed character+pixel coordinates), runs rsc2srs on
 * it, and checks the exit code and the .SRS output. One test compiles the converted
 * script with SRSC to check the output is valid .SRS.
 *
 * Fixture notes: link fields (ob_next/ob_head/ob_tail) are written relative to the
 * tree's root object, and the last child's ob_next points back to its parent, as GEM
 * files do. G_STRING/G_BUTTON/G_TITLE take a string offset in ob_spec; G_TEXT and
 * G_FTEXT take a TEDINFO offset.
 */

#define _DEFAULT_SOURCE 1  /* For mkdtemp. */

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#ifndef RSC2SRS_PATH
#define RSC2SRS_PATH "rsc2srs"
#endif

#ifndef SRSC_PATH
#define SRSC_PATH "srsc"
#endif

namespace
{

/* ----- Helpers. */

class TempDir
{
public:
    TempDir()
    {
        char tmpl[] = "/tmp/rsc2srs_test_XXXXXX";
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

static bool write_binary(const std::string &path, const std::vector<uint8_t> &data)
{
    std::ofstream f(path, std::ios::binary);
    if(!f) return false;
    f.write(reinterpret_cast<const char *>(data.data()), (std::streamsize)data.size());
    return f.good();
}

static std::string read_text(const std::string &path)
{
    std::ifstream f(path);
    if(!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

static int run_tool(const std::string &tool, const std::string &args)
{
    std::string cmd = tool + " " + args + " 2>/dev/null";
    return std::system(cmd.c_str());
}

static int run_rsc2srs(const std::string &args) { return run_tool(RSC2SRS_PATH, args); }

/* ----- A minimal PC GEM .RSC builder. */

static void put16(std::vector<uint8_t> &d, size_t off, uint16_t v)
{
    d[off] = (uint8_t)v;
    d[off + 1] = (uint8_t)(v >> 8);
}

static void put32(std::vector<uint8_t> &d, size_t off, uint32_t v)
{
    d[off] = (uint8_t)v;
    d[off + 1] = (uint8_t)(v >> 8);
    d[off + 2] = (uint8_t)(v >> 16);
    d[off + 3] = (uint8_t)(v >> 24);
}

/** Packs a GEM coordinate word: character cells in the low byte, signed pixels high. */
static uint16_t pack_coord(int cells, int pixels)
{
    return (uint16_t)((cells & 0xFF) | ((pixels & 0xFF) << 8));
}

class RscBuilder
{
public:
    struct Obj
    {
        int16_t  next, head, tail;
        uint16_t type, flags, state;
        uint32_t spec;
        uint16_t x, y, w, h;
    };

    uint32_t add_string(const std::string &s)
    {
        uint32_t off = (uint32_t)(36 + strings_.size());
        strings_.insert(strings_.end(), s.begin(), s.end());
        strings_.push_back(0);
        return off;
    }

    int add_obj(int16_t next, int16_t head, int16_t tail, uint16_t type, uint16_t flags,
                uint16_t state, uint32_t spec, uint16_t x, uint16_t y, uint16_t w, uint16_t h)
    {
        objs_.push_back({next, head, tail, type, flags, state, spec, x, y, w, h});
        return (int)objs_.size() - 1;
    }

    int add_tedinfo(uint32_t ptext, uint32_t ptmplt, uint32_t pvalid,
                    uint16_t txtlen, uint16_t tmplen)
    {
        tedinfos_.push_back({ptext, ptmplt, pvalid, txtlen, tmplen});
        return (int)tedinfos_.size() - 1;
    }

    /** File offset of TEDINFO i; call only after all strings have been added. */
    uint32_t tedinfo_file_offset(int i) const
    {
        return (uint32_t)(36 + strings_.size() + (size_t)i * 28);
    }

    void add_tree(int root_index) { trees_.push_back(root_index); }
    void add_free_string(uint32_t str_off) { frstr_.push_back(str_off); }

    std::vector<uint8_t> build()
    {
        uint32_t string_off  = 36;
        uint32_t tedinfo_off = string_off + (uint32_t)strings_.size();
        uint32_t object_off  = tedinfo_off + (uint32_t)tedinfos_.size() * 28;
        uint32_t trindex_off = object_off + (uint32_t)objs_.size() * 24;
        uint32_t frstr_off   = trindex_off + (uint32_t)trees_.size() * 4;
        uint32_t total       = frstr_off + (uint32_t)frstr_.size() * 4;

        std::vector<uint8_t> d(total, 0);

        /* RSHDR: 18 WORDs. */
        put16(d, 0,  0);            /* rsh_vrsn */
        put16(d, 2,  (uint16_t)object_off);
        put16(d, 4,  (uint16_t)tedinfo_off);
        put16(d, 6,  (uint16_t)tedinfo_off);  /* iconblk, unused */
        put16(d, 8,  (uint16_t)object_off);   /* bitblk, unused */
        put16(d, 10, (uint16_t)frstr_off);
        put16(d, 12, (uint16_t)string_off);
        put16(d, 14, 0);            /* imdata */
        put16(d, 16, 0);            /* frimg */
        put16(d, 18, (uint16_t)trindex_off);
        put16(d, 20, (uint16_t)objs_.size());
        put16(d, 22, (uint16_t)trees_.size());
        put16(d, 24, (uint16_t)tedinfos_.size());
        put16(d, 26, 0);            /* nib */
        put16(d, 28, 0);            /* nbb */
        put16(d, 30, (uint16_t)frstr_.size());
        put16(d, 32, 0);            /* nimages */
        put16(d, 34, (uint16_t)total);

        std::memcpy(d.data() + string_off, strings_.data(), strings_.size());

        for(size_t i = 0; i < tedinfos_.size(); i++)
        {
            size_t o = tedinfo_off + i * 28;
            put32(d, o + 0,  tedinfos_[i].ptext);
            put32(d, o + 4,  tedinfos_[i].ptmplt);
            put32(d, o + 8,  tedinfos_[i].pvalid);
            put16(d, o + 12, 3);       /* te_font */
            put16(d, o + 14, 0);       /* junk */
            put16(d, o + 16, 0);       /* te_just */
            put16(d, o + 18, 0x1180);  /* te_color */
            put16(d, o + 20, 0);       /* junk */
            put16(d, o + 22, 0xFFFF);  /* te_thickness */
            put16(d, o + 24, tedinfos_[i].txtlen);
            put16(d, o + 26, tedinfos_[i].tmplen);
        }

        for(size_t i = 0; i < objs_.size(); i++)
        {
            size_t o = object_off + i * 24;
            put16(d, o + 0,  (uint16_t)objs_[i].next);
            put16(d, o + 2,  (uint16_t)objs_[i].head);
            put16(d, o + 4,  (uint16_t)objs_[i].tail);
            put16(d, o + 6,  objs_[i].type);
            put16(d, o + 8,  objs_[i].flags);
            put16(d, o + 10, objs_[i].state);
            put32(d, o + 12, objs_[i].spec);
            put16(d, o + 16, objs_[i].x);
            put16(d, o + 18, objs_[i].y);
            put16(d, o + 20, objs_[i].w);
            put16(d, o + 22, objs_[i].h);
        }

        for(size_t i = 0; i < trees_.size(); i++)
            put32(d, trindex_off + i * 4, object_off + (uint32_t)trees_[i] * 24);

        for(size_t i = 0; i < frstr_.size(); i++)
            put32(d, frstr_off + i * 4, frstr_[i]);

        return d;
    }

private:
    std::vector<uint8_t> strings_;
    std::vector<Obj>     objs_;
    struct Ted { uint32_t ptext, ptmplt, pvalid; uint16_t txtlen, tmplen; };
    std::vector<Ted>     tedinfos_;
    std::vector<int>     trees_;
    std::vector<uint32_t> frstr_;
};

/* GEM object types and flags used in the fixtures. */
#define G_BOX 20
#define G_IBOX 25
#define G_BUTTON 26
#define G_STRING 28
#define G_FTEXT 29
#define G_TITLE 32

#define FL_HIDETREE 0x0080
#define ST_DISABLED 0x0008

/* ----- Tests. */

TEST(Rsc2srs, NoArguments)
{
    EXPECT_NE(run_rsc2srs(""), 0);
}

TEST(Rsc2srs, MissingFile)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    EXPECT_NE(run_rsc2srs(d.file("nonexistent.rsc") + " --output " + d.file("out.srs")), 0);
}

TEST(Rsc2srs, TooSmall)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    ASSERT_TRUE(write_binary(d.file("tiny.rsc"), std::vector<uint8_t>(10, 0)));
    EXPECT_NE(run_rsc2srs(d.file("tiny.rsc") + " --output " + d.file("out.srs")), 0);
}

TEST(Rsc2srs, Garbage)
{
    TempDir d;
    ASSERT_TRUE(d.valid());
    ASSERT_TRUE(write_binary(d.file("garbage.rsc"), std::vector<uint8_t>(256, 0xAB)));
    EXPECT_NE(run_rsc2srs(d.file("garbage.rsc") + " --output " + d.file("out.srs")), 0);
}

TEST(Rsc2srs, BigEndianRefused)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* A valid file with its header words byte-swapped (an Atari ST file). */
    RscBuilder b;
    uint32_t s = b.add_string("Hello");
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_tree(0);
    b.add_free_string(s);
    std::vector<uint8_t> data = b.build();
    for(size_t off = 0; off < 36; off += 2)
        std::swap(data[off], data[off + 1]);

    ASSERT_TRUE(write_binary(d.file("be.rsc"), data));
    EXPECT_NE(run_rsc2srs(d.file("be.rsc") + " --output " + d.file("out.srs")), 0);
}

TEST(Rsc2srs, StringTable)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    RscBuilder b;
    uint32_t s1 = b.add_string("Hello");
    uint32_t s2 = b.add_string("World");
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_tree(0);
    b.add_free_string(s1);
    b.add_free_string(s2);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("STRINGTABLE 1"), std::string::npos);
    EXPECT_NE(out.find("1 \"Hello\""), std::string::npos);
    EXPECT_NE(out.find("2 \"World\""), std::string::npos);
}

TEST(Rsc2srs, DialogCoordinates)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* One dialog tree, root at object 0 (links absolute): root box 20x10 cells, a
     * text child at 1,1 cells with a +3 pixel y offset, and a button at 2,5. */
    RscBuilder b;
    uint32_t txt = b.add_string("Hello");
    uint32_t ok  = b.add_string("Ok");

    b.add_obj(-1, 1, 2, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_obj(2, -1, -1, G_STRING, 0, 0, txt, pack_coord(1, 0), pack_coord(1, 3),
              pack_coord(10, 0), pack_coord(1, 0));
    b.add_obj(0, -1, -1, G_BUTTON, 0, 0, ok, pack_coord(2, 0), pack_coord(5, 0),
              pack_coord(6, 0), pack_coord(1, 0));
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("DIALOG 1"), std::string::npos);
    /* Root background: 20x10 cells at 8x8 pixels. */
    EXPECT_NE(out.find("BOX 0,0,160,80"), std::string::npos);
    /* Text child: absolute 1*8, 1*8+3 pixels. */
    EXPECT_NE(out.find("TEXT 8,11,80,8,\"Hello\""), std::string::npos);
    /* Button: absolute 16,40 pixels, command = object index + 1 = 3. */
    EXPECT_NE(out.find("BUTTON 16,40,48,8,\"Ok\",3"), std::string::npos);
}

TEST(Rsc2srs, WidthOf80CellsIsFullScreen)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    RscBuilder b;
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(80, 0), pack_coord(25, 0));
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    /* 80 cells wide means the full screen width (640 by default), 25 cells high. */
    EXPECT_NE(out.find("BOX 0,0,640,200"), std::string::npos);
}

TEST(Rsc2srs, RootRelativeLinks)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* Two trees. Tree 1's root is object 3 and its links are relative to it:
     * head=1 means object 4, not object 1. Object 2 belongs to no tree. */
    RscBuilder b;
    uint32_t a = b.add_string("TreeA");
    uint32_t c = b.add_string("TreeC");

    b.add_obj(-1, 1, 1, G_BOX, 0, 0, 0, 0, 0, pack_coord(10, 0), pack_coord(5, 0));   /* 0: tree 0 root */
    b.add_obj(0, -1, -1, G_STRING, 0, 0, a, 0, 0, pack_coord(5, 0), pack_coord(1, 0)); /* 1: tree 0 child */
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(1, 0), pack_coord(1, 0));  /* 2: unused */
    b.add_obj(-1, 1, 1, G_BOX, 0, 0, 0, 0, 0, pack_coord(10, 0), pack_coord(5, 0));   /* 3: tree 1 root */
    b.add_obj(0, -1, -1, G_STRING, 0, 0, c, 0, 0, pack_coord(5, 0), pack_coord(1, 0)); /* 4: tree 1 child */
    b.add_tree(0);
    b.add_tree(3);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("DIALOG 1"), std::string::npos);
    EXPECT_NE(out.find("DIALOG 2"), std::string::npos);
    size_t pos_a = out.find("\"TreeA\"");
    size_t pos_c = out.find("\"TreeC\"");
    EXPECT_NE(pos_a, std::string::npos);
    EXPECT_NE(pos_c, std::string::npos);
    EXPECT_LT(pos_a, pos_c);
}

TEST(Rsc2srs, FieldMaxLength)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* A G_FTEXT whose TEDINFO has a 1-byte text buffer and a 13-byte template:
     * the FIELD maximum is the larger buffer minus the NUL = 12. */
    RscBuilder b;
    uint32_t empty = b.add_string("");
    uint32_t tmpl  = b.add_string("________.DOO");
    uint32_t valid = b.add_string("ANNNNNNN");
    int ted = b.add_tedinfo(empty, tmpl, valid, 1, 13);
    uint32_t ted_off = b.tedinfo_file_offset(ted);

    b.add_obj(-1, 1, 1, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_obj(0, -1, -1, G_FTEXT, 0, 0, ted_off, pack_coord(1, 0), pack_coord(1, 0),
              pack_coord(12, 0), pack_coord(1, 0));
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("FIELD 8,8,96,8,12"), std::string::npos);
}

TEST(Rsc2srs, Menu)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* A PC GEM style menu tree, root at object 0 (links absolute):
     *   root (G_IBOX) children: bar (1), desktop (5)
     *   bar (G_BOX) child: titles box (2, at x=2) children: " Desk " (3, x=0,w=6),
     *                       " _File " (4, x=6,w=6)
     *   desktop (G_IBOX, y=1) children: pull-down (6, x=2) children: "  _Open" (7),
     *                       dashes (8); pull-down (9, x=8) child: disabled "  _Quit" (10) */
    RscBuilder b;
    uint32_t t_desk = b.add_string(" Desk ");
    uint32_t t_file = b.add_string(" _File ");
    uint32_t i_open = b.add_string("  _Open");
    uint32_t i_dash = b.add_string("----------");
    uint32_t i_quit = b.add_string("  _Quit");

    b.add_obj(-1, 1, 5, G_IBOX, 0, 0, 0, 0, 0, pack_coord(80, 0), pack_coord(25, 0)); /* 0 root */
    b.add_obj(5, 2, 2, G_BOX, 0, 0, 0, 0, 0, pack_coord(80, 0), pack_coord(1, 2));     /* 1 bar */
    b.add_obj(1, 3, 4, G_IBOX, 0, 0, 0, pack_coord(2, 0), 0, pack_coord(12, 0),
              pack_coord(1, 3));                                                       /* 2 titles box */
    b.add_obj(4, -1, -1, G_TITLE, 0, 0, t_desk, 0, 0, pack_coord(6, 0),
              pack_coord(1, 3));                                                       /* 3 title Desk */
    b.add_obj(2, -1, -1, G_TITLE, 0, 0, t_file, pack_coord(6, 0), 0, pack_coord(6, 0),
              pack_coord(1, 3));                                                       /* 4 title File */
    b.add_obj(0, 6, 9, G_IBOX, 0, 0, 0, 0, pack_coord(1, 3), pack_coord(80, 0),
              pack_coord(24, 0));                                                      /* 5 desktop */
    b.add_obj(9, 7, 8, G_BOX, 0, 0, 0, pack_coord(2, 0), 0, pack_coord(20, 0),
              pack_coord(2, 0));                                                       /* 6 pull-down 1 */
    b.add_obj(8, -1, -1, G_STRING, 0, 0, i_open, 0, 0, pack_coord(20, 0),
              pack_coord(1, 0));                                                       /* 7 Open */
    b.add_obj(6, -1, -1, G_STRING, 0, 0, i_dash, 0, pack_coord(1, 0), pack_coord(20, 0),
              pack_coord(1, 0));                                                       /* 8 dashes */
    b.add_obj(5, 10, 10, G_BOX, 0, 0, 0, pack_coord(8, 0), 0, pack_coord(20, 0),
              pack_coord(1, 0));                                                       /* 9 pull-down 2 */
    b.add_obj(9, -1, -1, G_STRING, 0, ST_DISABLED, i_quit, 0, 0, pack_coord(20, 0),
              pack_coord(1, 0));                                                       /* 10 Quit */
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("MENU 1"), std::string::npos);
    /* Titles at column 0, with the GEM '_' shortcut converted to '&'. */
    EXPECT_NE(out.find("\n\" Desk \"\n"), std::string::npos);
    EXPECT_NE(out.find("\n\" &File \"\n"), std::string::npos);
    /* Pull-down at x=2 aligns with the Desk title (abs x=2 cells): Open (object 7,
     * command 8) and the dash separator. */
    EXPECT_NE(out.find("\"  &Open\",8"), std::string::npos);
    EXPECT_NE(out.find("SEPARATOR"), std::string::npos);
    /* Pull-down at x=8 aligns with the File title (abs x=2+6=8 cells): Quit
     * (object 10, command 11), noted as disabled. */
    EXPECT_NE(out.find("\"  &Quit\",11"), std::string::npos);
    EXPECT_NE(out.find("is disabled"), std::string::npos);
    /* Items must appear under their own title. */
    size_t pos_desk = out.find("\" Desk \"");
    size_t pos_open = out.find("\"  &Open\",8");
    size_t pos_file = out.find("\" &File \"");
    size_t pos_quit = out.find("\"  &Quit\",11");
    EXPECT_LT(pos_desk, pos_open);
    EXPECT_LT(pos_open, pos_file);
    EXPECT_LT(pos_file, pos_quit);
}

TEST(Rsc2srs, HiddenTreeSkipped)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    RscBuilder b;
    uint32_t hidden_txt = b.add_string("Hidden");
    uint32_t shown_txt  = b.add_string("Shown");

    b.add_obj(-1, 1, 2, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0)); /* 0 root */
    b.add_obj(2, 3, 3, G_BOX, FL_HIDETREE, 0, 0, 0, 0, pack_coord(5, 0),
              pack_coord(5, 0));                                                      /* 1 hidden box */
    b.add_obj(0, -1, -1, G_STRING, 0, 0, shown_txt, 0, 0, pack_coord(5, 0),
              pack_coord(1, 0));                                                      /* 2 shown */
    b.add_obj(1, -1, -1, G_STRING, 0, 0, hidden_txt, 0, 0, pack_coord(5, 0),
              pack_coord(1, 0));                                                      /* 3 hidden child */
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("\"Shown\""), std::string::npos);
    EXPECT_EQ(out.find("\"Hidden\""), std::string::npos);
}

TEST(Rsc2srs, MalformedCycleTerminates)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* A sibling cycle that never reaches the tail: the converter must still
     * terminate (its guards against circular lists). */
    RscBuilder b;
    uint32_t t1 = b.add_string("One");
    uint32_t t2 = b.add_string("Two");

    b.add_obj(-1, 1, 9, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_obj(2, -1, -1, G_STRING, 0, 0, t1, 0, 0, pack_coord(5, 0), pack_coord(1, 0));
    b.add_obj(1, -1, -1, G_STRING, 0, 0, t2, 0, 0, pack_coord(5, 0), pack_coord(1, 0));
    b.add_tree(0);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("DIALOG 1"), std::string::npos);
    EXPECT_NE(out.find("\"One\""), std::string::npos);
    EXPECT_NE(out.find("\"Two\""), std::string::npos);
}

TEST(Rsc2srs, BaseAndCharSizeOptions)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    RscBuilder b;
    uint32_t s = b.add_string("Hi");
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));
    b.add_tree(0);
    b.add_free_string(s);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs") +
                         " --base 100 --char-w 16 --char-h 16");
    EXPECT_EQ(rc, 0);

    std::string out = read_text(d.file("out.srs"));
    EXPECT_NE(out.find("STRINGTABLE 100"), std::string::npos);
    EXPECT_NE(out.find("DIALOG 101"), std::string::npos);
    /* 20x10 cells at 16x16 pixels. */
    EXPECT_NE(out.find("BOX 0,0,320,160"), std::string::npos);
}

TEST(Rsc2srs, OutputCompilesWithSrsc)
{
    TempDir d;
    ASSERT_TRUE(d.valid());

    /* A file with a string table, a dialog (tree 0, objects 0-2) and a menu
     * (tree 1, root at object 3, links relative to 3); the converted script must
     * be accepted by SRSC. */
    RscBuilder b;
    uint32_t free1 = b.add_string("Free string");
    uint32_t txt   = b.add_string("Label");
    uint32_t ok    = b.add_string("Ok");
    uint32_t title = b.add_string(" _Menu");
    uint32_t item  = b.add_string("  _Item");

    /* Tree 0: dialog. */
    b.add_obj(-1, 1, 2, G_BOX, 0, 0, 0, 0, 0, pack_coord(20, 0), pack_coord(10, 0));  /* 0 root */
    b.add_obj(2, -1, -1, G_STRING, 0, 0, txt, pack_coord(1, 0), pack_coord(1, 0),
              pack_coord(10, 0), pack_coord(1, 0));                                    /* 1 label */
    b.add_obj(0, -1, -1, G_BUTTON, 0, 0, ok, pack_coord(2, 0), pack_coord(5, 0),
              pack_coord(6, 0), pack_coord(1, 0));                                     /* 2 button */

    /* Tree 1: menu, root at object 3. */
    b.add_obj(-1, 1, 2, G_IBOX, 0, 0, 0, 0, 0, pack_coord(80, 0), pack_coord(25, 0));  /* 3 root */
    b.add_obj(2, -1, -1, G_TITLE, 0, 0, title, 0, 0, pack_coord(6, 0),
              pack_coord(1, 0));                                                        /* 4 title */
    b.add_obj(0, 3, 3, G_BOX, 0, 0, 0, 0, pack_coord(1, 0), pack_coord(20, 0),
              pack_coord(2, 0));                                                        /* 5 pull-down */
    b.add_obj(2, -1, -1, G_STRING, 0, 0, item, 0, 0, pack_coord(20, 0),
              pack_coord(1, 0));                                                        /* 6 item */
    b.add_obj(-1, -1, -1, G_BOX, 0, 0, 0, 0, 0, pack_coord(1, 0), pack_coord(1, 0));  /* 7 unused */

    b.add_tree(0);
    b.add_tree(3);
    b.add_free_string(free1);
    ASSERT_TRUE(write_binary(d.file("in.rsc"), b.build()));

    int rc = run_rsc2srs(d.file("in.rsc") + " --output " + d.file("out.srs"));
    ASSERT_EQ(rc, 0);

    rc = run_tool(SRSC_PATH, d.file("out.srs") + " --rsrc " + d.file("out.bin") +
                  " --header " + d.file("out.h"));
    EXPECT_EQ(rc, 0);

    std::string header = read_text(d.file("out.h"));
    EXPECT_NE(header.find("SAPP_STR_1"), std::string::npos);
    EXPECT_NE(header.find("SAPP_DLG_2"), std::string::npos);
    EXPECT_NE(header.find("SAPP_MENU_3"), std::string::npos);
}

} // namespace
