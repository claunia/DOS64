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
 * @file icons_tests.cpp
 * @brief Unit tests for MAXVIEW's icons (D344): maxview.srs's DATA statements against icons.c's
 *        resource tables, so the two never drift apart; and icons_load()/icons_draw() through the
 *        SDK bindings against a fake host that serves the compiled resources (resource_server.cpp).
 */

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <sapphire/sapphire.h>

#include "icons.h"
#include "resource_server.h"

#ifndef MAXVIEW_DIR
#define MAXVIEW_DIR "."
#endif

#ifndef MAXVIEW_RES_BIN
#define MAXVIEW_RES_BIN "maxview_res.bin"
#endif

namespace
{

std::string read_file(const char *name)
{
    std::string path = std::string(MAXVIEW_DIR) + "/" + name;
    FILE       *f    = fopen(path.c_str(), "rb");

    EXPECT_NE(f, nullptr) << "cannot open " << path;

    if(!f) return "";

    std::string data;
    char        buf[4096];
    size_t      n;

    while((n = fread(buf, 1, sizeof(buf), f)) > 0) data.append(buf, n);

    fclose(f);

    return data;
}

std::vector<std::string> lines_of(const std::string &data)
{
    std::vector<std::string> lines;
    size_t                  start = 0;

    for(size_t i = 0; i <= data.size(); i++)
        if(i == data.size() || data[i] == '\n')
        {
            std::string line = data.substr(start, i - start);

            if(!line.empty() && line.back() == '\r') line.pop_back();
            lines.push_back(line);
            start = i + 1;
        }

    return lines;
}

/* ----- maxview.srs: the DATA statements, as number -> (file, comment). */

struct DataRes
{
    std::string file;
    std::string comment;
};

std::map<int, DataRes> script_data()
{
    std::map<int, DataRes> out;

    for(const std::string &line : lines_of(read_file("maxview.srs")))
    {
        if(line.compare(0, 4, "DATA") != 0) continue;

        int         number = 0;
        char        file[256], comment[256];
        const char *p = line.c_str() + 4;

        while(*p == ' ') p++;
        number = atoi(p);
        while(*p >= '0' && *p <= '9') p++;
        while(*p == ' ') p++;
        if(*p != '"') continue;
        p++;
        const char *q = strchr(p, '"');
        if(!q) continue;
        snprintf(file, sizeof(file), "%.*s", (int)(q - p), p);
        q++;
        const char *c = strchr(q, ';');
        if(c)
        {
            c++;
            while(*c == ' ') c++;
            snprintf(comment, sizeof(comment), "%s", c);
        }
        else
            comment[0] = 0;

        out[number] = {file, comment};
    }

    return out;
}

/* ----- icons.c: the resource tables, as set index -> (number, comment name). */

std::vector<std::pair<int, std::string>> table_entries(const std::string &src, const char *table)
{
    std::vector<std::pair<int, std::string>> out;
    size_t                                 at = src.find(table);

    EXPECT_NE(at, std::string::npos) << "icons.c has no " << table;

    if(at == std::string::npos) return out;

    size_t end = src.find("};", at);
    std::string block = src.substr(at, end - at);

    for(size_t i = 0; i < block.size(); i++)
    {
        size_t p = block.find("SAPP_DATA_", i);
        if(p == std::string::npos) break;
        int number = atoi(block.c_str() + p + 10);
        size_t c0 = block.find("/*", p);
        size_t c1 = block.find("*/", p);
        std::string comment;
        if(c0 != std::string::npos && c1 != std::string::npos && c0 < c1)
            comment = block.substr(c0 + 2, c1 - c0 - 2);
        // Trim.
        size_t b = comment.find_first_not_of(" \t");
        size_t e = comment.find_last_not_of(" \t");
        comment = b == std::string::npos ? "" : comment.substr(b, e - b + 1);
        out.push_back({number, comment});
        i = p + 10;
    }

    return out;
}

std::string normalize(std::string s)
{
    for(char &c : s)
        if(c == '_') c = ' ';
    return s;
}

/* ----- The fake host: serves the compiled resources and records what icons.c draws. */

const char *g_svg_data = nullptr;
int         g_svg_size = 0;
int         g_svg_x = 0, g_svg_y = 0, g_svg_w = 0, g_svg_h = 0;
int         g_svg_calls = 0;
int         g_frame_calls = 0;
char        g_text[16];
int         g_text_x = 0, g_text_y = 0;
sap_colour  g_text_fg = {0, 0, 0, 0};
int         g_text_calls = 0;

extern "C"
{

const void *resource_data_stub(void *ctx, sap_resource_type type, int number, size_t *size)
{
    (void)ctx;
    return test_resource_data((int)type, number, size);
}

int draw_svg_stub(void *ctx, const char *svg_data, int svg_size, int x, int y, int width, int height)
{
    (void)ctx;
    g_svg_data = svg_data;
    g_svg_size = svg_size;
    g_svg_x = x; g_svg_y = y; g_svg_w = width; g_svg_h = height;
    g_svg_calls++;
    return 0;
}

void draw_frame_stub(void *ctx, sap_rect r, int thickness, sap_colour colour)
{
    (void)ctx; (void)r; (void)thickness; (void)colour;
    g_frame_calls++;
}

int draw_text_stub(void *ctx, sap_font *font, int x, int y, const char *text, size_t length,
                   sap_colour foreground, sap_colour background)
{
    (void)ctx; (void)font; (void)background;
    snprintf(g_text, sizeof(g_text), "%.*s", (int)length, text);
    g_text_x = x; g_text_y = y;
    g_text_fg = foreground;
    g_text_calls++;
    return (int)length;
}

}  // extern "C"

struct FakeHost
{
    sap_host_api api;
    sap_handle  *h;
    surface     g;

