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
 * @file source_tests.cpp
 * @brief Tests of DEBUG's finding of debug files, matched by GUID and age, and of its source-level commands .LINE,
 * .SYM and .DLL, and the symbols its single-letter commands take.
 */

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include <gtest/gtest.h>

#include "dbgfind.h"
#include "images.h"
#include "source.h"

namespace
{

namespace fs = std::filesystem;

/** A directory of its own for a test, removed after it. */
struct scratch
{
    fs::path root;

    explicit scratch(const char *name) : root(fs::path(::testing::TempDir()) / name)
    {
        fs::remove_all(root);
        fs::create_directories(root);
    }

    ~scratch() { fs::remove_all(root); }

    fs::path copy(const char *image, const fs::path &to)
    {
        fs::create_directories((root / to).parent_path());
        fs::copy_file(image_path(image), root / to, fs::copy_options::overwrite_existing);
        return root / to;
    }
};

std::string key_of(const char *image)
{
    std::vector<uint8_t> data = read_image(image);
    pefile               pe{};
    char                 key[48] = "";

    pefile_parse(&pe, data.data(), data.size());
    pefile_symbol_key(&pe, key, sizeof(key));
    pefile_free(&pe);

    return key;
}

TEST(dbgfind, TakesTheImagesOwnDwarf)
{
    dbg_info  info{};
    dbg_found found;
    char      used[512];

    ASSERT_TRUE(dbg_find(&info, image_path("prog5.exe").c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_IMAGE);
    EXPECT_EQ(std::string(used), image_path("prog5.exe"));
    EXPECT_NE(dbg_function_named(&info, "add_points"), nullptr);
    dbg_info_free(&info);
}

TEST(dbgfind, FindsTheDebugFileBeside)
{
    dbg_info  info{};
    dbg_found found;
    char      used[512];

    ASSERT_TRUE(dbg_find(&info, image_path("progsplit.exe").c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_BESIDE);
    EXPECT_EQ(std::string(used), image_path("progsplit.dbg"));
    EXPECT_NE(dbg_function_named(&info, "count_down"), nullptr);
    dbg_info_free(&info);
}

TEST(dbgfind, FindsTheSymbolTreeAndDbgpath)
{
    scratch  s("dbgfind_tree");
    fs::path image = s.copy("progsplit.exe", "bin/progsplit.exe");
    fs::path in_tree =
        s.copy("progsplit.dbg", fs::path("tree") / "progsplit.exe" / key_of("progsplit.exe") / "progsplit.dbg");

    dbg_info  info{};
    dbg_found found;
    char      used[512];
    auto      tree = (s.root / "tree").string();

    ASSERT_TRUE(dbg_find(&info, image.c_str(), tree.c_str(), nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_TREE);
    EXPECT_EQ(fs::path(used), in_tree);
    dbg_info_free(&info);

    // DBGPATH's directories: a plain one after one that has nothing.
    s.copy("progsplit.dbg", "plain/progsplit.dbg");

    auto search = (s.root / "none").string() + ";" + (s.root / "plain").string();

    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, search.c_str(), &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_DBGPATH);
    EXPECT_EQ(fs::path(used), s.root / "plain" / "progsplit.dbg");
    EXPECT_NE(dbg_function_named(&info, "add_points"), nullptr);
    dbg_info_free(&info);

    // DBGPATH's directory as a symbol tree.
    search = tree;
    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, search.c_str(), &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_DBGPATH);
    dbg_info_free(&info);
}

TEST(dbgfind, NeverTakesAnotherBuildsDebugFile)
{
    // A debug file beside the image, of the right name but of another build: prog4.exe's DWARF. (prog5.exe is the
    // same build as progsplit.exe: the same sources and options give the same image, and the same GUID.)
    scratch  s("dbgfind_other");
    fs::path image = s.copy("progsplit.exe", "progsplit.exe");

    s.copy("prog4.exe", "progsplit.dbg");

    dbg_info  info{};
    dbg_found found;
    char      used[512];

    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_NONE);
    EXPECT_STREQ(used, "");
    EXPECT_FALSE(info.has_dwarf);
    dbg_info_free(&info);

    EXPECT_FALSE(dbg_find(&info, (s.root / "missing.exe").c_str(), nullptr, nullptr, &found, nullptr, 0));
}

TEST(dbgfind, KeepsADllsExportsWithItsDebugFile)
{
    // lib.dll split as DOS64's own files are: its exports come from the image, its DWARF from LIB.DBG.
    scratch  s("dbgfind_dll");
    fs::path image = s.copy("lib.dll", "lib.dll");

    s.copy("lib.dll", "lib.dbg");

    dbg_info  info{};
    dbg_found found;

    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, nullptr, &found, nullptr, 0));
    EXPECT_EQ(found, DBG_FOUND_IMAGE);
    dbg_info_free(&info);
}

