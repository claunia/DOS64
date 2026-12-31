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
 * @file resource_tests.cpp
 * @brief Unit tests for Sapphire's resources (D344): the .rsrc tree walk, the SRES data header validation, the
 * string table reader, the .icon section lookup, and the .icon entry reader.
 */

#include <cstring>
#include <cstdint>
#include <initializer_list>
#include <vector>

#include <gtest/gtest.h>

#include "sap_resource.h"

namespace
{

/* ----- Little-endian writers for building test images. */

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void put64(uint8_t *p, uint64_t v)
{
    for(int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (i * 8));
}

/* ----- A minimal PE32+ image builder for tests. */

/**
 * Builds a minimal PE32+ image in memory with:
 *  - A .rsrc section containing a resource directory tree with one type ("SAPPSTR"), one resource number (1),
 *    and two languages (0x0409 US English, 0x0000 neutral), each pointing to an SRES string table.
 *  - A .icon section with one PNG icon entry.
 *
 * The image is laid out as it would be after pe_load(): headers at offset 0, sections at their RVAs.
 */
class TestPeImage
{
public:
    static constexpr uint32_t IMAGE_SIZE = 0x2000;
    static constexpr uint32_t RSRC_RVA   = 0x1000;
    static constexpr uint32_t ICON_RVA   = 0x1800;

    std::vector<uint8_t> data;

    TestPeImage() : data(IMAGE_SIZE, 0)
    {
        build_dos_header();
        build_pe_header();
        build_section_table();
        build_rsrc_section();
        build_icon_section();
    }

    const void *base() const { return data.data(); }
    uint8_t *mutable_base() { return data.data(); }

private:
    void build_dos_header()
    {
        uint8_t *d = data.data();
        d[0] = 'M'; d[1] = 'Z';
        put32(d + 0x3C, 0x40);  /* e_lfanew: PE header at offset 0x40. */
    }

    void build_pe_header()
    {
        uint8_t *pe = data.data() + 0x40;

        put32(pe, 0x00004550);  /* "PE\0\0" */

        uint8_t *coff = pe + 4;
        put16(coff + 0, 0x8664);   /* Machine: AMD64. */
        put16(coff + 2, 2);        /* NumberOfSections: .rsrc and .icon. */
        put16(coff + 16, 0xF0);    /* SizeOfOptionalHeader: 240 bytes. */
        put16(coff + 18, 0x0022);  /* Characteristics. */

        uint8_t *opt = coff + 20;
        put16(opt + 0, 0x20B);          /* Magic: PE32+. */
        put32(opt + 16, 0x1000);        /* AddressOfEntryPoint. */
        put64(opt + 24, 0x140000000);   /* ImageBase. */
        put32(opt + 56, IMAGE_SIZE);    /* SizeOfImage. */
        put32(opt + 60, 0x200);         /* SizeOfHeaders. */
        put16(opt + 68, 0x5341);        /* Subsystem: Sapphire. */
        put32(opt + 108, 16);           /* NumberOfRvaAndSizes. */

        put32(opt + 112 + 2 * 8, RSRC_RVA);       /* Data directory[2]: resource RVA. */
        put32(opt + 112 + 2 * 8 + 4, 0x800);      /* Resource size. */
    }

    void build_section_table()
    {
        uint8_t *st = data.data() + 0x40 + 4 + 20 + 0xF0;

        /* Section 0: .rsrc */
        uint8_t *s0 = st;
        memcpy(s0, ".rsrc", 6);
        put32(s0 + 8, 0x800);       /* VirtualSize. */
        put32(s0 + 12, RSRC_RVA);   /* VirtualAddress. */
        put32(s0 + 16, 0x800);      /* SizeOfRawData. */
        put32(s0 + 20, RSRC_RVA);   /* PointerToRawData. */
        put32(s0 + 36, 0x40000040); /* Characteristics. */

        /* Section 1: .icon */
        uint8_t *s1 = st + 40;
        memcpy(s1, ".icon", 6);
        put32(s1 + 8, 0x100);       /* VirtualSize. */
        put32(s1 + 12, ICON_RVA);   /* VirtualAddress. */
        put32(s1 + 16, 0x100);      /* SizeOfRawData. */
        put32(s1 + 20, ICON_RVA);   /* PointerToRawData. */
        put32(s1 + 36, 0x40000040); /* Characteristics. */
    }