    FakeHost()
    {
        std::memset(&api, 0, sizeof(api));
        api.resource_data = resource_data_stub;
        api.draw_svg      = draw_svg_stub;
        api.draw_frame    = draw_frame_stub;
        api.draw_text     = draw_text_stub;

        h = sap_init(&api);

        EXPECT_TRUE(test_resources_open(MAXVIEW_RES_BIN));

        std::memset(&g, 0, sizeof(g));
        g.h = h;

        g_svg_data = nullptr;
        g_svg_calls = g_frame_calls = g_text_calls = 0;
    }

    ~FakeHost() { sap_exit(h); }

    void reset() { g_svg_data = nullptr; g_svg_calls = g_frame_calls = g_text_calls = 0; }
};

/* The set index each DATA comment names: "app icon, set 3 draw" -> 3, "folder" -> -1. */
int comment_set(const std::string &comment, const char *kind)
{
    std::string prefix = std::string(kind) + " icon, set ";
    if(comment.compare(0, prefix.size(), prefix) != 0) return -1;
    return atoi(comment.c_str() + prefix.size());
}

}  // namespace

/* ----- The script against icons.c's tables. */

TEST(MaxviewIcons, ScriptMatchesIconsC)
{
    std::map<int, DataRes> data = script_data();
    std::string            src  = read_file("icons.c");

    ASSERT_EQ(data.size(), (size_t)80) << "maxview.srs must have 80 DATA statements";

    /* Every number once, every file there, under icons/. */
    std::set<int> numbers;
    for(auto &kv : data)
    {
        EXPECT_TRUE(numbers.insert(kv.first).second) << "duplicate DATA " << kv.first;
        EXPECT_EQ(kv.second.file.compare(0, 6, "icons/"), 0) << "DATA " << kv.first << " not under icons/";
        std::string path = std::string(MAXVIEW_DIR) + "/" + kv.second.file;
        FILE       *f    = fopen(path.c_str(), "rb");
        EXPECT_NE(f, nullptr) << "missing " << path;
        if(f) fclose(f);
    }

    /* icons.c's tables, in the sets' order. */
    std::vector<std::pair<int, std::string>> apps  = table_entries(src, "app_res[ICONS_SETS]");
    std::vector<std::pair<int, std::string>> docs  = table_entries(src, "doc_res[ICONS_SETS]");
    std::vector<std::pair<int, std::string>> drives = table_entries(src, "drive_res[]");

    ASSERT_EQ(apps.size(), (size_t)ICONS_SETS);
    ASSERT_EQ(docs.size(), (size_t)ICONS_SETS);
    ASSERT_EQ(drives.size(), (size_t)5);

    const char *drive_names[] = {"diskette", "hard disk", "cdrom", "network", "ram"};

    for(size_t i = 0; i < apps.size(); i++)
    {
        /* The script's comment for the number icons.c uses names the same set. */
        auto it = data.find(apps[i].first);
        ASSERT_NE(it, data.end()) << "app set " << i << ": DATA " << apps[i].first << " not in the script";
        EXPECT_EQ(comment_set(it->second.comment, "app"), (int)i) << "app set " << i << " comment drift";

        /* The set's name agrees too: icons.c's "4 desktop publishing" against the script's
         * "app icon, set 4 desktop_publishing". */
        std::string want_name = it->second.comment.substr(it->second.comment.find_last_of(' ') + 1);
        std::string got_name  = apps[i].second.substr(apps[i].second.find(' ') + 1);
        EXPECT_EQ(normalize(got_name), normalize(want_name)) << "app set " << i << " name drift";

        auto jt = data.find(docs[i].first);
        ASSERT_NE(jt, data.end()) << "doc set " << i << ": DATA " << docs[i].first << " not in the script";
        EXPECT_EQ(comment_set(jt->second.comment, "document"), (int)i) << "doc set " << i << " comment drift";

        /* The selected variant is the next number, named so in the script. */
        auto nt = data.find(apps[i].first + 1);
        ASSERT_NE(nt, data.end());
        EXPECT_EQ(nt->second.comment, it->second.comment + " (selected)");
        auto mt = data.find(docs[i].first + 1);
        ASSERT_NE(mt, data.end());
        EXPECT_EQ(mt->second.comment, jt->second.comment + " (selected)");
    }

    for(size_t k = 0; k < drives.size(); k++)
    {
        auto it = data.find(drives[k].first);
        ASSERT_NE(it, data.end()) << "drive " << k << ": DATA " << drives[k].first << " not in the script";
        EXPECT_EQ(it->second.comment, std::string(drive_names[k]) + " drive") << "drive " << k << " comment drift";
        EXPECT_EQ(normalize(drives[k].second), normalize(drive_names[k])) << "drive " << k << " name drift";
        auto nt = data.find(drives[k].first + 1);
        ASSERT_NE(nt, data.end());
        EXPECT_EQ(nt->second.comment, it->second.comment + " (selected)");
    }

    /* The folder. */
    size_t folder_at = src.find("FOLDER_RES");
    ASSERT_NE(folder_at, std::string::npos);
    int folder_number = atoi(src.c_str() + src.find("SAPP_DATA_", folder_at) + 10);
    auto ft = data.find(folder_number);
    ASSERT_NE(ft, data.end());
    EXPECT_EQ(ft->second.comment, "folder");
    auto fn = data.find(folder_number + 1);
    ASSERT_NE(fn, data.end());
    EXPECT_EQ(fn->second.comment, "folder (selected)");

    /* The desktop's Computer and Control Panel pairs. */
    size_t computer_at = src.find("COMPUTER_RES");
    ASSERT_NE(computer_at, std::string::npos);
    int  computer_number = atoi(src.c_str() + src.find("SAPP_DATA_", computer_at) + 10);
    auto ct              = data.find(computer_number);
    ASSERT_NE(ct, data.end());
    EXPECT_EQ(ct->second.comment, "computer icon");
    auto cn = data.find(computer_number + 1);
    ASSERT_NE(cn, data.end());
    EXPECT_EQ(cn->second.comment, "computer icon (selected)");

    size_t panel_at = src.find("CONTROL_PANEL_RES");
    ASSERT_NE(panel_at, std::string::npos);
    int  panel_number = atoi(src.c_str() + src.find("SAPP_DATA_", panel_at) + 10);
    auto pt           = data.find(panel_number);
    ASSERT_NE(pt, data.end());
    EXPECT_EQ(pt->second.comment, "control panel icon");
    auto pn = data.find(panel_number + 1);
    ASSERT_NE(pn, data.end());
    EXPECT_EQ(pn->second.comment, "control panel icon (selected)");
}

