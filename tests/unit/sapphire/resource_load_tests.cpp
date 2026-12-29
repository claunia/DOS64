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
 * @file resource_load_tests.cpp
 * @brief Unit tests for the SDK's resource loaders (D344, D403): sap_resource_menu_parse and
 * sap_resource_dialog_parse against hand-built payloads, corrupt data refused, and the wrappers against a
 * recording sap_resource_data stub.
 */

#include <cstring>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/resource.h>

namespace
{

/* ----- Little-endian writers for building test payloads, as SRSC writes them (D344). */

static void put16(std::vector<uint8_t> &b, uint16_t v)
{
    b.push_back((uint8_t)v);
    b.push_back((uint8_t)(v >> 8));
}

static void put32(std::vector<uint8_t> &b, uint32_t v)
{
    for(int i = 0; i < 4; i++) b.push_back((uint8_t)(v >> (i * 8)));
}

static void patch16(std::vector<uint8_t> &b, size_t at, uint16_t v)
{
    b[at] = (uint8_t)v;
    b[at + 1] = (uint8_t)(v >> 8);
}

static void patch32(std::vector<uint8_t> &b, size_t at, uint32_t v)
{
    for(int i = 0; i < 4; i++) b[at + i] = (uint8_t)(v >> (i * 8));
}

/* ----- A MENU payload builder: count, then 12-byte entries, then the texts. */

struct MenuEntry
{
    uint16_t    depth;
    uint16_t    flags;
    uint32_t    command;
    const char *text; /* NULL for none */
};

static std::vector<uint8_t> menu_payload(const std::vector<MenuEntry> &entries)
{
    std::vector<uint8_t> b;

    put32(b, (uint32_t)entries.size());

    size_t entries_off = b.size();
    for(size_t i = 0; i < entries.size(); i++)
    {
        put16(b, entries[i].depth);
        put16(b, entries[i].flags);
        put32(b, entries[i].command);
        put32(b, 0); /* text offset, patched below */
    }

    for(size_t i = 0; i < entries.size(); i++)
    {
        if(entries[i].text)
        {
            patch32(b, entries_off + i * 12 + 8, (uint32_t)b.size());
            b.insert(b.end(), entries[i].text, entries[i].text + strlen(entries[i].text) + 1);
        }
        else
            patch32(b, entries_off + i * 12 + 8, 0xFFFFFFFFu);
    }

    return b;
}

/* ----- A DIALOG payload builder: count, then 40-byte objects, then the texts. */

struct DlgObject
{
    uint16_t    next, child, last; /* object indices, 0xFFFF for none */
    uint16_t    kind, flags, state;
    uint16_t    x, y, w, h;
    const char *text; /* NULL for none */
    uint32_t    value;
};

static std::vector<uint8_t> dialog_payload(const std::vector<DlgObject> &objects)
{
    std::vector<uint8_t> b;

    put32(b, (uint32_t)objects.size());

    size_t objects_off = b.size();
    for(size_t i = 0; i < objects.size(); i++)
    {
        put16(b, objects[i].next);
        put16(b, objects[i].child);
        put16(b, objects[i].last);
        put16(b, objects[i].kind);
        put16(b, objects[i].flags);
        put16(b, objects[i].state);
        put16(b, objects[i].x);
        put16(b, objects[i].y);
        put16(b, objects[i].w);
        put16(b, objects[i].h);
        put32(b, 0); /* text offset, patched below */
        put32(b, objects[i].value);
        put16(b, 0);     /* key */
        b.push_back(0);  /* modifiers */
        b.push_back(0);  /* reserved */
        for(int p = 0; p < 8; p++) b.push_back(0);
    }

    for(size_t i = 0; i < objects.size(); i++)
    {
        if(objects[i].text)
        {
            patch32(b, objects_off + i * 40 + 20, (uint32_t)b.size());
            b.insert(b.end(), objects[i].text, objects[i].text + strlen(objects[i].text) + 1);
        }
        else
            patch32(b, objects_off + i * 40 + 20, 0xFFFFFFFFu);
    }

    return b;
}

/* ----- The recording sap_resource_data stub for the wrappers. resource.c is compiled without sapphire.c,
 * so this is the only definition. */

const void *g_blob = nullptr;
size_t      g_blob_size = 0;
int         g_last_type = 0;
int         g_last_number = 0;

} // namespace