    void write_res_dir(uint32_t rsrc_off, uint16_t named, uint16_t ids)
    {
        uint8_t *d = data.data() + RSRC_RVA + rsrc_off;
        put16(d + 12, named);
        put16(d + 14, ids);
    }

    void write_res_entry(uint32_t rsrc_off, uint32_t name_or_id, uint32_t offset)
    {
        uint8_t *e = data.data() + RSRC_RVA + rsrc_off;
        put32(e, name_or_id);
        put32(e + 4, offset);
    }

    void write_unicode_string(uint32_t rsrc_off, const char *str)
    {
        uint8_t *p = data.data() + RSRC_RVA + rsrc_off;
        size_t   len = strlen(str);
        put16(p, (uint16_t)len);
        for(size_t i = 0; i < len; i++)
            put16(p + 2 + i * 2, (uint8_t)str[i]);
    }

    /* Writes an SRES header + string table data at the given offset within .rsrc. */
    void write_sres_string_table(uint32_t rsrc_off, uint16_t type, const char *str1, const char *str2)
    {
        uint8_t *p = data.data() + RSRC_RVA + rsrc_off;

        /* SRES header (16 bytes). */
        put32(p + 0, 0x53455253);  /* "SRES" */
        put16(p + 4, 1);           /* Version. */
        put16(p + 6, type);        /* Type. */
        put32(p + 12, 0);          /* Reserved. */

        /* String table data (after SRES header). */
        uint8_t *st = p + 16;
        put32(st + 0, 2);          /* Count: 2 strings. */

        put32(st + 4, 1);          /* Entry 0: string ID 1. */
        uint32_t str1_off = 4 + 2 * 8;
        put32(st + 8, str1_off);

        put32(st + 12, 2);         /* Entry 1: string ID 2. */
        uint32_t str2_off = str1_off + strlen(str1) + 1;
        put32(st + 16, str2_off);

        uint8_t *pool = st + 4 + 2 * 8;
        memcpy(pool, str1, strlen(str1) + 1);
        memcpy(pool + strlen(str1) + 1, str2, strlen(str2) + 1);

        uint32_t data_size = 4 + 2 * 8 + strlen(str1) + 1 + strlen(str2) + 1;
        put32(p + 8, data_size);
    }

    void build_rsrc_section()
    {
        /* Layout within .rsrc (RVA 0x1000):
         *   0x000: Root directory (1 named entry: "SAPPSTR")
         *   0x010: Root entry 0 (name -> 0x100, dir -> 0x020)
         *   0x020: Type directory (1 ID entry: resource 1)
         *   0x030: Type entry 0 (ID 1, dir -> 0x040)
         *   0x040: Name directory (2 ID entries: lang 0x0409, lang 0x0000)
         *   0x050: Name entry 0 (ID 0x0409, data -> 0x070)
         *   0x058: Name entry 1 (ID 0x0000, data -> 0x080)
         *   0x070: Data entry for lang 0x0409 (section offset -> 0x120)
         *   0x080: Data entry for lang 0x0000 (section offset -> 0x1A0)
         *   0x100: Unicode string "SAPPSTR"
         *   0x120: SRES data for lang 0x0409
         *   0x1A0: SRES data for lang 0x0000
         */

        write_res_dir(0x000, 1, 0);
        write_res_entry(0x010, 0x80000000u | 0x100, 0x80000000u | 0x020);

        write_res_dir(0x020, 0, 1);
        write_res_entry(0x030, 1, 0x80000000u | 0x040);

        write_res_dir(0x040, 0, 2);
        write_res_entry(0x050, 0x0409, 0x070);
        write_res_entry(0x058, 0x0000, 0x080);

        /* Data entry for lang 0x0409: data at section offset 0x120 (SRSC format, D344).
         * The resource reader adds the .rsrc section RVA to this offset. */
        uint8_t *de0 = data.data() + RSRC_RVA + 0x070;
        put32(de0 + 0, 0x120);
        put32(de0 + 4, 0x60);
        put32(de0 + 8, 0);
        put32(de0 + 12, 0);

        /* Data entry for lang 0x0000: data at section offset 0x1A0. */
        uint8_t *de1 = data.data() + RSRC_RVA + 0x080;
        put32(de1 + 0, 0x1A0);
        put32(de1 + 4, 0x60);
        put32(de1 + 8, 0);
        put32(de1 + 12, 0);

        write_unicode_string(0x100, "SAPPSTR");

        /* SRES string tables: type must match SAP_RESTYPE_STRING (3). */
        write_sres_string_table(0x120, SAP_RESTYPE_STRING, "Hello", "World");
        write_sres_string_table(0x1A0, SAP_RESTYPE_STRING, "Hola", "Mundo");
    }