/* ----- icons_load() and icons_draw() against the compiled resources. */

TEST(MaxviewIcons, MissingIconsDrawAFrame)
{
    /* Before icons_load() ever runs, every icon is missing and draws the plain frame. This test
     * must stay first: the tables are static and stay loaded once any test loads them. */
    FakeHost host;
    surface  g = host.g;

    icons_draw(&g, 0, false, 10, 20, false);
    EXPECT_EQ(g_svg_calls, 0);
    EXPECT_EQ(g_frame_calls, 1);
}

TEST(MaxviewIcons, LoadsAndDrawsEveryIcon)
{
    FakeHost host;
    surface  g = host.g;

    icons_load(host.h);

    std::map<int, DataRes> data = script_data();
    std::string            src  = read_file("icons.c");

    std::vector<std::pair<int, std::string>> apps   = table_entries(src, "app_res[ICONS_SETS]");
    std::vector<std::pair<int, std::string>> docs   = table_entries(src, "doc_res[ICONS_SETS]");
    std::vector<std::pair<int, std::string>> drives = table_entries(src, "drive_res[]");

    size_t folder_at = src.find("FOLDER_RES");
    int    folder_number = atoi(src.c_str() + src.find("SAPP_DATA_", folder_at) + 10);
    size_t computer_at     = src.find("COMPUTER_RES");
    int    computer_number = atoi(src.c_str() + src.find("SAPP_DATA_", computer_at) + 10);
    size_t panel_at        = src.find("CONTROL_PANEL_RES");
    int    panel_number    = atoi(src.c_str() + src.find("SAPP_DATA_", panel_at) + 10);

    /* Each draw fetches exactly the resource its table entry names, at the cell asked for. */
    for(size_t i = 0; i < apps.size(); i++)
    {
        for(int document = 0; document < 2; document++)
        {
            int number = document ? docs[i].first : apps[i].first;

            for(int inverted = 0; inverted < 2; inverted++)
            {
                host.reset();
                icons_draw(&g, (int)i, document, 10, 20, inverted);

                size_t      size = 0;
                const void *want = test_resource_data(SAP_RESTYPE_DATA, number + inverted, &size);

                ASSERT_NE(want, nullptr) << "set " << i << " document " << document << " inverted " << inverted;
                EXPECT_EQ(g_svg_calls, 1);
                EXPECT_EQ(g_svg_data, (const char *)want);
                EXPECT_EQ(g_svg_size, (int)size);
                EXPECT_EQ(g_svg_x, 10);
                EXPECT_EQ(g_svg_y, 20);
                EXPECT_EQ(g_svg_w, ICON_SIZE);
                EXPECT_EQ(g_svg_h, ICON_SIZE);
                EXPECT_EQ(g_frame_calls, 0);
            }
        }
    }

    /* A set out of range is the generic one. */
    host.reset();
    icons_draw(&g, 99, false, 0, 0, false);
    size_t      size = 0;
    const void *want = test_resource_data(SAP_RESTYPE_DATA, apps[ICONS_GENERIC].first, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);

    /* The folder. */
    host.reset();
    icons_draw_folder(&g, 5, 6, false);
    want = test_resource_data(SAP_RESTYPE_DATA, folder_number, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);
    EXPECT_EQ(g_svg_x, 5);
    EXPECT_EQ(g_svg_y, 6);

    host.reset();
    icons_draw_folder(&g, 5, 6, true);
    want = test_resource_data(SAP_RESTYPE_DATA, folder_number + 1, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);

    /* The desktop's Computer and Control Panel, each normal and selected. */
    host.reset();
    icons_draw_computer(&g, 7, 8, false);
    want = test_resource_data(SAP_RESTYPE_DATA, computer_number, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);
    EXPECT_EQ(g_svg_x, 7);
    EXPECT_EQ(g_svg_y, 8);

    host.reset();
    icons_draw_computer(&g, 7, 8, true);
    want = test_resource_data(SAP_RESTYPE_DATA, computer_number + 1, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);

    host.reset();
    icons_draw_control_panel(&g, 9, 10, false);
    want = test_resource_data(SAP_RESTYPE_DATA, panel_number, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);
    EXPECT_EQ(g_svg_x, 9);
    EXPECT_EQ(g_svg_y, 10);

    host.reset();
    icons_draw_control_panel(&g, 9, 10, true);
    want = test_resource_data(SAP_RESTYPE_DATA, panel_number + 1, &size);
    EXPECT_EQ(g_svg_data, (const char *)want);

    /* The drives, with their letters on their white plates. */
    const struct { int x, y; } letter_at[] = {{8, 19}, {5, 20}, {3, 20}, {3, 12}, {4, 10}};

    for(size_t k = 0; k < drives.size(); k++)
    {
        host.reset();
        icons_draw_drive(&g, (drive_kind)k, "C:", 100, 200, false);

        want = test_resource_data(SAP_RESTYPE_DATA, drives[k].first, &size);
        EXPECT_EQ(g_svg_data, (const char *)want) << "drive " << k;
        EXPECT_EQ(g_svg_x, 100);
        EXPECT_EQ(g_svg_y, 200);

        ASSERT_EQ(g_text_calls, 1) << "drive " << k;
        EXPECT_STREQ(g_text, "C");
        EXPECT_EQ(g_text_x, 100 + letter_at[k].x);
        EXPECT_EQ(g_text_y, 200 + letter_at[k].y);
        EXPECT_EQ(g_text_fg.r, 0);
        EXPECT_EQ(g_text_fg.g, 0);
        EXPECT_EQ(g_text_fg.b, 0);

        host.reset();
        icons_draw_drive(&g, (drive_kind)k, "C:", 100, 200, true);
        want = test_resource_data(SAP_RESTYPE_DATA, drives[k].first + 1, &size);
        EXPECT_EQ(g_svg_data, (const char *)want) << "drive " << k << " selected";
        EXPECT_EQ(g_text_fg.r, 255);
        EXPECT_EQ(g_text_fg.g, 255);
        EXPECT_EQ(g_text_fg.b, 255);
    }
}

