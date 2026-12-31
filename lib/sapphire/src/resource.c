// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file resource.c
 * @brief Sapphire's resources: the .rsrc trees and .icon sections of D344.
 *
 * The host walks the .rsrc tree in place, copying nothing it only reads (D344). The container is PE's own .rsrc
 * section and its three-level directory (type, number, language), used as PE defines it; the data inside each
 * resource is Sapphire's own SRES format. Every offset, count and size read from the image is checked against the
 * image and the resource before it is used, so a corrupt resource is refused, not crashed on. The components live
 * in SAPPHIRE.EXE, the host.
 *
 * PE's resource directory offsets are relative to the start of the .rsrc section, not the image base; the data
 * RVA in a data entry is a proper image RVA. This file adds the section's RVA where PE does.
 */

#include <stdlib.h>
#include <string.h>

#include "sap_resource.h"

/* ----- PE32+ structures, read from the loaded image (D344). */

#define PE_DOS_MAGIC      0x5A4D  /* "MZ" */
#define PE_NT_MAGIC       0x00004550  /* "PE\0\0" */
#define PE_OPT_MAGIC_PE32P 0x20B
#define PE_MACHINE_AMD64  0x8664
#define PE_DIRECTORY_RESOURCE 2
#define PE_SECTION_HEADER_SIZE 40
#define PE_RESOURCE_DIR_SIZE  16
#define PE_RESOURCE_ENTRY_SIZE 8
#define PE_RESOURCE_DATA_SIZE 16

/* Resource directory entry flags. */
#define PE_RES_ENTRY_NAME     0x80000000u  /* Name field is an offset to a Unicode string. */
#define PE_RES_ENTRY_DIR      0x80000000u  /* Offset field is an offset to another directory. */

/* SRES resource data header (D344): 16 bytes at the start of every resource's data. */
#define SRES_SIGNATURE 0x53455253u  /* "SRES" */
#define SRES_VERSION   1
#define SRES_HEADER_SIZE 16
#define SRES_STRING_NONE 0xFFFFFFFFu

/* ----- Little-endian readers; every multi-byte field in PE and SRES is little-endian. */

static uint16_t get16(const void *p)
{
    const uint8_t *b = p;
    return (uint16_t)(b[0] | (b[1] << 8));
}