    void build_icon_section()
    {
        uint8_t *icon = data.data() + ICON_RVA;

        memcpy(icon, "ICON", 4);
        put16(icon + 4, 1);  /* Version. */
        put16(icon + 6, 1);  /* Count: 1 entry. */

        uint8_t *e = icon + 8;
        put16(e + 0, 1);     /* Number. */
        put16(e + 2, 2);     /* Kind: PNG. */
        put16(e + 4, 32);    /* Width. */
        put16(e + 6, 32);    /* Height. */
        put32(e + 8, 24);    /* Offset from section start. */
        put32(e + 12, 64);   /* Size. */

        memset(icon + 24, 0xAB, 64);
    }
};

/* ----- Tests for sap_resource_find / sap_resource_find_lang. */

TEST(SapphireResourceFind, NullImage)
{
    EXPECT_EQ(sap_resource_find(nullptr, SAP_RESTYPE_STRING, 1), nullptr);
}

TEST(SapphireResourceFind, InvalidType)
{
    TestPeImage img;
    EXPECT_EQ(sap_resource_find(img.base(), (sap_resource_type)0, 1), nullptr);
    EXPECT_EQ(sap_resource_find(img.base(), (sap_resource_type)99, 1), nullptr);
}

TEST(SapphireResourceFind, InvalidNumber)
{
    TestPeImage img;
    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 0), nullptr);
    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, -1), nullptr);
    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 65536), nullptr);
}

TEST(SapphireResourceFind, FindsStringTable)
{
    TestPeImage img;

    sap_resource *r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(r, nullptr);

    size_t size = 0;
    const void *data = sap_resource_data(r, &size);
    ASSERT_NE(data, nullptr);
    EXPECT_GT(size, 0u);
}

TEST(SapphireResourceFind, NotFoundWrongNumber)
{
    TestPeImage img;
    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 99), nullptr);
}

TEST(SapphireResourceFind, PoolGrowsPastSixtyFour)
{
    /* The old fixed pool of 64 let every find after the 64th fail; the pool now grows in chunks that
     * never move, so a pointer held from an early find stays valid however many finds follow. */
    TestPeImage img;

    sap_resource *first = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(first, nullptr);

    for(int i = 0; i < 200; i++)
    {
        sap_resource *r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
        ASSERT_NE(r, nullptr) << "find " << i;
        EXPECT_STREQ(sap_resource_string(r, 1), "Hello") << "find " << i;
    }

    EXPECT_STREQ(sap_resource_string(first, 1), "Hello");
    EXPECT_STREQ(sap_resource_string(first, 2), "World");
}

TEST(SapphireResourceFind, NotFoundWrongType)
{
    TestPeImage img;
    /* The image only has SAPPSTR; looking for SAPPMENU should fail. */
    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_MENU, 1), nullptr);
}

TEST(SapphireResourceFindLang, ExplicitLanguage)
{
    TestPeImage img;

    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    const char *s = sap_resource_string(r, 1);
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s, "Hello");
}

TEST(SapphireResourceFindLang, NeutralLanguage)
{
    TestPeImage img;

    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0000);
    ASSERT_NE(r, nullptr);

    const char *s = sap_resource_string(r, 1);
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s, "Hola");
}