TEST(MaxviewIcons, SelectedIsTheNormalInverted)
{
    FakeHost host;
    (void)host;

    std::map<int, DataRes> data = script_data();

    /* Every normal icon's selected variant is the same SVG with each of its colours inverted. */
    for(auto &kv : data)
    {
        if(kv.second.comment.find("(selected)") != std::string::npos) continue;

        size_t      nsize = 0, ssize = 0;
        const char *normal   = (const char *)test_resource_data(SAP_RESTYPE_DATA, kv.first, &nsize);
        const char *selected = (const char *)test_resource_data(SAP_RESTYPE_DATA, kv.first + 1, &ssize);

        ASSERT_NE(normal, nullptr) << "DATA " << kv.first;
        ASSERT_NE(selected, nullptr) << "DATA " << kv.first + 1;

        /* The drawings start at their <svg> element: what comes before is the files' header. */
        std::string inverted(normal, nsize), want(selected, ssize);
        ASSERT_NE(inverted.find("<svg"), std::string::npos) << "DATA " << kv.first;
        ASSERT_NE(want.find("<svg"), std::string::npos) << "DATA " << kv.first + 1;
        inverted.erase(0, inverted.find("<svg"));
        want.erase(0, want.find("<svg"));

        int colours = 0;

        for(size_t at = 0; (at = inverted.find('#', at)) != std::string::npos; at++)
        {
            if(at + 7 > inverted.size()) break;

            bool hex = true;
            for(int i = 1; i <= 6; i++) hex = hex && isxdigit((unsigned char)inverted[at + i]);
            if(!hex) continue;

            unsigned long colour = strtoul(inverted.substr(at + 1, 6).c_str(), nullptr, 16) ^ 0xFFFFFFul;
            char          text[8];
            snprintf(text, sizeof text, "#%06lx", colour);
            inverted.replace(at, 7, text);
            colours++;
        }

        EXPECT_GT(colours, 0) << "DATA " << kv.first;
        EXPECT_EQ(inverted, want) << "DATA " << kv.first << " selected variant drift";
    }
}