static uint32_t get32(const void *p)
{
    const uint8_t *b = p;
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

/* ----- The parsed PE header of a loaded image. */

typedef struct
{
    const uint8_t *base;          /* The loaded image base. */
    uint32_t       image_size;     /* Bytes the image takes in memory. */
    uint32_t       section_table;  /* Offset of the section table from the image base. */
    uint16_t       section_count;
    uint32_t       resource_rva;   /* RVA of the .rsrc directory; 0 when there is none. */
    uint32_t       resource_size;
} pe_header;

/** Reads the PE header of a loaded image at @p base. Returns false when the image is not a valid PE32+. */
static bool pe_header_read(pe_header *h, const void *base)
{
    const uint8_t *b = base;

    if(!b) return false;

    if(get16(b) != PE_DOS_MAGIC) return false;

    uint32_t pe_off = get32(b + 0x3C);

    if(pe_off > 0x100000) return false;

    const uint8_t *pe = b + pe_off;

    if(get32(pe) != PE_NT_MAGIC) return false;

    const uint8_t *coff = pe + 4;

    if(get16(coff) != PE_MACHINE_AMD64) return false;

    uint16_t section_count = get16(coff + 2);
    uint16_t optional_size = get16(coff + 16);

    if(optional_size < 112) return false;

    const uint8_t *opt = coff + 20;

    if(get16(opt) != PE_OPT_MAGIC_PE32P) return false;

    h->base          = b;
    h->image_size    = get32(opt + 56);
    h->section_count = section_count;
    h->section_table = (uint32_t)(pe_off + 4 + 20 + optional_size);

    uint32_t dir_count = get32(opt + 108);

    if(dir_count > PE_DIRECTORY_RESOURCE && optional_size >= 112 + (PE_DIRECTORY_RESOURCE + 1) * 8)
    {
        h->resource_rva  = get32(opt + 112 + PE_DIRECTORY_RESOURCE * 8);
        h->resource_size = get32(opt + 112 + PE_DIRECTORY_RESOURCE * 8 + 4);
    }
    else
    {
        h->resource_rva  = 0;
        h->resource_size = 0;
    }

    if(h->section_table > h->image_size) return false;
    if((uint64_t)h->section_table + (uint64_t)section_count * PE_SECTION_HEADER_SIZE > h->image_size) return false;

    return true;
}

/** Finds a section by name in a loaded image. Returns its RVA and size, or false when not found. */
static bool pe_find_section(const pe_header *h, const char *name, uint32_t *rva, uint32_t *size)
{
    for(uint16_t i = 0; i < h->section_count; i++)
    {
        const uint8_t *s = h->base + h->section_table + (uint32_t)i * PE_SECTION_HEADER_SIZE;

        char sec_name[9];
        memcpy(sec_name, s, 8);
        sec_name[8] = 0;

        if(strcmp(sec_name, name) == 0)
        {
            uint32_t virtual_size = get32(s + 8);
            uint32_t raw_size     = get32(s + 16);

            *rva  = get32(s + 12);
            *size = virtual_size ? virtual_size : raw_size;

            if(*rva >= h->image_size) return false;
            if(*size > h->image_size - *rva) *size = h->image_size - *rva;

            return true;
        }
    }

    return false;
}

/* ----- The resource directory walk (D344).
 *
 * All offsets read from directory entries are relative to the start of the .rsrc section. The walk functions take
 * the section's RVA (@p rsrc_rva) and the image base (@p base); a directory at section-offset @p off is at
 * base + rsrc_rva + off. The data RVA in a data entry is a proper image RVA, used as it is. */

/** The named type strings of D344, indexed by sap_resource_type. */
static const char *const resource_type_names[] = {
    NULL,        /* 0: none */
    "SAPPTREE",  /* 1: SAP_RESTYPE_TREE */
    "SAPPMENU",  /* 2: SAP_RESTYPE_MENU */
    "SAPPSTR",   /* 3: SAP_RESTYPE_STRING */
    "SAPPIMG",   /* 4: SAP_RESTYPE_IMAGE */
    NULL,        /* 5: unused */
    "SAPPCURS",  /* 6: SAP_RESTYPE_CURSOR */
    "SAPPFONT",  /* 7: SAP_RESTYPE_FONT */
    "SAPPDATA",  /* 8: SAP_RESTYPE_DATA */
};

/** Reads a Unicode (UTF-16LE) resource type name at section-offset @p name_offset and compares it to @p name. */
static bool resource_type_name_equals(const uint8_t *base, uint32_t rsrc_rva, uint32_t image_size,
                                      uint32_t name_offset, const char *name)
{
    uint64_t absolute = (uint64_t)rsrc_rva + name_offset;

    if(absolute >= image_size) return false;

    const uint8_t *p = base + absolute;
    uint16_t       len = get16(p);

    if(absolute + 2 + (uint64_t)len * 2 > image_size) return false;

    size_t name_len = strlen(name);
    if(len != name_len) return false;

    for(uint16_t i = 0; i < len; i++)
        if(get16(p + 2 + i * 2) != (uint8_t)name[i]) return false;

    return true;
}

/** Finds a directory entry by integer ID in the directory at section-offset @p dir_offset.
 *  Returns the entry's raw offset field (still section-relative), or -1 when not found. */
static int64_t resource_find_by_id(const uint8_t *base, uint32_t rsrc_rva, uint32_t image_size,
                                   uint32_t dir_offset, uint32_t id)
{
    uint64_t absolute = (uint64_t)rsrc_rva + dir_offset;

    if(absolute > image_size || image_size - absolute < PE_RESOURCE_DIR_SIZE) return -1;

    const uint8_t *dir = base + absolute;
    uint16_t       named = get16(dir + 12);
    uint16_t       ids   = get16(dir + 14);
    uint64_t       entries_absolute = absolute + PE_RESOURCE_DIR_SIZE;
    uint32_t       total = (uint32_t)named + ids;

    if(entries_absolute > image_size ||
       entries_absolute + (uint64_t)total * PE_RESOURCE_ENTRY_SIZE > image_size)
        return -1;

    for(uint16_t i = 0; i < ids; i++)
    {
        const uint8_t *e = base + entries_absolute + ((uint32_t)named + i) * PE_RESOURCE_ENTRY_SIZE;
        uint32_t       name_or_id = get32(e);

        if(name_or_id & PE_RES_ENTRY_NAME) continue;
        if((name_or_id & 0xFFFFu) == id) return (int64_t)get32(e + 4);
    }

    return -1;
}

/** Finds a directory entry by type name in the directory at section-offset @p dir_offset.
 *  Returns the entry's raw offset field (still section-relative), or -1 when not found. */
static int64_t resource_find_by_type_name(const uint8_t *base, uint32_t rsrc_rva, uint32_t image_size,
                                          uint32_t dir_offset, const char *type_name)
{
    uint64_t absolute = (uint64_t)rsrc_rva + dir_offset;

    if(absolute > image_size || image_size - absolute < PE_RESOURCE_DIR_SIZE) return -1;

    const uint8_t *dir = base + absolute;
    uint16_t       named = get16(dir + 12);
    uint64_t       entries_absolute = absolute + PE_RESOURCE_DIR_SIZE;

    if(entries_absolute > image_size ||
       entries_absolute + (uint64_t)named * PE_RESOURCE_ENTRY_SIZE > image_size)
        return -1;

    for(uint16_t i = 0; i < named; i++)
    {
        const uint8_t *e = base + entries_absolute + (uint32_t)i * PE_RESOURCE_ENTRY_SIZE;
        uint32_t       name_or_id = get32(e);

        if(!(name_or_id & PE_RES_ENTRY_NAME)) continue;

        uint32_t name_offset = name_or_id & 0x7FFFFFFFu;

        if(resource_type_name_equals(base, rsrc_rva, image_size, name_offset, type_name))
            return (int64_t)get32(e + 4);
    }

    return -1;
}

/** Collects the language IDs in the directory at section-offset @p dir_offset.
 *  Returns how many, or -1 on error. */
static int resource_languages(const uint8_t *base, uint32_t rsrc_rva, uint32_t image_size,
                              uint32_t dir_offset, uint16_t *langs, int max_langs)
{
    uint64_t absolute = (uint64_t)rsrc_rva + dir_offset;

    if(absolute > image_size || image_size - absolute < PE_RESOURCE_DIR_SIZE) return -1;

    const uint8_t *dir = base + absolute;
    uint16_t       named = get16(dir + 12);
    uint16_t       ids   = get16(dir + 14);
    uint64_t       entries_absolute = absolute + PE_RESOURCE_DIR_SIZE;
    uint32_t       total = (uint32_t)named + ids;

    if(entries_absolute > image_size ||
       entries_absolute + (uint64_t)total * PE_RESOURCE_ENTRY_SIZE > image_size)
        return -1;

    int count = 0;

    for(uint16_t i = 0; i < ids && count < max_langs; i++)
    {
        const uint8_t *e = base + entries_absolute + ((uint32_t)named + i) * PE_RESOURCE_ENTRY_SIZE;
        uint32_t       name_or_id = get32(e);

        if(name_or_id & PE_RES_ENTRY_NAME) continue;

        langs[count++] = (uint16_t)(name_or_id & 0xFFFFu);
    }

    return count;
}

/** Chooses a language from the available ones, by D344's order: the exact match, then the same primary language
 *  in any sublanguage, then neutral (0), then US English (0409h), then the first there is. */
static uint16_t resource_choose_language(const uint16_t *langs, int count, uint16_t wanted)
{
    if(count <= 0) return 0;

    for(int i = 0; i < count; i++)
        if(langs[i] == wanted) return langs[i];

    uint16_t primary = wanted & 0xFF;
    for(int i = 0; i < count; i++)
        if((langs[i] & 0xFF) == primary) return langs[i];

    for(int i = 0; i < count; i++)
        if(langs[i] == 0) return 0;

    for(int i = 0; i < count; i++)
        if(langs[i] == 0x0409) return 0x0409;

    return langs[0];
}

/* ----- The resource data header (SRES, D344). */

/** Validates the SRES header of a resource's data. Returns the data size, or -1 when invalid. */
static int64_t sres_validate(const uint8_t *data, size_t size, sap_resource_type expected_type)
{
    if(size < SRES_HEADER_SIZE) return -1;

    if(get32(data) != SRES_SIGNATURE) return -1;
    if(get16(data + 4) != SRES_VERSION) return -1;

    uint16_t type = get16(data + 6);
    if(type != (uint16_t)expected_type) return -1;

    uint32_t data_size = get32(data + 8);

    if((uint64_t)SRES_HEADER_SIZE + data_size > size) return -1;

    if(get32(data + 12) != 0) return -1;

    return (int64_t)data_size;
}

/* ----- The public API. */

struct sap_resource
{
    const void *data;      /* Points at the SRES header. */
    size_t      size;      /* The full resource size, header included. */
    size_t      data_size; /* The size of the data after the SRES header. */
};

/* ----- The pool of sap_resource's the finds return (D344).
 *
 * A find hands the caller a pointer that must stay valid while the image is mapped, so the structs come
 * from a pool instead of the stack. Chunks are allocated as needed and never moved or freed, so a pointer
 * a caller holds stays valid however many finds follow; the old fixed pool of 64 ran out in a long
 * session — a program loading a hundred strings, or a dialog opened often enough — and every later find
 * failed (a known bug). */

#define RESOURCE_POOL_CHUNK 64

typedef struct resource_pool_chunk
{
    struct resource_pool_chunk *next;
    sap_resource                entries[RESOURCE_POOL_CHUNK];
} resource_pool_chunk;

static resource_pool_chunk *pool_chunk = NULL;
static size_t               pool_used  = 0;

static sap_resource *pool_alloc(void)
{
    if(!pool_chunk || pool_used >= RESOURCE_POOL_CHUNK)
    {
        resource_pool_chunk *c = calloc(1, sizeof(*c));

        if(!c) return NULL;

        c->next    = pool_chunk;
        pool_chunk = c;
        pool_used  = 0;
    }

    return &pool_chunk->entries[pool_used++];
}

/** Reads the data entry at section-offset @p data_entry_offset and validates its SRES data.
 *  Returns a sap_resource from the pool, or NULL when invalid or out of memory. */
static sap_resource *resource_from_data_entry(const uint8_t *base, uint32_t rsrc_rva, uint32_t image_size,
                                              uint32_t data_entry_offset, sap_resource_type type)
{
    uint64_t absolute = (uint64_t)rsrc_rva + data_entry_offset;

    if(absolute > image_size || image_size - absolute < PE_RESOURCE_DATA_SIZE) return NULL;

    const uint8_t *de = base + absolute;
    uint32_t       data_off  = get32(de);       /* Section-relative offset (SRSC output, D344). */
    uint32_t       data_size = get32(de + 4);

    /* SRSC writes section-relative offsets in data entries; add the .rsrc section RVA.
     * TODO(D344): when SRSC writes COFF objects with relocations, the linker resolves these
     * to proper image RVAs and this addition must be removed. */
    uint64_t data_absolute = (uint64_t)rsrc_rva + data_off;

    if(data_absolute >= image_size) return NULL;
    if(data_size > image_size - data_absolute) return NULL;
    if(data_size < SRES_HEADER_SIZE) return NULL;

    const uint8_t *data = base + data_absolute;

    int64_t sres_data_size = sres_validate(data, data_size, type);
    if(sres_data_size < 0) return NULL;

    sap_resource *r = pool_alloc();

    if(!r) return NULL;

    r->data      = data;
    r->size      = data_size;
    r->data_size = (size_t)sres_data_size;

    return r;
}

/* ----- The preferred language (D344). */

static uint16_t preferred_langid = 0x0409;  /* US English by default. */

void sap_resource_set_language(uint16_t langid)
{
    preferred_langid = langid;
}

uint16_t sap_resource_language(void)
{
    return preferred_langid;
}

/* Maps a DOS country code to a Windows LANGID (D344). The table covers the country codes of DOS64's COUNTRY.SYS,
 * those of tools/nls/countries.txt; countries not in the table give US English. */
uint16_t sap_resource_country_langid(uint16_t country)
{
    static const struct { uint16_t country; uint16_t langid; } map[] = {
        { 1,   0x0409 },  /* United States          -> English (US) */
        { 2,   0x0C0C },  /* Canadian-French        -> French (Canada) */
        { 3,   0x580A },  /* Latin America          -> Spanish (Latin America) */
        { 7,   0x0419 },  /* Russia                 -> Russian */
        { 30,  0x0408 },  /* Greece                 -> Greek */
        { 31,  0x0413 },  /* Netherlands            -> Dutch (Netherlands) */
        { 32,  0x0813 },  /* Belgium                -> Dutch (Belgium) */
        { 33,  0x040C },  /* France                 -> French (France) */
        { 34,  0x040A },  /* Spain                  -> Spanish (Spain) */
        { 36,  0x040E },  /* Hungary                -> Hungarian */
        { 38,  0x081A },  /* Yugoslavia             -> Serbian (Latin) */
        { 39,  0x0410 },  /* Italy                  -> Italian (Italy) */
        { 40,  0x0418 },  /* Romania                -> Romanian */
        { 41,  0x0807 },  /* Switzerland            -> German (Switzerland) */
        { 42,  0x0405 },  /* Czechoslovakia         -> Czech */
        { 43,  0x0C07 },  /* Austria                -> German (Austria) */
        { 44,  0x0809 },  /* United Kingdom         -> English (UK) */
        { 45,  0x0406 },  /* Denmark                -> Danish */
        { 46,  0x041D },  /* Sweden                 -> Swedish */
        { 47,  0x0414 },  /* Norway                 -> Norwegian (Bokmal) */
        { 48,  0x0415 },  /* Poland                 -> Polish */
        { 49,  0x0407 },  /* Germany                -> German (Germany) */
        { 52,  0x080A },  /* Mexico                 -> Spanish (Mexico) */
        { 54,  0x2C0A },  /* Argentina              -> Spanish (Argentina) */
        { 55,  0x0416 },  /* Brazil                 -> Portuguese (Brazil) */
        { 61,  0x0809 },  /* International English  -> English (UK) */
        { 81,  0x0411 },  /* Japan                  -> Japanese */
        { 82,  0x0412 },  /* Korea                  -> Korean */
        { 84,  0x042A },  /* Vietnam                -> Vietnamese */
        { 86,  0x0804 },  /* China                  -> Chinese (PRC) */
        { 88,  0x0404 },  /* Taiwan                 -> Chinese (Taiwan) */
        { 90,  0x041F },  /* Turkey                 -> Turkish */
        { 229, 0x040C },  /* Benin                  -> French (France) */
        { 351, 0x0816 },  /* Portugal               -> Portuguese (Portugal) */
        { 353, 0x1809 },  /* Ireland                -> English (Ireland) */
        { 354, 0x040F },  /* Iceland                -> Icelandic */
        { 356, 0x043A },  /* Malta                  -> Maltese */
        { 358, 0x040B },  /* Finland                -> Finnish */
        { 359, 0x0402 },  /* Bulgaria               -> Bulgarian */
        { 370, 0x0427 },  /* Lithuania              -> Lithuanian */
        { 371, 0x0426 },  /* Latvia                 -> Latvian */
        { 372, 0x0425 },  /* Estonia                -> Estonian */
        { 374, 0x042B },  /* Armenia                -> Armenian */
        { 375, 0x0423 },  /* Belarus                -> Belarusian */
        { 380, 0x0422 },  /* Ukraine                -> Ukrainian */
        { 381, 0x0C1A },  /* Serbia                 -> Serbian (Cyrillic) */
        { 385, 0x041A },  /* Croatia                -> Croatian */
        { 386, 0x0424 },  /* Slovenia               -> Slovenian */
        { 420, 0x0405 },  /* Czech Republic         -> Czech */
        { 421, 0x041B },  /* Slovakia               -> Slovak */
        { 785, 0x0401 },  /* Arabic                 -> Arabic (Saudi Arabia) */
        { 972, 0x040D },  /* Israel                 -> Hebrew */
        { 976, 0x0450 },  /* Mongolia               -> Mongolian */
        { 992, 0x0428 },  /* Tajikistan             -> Tajik */
        { 993, 0x0442 },  /* Turkmenistan           -> Turkmen */
        { 994, 0x042C },  /* Azerbaijan             -> Azerbaijani (Latin) */
        { 995, 0x0437 },  /* Georgia                -> Georgian */
        { 996, 0x0440 },  /* Kyrgyzstan             -> Kyrgyz */
        { 997, 0x043F },  /* Kazakhstan             -> Kazakh */
        { 998, 0x0443 },  /* Uzbekistan             -> Uzbek (Latin) */
    };

    for(size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if(map[i].country == country) return map[i].langid;

    return 0x0409;  /* US English. */
}

sap_resource *sap_resource_find_lang(const void *image_base, sap_resource_type type, int number, int lang)
{
    if(!image_base || number < 1 || number > 65535) return NULL;
    if(type <= 0 || type > SAP_RESTYPE_DATA) return NULL;
    if(!resource_type_names[type]) return NULL;

    pe_header h;
    if(!pe_header_read(&h, image_base)) return NULL;
    if(!h.resource_rva) return NULL;

    const uint8_t *base       = h.base;
    uint32_t       image_size = h.image_size;
    uint32_t       rsrc_rva   = h.resource_rva;

    /* Level 1: find the type directory by name. The root directory is at section-offset 0. */
    int64_t type_dir = resource_find_by_type_name(base, rsrc_rva, image_size, 0, resource_type_names[type]);
    if(type_dir < 0) return NULL;

    /* The returned offset is section-relative and has the directory flag set; mask the flag off. */
    uint32_t type_dir_offset = (uint32_t)type_dir & 0x7FFFFFFFu;

    /* Level 2: find the resource number within the type directory. */
    int64_t name_dir = resource_find_by_id(base, rsrc_rva, image_size, type_dir_offset, (uint32_t)number);
    if(name_dir < 0) return NULL;

    uint32_t name_dir_offset = (uint32_t)name_dir & 0x7FFFFFFFu;

    /* Level 3: choose the language. */
    uint16_t langs[32];
    int      lang_count = resource_languages(base, rsrc_rva, image_size, name_dir_offset, langs, 32);

    if(lang_count <= 0) return NULL;

    uint16_t chosen;
    if(lang >= 0 && lang <= 0xFFFF)
    {
        chosen = (uint16_t)lang;
        bool found = false;
        for(int i = 0; i < lang_count; i++)
            if(langs[i] == chosen) { found = true; break; }
        if(!found) chosen = resource_choose_language(langs, lang_count, chosen);
    }
    else
    {
        /* Use the preferred language set by sap_resource_set_language() (D344). */
        chosen = resource_choose_language(langs, lang_count, preferred_langid);
    }

    /* Find the data entry for the chosen language. */
    int64_t data_entry = resource_find_by_id(base, rsrc_rva, image_size, name_dir_offset, chosen);
    if(data_entry < 0) return NULL;

    /* The offset at the language level points directly to a data entry (no directory flag). */
    uint32_t data_entry_offset = (uint32_t)data_entry & 0x7FFFFFFFu;

    return resource_from_data_entry(base, rsrc_rva, image_size, data_entry_offset, type);
}

sap_resource *sap_resource_find(const void *image_base, sap_resource_type type, int number)
{
    return sap_resource_find_lang(image_base, type, number, -1);
}

const void *sap_resource_data(const sap_resource *r, size_t *size)
{
    if(!r) return NULL;

    if(size) *size = r->data_size;

    return (const uint8_t *)r->data + SRES_HEADER_SIZE;
}

const char *sap_resource_string(const sap_resource *table, int string_id)
{
    if(!table || string_id < 0) return NULL;

    const uint8_t *data = (const uint8_t *)table->data + SRES_HEADER_SIZE;
    size_t         size = table->data_size;

    if(size < 4) return NULL;

    uint32_t count = get32(data);

    if((uint64_t)4 + (uint64_t)count * 8 > size) return NULL;

    uint32_t lo = 0, hi = count;

    while(lo < hi)
    {
        uint32_t       mid = lo + (hi - lo) / 2;
        const uint8_t *e   = data + 4 + mid * 8;
        uint32_t       num = get32(e);

        if(num == (uint32_t)string_id)
        {
            uint32_t offset = get32(e + 4);

            if(offset == SRES_STRING_NONE) return NULL;
            if(offset >= size) return NULL;

            const char *s = (const char *)(data + offset);
            size_t      max_len = size - offset;

            if(!memchr(s, 0, max_len)) return NULL;

            return s;
        }
        else if(num < (uint32_t)string_id)
            lo = mid + 1;
        else
            hi = mid;
    }

    return NULL;
}

const void *sap_icon_section(const void *image_base, size_t *size)
{
    if(size) *size = 0;
    if(!image_base) return NULL;

    pe_header h;
    if(!pe_header_read(&h, image_base)) return NULL;

    uint32_t rva, sec_size;
    if(!pe_find_section(&h, ".icon", &rva, &sec_size)) return NULL;

    if(size) *size = sec_size;

    return h.base + rva;
}

const sap_icon_entry *sap_icon_find(const void *section, size_t section_size, int number, int kind)
{
    if(!section || section_size < sizeof(sap_icon_header)) return NULL;

    const sap_icon_header *header = section;

    if(memcmp(header->signature, "ICON", 4) != 0) return NULL;
    if(header->version != 1) return NULL;

    const sap_icon_entry *entries = (const sap_icon_entry *)((const uint8_t *)section + sizeof(sap_icon_header));
    size_t available = section_size - sizeof(sap_icon_header);
    size_t count = header->count;

    if(count * sizeof(sap_icon_entry) > available) count = available / sizeof(sap_icon_entry);

    for(size_t i = 0; i < count; i++)
        if(entries[i].number == number && (kind == 0 || entries[i].kind == kind)) return &entries[i];

    return NULL;
}

sap_icon_choice sap_icon_choose(const void *section, size_t section_size, int number, int width, int height,
                                const sap_icon_entry **entry_out)
{
    if(entry_out) *entry_out = NULL;

    if(!section || section_size < sizeof(sap_icon_header) || number < 1 || width < 1 || height < 1)
        return SAP_ICON_CHOICE_NONE;

    const sap_icon_header *header = section;

    if(memcmp(header->signature, "ICON", 4) != 0) return SAP_ICON_CHOICE_NONE;
    if(header->version != 1) return SAP_ICON_CHOICE_NONE;

    const sap_icon_entry *entries = (const sap_icon_entry *)((const uint8_t *)section + sizeof(sap_icon_header));
    size_t available = section_size - sizeof(sap_icon_header);
    size_t count = header->count;

    if(count * sizeof(sap_icon_entry) > available) count = available / sizeof(sap_icon_entry);

    const sap_icon_entry *svg = NULL, *nearest = NULL;
    int nearest_distance = 0;

    for(size_t i = 0; i < count; i++)
    {
        if(entries[i].number != number) continue;

        if(entries[i].kind == 2)  /* PNG. */
        {
            if(entries[i].width == width && entries[i].height == height)
            {
                if(entry_out) *entry_out = &entries[i];
                return SAP_ICON_CHOICE_PNG_EXACT;
            }

            int dw = (int)entries[i].width - width;
            int dh = (int)entries[i].height - height;
            int distance = (dw < 0 ? -dw : dw) + (dh < 0 ? -dh : dh);

            if(!nearest || distance < nearest_distance)
            {
                nearest = &entries[i];
                nearest_distance = distance;
            }
        }
        else if(entries[i].kind == 1 && !svg)  /* SVG. */
            svg = &entries[i];
    }

    /* An SVG rasterizes at any size, so it beats a PNG that would be scaled. */
    if(svg)
    {
        if(entry_out) *entry_out = svg;
        return SAP_ICON_CHOICE_SVG;
    }

    if(nearest)
    {
        if(entry_out) *entry_out = nearest;
        return SAP_ICON_CHOICE_PNG_SCALED;
    }

    return SAP_ICON_CHOICE_NONE;
}