TEST(SapphireResourceFindLang, FallbackToAvailable)
{
    TestPeImage img;

    /* Request a language that does not exist (0x0407 German); should fall back. */
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0407);
    ASSERT_NE(r, nullptr);
}

/* ----- Tests for the preferred language (sap_resource_set_language / sap_resource_language). */

TEST(SapphireResourceLanguage, DefaultIsUsEnglish)
{
    EXPECT_EQ(sap_resource_language(), 0x0409);
}

TEST(SapphireResourceLanguage, SetAndGetRoundTrip)
{
    sap_resource_set_language(0x040C);
    EXPECT_EQ(sap_resource_language(), 0x040C);

    /* Restore the default: the preferred language is global state. */
    sap_resource_set_language(0x0409);
    EXPECT_EQ(sap_resource_language(), 0x0409);
}

TEST(SapphireResourceLanguage, CountryLangidMapsCountries)
{
    EXPECT_EQ(sap_resource_country_langid(1), 0x0409);   /* United States. */
    EXPECT_EQ(sap_resource_country_langid(31), 0x0413);  /* Netherlands. */
    EXPECT_EQ(sap_resource_country_langid(33), 0x040C);  /* France. */
    EXPECT_EQ(sap_resource_country_langid(34), 0x040A);  /* Spain. */
    EXPECT_EQ(sap_resource_country_langid(39), 0x0410);  /* Italy. */
    EXPECT_EQ(sap_resource_country_langid(49), 0x0407);  /* Germany. */
    EXPECT_EQ(sap_resource_country_langid(81), 0x0411);  /* Japan. */
    EXPECT_EQ(sap_resource_country_langid(30), 0x0408);  /* Greece. */
    EXPECT_EQ(sap_resource_country_langid(86), 0x0804);  /* China. */
    EXPECT_EQ(sap_resource_country_langid(351), 0x0816); /* Portugal. */
    EXPECT_EQ(sap_resource_country_langid(358), 0x040B); /* Finland. */
    EXPECT_EQ(sap_resource_country_langid(972), 0x040D); /* Israel. */
}

TEST(SapphireResourceLanguage, CountryLangidDefaultsToUsEnglish)
{
    EXPECT_EQ(sap_resource_country_langid(0), 0x0409);
    EXPECT_EQ(sap_resource_country_langid(999), 0x0409);
}

TEST(SapphireResourceLanguage, FindUsesPreferredLanguage)
{
    TestPeImage img;

    /* Default US English: exact 0x0409 variant. */
    sap_resource *r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(sap_resource_string(r, 1), "Hello");

    /* UK English (0x0809): no exact variant, same primary language as 0x0409. */
    sap_resource_set_language(0x0809);
    r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(sap_resource_string(r, 1), "Hello");

    /* French (0x040C): absent, no relative; falls back to the neutral variant. */
    sap_resource_set_language(0x040C);
    r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(sap_resource_string(r, 1), "Hola");

    /* Restore the default: the preferred language is global state. */
    sap_resource_set_language(0x0409);
    r = sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1);
    ASSERT_NE(r, nullptr);
    EXPECT_STREQ(sap_resource_string(r, 1), "Hello");
}

/* ----- Tests for sap_resource_string. */

TEST(SapphireResourceString, NullTable)
{
    EXPECT_EQ(sap_resource_string(nullptr, 1), nullptr);
}

TEST(SapphireResourceString, FindsFirstString)
{
    TestPeImage img;
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    const char *s = sap_resource_string(r, 1);
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s, "Hello");
}

TEST(SapphireResourceString, FindsSecondString)
{
    TestPeImage img;
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    const char *s = sap_resource_string(r, 2);
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s, "World");
}

TEST(SapphireResourceString, NotFoundWrongId)
{
    TestPeImage img;
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    EXPECT_EQ(sap_resource_string(r, 99), nullptr);
}

TEST(SapphireResourceString, NegativeId)
{
    TestPeImage img;
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    EXPECT_EQ(sap_resource_string(r, -1), nullptr);
}

/* ----- Tests for sap_resource_data. */