extern "C" const void *sap_resource_data(sap_handle *h, sap_resource_type type, int number, size_t *size)
{
    (void)h;
    g_last_type   = (int)type;
    g_last_number = number;

    if(size) *size = g_blob ? g_blob_size : 0;

    return g_blob;
}

namespace
{

constexpr uint16_t NONE = 0xFFFFu;

/* ----- MENUS. */

TEST(ResourceLoadMenu, BuildsTheTree)
{
    std::vector<MenuEntry> entries = {
        {0, 0, 0, "&File"},
        {1, 0, 100, "&Open"},
        {1, SAP_OBJ_FLAG_SEPARATOR, 0, nullptr},
        {1, 0, 101, "E&xit"},
        {0, 0, 0, "&Help"},
        {1, 0, 200, "&About"},
    };
    std::vector<uint8_t> payload = menu_payload(entries);

    sap_object objects[16];
    sap_object *bar = sap_resource_menu_parse(payload.data(), payload.size(), objects, 16);

    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar, &objects[0]);
    EXPECT_EQ(bar->kind, SAP_OBJ_BOX);

    /* The bar holds the two titles, selectable boxes with their text, as hand-built titles are. */
    sap_object *file = bar->child;
    ASSERT_NE(file, nullptr);
    EXPECT_EQ(file->kind, SAP_OBJ_BOX);
    EXPECT_EQ(file->flags, SAP_OBJ_FLAG_SELECTABLE);
    ASSERT_NE(file->text, nullptr);
    EXPECT_STREQ(file->text, "&File");

    sap_object *help = file->next;
    ASSERT_NE(help, nullptr);
    EXPECT_STREQ(help->text, "&Help");
    EXPECT_EQ(help->next, nullptr);
    EXPECT_EQ(bar->last, help);

    /* Each title's child is its pull-down box. */
    sap_object *file_box = file->child;
    ASSERT_NE(file_box, nullptr);
    EXPECT_EQ(file_box->kind, SAP_OBJ_BOX);
    EXPECT_EQ(file->last, file_box);

    /* The pull-down holds the items, the separator between them. */
    sap_object *open = file_box->child;
    ASSERT_NE(open, nullptr);
    EXPECT_EQ(open->kind, SAP_OBJ_TEXT);
    EXPECT_EQ(open->flags, SAP_OBJ_FLAG_SELECTABLE);
    EXPECT_STREQ(open->text, "&Open");
    EXPECT_EQ(open->value, (uintptr_t)100);

    sap_object *sep = open->next;
    ASSERT_NE(sep, nullptr);
    EXPECT_EQ(sep->kind, SAP_OBJ_BOX);
    EXPECT_EQ(sep->flags, SAP_OBJ_FLAG_SEPARATOR);
    EXPECT_EQ(sep->text, nullptr);

    sap_object *exit = sep->next;
    ASSERT_NE(exit, nullptr);
    EXPECT_STREQ(exit->text, "E&xit");
    EXPECT_EQ(exit->value, (uintptr_t)101);
    EXPECT_EQ(exit->next, nullptr);
    EXPECT_EQ(file_box->last, exit);

    sap_object *help_box = help->child;
    ASSERT_NE(help_box, nullptr);
    ASSERT_NE(help_box->child, nullptr);
    EXPECT_STREQ(help_box->child->text, "&About");
    EXPECT_EQ(help_box->child->value, (uintptr_t)200);
    EXPECT_EQ(help_box->last, help_box->child);
}

TEST(ResourceLoadMenu, TextsPointIntoThePayload)
{
    std::vector<MenuEntry> entries = {{0, 0, 0, "&File"}, {1, 0, 1, "&Open"}};
    std::vector<uint8_t>   payload = menu_payload(entries);

    sap_object  objects[8];
    sap_object *bar = sap_resource_menu_parse(payload.data(), payload.size(), objects, 8);

    ASSERT_NE(bar, nullptr);
    const uint8_t *begin = payload.data();
    const uint8_t *end   = payload.data() + payload.size();

    EXPECT_GE((const uint8_t *)bar->child->text, begin);
    EXPECT_LT((const uint8_t *)bar->child->text, end);
    EXPECT_GE((const uint8_t *)bar->child->child->child->text, begin);
    EXPECT_LT((const uint8_t *)bar->child->child->child->text, end);
}