TEST(dbgfind, FindsThePdbBeside)
{
    dbg_info  info{};
    dbg_found found;
    char      used[512];

    ASSERT_TRUE(dbg_find(&info, image_path("progpdb.exe").c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_PDB);
    EXPECT_EQ(std::string(used), image_path("progpdb.pdb"));
    EXPECT_TRUE(info.has_pdb);
    EXPECT_NE(dbg_function_named(&info, "count_down"), nullptr);
    dbg_info_free(&info);
}

TEST(dbgfind, NeverTakesAnotherBuildsPdb)
{
    // The PDB the image names, beside it, but of another build: progpdbopt.exe's. Its name alone is not enough.
    scratch  s("dbgfind_pdb");
    fs::path image = s.copy("progpdb.exe", "progpdb.exe");

    s.copy("progpdbopt.pdb", "progpdb.pdb");

    dbg_info  info{};
    dbg_found found;
    char      used[512];

    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_NONE);
    EXPECT_STREQ(used, "");
    EXPECT_FALSE(info.has_pdb);
    EXPECT_EQ(info.function_count, 0u);
    dbg_info_free(&info);

    // The right one, beside the image moved elsewhere: found by the file name the image gives, in its directory.
    s.copy("progpdb.pdb", "progpdb.pdb");

    ASSERT_TRUE(dbg_find(&info, image.c_str(), nullptr, nullptr, &found, used, sizeof(used)));
    EXPECT_EQ(found, DBG_FOUND_PDB);
    EXPECT_EQ(fs::path(used), s.root / "progpdb.pdb");
    dbg_info_free(&info);
}

/** A session with prog5.exe loaded at @p base. */
struct source_test : ::testing::Test
{
    src_session session{};

    void load(const char *name, uint64_t base) { ASSERT_TRUE(src_add_image(&session, image_path(name).c_str(), base)); }

    void TearDown() override { src_clear(&session); }

    std::string run(const char *line, bool *ok = nullptr)
    {
        FILE *out  = tmpfile();
        bool  done = src_command(&session, line, out);

        if(ok) *ok = done;

        std::string text;
        char        buffer[1024];

        rewind(out);

        while(size_t got = fread(buffer, 1, sizeof(buffer), out)) text.append(buffer, got);

        fclose(out);

        return text;
    }

    /** The output with the images' paths cut to their names. */
    std::string strip(std::string text)
    {
        std::string dir = std::string(DOS64_DBGINFO_IMAGES) + "/";

        for(size_t at; (at = text.find(dir)) != std::string::npos;) text.erase(at, dir.size());

        return text;
    }
};

TEST_F(source_test, ShowsTheLineOfAnAddress)
{
    load("prog5.exe", 0x140000000);

    EXPECT_EQ(run(".LINE 0x14000100E"), "000000014000100E  add_points+E  ./prog.c:55:15\n");
    EXPECT_EQ(run(".line 0x140001042"), "0000000140001042  add_points+42  ./prog.c:51:76\n"
                                        "                  in twice, inlined at ./prog.c:58:12\n");
    EXPECT_EQ(run(".LINE count_down"), "00000001400010C0  count_down  ./prog.c:62\n");
    EXPECT_EQ(run(".LINE 0x150000000"), "No debugging information there\n");
    EXPECT_EQ(run(".LINE nothing"), "No symbol of that name\n");

    bool ok;

    run(".LINE", &ok);
    EXPECT_FALSE(ok);
}

TEST_F(source_test, ShowsTheAddressesOfALine)
{
    load("prog5.exe", 0x140000000);

    EXPECT_EQ(run(".LINE prog.c:65"), "./prog.c:65  00000001400010D0  count_down+10\n"
                                      "./prog.c:65  00000001400010F6  count_down+36\n");
    EXPECT_EQ(run(".LINE PROG.C:56"), "./prog.c:57  0000000140001020  add_points+20\n");
    EXPECT_EQ(run(".LINE prog.c:200"), "No code at that line\n");
}