TEST(SapphireResourceData, NullResource)
{
    size_t size = 99;
    EXPECT_EQ(sap_resource_data(nullptr, &size), nullptr);
}

TEST(SapphireResourceData, ReturnsDataPastHeader)
{
    TestPeImage img;
    sap_resource *r = sap_resource_find_lang(img.base(), SAP_RESTYPE_STRING, 1, 0x0409);
    ASSERT_NE(r, nullptr);

    size_t size = 0;
    const void *data = sap_resource_data(r, &size);
    ASSERT_NE(data, nullptr);
    EXPECT_GT(size, 0u);

    /* The data should start with the string table count (2). */
    const uint8_t *bytes = (const uint8_t *)data;
    EXPECT_EQ(bytes[0], 2);
    EXPECT_EQ(bytes[1], 0);
    EXPECT_EQ(bytes[2], 0);
    EXPECT_EQ(bytes[3], 0);
}

/* ----- Tests for sap_icon_section. */

TEST(SapphireIconSection, NullImage)
{
    size_t size = 99;
    EXPECT_EQ(sap_icon_section(nullptr, &size), nullptr);
    EXPECT_EQ(size, 0u);
}

TEST(SapphireIconSection, FindsIconSection)
{
    TestPeImage img;

    size_t size = 0;
    const void *section = sap_icon_section(img.base(), &size);
    ASSERT_NE(section, nullptr);
    EXPECT_GT(size, 0u);

    const uint8_t *bytes = (const uint8_t *)section;
    EXPECT_EQ(bytes[0], 'I');
    EXPECT_EQ(bytes[1], 'C');
    EXPECT_EQ(bytes[2], 'O');
    EXPECT_EQ(bytes[3], 'N');
}

TEST(SapphireIconSection, FindsIconEntryThroughSection)
{
    TestPeImage img;

    size_t size = 0;
    const void *section = sap_icon_section(img.base(), &size);
    ASSERT_NE(section, nullptr);

    const sap_icon_entry *e = sap_icon_find(section, size, 1, 2);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->number, 1);
    EXPECT_EQ(e->kind, 2);
    EXPECT_EQ(e->width, 32);
    EXPECT_EQ(e->height, 32);
}

/* ----- Tests for the .icon entry reader ( sap_icon_find ). */

TEST(SapphireIconFind, FindsByNumberAndKind)
{
    TestPeImage img;
    size_t size = 0;
    const void *section = sap_icon_section(img.base(), &size);
    ASSERT_NE(section, nullptr);

    const sap_icon_entry *e = sap_icon_find(section, size, 1, 2);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->number, 1);
    EXPECT_EQ(e->kind, 2);
}

TEST(SapphireIconFind, NotFoundWrongNumber)
{
    TestPeImage img;
    size_t size = 0;
    const void *section = sap_icon_section(img.base(), &size);
    ASSERT_NE(section, nullptr);

    EXPECT_EQ(sap_icon_find(section, size, 99, 0), nullptr);
}

TEST(SapphireIconFind, NullSection)
{
    EXPECT_EQ(sap_icon_find(nullptr, 100, 1, 0), nullptr);
}

/* ----- Tests for corrupt/invalid images. */

TEST(SapphireResourceFind, BadDosSignature)
{
    TestPeImage img;
    img.mutable_base()[0] = 'X';

    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1), nullptr);
}

TEST(SapphireResourceFind, BadPeSignature)
{
    TestPeImage img;
    put32(img.mutable_base() + 0x40, 0x12345678);

    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1), nullptr);
}

TEST(SapphireResourceFind, BadMachine)
{
    TestPeImage img;
    put16(img.mutable_base() + 0x40 + 4, 0x014C);  /* i386 instead of AMD64. */

    EXPECT_EQ(sap_resource_find(img.base(), SAP_RESTYPE_STRING, 1), nullptr);
}

TEST(SapphireIconSection, BadDosSignature)
{
    TestPeImage img;
    img.mutable_base()[0] = 'X';

    size_t size = 99;
    EXPECT_EQ(sap_icon_section(img.base(), &size), nullptr);
}