TEST(ResourceLoadMenu, EmptyMenuGivesAnEmptyBar)
{
    std::vector<uint8_t> payload = menu_payload({});

    sap_object  objects[4];
    sap_object *bar = sap_resource_menu_parse(payload.data(), payload.size(), objects, 4);

    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(bar->child, nullptr);
    EXPECT_EQ(bar->last, nullptr);
}

TEST(ResourceLoadMenu, RefusesCorruptData)
{
    sap_object objects[16];

    /* NULL data. */
    EXPECT_EQ(sap_resource_menu_parse(nullptr, 0, objects, 16), nullptr);

    /* Too small for the count. */
    std::vector<uint8_t> tiny = {1, 0, 0};
    EXPECT_EQ(sap_resource_menu_parse(tiny.data(), tiny.size(), objects, 16), nullptr);

    /* The count does not fit the payload. */
    std::vector<uint8_t> bad_count;
    put32(bad_count, 100);
    EXPECT_EQ(sap_resource_menu_parse(bad_count.data(), bad_count.size(), objects, 16), nullptr);

    /* A depth other than 0 or 1. */
    std::vector<uint8_t> bad_depth = menu_payload({{2, 0, 0, "&File"}});
    EXPECT_EQ(sap_resource_menu_parse(bad_depth.data(), bad_depth.size(), objects, 16), nullptr);

    /* An item before any title. */
    std::vector<uint8_t> no_title = menu_payload({{1, 0, 100, "&Open"}});
    EXPECT_EQ(sap_resource_menu_parse(no_title.data(), no_title.size(), objects, 16), nullptr);

    /* A separator as a title. */
    std::vector<uint8_t> sep_title = menu_payload({{0, SAP_OBJ_FLAG_SEPARATOR, 0, nullptr}});
    EXPECT_EQ(sap_resource_menu_parse(sep_title.data(), sep_title.size(), objects, 16), nullptr);

    /* A text offset outside the payload. */
    std::vector<uint8_t> bad_text = menu_payload({{0, 0, 0, "&File"}});
    patch32(bad_text, 4 + 8, (uint32_t)bad_text.size() + 8);
    EXPECT_EQ(sap_resource_menu_parse(bad_text.data(), bad_text.size(), objects, 16), nullptr);

    /* An unterminated text. */
    std::vector<uint8_t> unterminated = menu_payload({{0, 0, 0, "&File"}});
    unterminated.back() = 'X';
    EXPECT_EQ(sap_resource_menu_parse(unterminated.data(), unterminated.size(), objects, 16), nullptr);

    /* Too little capacity. */
    std::vector<uint8_t> payload = menu_payload({{0, 0, 0, "&File"}, {1, 0, 100, "&Open"}});
    EXPECT_EQ(sap_resource_menu_parse(payload.data(), payload.size(), objects, 2), nullptr);
}

TEST(ResourceLoadMenu, WrapperFetchesThroughTheHost)
{
    std::vector<MenuEntry> entries = {{0, 0, 0, "&File"}, {1, 0, 100, "&Open"}};
    std::vector<uint8_t>   payload = menu_payload(entries);

    g_blob      = payload.data();
    g_blob_size = payload.size();

    sap_object  objects[8];
    sap_object *bar = sap_resource_menu(nullptr, 7, objects, 8);

    ASSERT_NE(bar, nullptr);
    EXPECT_EQ(g_last_type, (int)SAP_RESTYPE_MENU);
    EXPECT_EQ(g_last_number, 7);
    EXPECT_STREQ(bar->child->text, "&File");

    /* When the host has no such resource, the wrapper returns NULL. */
    g_blob = nullptr;
    EXPECT_EQ(sap_resource_menu(nullptr, 7, objects, 8), nullptr);
}