TEST(MaxviewIcons, EachSetHasItsOwnArt)
{
    FakeHost host;
    (void)host;

    std::string src = read_file("icons.c");

    std::vector<std::pair<int, std::string>> apps = table_entries(src, "app_res[ICONS_SETS]");
    std::vector<std::pair<int, std::string>> docs = table_entries(src, "doc_res[ICONS_SETS]");

    std::set<std::string> app_art, doc_art;

    for(size_t i = 0; i < apps.size(); i++)
    {
        size_t      size = 0;
        const char *a = (const char *)test_resource_data(SAP_RESTYPE_DATA, apps[i].first, &size);
        const char *d = (const char *)test_resource_data(SAP_RESTYPE_DATA, docs[i].first, &size);

        ASSERT_NE(a, nullptr);
        ASSERT_NE(d, nullptr);

        app_art.insert(std::string(a));
        doc_art.insert(std::string(d));

        /* An application's icon and its documents' differ. */
        size_t asize = 0, dsize = 0;
        const char *aa = (const char *)test_resource_data(SAP_RESTYPE_DATA, apps[i].first, &asize);
        const char *dd = (const char *)test_resource_data(SAP_RESTYPE_DATA, docs[i].first, &dsize);
        EXPECT_NE(std::string(aa, asize), std::string(dd, dsize)) << "set " << i;
    }

    EXPECT_EQ(app_art.size(), (size_t)ICONS_SETS) << "two sets share their application icon";
    EXPECT_EQ(doc_art.size(), (size_t)ICONS_SETS) << "two sets share their document icon";
}