/* ----- Tests for sap_icon_choose, the icon choice at a requested size (D344). */

/** An .icon entry to build a test section with: number, kind (1 SVG, 2 PNG), width, height. */
struct IconSpec
{
    int number, kind, width, height;
};

/** Builds an .icon section with the given entries. */
static std::vector<uint8_t> make_icon_section(std::initializer_list<IconSpec> entries)
{
    std::vector<uint8_t> s(8 + entries.size() * 16, 0);

    memcpy(s.data(), "ICON", 4);
    put16(s.data() + 4, 1);  /* Version. */
    put16(s.data() + 6, (uint16_t)entries.size());

    size_t i = 0;
    for(const IconSpec &spec : entries)
    {
        uint8_t *p = s.data() + 8 + i * 16;
        put16(p + 0, (uint16_t)spec.number);
        put16(p + 2, (uint16_t)spec.kind);
        put16(p + 4, (uint16_t)spec.width);
        put16(p + 6, (uint16_t)spec.height);
        i++;
    }

    return s;
}

#define ICON_SECTION(...) make_icon_section({__VA_ARGS__})

TEST(SapphireIconChoose, NullSection)
{
    const sap_icon_entry *e = (const sap_icon_entry *)0x1;
    EXPECT_EQ(sap_icon_choose(nullptr, 100, 1, 32, 32, &e), SAP_ICON_CHOICE_NONE);
    EXPECT_EQ(e, nullptr);
}

TEST(SapphireIconChoose, BadSignature)
{
    auto s = ICON_SECTION({1, 2, 32, 32});
    s[0] = 'X';

    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, nullptr), SAP_ICON_CHOICE_NONE);
}

TEST(SapphireIconChoose, BadVersion)
{
    auto s = ICON_SECTION({1, 2, 32, 32});
    put16(s.data() + 4, 2);

    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, nullptr), SAP_ICON_CHOICE_NONE);
}

TEST(SapphireIconChoose, NoEntryWithTheNumber)
{
    auto s = ICON_SECTION({1, 2, 32, 32});

    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 99, 32, 32, nullptr), SAP_ICON_CHOICE_NONE);
}

TEST(SapphireIconChoose, BadRequestedSize)
{
    auto s = ICON_SECTION({1, 2, 32, 32});

    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 0, 32, nullptr), SAP_ICON_CHOICE_NONE);
    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 0, nullptr), SAP_ICON_CHOICE_NONE);
}

TEST(SapphireIconChoose, ExactPngWins)
{
    auto s = ICON_SECTION({1, 1, 0, 0}, {1, 2, 32, 32}, {1, 2, 16, 16});

    const sap_icon_entry *e = nullptr;
    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, &e), SAP_ICON_CHOICE_PNG_EXACT);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->kind, 2);
    EXPECT_EQ(e->width, 32);
    EXPECT_EQ(e->height, 32);
}

TEST(SapphireIconChoose, SvgBeatsScaledPng)
{
    auto s = ICON_SECTION({1, 2, 16, 16}, {1, 1, 0, 0});

    const sap_icon_entry *e = nullptr;
    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, &e), SAP_ICON_CHOICE_SVG);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->kind, 1);
}

TEST(SapphireIconChoose, NearestPngScaled)
{
    auto s = ICON_SECTION({1, 2, 16, 16}, {1, 2, 64, 64}, {1, 2, 24, 24});

    const sap_icon_entry *e = nullptr;
    /* 24x24 is nearer to 32x32 (8+8) than 16x16 (16+16) or 64x64 (32+32). */
    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, &e), SAP_ICON_CHOICE_PNG_SCALED);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->width, 24);
    EXPECT_EQ(e->height, 24);
}

TEST(SapphireIconChoose, TruncatedEntryTable)
{
    auto s = ICON_SECTION({1, 2, 32, 32});
    s.resize(8 + 8);  /* Half an entry: the count is clamped to what is there. */

    EXPECT_EQ(sap_icon_choose(s.data(), s.size(), 1, 32, 32, nullptr), SAP_ICON_CHOICE_NONE);
}

} // namespace