TEST_F(source_test, FollowsAMovedImage)
{
    // Loaded elsewhere than it was linked: every address moves with it.
    load("prog5.exe", 0x7000000000);

    EXPECT_EQ(run(".LINE 0x700000100E"), "000000700000100E  add_points+E  ./prog.c:55:15\n");
    EXPECT_EQ(run(".LINE prog.c:80"), "./prog.c:80  0000007000001087  dos64_start+37\n");

    uint64_t address;

    ASSERT_TRUE(src_resolve(&session, "counter", 7, &address));
    EXPECT_EQ(address, 0x7000004000u);
    // A function: where its body starts, after its prologue, as a breakpoint on it; its entry for U.
    ASSERT_TRUE(src_resolve(&session, "count_down", 10, &address));
    EXPECT_EQ(address, 0x70000010C8u);
    ASSERT_TRUE(src_resolve_entry(&session, "count_down", 10, &address));
    EXPECT_EQ(address, 0x70000010C0u);
    ASSERT_TRUE(src_resolve(&session, "prog.c:80 and more", 9, &address));
    EXPECT_EQ(address, 0x7000001087u);
    EXPECT_FALSE(src_resolve(&session, "twice", 5, &address));
    EXPECT_FALSE(src_resolve(&session, "prog.c:", 7, &address));
}

TEST_F(source_test, FindsSymbols)
{
    load("prog5.exe", 0x140000000);
    load("lib.dll", 0x180000000);

    EXPECT_EQ(run(".SYM add*"), "0000000140001000  function  add_points\n");
    EXPECT_EQ(run(".SYM C*"), "00000001400010C0  function  count_down\n"
                              "0000000140004000  data      counter\n");
    EXPECT_EQ(run(".SYM lib_?egate"), "0000000180001030  function  lib_negate\n");
    EXPECT_EQ(run(".SYM 0x140004011"), "0000000140004011  origin+1\n");
    EXPECT_EQ(run(".SYM 0x180001031"), "0000000180001031  lib_negate+1\n");
    EXPECT_EQ(run(".SYM zzz"), "No symbol matches\n");

    uint64_t address;

    ASSERT_TRUE(src_resolve(&session, "lib_scale", 9, &address));
    EXPECT_EQ(address, 0x180001008u);
    ASSERT_TRUE(src_resolve_entry(&session, "lib_scale", 9, &address));
    EXPECT_EQ(address, 0x180001000u);

    char name[64];

    ASSERT_TRUE(src_symbolize(&session, 0x140001042, name, sizeof(name)));
    EXPECT_STREQ(name, "add_points+42");
    EXPECT_FALSE(src_symbolize(&session, 0x100000000, name, sizeof(name)));
}

TEST_F(source_test, TakesAPdb)
{
    // The same commands on CodeView: progpdb.exe has its PDB beside it.
    load("progpdb.exe", 0x140000000);

    EXPECT_EQ(run(".LINE 0x14000100E"), "000000014000100E  add_points+E  /src/prog.c:55\n");
    EXPECT_EQ(run(".LINE 0x140001042"), "0000000140001042  add_points+42  /src/prog.c:51\n"
                                        "                  in twice, inlined at /src/prog.c:58\n");
    EXPECT_EQ(run(".LINE prog.c:65"), "/src/prog.c:65  00000001400010D0  count_down+10\n"
                                      "/src/prog.c:65  00000001400010F6  count_down+36\n");
    EXPECT_EQ(run(".SYM c*"), "00000001400010C0  function  count_down\n"
                              "0000000140004000  data      counter\n");
    EXPECT_EQ(strip(run(".DLL")), "0000000140000000 0000000140005FFF  progpdb.exe  progpdb.pdb\n");
}

TEST_F(source_test, ListsTheImages)
{
    EXPECT_EQ(run(".DLL"), "No program loaded\n");

    load("prog5.exe", 0x140000000);
    load("progsplit.exe", 0x150000000);

    EXPECT_EQ(strip(run(".DLL")), "0000000140000000 000000014000CFFF  prog5.exe  in the image\n"
                                  "0000000150000000 0000000150004FFF  progsplit.exe  progsplit.dbg\n");

    bool ok;

    run(".DLL x", &ok);
    EXPECT_FALSE(ok);
    run(".NOPE", &ok);
    EXPECT_FALSE(ok);
    run("LINE 1", &ok);
    EXPECT_FALSE(ok);
}

}  // namespace