/* ----- DIALOGS. */

TEST(ResourceLoadDialog, FlatTreeFromSrscLinks)
{
    /* As SRSC writes them: every link 0xFFFF, so the objects form a flat tree, the first the root. */
    std::vector<DlgObject> objs = {
        {NONE, NONE, NONE, SAP_OBJ_BOX, 0, 0, 0, 0, 220, 120, nullptr, 0},
        {NONE, NONE, NONE, SAP_OBJ_TEXT, 0, 0, 10, 10, 200, 16, "Hello", 0},
        {NONE, NONE, NONE, SAP_OBJ_FIELD, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE, 0, 10, 50, 200, 20, nullptr, 80},
        {NONE, NONE, NONE, SAP_OBJ_BUTTON, SAP_OBJ_FLAG_SELECTABLE, 0, 30, 80, 70, 24, "&OK", 1},
        {NONE, NONE, NONE, SAP_OBJ_BUTTON, SAP_OBJ_FLAG_SELECTABLE, 0, 120, 80, 70, 24, "&Cancel", 2},
    };
    std::vector<uint8_t> payload = dialog_payload(objs);

    sap_object  objects[8];
    sap_object *root = sap_resource_dialog_parse(payload.data(), payload.size(), objects, 8);

    ASSERT_NE(root, nullptr);
    EXPECT_EQ(root, &objects[0]);
    EXPECT_EQ(root->kind, SAP_OBJ_BOX);
    EXPECT_EQ(root->w, 220);
    EXPECT_EQ(root->h, 120);

    /* The rest are its children, in order. */
    sap_object *text = root->child;
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(text, &objects[1]);
    EXPECT_EQ(text->kind, SAP_OBJ_TEXT);
    EXPECT_STREQ(text->text, "Hello");
    EXPECT_EQ(text->x, 10);
    EXPECT_EQ(text->y, 10);

    sap_object *field = text->next;
    ASSERT_NE(field, nullptr);
    EXPECT_EQ(field->kind, SAP_OBJ_FIELD);
    EXPECT_EQ(field->flags, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    EXPECT_EQ(field->value, (uintptr_t)80); /* the maximum length, until the program points it at its sap_field */

    sap_object *ok = field->next;
    ASSERT_NE(ok, nullptr);
    EXPECT_EQ(ok->kind, SAP_OBJ_BUTTON);
    EXPECT_STREQ(ok->text, "&OK");
    EXPECT_EQ(ok->value, (uintptr_t)1);

    sap_object *cancel = ok->next;
    ASSERT_NE(cancel, nullptr);
    EXPECT_STREQ(cancel->text, "&Cancel");
    EXPECT_EQ(cancel->value, (uintptr_t)2);
    EXPECT_EQ(cancel->next, nullptr);
    EXPECT_EQ(root->last, cancel);
}

TEST(ResourceLoadDialog, TakesEveryKindOfObject)
{
    /* The last kind as much as the first: a combo box, which SRSC writes with COMBO. */
    for(int kind = SAP_OBJ_BOX; kind <= SAP_OBJ_COMBO; kind++)
    {
        std::vector<uint8_t> payload = dialog_payload(
            {{NONE, NONE, NONE, SAP_OBJ_BOX, 0, 0, 0, 0, 100, 100, nullptr, 0},
             {NONE, NONE, NONE, (uint16_t)kind, SAP_OBJ_FLAG_SELECTABLE, 0, 10, 10, 80, 20, "A\nB", 0}});

        sap_object  objects[4];
        sap_object *root = sap_resource_dialog_parse(payload.data(), payload.size(), objects, 4);

        ASSERT_NE(root, nullptr) << "kind " << kind;
        ASSERT_NE(root->child, nullptr);
        EXPECT_EQ(root->child->kind, kind);
        EXPECT_STREQ(root->child->text, "A\nB");
    }
}

TEST(ResourceLoadDialog, HonoursIndexedLinks)
{
    /* A root whose child is object 2, with object 1 and 2 chained as siblings. */
    std::vector<DlgObject> objs = {
        {NONE, 2, 2, SAP_OBJ_BOX, 0, 0, 0, 0, 100, 100, nullptr, 0},
        {2, NONE, NONE, SAP_OBJ_TEXT, 0, 0, 0, 0, 10, 10, "one", 0},
        {NONE, NONE, NONE, SAP_OBJ_TEXT, 0, 0, 0, 20, 10, 10, "two", 0},
    };
    std::vector<uint8_t> payload = dialog_payload(objs);

    sap_object  objects[4];
    sap_object *root = sap_resource_dialog_parse(payload.data(), payload.size(), objects, 4);

    ASSERT_NE(root, nullptr);
    EXPECT_EQ(root->child, &objects[2]);
    EXPECT_EQ(root->last, &objects[2]);
    EXPECT_EQ(objects[1].next, &objects[2]);
    EXPECT_EQ(objects[2].next, nullptr);
    EXPECT_STREQ(objects[2].text, "two");
}

TEST(ResourceLoadDialog, RefusesCorruptData)
{
    sap_object objects[8];

    EXPECT_EQ(sap_resource_dialog_parse(nullptr, 0, objects, 8), nullptr);

    /* No objects. */
    std::vector<uint8_t> empty;
    put32(empty, 0);
    EXPECT_EQ(sap_resource_dialog_parse(empty.data(), empty.size(), objects, 8), nullptr);

    /* The count does not fit the payload. */
    std::vector<uint8_t> bad_count;
    put32(bad_count, 100);
    EXPECT_EQ(sap_resource_dialog_parse(bad_count.data(), bad_count.size(), objects, 8), nullptr);

    /* A kind beyond the last. */
    std::vector<uint8_t> bad_kind = dialog_payload(
        {{NONE, NONE, NONE, SAP_OBJ_COMBO + 1, 0, 0, 0, 0, 10, 10, nullptr, 0}});
    EXPECT_EQ(sap_resource_dialog_parse(bad_kind.data(), bad_kind.size(), objects, 8), nullptr);

    /* A text offset outside the payload. */
    std::vector<uint8_t> bad_text = dialog_payload({{NONE, NONE, NONE, SAP_OBJ_TEXT, 0, 0, 0, 0, 10, 10, "hi", 0}});
    patch32(bad_text, 4 + 20, (uint32_t)bad_text.size() + 4);
    EXPECT_EQ(sap_resource_dialog_parse(bad_text.data(), bad_text.size(), objects, 8), nullptr);

    /* A link index beyond the objects. */
    std::vector<uint8_t> bad_link = dialog_payload({{9, NONE, NONE, SAP_OBJ_BOX, 0, 0, 0, 0, 10, 10, nullptr, 0}});
    EXPECT_EQ(sap_resource_dialog_parse(bad_link.data(), bad_link.size(), objects, 8), nullptr);

    /* Too little capacity. */
    std::vector<uint8_t> payload = dialog_payload(
        {{NONE, NONE, NONE, SAP_OBJ_BOX, 0, 0, 0, 0, 10, 10, nullptr, 0},
         {NONE, NONE, NONE, SAP_OBJ_TEXT, 0, 0, 0, 0, 10, 10, "hi", 0}});
    EXPECT_EQ(sap_resource_dialog_parse(payload.data(), payload.size(), objects, 1), nullptr);
}

TEST(ResourceLoadDialog, WrapperFetchesThroughTheHost)
{
    std::vector<uint8_t> payload = dialog_payload({{NONE, NONE, NONE, SAP_OBJ_BOX, 0, 0, 0, 0, 50, 50, nullptr, 0}});

    g_blob      = payload.data();
    g_blob_size = payload.size();

    sap_object  objects[4];
    sap_object *root = sap_resource_dialog(nullptr, 100, objects, 4);

    ASSERT_NE(root, nullptr);
    EXPECT_EQ(g_last_type, (int)SAP_RESTYPE_TREE);
    EXPECT_EQ(g_last_number, 100);
    EXPECT_EQ(root->kind, SAP_OBJ_BOX);

    g_blob = nullptr;
    EXPECT_EQ(sap_resource_dialog(nullptr, 100, objects, 4), nullptr);
}

} // namespace
