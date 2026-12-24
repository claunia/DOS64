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
 * @file pdb.c
 * @brief CodeView in PDB files, read into the model DWARF fills (D379).
 *
 * Written from Microsoft's description of the format in its microsoft-pdb repository and LLVM's documentation of it.
 * The MSF container gives the streams: the PDB info stream (the GUID and age matched to the image, and the names of
 * the named streams), the DBI stream (the modules, their section contributions and the section headers), TPI (the
 * types), IPI (the inlined functions' names and the units' build information), the symbol records (globals and
 * publics), "/names" (the source files' names) and each module's stream (its symbols, lines, files and inlined calls'
 * lines).
 *
 * Every stream is read whole into memory while the model is filled, and every string the model keeps is copied into
 * it, so that the PDB's bytes are freed at the end. Locations are written as DWARF expressions: a frame or register
 * relative place as DW_OP_bregN, a register as DW_OP_regN, a global as DW_OP_addr; a variable whose place changes
 * along its function gets a location list, written in DWARF 5's form into the model's own .debug_loclists, with
 * absolute addresses (DW_LLE_start_length), each module standing as a unit of DWARF 5 in the model's dw.units, so
 * that dwexpr.c reads them all. The lines of inlined calls, which CodeView keeps in their call sites' annotations, are
 * written into the line rows as DWARF has them. Types keep their CodeView type index in die; the typedefs that
 * S_UDT names become types of their own, as CodeView has none.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dbginfo.h"
#include "demangle.h"

// ----- The format's numbers

#define MSF_MAGIC_SIZE 32
#define MSF_NIL        UINT32_MAX

enum
{
    STREAM_INFO = 1,
    STREAM_TPI  = 2,
    STREAM_DBI  = 3,
    STREAM_IPI  = 4,
};

enum
{
    DBI_SECTION_HEADERS = 5,  ///< The optional debug header's entry of the image's section headers.
};

#define SECTION_CONTRIB_V1 0xF12EBA2Du
#define SECTION_CONTRIB_V2 0xF13151E4u
#define SCN_CNT_CODE       0x00000020u
#define NAMES_SIGNATURE    0xEFFEEFFEu

// Type records (leaves).
enum
{
    LF_VTSHAPE     = 0x000A,
    LF_MODIFIER    = 0x1001,
    LF_POINTER     = 0x1002,
    LF_PROCEDURE   = 0x1008,
    LF_MFUNCTION   = 0x1009,
    LF_ARGLIST     = 0x1201,
    LF_FIELDLIST   = 0x1203,
    LF_BITFIELD    = 0x1205,
    LF_BCLASS      = 0x1400,
    LF_VBCLASS     = 0x1401,
    LF_IVBCLASS    = 0x1402,
    LF_INDEX       = 0x1404,
    LF_VFUNCTAB    = 0x1409,
    LF_ENUMERATE   = 0x1502,
    LF_ARRAY       = 0x1503,
    LF_CLASS       = 0x1504,
    LF_STRUCTURE   = 0x1505,
    LF_UNION       = 0x1506,
    LF_ENUM        = 0x1507,
    LF_MEMBER      = 0x150D,
    LF_STMEMBER    = 0x150E,
    LF_METHOD      = 0x150F,
    LF_NESTTYPE    = 0x1510,
    LF_ONEMETHOD   = 0x1511,
    LF_INTERFACE   = 0x1519,
    LF_FUNC_ID     = 0x1601,
    LF_MFUNC_ID    = 0x1602,
    LF_BUILDINFO   = 0x1603,
    LF_STRING_ID   = 0x1605,
    LF_NUMERIC     = 0x8000,
    LF_CHAR        = 0x8000,
    LF_SHORT       = 0x8001,
    LF_USHORT      = 0x8002,
    LF_LONG        = 0x8003,
    LF_ULONG       = 0x8004,
    LF_QUADWORD    = 0x8009,
    LF_UQUADWORD   = 0x800A,
    LF_PAD0        = 0xF0,
    PROP_FWDREF    = 0x0080,
    PROP_UNIQUE    = 0x0200,
    FIELD_COMPGEN  = 0x0100,
    METHOD_INTRO   = 4,
    METHOD_PUREINT = 6,
};

// Symbol records.
enum
{
    S_END                        = 0x0006,
    S_OBJNAME                    = 0x1101,
    S_THUNK32                    = 0x1102,
    S_BLOCK32                    = 0x1103,
    S_REGISTER                   = 0x1106,
    S_UDT                        = 0x1108,
    S_BPREL32                    = 0x110B,
    S_LDATA32                    = 0x110C,
    S_GDATA32                    = 0x110D,
    S_PUB32                      = 0x110E,
    S_LPROC32                    = 0x110F,
    S_GPROC32                    = 0x1110,
    S_REGREL32                   = 0x1111,
    S_FRAMEPROC                  = 0x1012,
    S_COMPILE3                   = 0x113C,
    S_LOCAL                      = 0x113E,
    S_DEFRANGE                   = 0x113F,
    S_DEFRANGE_SUBFIELD          = 0x1140,
    S_DEFRANGE_REGISTER          = 0x1141,
    S_DEFRANGE_FRAMEPOINTER_REL  = 0x1142,
    S_DEFRANGE_SUBFIELD_REGISTER = 0x1143,
    S_DEFRANGE_FP_REL_FULL_SCOPE = 0x1144,
    S_DEFRANGE_REGISTER_REL      = 0x1145,
    S_LPROC32_ID                 = 0x1146,
    S_GPROC32_ID                 = 0x1147,
    S_BUILDINFO                  = 0x114C,
    S_INLINESITE                 = 0x114D,
    S_INLINESITE_END             = 0x114E,
    S_PROC_ID_END                = 0x114F,
    S_INLINESITE2                = 0x115D,
};

// S_LOCAL's flags.
enum
{
    LOCAL_PARAMETER     = 0x0001,
    LOCAL_OPTIMIZED_OUT = 0x0100,
};

// A module's subsections of C13 debugging information.
enum
{
    DEBUG_S_LINES        = 0xF2,
    DEBUG_S_FILECHKSMS   = 0xF4,
    DEBUG_S_INLINEELINES = 0xF6,
    DEBUG_S_IGNORE       = 0x80000000u,
};

#define LINES_HAVE_COLUMNS 0x0001
#define LINE_HIDDEN_1      0xFEEFEE
#define LINE_HIDDEN_2      0xF00F00

// S_COMPILE3's languages.
enum
{
    CV_CFL_C    = 0x00,
    CV_CFL_CXX  = 0x01,
    CV_CFL_LINK = 0x07,
};

// Binary annotations of S_INLINESITE.
enum
{
    BA_CODE_OFFSET                   = 1,
    BA_CHANGE_CODE_OFFSET_BASE       = 2,
    BA_CHANGE_CODE_OFFSET            = 3,
    BA_CHANGE_CODE_LENGTH            = 4,
    BA_CHANGE_FILE                   = 5,
    BA_CHANGE_LINE_OFFSET            = 6,
    BA_CHANGE_LINE_END_DELTA         = 7,
    BA_CHANGE_RANGE_KIND             = 8,
    BA_CHANGE_COLUMN_START           = 9,
    BA_CHANGE_COLUMN_END_DELTA       = 10,
    BA_CHANGE_CODE_OFFSET_AND_LINE   = 11,
    BA_CHANGE_CODE_LENGTH_AND_OFFSET = 12,
    BA_CHANGE_COLUMN_END             = 13,
};

// DWARF's operations the locations are written with.
enum
{
    OP_addr          = 0x03,
    OP_breg0         = 0x70,
    OP_reg0          = 0x50,
    OP_regx          = 0x90,
    OP_bregx         = 0x92,
    LLE_end          = 0x00,
    LLE_start_length = 0x08,
};

// ----- Reading the streams

typedef struct
{
    uint64_t low, high;
    uint32_t function;  ///< The inlined call the lines are of.
    uint32_t file;
    uint32_t line;
    uint16_t depth;
} segment;

typedef struct
{
    uint32_t offset;  ///< In the module's checksums.
    uint32_t file;    ///< The model's file.
} file_entry;

typedef struct
{
    uint32_t inlinee;
    uint32_t file;
    uint32_t line;
} inlinee_entry;

typedef struct
{
    uint64_t    address;
    const char *name;
} public_entry;

/** A location being gathered from the S_DEFRANGE records after an S_LOCAL. */
typedef struct
{
    uint64_t begin, end;
    uint8_t  expression[24];
    uint8_t  size;
} range_entry;

#define MAX_RANGES 64
#define MAX_NEST   64

typedef struct
{
    dbg_info       *info;
    const uint8_t  *file;
    size_t          file_size;
    uint32_t        block_size;
    uint32_t        block_count;
    uint8_t        *directory;
    uint32_t        stream_count;
    const uint8_t  *stream_sizes;   ///< In the directory: each stream's size.
    const uint8_t **stream_blocks;  ///< Each stream's list of blocks in the directory.

    uint64_t *section_rva;  ///< Each section's address as linked, from 1.
    uint32_t  section_count;

    uint8_t *names;  ///< "/names": its strings start at 12.
    size_t   names_size;

    uint8_t  *tpi;
    size_t    tpi_size;
    uint32_t  type_begin, type_end;
    uint32_t *type_offsets;  ///< Each record's offset in tpi.
    uint32_t *type_map;      ///< Each record's type in the model, its outermost qualifier first.
    uint32_t *type_core;     ///< Each record's type itself, under the qualifiers its record adds.
    uint32_t  simple_map[0x1000];

    uint8_t  *ipi;
    size_t    ipi_size;
    uint32_t  id_begin, id_end;
    uint32_t *id_offsets;

    uint8_t *contributions;  ///< The DBI's section contributions, entries of contribution_size bytes.
    size_t   contribution_count;
    size_t   contribution_size;

    public_entry *publics;  ///< Sorted by address.
    size_t        public_count;

    uint8_t *loclists;  ///< The location lists, as DWARF 5's .debug_loclists.
    size_t   loclists_size;
    size_t   loclists_room;

    segment       *segments;  ///< The current module's inlined calls' lines.
    size_t         segment_count;
    dbg_row       *base_rows;  ///< The current module's rows, before the inlined calls' lines are written into them.
    size_t         base_row_count;
    file_entry    *module_files;
    size_t         module_file_count;
    inlinee_entry *inlinees;
    size_t         inlinee_count;

    bool any_cxx;
    bool failed;
} pdb_reader;

/** Makes room for one more element of @p size bytes in the array at @p array holding @p count. */
static bool grow(void **array, size_t count, size_t size)
{
    if(count && (count & (count - 1))) return true;

    void *bigger = realloc(*array, (count ? count * 2 : 16) * size);

    if(!bigger) return false;

    *array = bigger;

    return true;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** Reads the superblock and the stream directory. */
static bool msf_open(pdb_reader *r)
{
    static const char magic[MSF_MAGIC_SIZE] = "Microsoft C/C++ MSF 7.00\r\n\x1a"
                                              "DS\0\0";

    if(r->file_size < 56 || memcmp(r->file, magic, sizeof(magic))) return false;

    r->block_size       = le32(r->file + 32);
    r->block_count      = le32(r->file + 40);
    uint32_t dir_bytes  = le32(r->file + 44);
    uint32_t map_block  = le32(r->file + 52);
    uint32_t block_size = r->block_size;

    if(block_size < 512 || block_size > 65536 || (block_size & (block_size - 1))) return false;
    if((uint64_t)r->block_count * block_size > r->file_size + block_size) return false;

    uint32_t dir_blocks = (dir_bytes + block_size - 1) / block_size;

    if(map_block >= r->block_count || (uint64_t)map_block * block_size + dir_blocks * 4ull > r->file_size) return false;
    if(!dir_bytes) return false;

    r->directory = malloc(dir_bytes);

    if(!r->directory) return false;

    const uint8_t *map = r->file + (size_t)map_block * block_size;

    for(uint32_t i = 0; i < dir_blocks; i++)
    {
        uint32_t block = le32(map + i * 4);
        uint32_t count = i + 1 == dir_blocks ? dir_bytes - i * block_size : block_size;

        if(block >= r->block_count || (uint64_t)block * block_size + count > r->file_size) return false;

        memcpy(r->directory + (size_t)i * block_size, r->file + (size_t)block * block_size, count);
    }

    r->stream_count = le32(r->directory);

    if(4 + (uint64_t)r->stream_count * 4 > dir_bytes) return false;

    r->stream_sizes  = r->directory + 4;
    r->stream_blocks = calloc(r->stream_count ? r->stream_count : 1, sizeof(*r->stream_blocks));

    if(!r->stream_blocks) return false;

    const uint8_t *p = r->stream_sizes + (size_t)r->stream_count * 4;

    for(uint32_t i = 0; i < r->stream_count; i++)
    {
        uint32_t size   = le32(r->stream_sizes + i * 4);
        uint32_t blocks = size == MSF_NIL ? 0 : (size + block_size - 1) / block_size;

        if((size_t)(p - r->directory) + blocks * 4ull > dir_bytes) return false;

        r->stream_blocks[i] = p;
        p += blocks * 4;
    }

    return true;
}

/** Stream @p index read whole into memory, which the caller frees; NULL for none, or one that cannot be read. */
static uint8_t *read_stream(pdb_reader *r, uint32_t index, size_t *size)
{
    *size = 0;

    if(index >= r->stream_count || index == 0xFFFF) return NULL;

    uint32_t bytes = le32(r->stream_sizes + index * 4);

    if(bytes == MSF_NIL || !bytes) return NULL;

    uint8_t *data = malloc(bytes);

    if(!data) return NULL;

    for(uint32_t done = 0, i = 0; done < bytes; i++)
    {
        uint32_t block = le32(r->stream_blocks[index] + i * 4);
        uint32_t count = bytes - done < r->block_size ? bytes - done : r->block_size;

        if(block >= r->block_count || (uint64_t)block * r->block_size + count > r->file_size)
        {
            free(data);
            return NULL;
        }

        memcpy(data + done, r->file + (size_t)block * r->block_size, count);
        done += count;
    }

    *size = bytes;

    return data;
}

/** The stream the PDB info stream's named stream map gives @p name, or MSF_NIL. */
static uint32_t named_stream(const uint8_t *info, size_t size, const char *name)
{
    dw_cursor c;

    dw_cursor_init(&c, info, size, 28);

    uint32_t       string_bytes = dw_u32(&c);
    const uint8_t *strings      = c.p;

    dw_skip(&c, string_bytes);

    uint32_t count = dw_u32(&c);

    dw_u32(&c);  // The capacity.

    uint32_t present_words = dw_u32(&c);

    dw_skip(&c, present_words * 4ull);

    uint32_t deleted_words = dw_u32(&c);

    dw_skip(&c, deleted_words * 4ull);

    for(uint32_t i = 0; i < count && !c.error; i++)
    {
        uint32_t key = dw_u32(&c), value = dw_u32(&c);

        if(c.error || key >= string_bytes) break;
        if(!memchr(strings + key, 0, string_bytes - key)) continue;
        if(!strcmp((const char *)strings + key, name)) return value;
    }

    return MSF_NIL;
}

/** The string at @p offset of "/names", or NULL. */
static const char *name_at(const pdb_reader *r, uint32_t offset)
{
    if(!r->names || r->names_size < 12) return NULL;

    uint32_t bytes = le32(r->names + 8);

    if(bytes > r->names_size - 12 || offset >= bytes) return NULL;

    const char *s = (const char *)r->names + 12 + offset;

    return memchr(s, 0, bytes - offset) ? s : NULL;
}

/** A section's offset as an address of the image as linked, or 0 for no section. */
static uint64_t address_of(const pdb_reader *r, uint16_t section, uint32_t offset)
{
    if(!section || section > r->section_count) return 0;

    return r->info->image_base + r->section_rva[section - 1] + offset;
}

/** A NUL-terminated name at the cursor, kept by the model; NULL for an empty one. */
static const char *keep_name(pdb_reader *r, dw_cursor *c)
{
    const char *name = dw_cstr(c);

    if(c->error || !*name) return NULL;

    return dbg_info_keep(r->info, name, SIZE_MAX);
}

/** A numeric leaf: a number below LF_NUMERIC is itself, else the kind of the number that follows. */
static int64_t numeric(dw_cursor *c)
{
    uint16_t leaf = dw_u16(c);

    if(leaf < LF_NUMERIC) return leaf;

    switch(leaf)
    {
        case LF_CHAR:
            return (int8_t)dw_u8(c);
        case LF_SHORT:
            return (int16_t)dw_u16(c);
        case LF_USHORT:
            return dw_u16(c);
        case LF_LONG:
            return (int32_t)dw_u32(c);
        case LF_ULONG:
            return dw_u32(c);
        case LF_QUADWORD:
            return (int64_t)dw_u64(c);
        case LF_UQUADWORD:
            return (int64_t)dw_u64(c);
        default:
            c->error = true;
            return 0;
    }
}

/** Indexes the records of a type stream, TPI or IPI, from its header. */
static bool index_records(const uint8_t *data, size_t size, uint32_t *begin, uint32_t *end, uint32_t **offsets)
{
    *offsets = NULL;
    *begin = *end = 0;

    if(!data || size < 56) return false;

    uint32_t header = le32(data + 4), first = le32(data + 8), last = le32(data + 12), bytes = le32(data + 16);

    if(header > size || bytes > size - header || last < first || last - first > (bytes / 4) + 1) return false;

    uint32_t count = last - first;

    *offsets = malloc((count ? count : 1) * sizeof(**offsets));

    if(!*offsets) return false;

    size_t at = header;

    for(uint32_t i = 0; i < count; i++)
    {
        if(at + 4 > header + (size_t)bytes)
        {
            count = i;
            break;
        }

        (*offsets)[i] = (uint32_t)at;
        at += 2 + le16(data + at);
    }

    *begin = first;
    *end   = first + count;

    return true;
}

/** The record @p index of a type stream: its kind, and a cursor on what follows it. */
static bool record_at(const uint8_t *data, const uint32_t *offsets, uint32_t begin, uint32_t end, uint32_t index,
                      uint16_t *kind, dw_cursor *c)
{
    if(index < begin || index >= end) return false;

    uint32_t at     = offsets[index - begin];
    uint16_t length = le16(data + at);

    if(length < 2) return false;

    *kind = le16(data + at + 2);
    dw_cursor_init(c, data + at + 4, length - 2u, 0);

    return true;
}

static bool type_record(const pdb_reader *r, uint32_t index, uint16_t *kind, dw_cursor *c)
{ return r->tpi && record_at(r->tpi, r->type_offsets, r->type_begin, r->type_end, index, kind, c); }

static bool id_record(const pdb_reader *r, uint32_t index, uint16_t *kind, dw_cursor *c)
{ return r->ipi && record_at(r->ipi, r->id_offsets, r->id_begin, r->id_end, index, kind, c); }

/** The text of the LF_STRING_ID @p index, or NULL. */
static const char *string_id(const pdb_reader *r, uint32_t index)
{
    uint16_t  kind;
    dw_cursor c;

    if(!id_record(r, index, &kind, &c) || kind != LF_STRING_ID) return NULL;

    dw_u32(&c);

    const char *s = dw_cstr(&c);

    return c.error ? NULL : s;
}

// ----- Types

static uint32_t add_type(pdb_reader *r, const dbg_type *type)
{
    dbg_info *info = r->info;

    if(!grow((void **)&info->types, info->type_count, sizeof(*info->types)))
    {
        r->failed = true;
        return DBG_NONE;
    }

    info->types[info->type_count] = *type;

    return (uint32_t)info->type_count++;
}

static void add_member(pdb_reader *r, const dbg_member *member)
{
    dbg_info *info = r->info;

    if(!grow((void **)&info->members, info->member_count, sizeof(*info->members)))
    {
        r->failed = true;
        return;
    }

    info->members[info->member_count++] = *member;
}

/** A simple type: a base type, or a pointer to one, by the bits of its index. */
static uint32_t simple_type(pdb_reader *r, uint32_t index)
{
    static const struct
    {
        uint8_t     kind;
        const char *name;
        uint8_t     size;
        uint8_t     encoding;
    } bases[] = {
        {0x10,        "signed char",  1,   DW_ATE_signed_char},
        {0x20,      "unsigned char",  1, DW_ATE_unsigned_char},
        {0x70,               "char",  1,   DW_ATE_signed_char},
        {0x71,            "wchar_t",  2,           DW_ATE_UTF},
        {0x7A,           "char16_t",  2,           DW_ATE_UTF},
        {0x7B,           "char32_t",  4,           DW_ATE_UTF},
        {0x7C,            "char8_t",  1,           DW_ATE_UTF},
        {0x11,              "short",  2,        DW_ATE_signed},
        {0x21,     "unsigned short",  2,      DW_ATE_unsigned},
        {0x72,              "short",  2,        DW_ATE_signed},
        {0x73,     "unsigned short",  2,      DW_ATE_unsigned},
        {0x12,               "long",  4,        DW_ATE_signed},
        {0x22,      "unsigned long",  4,      DW_ATE_unsigned},
        {0x74,                "int",  4,        DW_ATE_signed},
        {0x75,       "unsigned int",  4,      DW_ATE_unsigned},
        {0x13,          "long long",  8,        DW_ATE_signed},
        {0x23, "unsigned long long",  8,      DW_ATE_unsigned},
        {0x76,          "long long",  8,        DW_ATE_signed},
        {0x77, "unsigned long long",  8,      DW_ATE_unsigned},
        {0x40,              "float",  4,         DW_ATE_float},
        {0x41,             "double",  8,         DW_ATE_float},
        {0x42,        "long double", 10,         DW_ATE_float},
        {0x30,               "bool",  1,       DW_ATE_boolean},
        {0x31,               "bool",  2,       DW_ATE_boolean},
        {0x32,               "bool",  4,       DW_ATE_boolean},
        {0x33,               "bool",  8,       DW_ATE_boolean},
        {0x08,            "HRESULT",  4,        DW_ATE_signed},
    };

    if(index >= 0x1000) return DBG_NONE;
    if(r->simple_map[index]) return r->simple_map[index] - 1;

    uint32_t kind = index & 0xFF, mode = (index >> 8) & 0xF, made = DBG_NONE;

    if(mode)
    {
        // A pointer to the simple type of its kind: void * is 0x0603.
        dbg_type pointer = {.kind   = DBG_TYPE_POINTER,
                            .size   = mode == 4 || mode == 5 ? 4 : 8,
                            .target = simple_type(r, kind),
                            .die    = index};

        made = add_type(r, &pointer);
    }
    else
        for(size_t i = 0; i < sizeof(bases) / sizeof(bases[0]); i++)
            if(bases[i].kind == kind)
            {
                dbg_type base = {.kind           = DBG_TYPE_BASE,
                                 .name           = bases[i].name,
                                 .qualified_name = bases[i].name,
                                 .size           = bases[i].size,
                                 .target         = DBG_NONE,
                                 .encoding       = bases[i].encoding,
                                 .die            = index};

                made = add_type(r, &base);
                break;
            }

    // void, and the kinds DEBUG does not know, are no type.
    if(made != DBG_NONE) r->simple_map[index] = made + 1;

    return made;
}

/** The model's type for CodeView's type @p index: its outermost qualifier, or DBG_NONE for void and none. */
static uint32_t type_of(pdb_reader *r, uint32_t index)
{
    if(index < 0x1000) return simple_type(r, index);
    if(index < r->type_begin || index >= r->type_end) return DBG_NONE;

    return r->type_map[index - r->type_begin];
}

/** The name without its scopes: "rectangle" of "shapes::rectangle", outside the template's brackets. */
static const char *last_component(const char *name)
{
    const char *last  = name;
    int         depth = 0;

    for(const char *p = name; *p; p++)
    {
        if(*p == '<' || *p == '(')
            depth++;
        else if((*p == '>' || *p == ')') && depth)
            depth--;
        else if(!depth && p[0] == ':' && p[1] == ':')
            last = p + 2;
    }

    return last;
}

/** Whether CodeView's name is one the compiler made for a type that has none. */
static bool is_unnamed(const char *name) { return !name || !*name || name[0] == '<' || strstr(name, "<unnamed-"); }

static bool is_aggregate(uint16_t kind)
{ return kind == LF_CLASS || kind == LF_STRUCTURE || kind == LF_INTERFACE || kind == LF_UNION || kind == LF_ENUM; }

/** Reads a structure's, union's or enumeration's header: its fields, properties, size and names. */
static bool read_aggregate(uint16_t kind, dw_cursor *c, uint32_t *fields, uint16_t *properties, uint64_t *size,
                           uint32_t *underlying, const char **name, const char **unique)
{
    dw_u16(c);  // The count of members.
    *properties = dw_u16(c);
    *underlying = 0;
    *size       = 0;

    if(kind == LF_ENUM)
    {
        *underlying = dw_u32(c);
        *fields     = dw_u32(c);
    }
    else if(kind == LF_UNION)
    {
        *fields = dw_u32(c);
        *size   = (uint64_t)numeric(c);
    }
    else
    {
        *fields = dw_u32(c);
        dw_u32(c);  // The derived list.
        dw_u32(c);  // The vtable's shape.
        *size = (uint64_t)numeric(c);
    }

    *name   = dw_cstr(c);
    *unique = *properties & PROP_UNIQUE ? dw_cstr(c) : NULL;

    return !c->error;
}

typedef struct
{
    const char *key;
    uint16_t    kind;
    uint32_t    index;  ///< The record's index.
} definition;

static int compare_definitions(const void *a, const void *b)
{
    const definition *x = a, *y = b;
    int               order = strcmp(x->key, y->key);

    return order ? order : (x->kind > y->kind) - (x->kind < y->kind);
}

/** Pass one: a type in the model for every record that is one, with the qualifiers its record adds above it. */
static void create_types(pdb_reader *r)
{
    uint32_t count = r->type_end - r->type_begin;

    r->type_map  = malloc((count ? count : 1) * sizeof(*r->type_map));
    r->type_core = malloc((count ? count : 1) * sizeof(*r->type_core));

    if(!r->type_map || !r->type_core)
    {
        r->failed = true;
        return;
    }

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t  index = r->type_begin + i;
        uint16_t  kind;
        dw_cursor c;

        r->type_map[i] = r->type_core[i] = DBG_NONE;

        if(!type_record(r, index, &kind, &c)) continue;

        dbg_type type     = {.target = DBG_NONE, .die = index};
        bool     is_const = false, is_volatile = false;

        switch(kind)
        {
            case LF_MODIFIER:
            {
                uint32_t modified  = dw_u32(&c);
                uint16_t modifiers = dw_u16(&c);

                // Unaligned alone changes nothing DEBUG shows: the type itself.
                if(!(modifiers & 3))
                {
                    r->type_map[i] = r->type_core[i] = type_of(r, modified);
                    continue;
                }

                // Const and volatile both: a const above the record's volatile.
                type.kind = modifiers & 2 ? DBG_TYPE_VOLATILE : DBG_TYPE_CONST;
                is_const  = (modifiers & 3) == 3;
                break;
            }
            case LF_POINTER:
            {
                dw_u32(&c);
                uint32_t attributes = dw_u32(&c);
                uint32_t mode       = (attributes >> 5) & 7;

                type.kind   = mode == 1                ? DBG_TYPE_REFERENCE
                              : mode == 4              ? DBG_TYPE_RVALUE_REFERENCE
                              : mode == 2 || mode == 3 ? DBG_TYPE_POINTER_TO_MEMBER
                                                       : DBG_TYPE_POINTER;
                type.size   = (attributes >> 13) & 0x3F;
                is_volatile = attributes & (1u << 9);
                is_const    = attributes & (1u << 10);

                if(!type.size) type.size = 8;
                break;
            }
            case LF_PROCEDURE:
            case LF_MFUNCTION:
                type.kind = DBG_TYPE_FUNCTION;
                break;
            case LF_ARRAY:
                type.kind = DBG_TYPE_ARRAY;
                break;
            case LF_CLASS:
            case LF_STRUCTURE:
            case LF_INTERFACE:
            case LF_UNION:
            case LF_ENUM:
            {
                uint32_t    fields, underlying;
                uint16_t    properties;
                const char *name, *unique;

                if(!read_aggregate(kind, &c, &fields, &properties, &type.size, &underlying, &name, &unique)) continue;

                type.kind        = kind == LF_CLASS   ? DBG_TYPE_CLASS
                                   : kind == LF_UNION ? DBG_TYPE_UNION
                                   : kind == LF_ENUM  ? DBG_TYPE_ENUMERATION
                                                      : DBG_TYPE_STRUCTURE;
                type.declaration = properties & PROP_FWDREF;

                if(!is_unnamed(name))
                {
                    type.qualified_name = dbg_info_keep(r->info, name, SIZE_MAX);
                    type.name           = type.qualified_name ? last_component(type.qualified_name) : NULL;
                }

                break;
            }
            default:
                continue;
        }

        // The qualifiers the record adds go above its type: const, then volatile.
        uint32_t first = DBG_NONE;

        if(is_const)
        {
            dbg_type q = {.kind = DBG_TYPE_CONST, .target = DBG_NONE, .die = index | 1ull << 33};

            first = add_type(r, &q);
        }

        if(is_volatile)
        {
            dbg_type q = {.kind = DBG_TYPE_VOLATILE, .target = DBG_NONE, .die = index | 2ull << 33};
            uint32_t v = add_type(r, &q);

            if(first != DBG_NONE)
                r->info->types[first].target = v;
            else
                first = v;
        }

        uint32_t core = add_type(r, &type);

        if(first != DBG_NONE)
        {
            uint32_t last = first;

            while(r->info->types[last].target != DBG_NONE) last = r->info->types[last].target;

            r->info->types[last].target = core;
        }

        r->type_map[i]  = first != DBG_NONE ? first : core;
        r->type_core[i] = core;
    }

    if(r->failed) return;

    // Declarations stand for their definitions, found by their unique names, or their names.
    definition *defs  = malloc((count ? count : 1) * sizeof(*defs));
    size_t      found = 0;

    if(!defs)
    {
        r->failed = true;
        return;
    }

    for(uint32_t i = 0; i < count; i++)
    {
        uint16_t    kind, properties;
        uint32_t    fields, underlying;
        uint64_t    size;
        const char *name, *unique;
        dw_cursor   c;

        if(!type_record(r, r->type_begin + i, &kind, &c) || !is_aggregate(kind)) continue;
        if(!read_aggregate(kind, &c, &fields, &properties, &size, &underlying, &name, &unique)) continue;
        if(properties & PROP_FWDREF) continue;

        defs[found++] = (definition){unique ? unique : name, kind, r->type_begin + i};
    }

    qsort(defs, found, sizeof(*defs), compare_definitions);

    for(uint32_t i = 0; i < count && found; i++)
    {
        uint16_t    kind, properties;
        uint32_t    fields, underlying;
        uint64_t    size;
        const char *name, *unique;
        dw_cursor   c;

        if(!type_record(r, r->type_begin + i, &kind, &c) || !is_aggregate(kind)) continue;
        if(!read_aggregate(kind, &c, &fields, &properties, &size, &underlying, &name, &unique)) continue;
        if(!(properties & PROP_FWDREF)) continue;

        definition  key = {unique ? unique : name, kind, 0};
        definition *def = bsearch(&key, defs, found, sizeof(*defs), compare_definitions);

        if(def)
        {
            r->type_map[i]  = r->type_map[def->index - r->type_begin];
            r->type_core[i] = r->type_core[def->index - r->type_begin];
        }
    }

    free(defs);
}

/** The size of a type's values, through its qualifiers and typedefs. */
static uint64_t size_of(const dbg_info *info, uint32_t type)
{
    type = dbg_type_strip(info, type);

    return type == DBG_NONE ? 0 : info->types[type].size;
}

/** Adds the members of the field list @p index, following its continuations, to the type being filled. */
static void read_fields(pdb_reader *r, uint32_t index, const char *owner)
{
    for(int lists = 0; lists < 1024 && index; lists++)
    {
        uint16_t  kind;
        dw_cursor c;

        if(!type_record(r, index, &kind, &c) || kind != LF_FIELDLIST) return;

        index = 0;

        while(dw_left(&c) >= 2 && !c.error)
        {
            if(*c.p >= LF_PAD0)
            {
                dw_skip(&c, *c.p & 0x0F ? *c.p & 0x0F : 1);
                continue;
            }

            uint16_t   leaf   = dw_u16(&c);
            dbg_member member = {.type = DBG_NONE};

            switch(leaf)
            {
                case LF_MEMBER:
                {
                    uint16_t  attributes = dw_u16(&c);
                    uint32_t  type       = dw_u32(&c);
                    uint64_t  offset     = (uint64_t)numeric(&c);
                    uint16_t  bits_kind;
                    dw_cursor bits;

                    member.kind       = DBG_MEMBER_FIELD;
                    member.name       = keep_name(r, &c);
                    member.offset     = offset;
                    member.artificial = attributes & FIELD_COMPGEN;

                    if(type_record(r, type, &bits_kind, &bits) && bits_kind == LF_BITFIELD)
                    {
                        uint32_t base     = dw_u32(&bits);
                        uint8_t  length   = dw_u8(&bits);
                        uint8_t  position = dw_u8(&bits);

                        member.type       = type_of(r, base);
                        member.bit_size   = length;
                        member.bit_offset = (uint32_t)(offset * 8 + position);
                    }
                    else
                        member.type = type_of(r, type);

                    if(!c.error) add_member(r, &member);
                    break;
                }
                case LF_BCLASS:
                    dw_u16(&c);
                    member.kind   = DBG_MEMBER_BASE;
                    member.type   = type_of(r, dw_u32(&c));
                    member.offset = (uint64_t)numeric(&c);

                    if(!c.error) add_member(r, &member);
                    break;
                case LF_VBCLASS:
                case LF_IVBCLASS:
                    dw_u16(&c);
                    member.kind       = DBG_MEMBER_BASE;
                    member.type       = type_of(r, dw_u32(&c));
                    member.is_virtual = true;
                    dw_u32(&c);   // The virtual base pointer's type.
                    numeric(&c);  // Its offset.
                    numeric(&c);  // The base's index in the virtual base table.

                    // An indirect virtual base is a base's: DWARF lists the direct ones.
                    if(!c.error && leaf == LF_VBCLASS) add_member(r, &member);
                    break;
                case LF_ENUMERATE:
                    dw_u16(&c);
                    member.kind  = DBG_MEMBER_ENUMERATOR;
                    member.value = numeric(&c);
                    member.name  = keep_name(r, &c);

                    if(!c.error) add_member(r, &member);
                    break;
                case LF_VFUNCTAB:
                {
                    dw_u16(&c);
                    member.kind       = DBG_MEMBER_FIELD;
                    member.type       = type_of(r, dw_u32(&c));
                    member.artificial = true;

                    char name[128];

                    snprintf(name, sizeof(name), "_vptr$%s", owner ? owner : "");
                    member.name = dbg_info_keep(r->info, name, SIZE_MAX);

                    if(!c.error) add_member(r, &member);
                    break;
                }
                case LF_STMEMBER:
                    dw_u16(&c);
                    dw_u32(&c);
                    dw_cstr(&c);
                    break;
                case LF_METHOD:
                    dw_u16(&c);
                    dw_u32(&c);
                    dw_cstr(&c);
                    break;
                case LF_ONEMETHOD:
                {
                    uint16_t attributes = dw_u16(&c);
                    uint16_t property   = (attributes >> 2) & 7;

                    dw_u32(&c);

                    if(property == METHOD_INTRO || property == METHOD_PUREINT) dw_u32(&c);

                    dw_cstr(&c);
                    break;
                }
                case LF_NESTTYPE:
                    dw_u16(&c);
                    dw_u32(&c);
                    dw_cstr(&c);
                    break;
                case LF_INDEX:
                    dw_u16(&c);
                    index = dw_u32(&c);
                    break;
                default:
                    // A member DEBUG does not know: what follows cannot be found.
                    return;
            }
        }
    }
}

/** Pass two: every type's target, size and members, in the records' order, where each refers to those before it. */
static void fill_types(pdb_reader *r)
{
    dbg_info *info = r->info;

    for(uint32_t index = r->type_begin; index < r->type_end && !r->failed; index++)
    {
        uint16_t  kind;
        dw_cursor c;
        uint32_t  core = r->type_core[index - r->type_begin];

        if(core == DBG_NONE || info->types[core].die != index || !type_record(r, index, &kind, &c)) continue;

        switch(kind)
        {
            case LF_MODIFIER:
                info->types[core].target = type_of(r, dw_u32(&c));
                info->types[core].size   = size_of(info, info->types[core].target);
                break;
            case LF_POINTER:
                info->types[core].target = type_of(r, dw_u32(&c));
                break;
            case LF_PROCEDURE:
            case LF_MFUNCTION:
            {
                uint32_t returns = dw_u32(&c);

                if(kind == LF_MFUNCTION)
                {
                    dw_u32(&c);  // The class.
                    dw_u32(&c);  // this.
                }

                dw_u8(&c);   // The calling convention.
                dw_u8(&c);   // Options.
                dw_u16(&c);  // The count of parameters.

                uint32_t  list = dw_u32(&c);
                uint16_t  list_kind;
                dw_cursor args;

                info->types[core].target       = type_of(r, returns);
                info->types[core].first_member = (uint32_t)info->member_count;

                if(type_record(r, list, &list_kind, &args) && list_kind == LF_ARGLIST)
                {
                    uint32_t count = dw_u32(&args);

                    for(uint32_t i = 0; i < count && !args.error; i++)
                    {
                        uint32_t   arg    = dw_u32(&args);
                        dbg_member member = {.kind = arg ? DBG_MEMBER_PARAMETER : DBG_MEMBER_VARIADIC,
                                             .type = type_of(r, arg)};

                        if(!args.error) add_member(r, &member);
                    }
                }

                info->types[core].member_count = (uint32_t)(info->member_count - info->types[core].first_member);
                break;
            }
            case LF_ARRAY:
            {
                uint32_t element = type_of(r, dw_u32(&c));

                dw_u32(&c);  // The index's type.

                uint64_t size  = (uint64_t)numeric(&c);
                uint64_t each  = size_of(info, element);
                int64_t  count = each ? (int64_t)(size / each) : -1;

                info->types[core].size         = size;
                info->types[core].first_member = (uint32_t)info->member_count;

                dbg_member dimension = {.kind = DBG_MEMBER_DIMENSION, .type = DBG_NONE, .value = count};

                add_member(r, &dimension);

                // An array of arrays is one array of more dimensions, as DWARF has it.
                if(element != DBG_NONE && info->types[element].kind == DBG_TYPE_ARRAY)
                {
                    dbg_type inner = info->types[element];

                    for(uint32_t m = 0; m < inner.member_count; m++)
                    {
                        dbg_member copy = info->members[inner.first_member + m];

                        add_member(r, &copy);
                    }

                    element = inner.target;
                }

                info->types[core].target       = element;
                info->types[core].member_count = (uint32_t)(info->member_count - info->types[core].first_member);
                break;
            }
            case LF_CLASS:
            case LF_STRUCTURE:
            case LF_INTERFACE:
            case LF_UNION:
            case LF_ENUM:
            {
                uint32_t    fields, underlying;
                uint16_t    properties;
                uint64_t    size;
                const char *name, *unique;

                if(!read_aggregate(kind, &c, &fields, &properties, &size, &underlying, &name, &unique)) break;

                info->types[core].first_member = (uint32_t)info->member_count;

                if(kind == LF_ENUM)
                {
                    info->types[core].target = type_of(r, underlying);
                    info->types[core].size   = size_of(info, info->types[core].target);
                }

                if(!(properties & PROP_FWDREF)) read_fields(r, fields, info->types[core].name);

                info->types[core].member_count = (uint32_t)(info->member_count - info->types[core].first_member);
                break;
            }
        }

        // The qualifiers above take the size of what they qualify.
        uint32_t top = r->type_map[index - r->type_begin];

        while(top != DBG_NONE && top != core)
        {
            info->types[top].size = info->types[core].size;
            top                   = info->types[top].target;
        }
    }
}

static void read_types(pdb_reader *r)
{
    if(!index_records(r->tpi, r->tpi_size, &r->type_begin, &r->type_end, &r->type_offsets)) return;

    create_types(r);

    if(!r->failed) fill_types(r);
}

// ----- Lines

/** The model's file of the path @p path, added once. */
static uint32_t file_index(pdb_reader *r, const char *path)
{
    dbg_info *info = r->info;

    for(size_t i = 0; i < info->file_count; i++)
        if(!strcmp(info->files[i], path)) return (uint32_t)i;

    const char *kept = dbg_info_keep(info, path, SIZE_MAX);

    if(!kept || !grow((void **)&info->files, info->file_count, sizeof(*info->files))) return DBG_NONE;

    info->files[info->file_count] = kept;

    return (uint32_t)info->file_count++;
}

/** The model's file of the current module's checksum entry at @p offset, or DBG_NONE. */
static uint32_t module_file(const pdb_reader *r, uint32_t offset)
{
    for(size_t i = 0; i < r->module_file_count; i++)
        if(r->module_files[i].offset == offset) return r->module_files[i].file;

    return DBG_NONE;
}

/** Reads DEBUG_S_FILECHKSMS: the module's files, which become its unit's file table. */
static void read_checksums(pdb_reader *r, dw_cursor c, dbg_unit *unit)
{
    dbg_info *info = r->info;

    unit->first_file = (uint32_t)info->file_map_count;

    while(dw_left(&c) >= 6 && !c.error)
    {
        uint32_t offset = (uint32_t)dw_tell(&c);
        uint32_t name   = dw_u32(&c);
        uint8_t  bytes  = dw_u8(&c);

        dw_u8(&c);  // The kind of checksum.
        dw_skip(&c, bytes);
        dw_skip(&c, (4 - dw_tell(&c) % 4) % 4);

        const char *path = name_at(r, name);
        uint32_t    file = path ? file_index(r, path) : DBG_NONE;

        if(c.error) break;
        if(!grow((void **)&r->module_files, r->module_file_count, sizeof(*r->module_files))) break;
        if(!grow((void **)&info->file_map, info->file_map_count, sizeof(*info->file_map))) break;

        r->module_files[r->module_file_count++] = (file_entry){offset, file};
        info->file_map[info->file_map_count++]  = file;
        unit->file_count++;
    }
}

static bool add_base_row(pdb_reader *r, const dbg_row *row)
{
    if(!grow((void **)&r->base_rows, r->base_row_count, sizeof(*r->base_rows))) return false;

    r->base_rows[r->base_row_count++] = *row;

    return true;
}

static int compare_rows(const void *a, const void *b)
{
    const dbg_row *x = a, *y = b;

    if(x->address != y->address) return x->address < y->address ? -1 : 1;

    // The end of a sequence comes before a row that starts the next one at its address.
    return (y->flags & DBG_ROW_END_SEQUENCE) - (x->flags & DBG_ROW_END_SEQUENCE);
}

/** Reads one DEBUG_S_LINES: a run of code and its lines, from every file, ending in the end of its sequence. */
static void read_lines(pdb_reader *r, dw_cursor c)
{
    uint32_t offset  = dw_u32(&c);
    uint16_t section = dw_u16(&c);
    uint16_t flags   = dw_u16(&c);
    uint32_t size    = dw_u32(&c);
    uint64_t start   = address_of(r, section, offset);
    size_t   first   = r->base_row_count;

    if(c.error || !start) return;

    while(dw_left(&c) >= 12 && !c.error)
    {
        uint32_t  file  = module_file(r, dw_u32(&c));
        uint32_t  count = dw_u32(&c);
        uint32_t  bytes = dw_u32(&c);
        dw_cursor block = c;
        dw_cursor columns;

        if(bytes < 12) break;

        dw_skip(&c, bytes - 12);
        dw_cursor_init(&columns, block.p + count * 8ull,
                       dw_left(&block) > count * 8ull ? dw_left(&block) - count * 8 : 0, 0);

        for(uint32_t i = 0; i < count && !block.error; i++)
        {
            uint32_t at     = dw_u32(&block);
            uint32_t number = dw_u32(&block);
            uint32_t line   = number & 0xFFFFFF;
            dbg_row  row    = {.address = start + at, .file = file, .line = line};

            // Every line is a place for a breakpoint: CodeView's statement bit tells statements from expressions,
            // and clang never sets it.
            if(line == LINE_HIDDEN_1 || line == LINE_HIDDEN_2)
                row.line = 0;
            else
                row.flags |= DBG_ROW_STMT;
            if(flags & LINES_HAVE_COLUMNS)
            {
                row.column = dw_u16(&columns);
                dw_u16(&columns);
            }

            if(!block.error && !add_base_row(r, &row)) return;
        }
    }

    qsort(r->base_rows + first, r->base_row_count - first, sizeof(*r->base_rows), compare_rows);

    dbg_row end = {.address = start + size, .file = DBG_NONE, .flags = DBG_ROW_END_SEQUENCE};

    add_base_row(r, &end);
}

/** Reads DEBUG_S_INLINEELINES: where each function inlined in the module starts. */
static void read_inlinee_lines(pdb_reader *r, dw_cursor c)
{
    uint32_t signature = dw_u32(&c);

    while(dw_left(&c) >= 12 && !c.error)
    {
        uint32_t inlinee = dw_u32(&c);
        uint32_t file    = module_file(r, dw_u32(&c));
        uint32_t line    = dw_u32(&c);

        if(signature == 1) dw_skip(&c, dw_u32(&c) * 4ull);
        if(c.error) break;
        if(!grow((void **)&r->inlinees, r->inlinee_count, sizeof(*r->inlinees))) return;

        r->inlinees[r->inlinee_count++] = (inlinee_entry){inlinee, file, line};
    }
}

/** The line of code at @p address outside the calls inlined there, from the module's own rows. */
static const dbg_row *base_row_at(const pdb_reader *r, uint64_t address)
{
    const dbg_row *best = NULL;

    // The rows are sorted within each sequence: the last row at or before the address in the sequence holding it.
    for(size_t i = 0; i < r->base_row_count; i++)
    {
        const dbg_row *row = &r->base_rows[i];

        if(row->flags & DBG_ROW_END_SEQUENCE)
        {
            if(best && address < row->address) return best->line ? best : NULL;

            best = NULL;
            continue;
        }

        if(row->address <= address) best = row;
    }

    return NULL;
}

/** The line at @p address in the inlined call @p function: one of its lines, or NULL. */
static const segment *segment_at(const pdb_reader *r, uint32_t function, uint64_t address)
{
    for(size_t i = 0; i < r->segment_count; i++)
        if(r->segments[i].function == function && address >= r->segments[i].low && address < r->segments[i].high)
            return &r->segments[i];

    return NULL;
}

/** The deepest inlined call's line at @p address, or NULL. */
static const segment *deepest_segment(const pdb_reader *r, uint64_t address)
{
    const segment *best = NULL;

    for(size_t i = 0; i < r->segment_count; i++)
    {
        const segment *s = &r->segments[i];

        if(address >= s->low && address < s->high && (!best || s->depth >= best->depth)) best = s;
    }

    return best;
}

static int compare_addresses(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    return x < y ? -1 : x > y;
}

static bool add_row(dbg_info *info, const dbg_row *row)
{
    if(!grow((void **)&info->rows, info->row_count, sizeof(*info->rows))) return false;

    info->rows[info->row_count++] = *row;

    return true;
}

/**
 * Writes the module's rows into the model, with the lines of the calls inlined in them where they are, as DWARF has
 * them: at each address where a line or an inlined call starts or ends, the line of the deepest call there, or the
 * module's own.
 */
static void merge_rows(pdb_reader *r)
{
    dbg_info *info  = r->info;
    size_t    first = 0;

    for(size_t end = 0; end < r->base_row_count; end++)
    {
        if(!(r->base_rows[end].flags & DBG_ROW_END_SEQUENCE)) continue;

        uint64_t  low = r->base_rows[first].address, high = r->base_rows[end].address;
        size_t    room = end - first + r->segment_count * 2 + 1, count = 0;
        uint64_t *points = malloc(room * sizeof(*points));

        if(!points) return;

        for(size_t i = first; i < end; i++) points[count++] = r->base_rows[i].address;

        for(size_t i = 0; i < r->segment_count; i++)
        {
            const segment *s = &r->segments[i];

            if(s->low >= low && s->low < high) points[count++] = s->low;
            if(s->high > low && s->high < high) points[count++] = s->high;
        }

        qsort(points, count, sizeof(*points), compare_addresses);

        const dbg_row *base = NULL;
        size_t         next = first;
        dbg_row        last = {.file = DBG_NONE};
        bool           any  = false;

        for(size_t i = 0; i < count; i++)
        {
            uint64_t at = points[i];

            if(i && at == points[i - 1]) continue;

            bool exact = false;

            while(next < end && r->base_rows[next].address <= at)
            {
                exact = r->base_rows[next].address == at;
                base  = &r->base_rows[next++];
            }

            const segment *s = deepest_segment(r, at);
            dbg_row        row;

            if(s)
                row = (dbg_row){.address = at, .file = s->file, .line = s->line, .flags = DBG_ROW_STMT};
            else if(base)
            {
                row         = *base;
                row.address = at;

                if(!exact && any && last.file == row.file && last.line == row.line) continue;
            }
            else
                continue;

            if(s && any && last.file == row.file && last.line == row.line) continue;
            if(!add_row(info, &row)) break;

            last = row;
            any  = true;
        }

        free(points);
        add_row(info, &r->base_rows[end]);
        first = end + 1;
    }
}

typedef struct
{
    uint64_t address;
    size_t   first;
    size_t   count;
} sequence;

static int compare_sequences(const void *a, const void *b)
{
    const sequence *x = a, *y = b;

    return x->address < y->address ? -1 : x->address > y->address;
}

/** Puts the sequences of rows in the order of their addresses, as the queries need them. */
static void sort_sequences(dbg_info *info)
{
    sequence *list  = NULL;
    size_t    count = 0, first = 0;

    for(size_t i = 0; i < info->row_count; i++)
        if(info->rows[i].flags & DBG_ROW_END_SEQUENCE)
        {
            if(!grow((void **)&list, count, sizeof(*list))) break;

            list[count++] = (sequence){info->rows[first].address, first, i + 1 - first};
            first         = i + 1;
        }

    dbg_row *sorted = malloc((info->row_count ? info->row_count : 1) * sizeof(*sorted));

    if(list && sorted)
    {
        size_t at = 0;

        qsort(list, count, sizeof(*list), compare_sequences);

        for(size_t s = 0; s < count; s++)
        {
            memcpy(sorted + at, info->rows + list[s].first, list[s].count * sizeof(*sorted));
            at += list[s].count;
        }

        free(info->rows);
        info->rows      = sorted;
        info->row_count = at;
        sorted          = NULL;
    }

    free(sorted);
    free(list);
}

// ----- Symbols

typedef struct
{
    uint32_t function;   ///< The function or inlined call, or DBG_NONE.
    uint32_t scope;      ///< The scope within it, or DBG_NONE.
    uint32_t procedure;  ///< The outermost function.
    uint64_t start;      ///< The outermost function's first address, which inlined calls' offsets count from.
    uint64_t end;
    uint8_t  local_frame;  ///< DWARF's register the locals are relative to, from S_FRAMEPROC.
    uint8_t  param_frame;  ///< The parameters'.
} nest;

/** DWARF's number of CodeView's x64 register @p reg, or -1 when it has none. */
static int dwarf_register(uint16_t reg)
{
    // RAX, RBX, RCX, RDX, RSI, RDI, RBP, RSP: CodeView's order of the 64-bit registers, from 328.
    static const uint8_t wide[] = {0, 3, 2, 1, 4, 5, 6, 7};
    // EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI: the 32-bit and 16-bit registers' order, from 17 and from 9.
    static const uint8_t x86[]  = {0, 2, 1, 3, 7, 6, 4, 5};

    if(reg >= 328 && reg <= 335) return wide[reg - 328];
    if(reg >= 336 && reg <= 343) return 8 + reg - 336;  // R8 to R15.
    if(reg >= 17 && reg <= 24) return x86[reg - 17];
    if(reg >= 9 && reg <= 16) return x86[reg - 9];
    if(reg >= 1 && reg <= 4) return x86[reg - 1];             // AL, CL, DL, BL.
    if(reg >= 324 && reg <= 327) return 4 + reg - 324;        // SIL, DIL, BPL, SPL.
    if(reg >= 344 && reg <= 367) return 8 + (reg - 344) % 8;  // R8B to R15D.
    if(reg >= 154 && reg <= 161) return 17 + reg - 154;       // XMM0 to XMM7.
    if(reg >= 252 && reg <= 259) return 25 + reg - 252;       // XMM8 to XMM15.
    if(reg == 33) return 16;                                  // RIP.

    return -1;
}

/** The register S_FRAMEPROC's two bits name: none, the stack pointer, the frame pointer or the base pointer. */
static uint8_t frame_register(uint32_t encoded)
{
    static const uint8_t regs[] = {7, 7, 6, 13};

    return regs[encoded & 3];
}

static uint8_t put_uleb(uint8_t *out, uint64_t value)
{
    uint8_t n = 0;

    do
    {
        uint8_t byte = value & 0x7F;

        value >>= 7;
        out[n++] = byte | (value ? 0x80 : 0);
    } while(value);

    return n;
}

static uint8_t put_sleb(uint8_t *out, int64_t value)
{
    uint8_t n = 0;

    for(;;)
    {
        uint8_t byte = value & 0x7F;

        value >>= 7;

        bool done = (value == 0 && !(byte & 0x40)) || (value == -1 && (byte & 0x40));

        out[n++] = byte | (done ? 0 : 0x80);

        if(done) return n;
    }
}

/** DW_OP_bregN offset into @p out: the place @p offset bytes from register @p reg's value. */
static uint8_t register_relative(uint8_t *out, int reg, int64_t offset)
{
    uint8_t n = 0;

    if(reg < 32)
        out[n++] = (uint8_t)(OP_breg0 + reg);
    else
    {
        out[n++] = OP_bregx;
        n += put_uleb(out + n, (uint64_t)reg);
    }

    return n + put_sleb(out + n, offset);
}

/** DW_OP_regN into @p out: in register @p reg. */
static uint8_t in_register(uint8_t *out, int reg)
{
    if(reg < 32)
    {
        out[0] = (uint8_t)(OP_reg0 + reg);
        return 1;
    }

    out[0] = OP_regx;

    return 1 + put_uleb(out + 1, (uint64_t)reg);
}

static bool add_loclist_bytes(pdb_reader *r, const uint8_t *bytes, size_t size)
{
    if(r->loclists_size + size > r->loclists_room)
    {
        size_t bigger = r->loclists_room ? r->loclists_room * 2 : 4096;

        while(bigger < r->loclists_size + size) bigger *= 2;

        uint8_t *data = realloc(r->loclists, bigger);

        if(!data) return false;

        r->loclists      = data;
        r->loclists_room = bigger;
    }

    memcpy(r->loclists + r->loclists_size, bytes, size);
    r->loclists_size += size;

    return true;
}

/** The location of the ranges gathered for a variable: one expression, or a location list. */
static dbg_location make_location(pdb_reader *r, const range_entry *ranges, size_t count, bool whole, uint32_t unit)
{
    dbg_location location = {.kind = DBG_LOCATION_NONE, .unit = unit};

    if(!count) return location;

    if(count == 1 && whole)
    {
        location.kind = DBG_LOCATION_EXPRESSION;
        location.expression =
            (const uint8_t *)dbg_info_keep(r->info, (const char *)ranges[0].expression, ranges[0].size);
        location.size = location.expression ? ranges[0].size : 0;

        if(!location.expression) location.kind = DBG_LOCATION_NONE;

        return location;
    }

    uint64_t offset = r->loclists_size;

    for(size_t i = 0; i < count; i++)
    {
        uint8_t entry[48];
        uint8_t n = 0;

        if(ranges[i].end <= ranges[i].begin) continue;

        entry[n++] = LLE_start_length;
        memcpy(entry + n, &ranges[i].begin, 8);  // DOS64 is little-endian, as DWARF's numbers here.
        n += 8;
        n += put_uleb(entry + n, ranges[i].end - ranges[i].begin);
        n += put_uleb(entry + n, ranges[i].size);
        memcpy(entry + n, ranges[i].expression, ranges[i].size);
        n += ranges[i].size;

        if(!add_loclist_bytes(r, entry, n)) return location;
    }

    uint8_t end = LLE_end;

    if(!add_loclist_bytes(r, &end, 1)) return location;

    location.kind = DBG_LOCATION_LIST;
    location.list = offset;

    return location;
}

/** A variable read from an S_LOCAL and the S_DEFRANGE records after it, until it is complete. */
typedef struct
{
    bool              active;
    const char       *name;
    uint32_t          type;
    dbg_variable_kind kind;
    bool              optimized_out;
    nest              where;
    uint32_t          unit;
    range_entry       ranges[MAX_RANGES];
    size_t            count;
    bool              whole;  ///< One place for the whole function: an expression rather than a list.
} pending_variable;

static void add_variable(pdb_reader *r, const dbg_variable *variable)
{
    dbg_info *info = r->info;

    if(!grow((void **)&info->variables, info->variable_count, sizeof(*info->variables)))
    {
        r->failed = true;
        return;
    }

    info->variables[info->variable_count++] = *variable;
}

static void finish_variable(pdb_reader *r, pending_variable *p)
{
    if(!p->active) return;

    p->active = false;

    dbg_variable v = {.name      = p->name,
                      .kind      = p->kind,
                      .function  = p->where.function,
                      .scope     = p->where.scope,
                      .unit      = p->unit,
                      .decl_file = DBG_NONE,
                      .type      = p->type};

    v.location = p->optimized_out ? (dbg_location){.kind = DBG_LOCATION_NONE, .unit = p->unit}
                                  : make_location(r, p->ranges, p->count, p->whole, p->unit);

    add_variable(r, &v);
}

/** Adds the place of a range of a variable: [begin, end) less its gaps, which follow at the cursor. */
static void add_ranges(pending_variable *p, const uint8_t *expression, uint8_t size, uint64_t begin, uint64_t end,
                       dw_cursor *gaps)
{
    uint64_t at = begin;

    while(dw_left(gaps) >= 4)
    {
        uint64_t gap    = begin + dw_u16(gaps);
        uint64_t length = dw_u16(gaps);

        if(gap > at && p->count < MAX_RANGES)
        {
            p->ranges[p->count] = (range_entry){.begin = at, .end = gap, .size = size};
            memcpy(p->ranges[p->count++].expression, expression, size);
        }

        if(gap + length > at) at = gap + length;
    }

    if(end > at && p->count < MAX_RANGES)
    {
        p->ranges[p->count] = (range_entry){.begin = at, .end = end, .size = size};
        memcpy(p->ranges[p->count++].expression, expression, size);
    }

    p->whole = false;
}

/** A S_DEFRANGE record's place: the range after its first fields. */
static void read_range(pdb_reader *r, pending_variable *p, dw_cursor *c, const uint8_t *expression, uint8_t size)
{
    uint32_t offset  = dw_u32(c);
    uint16_t section = dw_u16(c);
    uint16_t length  = dw_u16(c);
    uint64_t begin   = address_of(r, section, offset);

    if(c->error || !begin) return;

    // The first place of the procedure's own variables, not an inlined call's: where its prologue has put them.
    if(p->where.function != DBG_NONE && p->where.function == p->where.procedure)
    {
        dbg_function *f = &r->info->functions[p->where.function];

        if(begin >= f->entry && (!f->body || begin < f->body)) f->body = begin;
    }

    // One place with no gaps for a variable in memory is an expression, as DWARF writes one.
    bool memory = size && ((expression[0] >= OP_breg0 && expression[0] < OP_breg0 + 32) || expression[0] == OP_bregx);
    bool first  = !p->count;
    bool gaps   = dw_left(c) >= 4;

    add_ranges(p, expression, size, begin, begin + length, c);

    if(first && p->count == 1 && memory && !gaps) p->whole = true;
}

/** Decodes one compressed number of a binary annotation. */
static uint32_t annotation(dw_cursor *c)
{
    uint8_t first = dw_u8(c);

    if(!(first & 0x80)) return first;
    if((first & 0xC0) == 0x80) return (uint32_t)(first & 0x3F) << 8 | dw_u8(c);
    if((first & 0xE0) == 0xC0)
    {
        uint32_t value = (uint32_t)(first & 0x1F) << 24;

        value |= (uint32_t)dw_u8(c) << 16;
        value |= (uint32_t)dw_u8(c) << 8;

        return value | dw_u8(c);
    }

    c->error = true;

    return 0;
}

static int32_t signed_annotation(uint32_t value) { return value & 1 ? -(int32_t)(value >> 1) : (int32_t)(value >> 1); }

static void add_segment(pdb_reader *r, const segment *s)
{
    if(s->high <= s->low) return;
    if(!grow((void **)&r->segments, r->segment_count, sizeof(*r->segments))) return;

    r->segments[r->segment_count++] = *s;
}

/** Reads an inlined call's binary annotations: its ranges, added to the model, and its lines, as segments. */
static uint32_t read_annotations(pdb_reader *r, dw_cursor *c, const nest *parent, uint32_t function, uint32_t file,
                                 uint32_t line, uint16_t depth, uint32_t *range_count)
{
    dbg_info *info   = r->info;
    uint32_t  first  = (uint32_t)info->range_count;
    uint64_t  offset = 0, range_start = 0;
    bool      open = false, have_line = false;
    segment   current = {.function = function, .depth = depth};

    *range_count = 0;

    while(dw_left(c) && !c->error)
    {
        uint32_t op = annotation(c);

        if(op == 0 || c->error) break;

        bool     emit         = false;
        uint64_t close_length = 0;
        bool     close        = false;

        switch(op)
        {
            case BA_CODE_OFFSET:
                offset = annotation(c);
                emit   = true;
                break;
            case BA_CHANGE_CODE_OFFSET_BASE:
                annotation(c);
                break;
            case BA_CHANGE_CODE_OFFSET:
                offset += annotation(c);
                emit = true;
                break;
            case BA_CHANGE_CODE_LENGTH:
                close_length = annotation(c);
                close        = true;
                break;
            case BA_CHANGE_FILE:
                file = module_file(r, annotation(c));
                break;
            case BA_CHANGE_LINE_OFFSET:
                line += signed_annotation(annotation(c));
                break;
            case BA_CHANGE_CODE_OFFSET_AND_LINE:
            {
                uint32_t value = annotation(c);

                line += signed_annotation(value >> 4);
                offset += value & 0xF;
                emit = true;
                break;
            }
            case BA_CHANGE_CODE_LENGTH_AND_OFFSET:
                close_length = annotation(c);
                offset += annotation(c);
                emit  = true;
                close = true;
                break;
            case BA_CHANGE_LINE_END_DELTA:
            case BA_CHANGE_RANGE_KIND:
            case BA_CHANGE_COLUMN_START:
            case BA_CHANGE_COLUMN_END_DELTA:
            case BA_CHANGE_COLUMN_END:
                annotation(c);
                break;
            default:
                c->error = true;
                break;
        }

        if(emit)
        {
            uint64_t at = parent->start + offset;

            if(have_line && open)
            {
                current.high = at;
                add_segment(r, &current);
            }

            if(!open)
            {
                open        = true;
                range_start = at;
            }

            current.low  = at;
            current.file = file;
            current.line = line;
            have_line    = true;
        }

        if(close && open)
        {
            uint64_t end = parent->start + offset + close_length;

            current.high = end;
            add_segment(r, &current);

            if(dbg_info_add_range(info, range_start, end) != DBG_NONE) (*range_count)++;

            offset += close_length;
            open      = false;
            have_line = false;
        }
    }

    if(open && parent->end > range_start)
    {
        current.high = parent->end;
        add_segment(r, &current);

        if(dbg_info_add_range(info, range_start, parent->end) != DBG_NONE) (*range_count)++;
    }

    return first;
}

static uint32_t add_function(pdb_reader *r, const dbg_function *function)
{
    dbg_info *info = r->info;

    if(!grow((void **)&info->functions, info->function_count, sizeof(*info->functions)))
    {
        r->failed = true;
        return DBG_NONE;
    }

    info->functions[info->function_count] = *function;

    return (uint32_t)info->function_count++;
}

static int compare_publics(const void *a, const void *b)
{
    const public_entry *x = a, *y = b;

    return x->address < y->address ? -1 : x->address > y->address;
}

/** The public symbol of a function at @p address, its linkage name, or NULL. */
static const char *public_at(const pdb_reader *r, uint64_t address)
{
    size_t low = 0, high = r->public_count;

    while(low < high)
    {
        size_t mid = (low + high) / 2;

        if(r->publics[mid].address < address)
            low = mid + 1;
        else
            high = mid;
    }

    return low < r->public_count && r->publics[low].address == address ? r->publics[low].name : NULL;
}

/** The name an inlined call shows: its function's, from IPI, with its class or namespace. */
static const char *inlinee_name(pdb_reader *r, uint32_t id, uint32_t *type)
{
    uint16_t  kind;
    dw_cursor c;

    *type = DBG_NONE;

    if(!id_record(r, id, &kind, &c) || (kind != LF_FUNC_ID && kind != LF_MFUNC_ID)) return NULL;

    uint32_t    scope    = dw_u32(&c);
    uint32_t    function = dw_u32(&c);
    const char *name     = dw_cstr(&c);
    const char *prefix   = NULL;

    if(c.error) return NULL;

    // What the function's type returns.
    uint16_t  fkind;
    dw_cursor f;

    if(type_record(r, function, &fkind, &f) && (fkind == LF_PROCEDURE || fkind == LF_MFUNCTION))
        *type = type_of(r, dw_u32(&f));

    if(kind == LF_MFUNC_ID)
    {
        uint32_t owner = type_of(r, scope);

        prefix = owner != DBG_NONE ? r->info->types[owner].qualified_name : NULL;
    }
    else if(scope)
        prefix = string_id(r, scope);

    if(!prefix) return dbg_info_keep(r->info, name, SIZE_MAX);

    size_t length = strlen(prefix) + strlen(name) + 3;
    char  *full   = malloc(length);

    if(!full) return NULL;

    snprintf(full, length, "%s::%s", prefix, name);

    const char *kept = dbg_info_keep(r->info, full, SIZE_MAX);

    free(full);

    return kept;
}

/** The return type of the function type @p index. */
static uint32_t returns_of(pdb_reader *r, uint32_t index)
{
    uint16_t  kind;
    dw_cursor c;

    if(!type_record(r, index, &kind, &c) || (kind != LF_PROCEDURE && kind != LF_MFUNCTION)) return DBG_NONE;

    return type_of(r, dw_u32(&c));
}

static uint32_t add_scope(pdb_reader *r, const dbg_scope *scope)
{
    dbg_info *info = r->info;

    if(!grow((void **)&info->scopes, info->scope_count, sizeof(*info->scopes)))
    {
        r->failed = true;
        return DBG_NONE;
    }

    info->scopes[info->scope_count] = *scope;

    return (uint32_t)info->scope_count++;
}

/** Whether a global or static variable of that name and address is in the model already. */
static bool has_variable(const dbg_info *info, const char *name, uint64_t address)
{
    for(size_t i = 0; i < info->variable_count; i++)
        if(info->variables[i].address == address && info->variables[i].name && name &&
           !strcmp(info->variables[i].name, name))
            return true;

    return false;
}

/** A variable at a fixed address: S_GDATA32 or S_LDATA32. */
static void add_data(pdb_reader *r, dw_cursor *c, dbg_variable_kind kind, const nest *where, uint32_t unit)
{
    uint32_t    type    = dw_u32(c);
    uint32_t    offset  = dw_u32(c);
    uint16_t    section = dw_u16(c);
    const char *name    = dw_cstr(c);
    uint64_t    address = address_of(r, section, offset);

    if(c->error || !address || !*name || has_variable(r->info, name, address)) return;

    uint8_t expression[9] = {OP_addr};

    memcpy(expression + 1, &address, 8);

    dbg_variable v = {.name      = dbg_info_keep(r->info, name, SIZE_MAX),
                      .kind      = kind,
                      .function  = where ? where->function : DBG_NONE,
                      .scope     = where ? where->scope : DBG_NONE,
                      .unit      = unit,
                      .decl_file = DBG_NONE,
                      .address   = address,
                      .type      = type_of(r, type),
                      .die       = 0};

    v.location = (dbg_location){.kind       = DBG_LOCATION_EXPRESSION,
                                .expression = (const uint8_t *)dbg_info_keep(r->info, (const char *)expression, 9),
                                .size       = 9,
                                .unit       = unit};

    if(!v.location.expression) v.location.kind = DBG_LOCATION_NONE;

    add_variable(r, &v);
}

/** The procedure an S_GPROC32 or S_LPROC32 starts: a function of the model. */
static uint32_t read_procedure(pdb_reader *r, dw_cursor *c, uint16_t kind, uint32_t unit, nest *out)
{
    dw_u32(c);  // The parent.
    dw_u32(c);  // The end.
    dw_u32(c);  // The next.

    uint32_t size = dw_u32(c);
    uint32_t body = dw_u32(c);
    dw_u32(c);  // The start of the epilogue.
    uint32_t type    = dw_u32(c);
    uint32_t offset  = dw_u32(c);
    uint16_t section = dw_u16(c);
    dw_u8(c);  // Flags.
    const char *name = dw_cstr(c);
    uint64_t    low  = address_of(r, section, offset);

    if(c->error || !low || !size) return DBG_NONE;

    uint32_t range = dbg_info_add_range(r->info, low, low + size);

    if(range == DBG_NONE) return DBG_NONE;

    dbg_function f = {.name        = dbg_info_keep(r->info, name, SIZE_MAX),
                      .first_range = range,
                      .range_count = 1,
                      .entry       = low,
                      .unit        = unit,
                      .decl_file   = DBG_NONE,
                      .parent      = DBG_NONE,
                      .call_file   = DBG_NONE,
                      .external    = kind == S_GPROC32 || kind == S_GPROC32_ID,
                      .type        = returns_of(r, type)};

    const char *linkage = public_at(r, low);

    f.linkage_name = linkage ? linkage : f.name;
    f.display_name = f.name;

    if(linkage)
    {
        char *text = dbg_demangle(linkage);

        if(text)
        {
            f.display_name = dbg_info_keep(r->info, text, SIZE_MAX);
            free(text);

            if(!f.display_name) f.display_name = f.name;
        }
    }

    // S_FRAMEPROC, which follows, gives the frame base.
    f.frame_base = (dbg_location){.kind = DBG_LOCATION_NONE, .unit = unit};

    *out = (nest){.scope = DBG_NONE, .start = low, .end = low + size, .local_frame = 7, .param_frame = 7};

    out->function  = add_function(r, &f);
    out->procedure = out->function;

    // The end of the prologue, when the compiler gave it.
    if(body && body < size && out->function != DBG_NONE)
        for(size_t i = 0; i < r->base_row_count; i++)
            if(r->base_rows[i].address == low + body && !(r->base_rows[i].flags & DBG_ROW_END_SEQUENCE))
                r->base_rows[i].flags |= DBG_ROW_PROLOGUE_END;

    return out->function;
}

/** The frame base of a function: the register its locals are relative to, as DW_OP_regN. */
static dbg_location frame_base(pdb_reader *r, uint8_t reg, uint32_t unit)
{
    uint8_t      expression[4];
    uint8_t      size     = in_register(expression, reg);
    dbg_location location = {.kind = DBG_LOCATION_EXPRESSION, .size = size, .unit = unit};

    location.expression = (const uint8_t *)dbg_info_keep(r->info, (const char *)expression, size);

    if(!location.expression) location.kind = DBG_LOCATION_NONE;

    return location;
}

/** Reads a module's symbols: its procedures, inlined calls, blocks and variables. */
static void read_symbols(pdb_reader *r, const uint8_t *data, size_t size, uint32_t unit)
{
    dbg_info        *info = r->info;
    nest             stack[MAX_NEST];
    int              depth = 0;
    pending_variable p     = {.active = false};
    dw_cursor        c;

    dw_cursor_init(&c, data, size, 4);

    while(dw_left(&c) >= 4 && !c.error && !r->failed)
    {
        uint16_t  length = dw_u16(&c);
        dw_cursor rec;

        if(length < 2 || length - 2u > dw_left(&c) - 2) break;

        uint16_t kind = dw_u16(&c);

        dw_cursor_init(&rec, c.p, length - 2u, 0);
        dw_skip(&c, length - 2u);

        bool is_range = kind == S_DEFRANGE_REGISTER || kind == S_DEFRANGE_FRAMEPOINTER_REL ||
                        kind == S_DEFRANGE_SUBFIELD_REGISTER || kind == S_DEFRANGE_FP_REL_FULL_SCOPE ||
                        kind == S_DEFRANGE_REGISTER_REL || kind == S_DEFRANGE || kind == S_DEFRANGE_SUBFIELD;

        if(!is_range) finish_variable(r, &p);

        nest *top = depth ? &stack[depth - 1] : NULL;

        switch(kind)
        {
            case S_GPROC32:
            case S_LPROC32:
            case S_GPROC32_ID:
            case S_LPROC32_ID:
            {
                nest n;

                if(depth >= MAX_NEST) break;
                if(read_procedure(r, &rec, kind, unit, &n) == DBG_NONE)
                    n = (nest){.function = DBG_NONE, .scope = DBG_NONE, .procedure = DBG_NONE};

                stack[depth++] = n;
                break;
            }
            case S_THUNK32:
            case S_BLOCK32:
            {
                if(depth >= MAX_NEST) break;

                nest n = top ? *top : (nest){.function = DBG_NONE, .scope = DBG_NONE, .procedure = DBG_NONE};

                if(kind == S_BLOCK32 && top && top->function != DBG_NONE)
                {
                    dw_u32(&rec);  // The parent.
                    dw_u32(&rec);  // The end.

                    uint32_t length_of = dw_u32(&rec);
                    uint32_t offset    = dw_u32(&rec);
                    uint16_t section   = dw_u16(&rec);
                    uint64_t low       = address_of(r, section, offset);
                    uint32_t range     = low && !rec.error ? dbg_info_add_range(info, low, low + length_of) : DBG_NONE;

                    if(range != DBG_NONE)
                    {
                        dbg_scope s = {
                            .function = top->function, .parent = top->scope, .first_range = range, .range_count = 1};

                        n.scope = add_scope(r, &s);
                    }
                }

                stack[depth++] = n;
                break;
            }
            case S_INLINESITE:
            case S_INLINESITE2:
            {
                if(depth >= MAX_NEST) break;

                nest n = top ? *top : (nest){.function = DBG_NONE, .scope = DBG_NONE, .procedure = DBG_NONE};

                dw_u32(&rec);  // The parent.
                dw_u32(&rec);  // The end.

                uint32_t inlinee = dw_u32(&rec);

                if(kind == S_INLINESITE2) dw_u32(&rec);  // Invocations.

                if(top && top->function != DBG_NONE && !rec.error)
                {
                    uint32_t file = DBG_NONE, line = 0, type;

                    for(size_t i = 0; i < r->inlinee_count; i++)
                        if(r->inlinees[i].inlinee == inlinee)
                        {
                            file = r->inlinees[i].file;
                            line = r->inlinees[i].line;
                            break;
                        }

                    uint32_t function = (uint32_t)info->function_count;
                    uint16_t level    = (uint16_t)(info->functions[top->function].depth + 1);
                    uint32_t count;
                    uint32_t first = read_annotations(r, &rec, top, function, file, line, level, &count);

                    if(count)
                    {
                        dbg_function f = {.name        = inlinee_name(r, inlinee, &type),
                                          .first_range = first,
                                          .range_count = count,
                                          .entry       = info->ranges[first].low,
                                          .unit        = unit,
                                          .decl_file   = file,
                                          .decl_line   = line,
                                          .parent      = top->function,
                                          .call_file   = DBG_NONE,
                                          .depth       = level,
                                          .inlined     = true,
                                          .frame_base  = info->functions[top->function].frame_base};

                        f.type         = type;
                        f.display_name = f.name;
                        f.linkage_name = NULL;

                        // Where it was called from: the line of its caller at its first address.
                        if(info->functions[top->function].inlined)
                        {
                            const segment *s = segment_at(r, top->function, f.entry);

                            if(s)
                            {
                                f.call_file = s->file;
                                f.call_line = s->line;
                            }
                        }
                        else
                        {
                            const dbg_row *row = base_row_at(r, f.entry);

                            if(row)
                            {
                                f.call_file = row->file;
                                f.call_line = row->line;
                            }
                        }

                        n.function = add_function(r, &f);
                        n.scope    = DBG_NONE;
                    }
                    else
                        n.function = DBG_NONE;
                }

                stack[depth++] = n;
                break;
            }
            case S_END:
            case S_PROC_ID_END:
            case S_INLINESITE_END:
                if(depth) depth--;
                break;
            case S_FRAMEPROC:
                if(top && top->function != DBG_NONE)
                {
                    dw_skip(&rec, 4 * 5 + 2);

                    uint32_t flags = dw_u32(&rec);

                    if(!rec.error)
                    {
                        top->local_frame                          = frame_register(flags >> 14);
                        top->param_frame                          = frame_register(flags >> 16);
                        info->functions[top->function].frame_base = frame_base(r, top->local_frame, unit);
                    }
                }
                break;
            case S_LOCAL:
            {
                if(!top || top->function == DBG_NONE) break;

                uint32_t type  = dw_u32(&rec);
                uint16_t flags = dw_u16(&rec);

                p = (pending_variable){.active = true,
                                       .name   = keep_name(r, &rec),
                                       .type   = type_of(r, type),
                                       .kind   = flags & LOCAL_PARAMETER ? DBG_VARIABLE_ARGUMENT : DBG_VARIABLE_LOCAL,
                                       .optimized_out = flags & LOCAL_OPTIMIZED_OUT,
                                       .where         = *top,
                                       .unit          = unit};

                if(rec.error) p.active = false;
                break;
            }
            case S_DEFRANGE_FRAMEPOINTER_REL:
            case S_DEFRANGE_FP_REL_FULL_SCOPE:
                if(p.active)
                {
                    int32_t offset = (int32_t)dw_u32(&rec);
                    int     reg    = p.kind == DBG_VARIABLE_ARGUMENT ? p.where.param_frame : p.where.local_frame;
                    uint8_t expression[24];
                    uint8_t size = register_relative(expression, reg, offset);

                    // The frame pointer stays the same along the procedure: the place holds all of it.
                    if(kind == S_DEFRANGE_FP_REL_FULL_SCOPE)
                    {
                        dw_cursor none;

                        dw_cursor_init(&none, NULL, 0, 0);
                        add_ranges(&p, expression, size, p.where.start, p.where.end, &none);

                        if(p.count == 1) p.whole = true;
                    }
                    else
                        read_range(r, &p, &rec, expression, size);
                }
                break;
            case S_DEFRANGE_REGISTER:
                if(p.active)
                {
                    int reg = dwarf_register(dw_u16(&rec));

                    dw_u16(&rec);  // May have no name.

                    if(reg >= 0)
                    {
                        uint8_t expression[8];
                        uint8_t size = in_register(expression, reg);

                        read_range(r, &p, &rec, expression, size);
                    }
                }
                break;
            case S_DEFRANGE_REGISTER_REL:
                if(p.active)
                {
                    int      reg    = dwarf_register(dw_u16(&rec));
                    uint16_t flags  = dw_u16(&rec);
                    int32_t  offset = (int32_t)dw_u32(&rec);

                    // A part of a structure spilled is a piece of it, which DEBUG does not follow.
                    if(reg >= 0 && !(flags & 1) && !(flags >> 4))
                    {
                        uint8_t expression[24];
                        uint8_t size = register_relative(expression, reg, offset);

                        read_range(r, &p, &rec, expression, size);
                    }
                }
                break;
            case S_REGREL32:
            case S_BPREL32:
            case S_REGISTER:
            {
                if(!top || top->function == DBG_NONE) break;

                uint8_t  expression[24];
                uint8_t  size;
                uint32_t type;

                if(kind == S_REGREL32)
                {
                    int32_t offset = (int32_t)dw_u32(&rec);

                    type = dw_u32(&rec);

                    int reg = dwarf_register(dw_u16(&rec));

                    if(reg < 0) break;

                    size = register_relative(expression, reg, offset);
                }
                else if(kind == S_BPREL32)
                {
                    int32_t offset = (int32_t)dw_u32(&rec);

                    type = dw_u32(&rec);
                    size = register_relative(expression, 6, offset);
                }
                else
                {
                    type = dw_u32(&rec);

                    int reg = dwarf_register(dw_u16(&rec));

                    if(reg < 0) break;

                    size = in_register(expression, reg);
                }

                const char *name = keep_name(r, &rec);

                if(rec.error) break;

                dbg_variable v = {.name      = name,
                                  .kind      = DBG_VARIABLE_LOCAL,
                                  .function  = top->function,
                                  .scope     = top->scope,
                                  .unit      = unit,
                                  .decl_file = DBG_NONE,
                                  .type      = type_of(r, type)};

                v.location =
                    (dbg_location){.kind       = DBG_LOCATION_EXPRESSION,
                                   .expression = (const uint8_t *)dbg_info_keep(info, (const char *)expression, size),
                                   .size       = size,
                                   .unit       = unit};

                add_variable(r, &v);
                break;
            }
            case S_LDATA32:
            case S_GDATA32:
                add_data(r, &rec, kind == S_GDATA32 ? DBG_VARIABLE_GLOBAL : DBG_VARIABLE_STATIC, top, unit);
                break;
        }
    }

    finish_variable(r, &p);
}

// ----- Modules

static uint16_t language_of(uint32_t flags)
{
    switch(flags & 0xFF)
    {
        case CV_CFL_C:
            return DW_LANG_C11;
        case CV_CFL_CXX:
            return DW_LANG_C_plus_plus_14;
        default:
            return 0;
    }
}

/** What the module's first records say of it: its language, its compiler, and its source and directory. */
static bool describe_module(pdb_reader *r, const uint8_t *data, size_t size, dbg_unit *unit)
{
    dw_cursor c;
    bool      compiled = false;

    dw_cursor_init(&c, data, size, 4);

    while(dw_left(&c) >= 4)
    {
        uint16_t  length = dw_u16(&c);
        dw_cursor rec;

        if(length < 2 || length - 2u > dw_left(&c) - 2) break;

        uint16_t kind = dw_u16(&c);

        dw_cursor_init(&rec, c.p, length - 2u, 0);
        dw_skip(&c, length - 2u);

        if(kind == S_COMPILE3)
        {
            uint32_t flags = dw_u32(&rec);

            if((flags & 0xFF) == CV_CFL_LINK) return false;

            dw_skip(&rec, 2 + 8 + 8);  // The machine, the front end's version and the back end's.

            unit->language = language_of(flags);
            unit->producer = keep_name(r, &rec);
            compiled       = true;
        }
        else if(kind == S_BUILDINFO)
        {
            uint16_t  info_kind;
            dw_cursor b;

            if(!id_record(r, dw_u32(&rec), &info_kind, &b) || info_kind != LF_BUILDINFO) continue;

            uint16_t count   = dw_u16(&b);
            uint32_t args[3] = {0, 0, 0};

            for(uint16_t a = 0; a < count && a < 3; a++) args[a] = dw_u32(&b);

            const char *directory = string_id(r, args[0]);
            const char *source    = count > 2 ? string_id(r, args[2]) : NULL;

            if(directory && *directory) unit->comp_dir = dbg_info_keep(r->info, directory, SIZE_MAX);
            if(source && *source) unit->name = dbg_info_keep(r->info, source, SIZE_MAX);
        }
    }

    return compiled;
}

/** The unit's address ranges: the module's contributions of code, joined where they touch. */
static void unit_ranges(pdb_reader *r, uint32_t module, dbg_unit *unit)
{
    unit->first_range = (uint32_t)r->info->range_count;

    for(size_t i = 0; i < r->contribution_count; i++)
    {
        const uint8_t *e = r->contributions + i * r->contribution_size;

        if(le16(e + 16) != module || !(le32(e + 12) & SCN_CNT_CODE)) continue;

        uint64_t low = address_of(r, le16(e), le32(e + 4)), high = low + le32(e + 8);

        if(!low || high == low) continue;

        dbg_range *last = unit->range_count ? &r->info->ranges[r->info->range_count - 1] : NULL;

        if(last && last->high == low)
            last->high = high;
        else if(dbg_info_add_range(r->info, low, high) != DBG_NONE)
            unit->range_count++;
    }
}

/** The DWARF unit standing for a module, whose numbers the location lists are read with. */
static void add_dwarf_unit(pdb_reader *r, const dbg_unit *unit)
{
    dwarf *dw = &r->info->dw;

    if(!grow((void **)&dw->units, dw->unit_count, sizeof(*dw->units))) return;

    dw->units[dw->unit_count++] = (dw_unit){.version      = 5,
                                            .type         = 1,
                                            .address_size = 8,
                                            .name         = unit->name,
                                            .comp_dir     = unit->comp_dir,
                                            .producer     = unit->producer,
                                            .language     = unit->language};
}

/** Reads the modules of the DBI's module information: each compiled one a unit, with its lines and symbols. */
static void read_modules(pdb_reader *r, const uint8_t *modules, size_t size)
{
    dbg_info *info = r->info;
    dw_cursor c;

    dw_cursor_init(&c, modules, size, 0);

    for(uint32_t module = 0; dw_left(&c) >= 64 && !r->failed; module++)
    {
        const uint8_t *entry = c.p;

        dw_skip(&c, 64);

        uint16_t    stream  = le16(entry + 34);
        uint32_t    symbols = le32(entry + 36);
        uint32_t    c11     = le32(entry + 40);
        uint32_t    c13     = le32(entry + 44);
        const char *name    = dw_cstr(&c);

        dw_cstr(&c);  // The object file.
        dw_skip(&c, (4 - dw_tell(&c) % 4) % 4);

        if(c.error) break;

        size_t   bytes;
        uint8_t *data = read_stream(r, stream, &bytes);

        if(!data) continue;
        if(symbols > bytes || c11 > bytes - symbols || c13 > bytes - symbols - c11 || symbols < 4)
        {
            free(data);
            continue;
        }

        dbg_unit unit = {.name = NULL};

        if(!describe_module(r, data, symbols, &unit))
        {
            free(data);
            continue;
        }

        if(!unit.name) unit.name = dbg_info_keep(info, name, SIZE_MAX);

        uint32_t index = (uint32_t)info->unit_count;

        r->module_file_count = r->inlinee_count = r->segment_count = r->base_row_count = 0;

        // The files first, which the lines and inlined calls name, then the lines, then the symbols.
        dw_cursor sub;

        for(int pass = 0; pass < 2; pass++)
        {
            dw_cursor_init(&sub, data + symbols + c11, c13, 0);

            while(dw_left(&sub) >= 8 && !sub.error)
            {
                uint32_t  kind   = dw_u32(&sub);
                uint32_t  length = dw_u32(&sub);
                dw_cursor body;

                if(length > dw_left(&sub)) break;

                dw_cursor_init(&body, sub.p, length, 0);
                dw_skip(&sub, length);
                dw_skip(&sub, (4 - dw_tell(&sub) % 4) % 4);

                if(kind & DEBUG_S_IGNORE) continue;
                if(pass == 0 && kind == DEBUG_S_FILECHKSMS) read_checksums(r, body, &unit);
                if(pass == 1 && kind == DEBUG_S_LINES) read_lines(r, body);
                if(pass == 1 && kind == DEBUG_S_INLINEELINES) read_inlinee_lines(r, body);
            }
        }

        // The types are C++'s when a module with source in the program is C++. Every object has a compiler's
        // record, those without debugging information too (as the C library's), which says nothing of the types.
        if(unit.language == DW_LANG_C_plus_plus_14 && r->module_file_count) r->any_cxx = true;

        unit_ranges(r, module, &unit);

        if(!grow((void **)&info->units, info->unit_count, sizeof(*info->units)))
        {
            free(data);
            r->failed = true;
            break;
        }

        info->units[info->unit_count++] = unit;
        add_dwarf_unit(r, &unit);
        read_symbols(r, data, symbols, index);
        merge_rows(r);
        free(data);
    }
}

// ----- Globals and publics

/** The unit whose ranges hold @p address: its module's contributions. */
static uint32_t unit_at(const pdb_reader *r, uint64_t address)
{
    const dbg_info *info = r->info;

    for(size_t u = 0; u < info->unit_count; u++)
        for(uint32_t i = 0; i < info->units[u].range_count; i++)
        {
            const dbg_range *range = &info->ranges[info->units[u].first_range + i];

            if(address >= range->low && address < range->high) return (uint32_t)u;
        }

    return 0;
}

/** Reads the publics of the symbol records, the functions' linkage names. */
static void read_publics(pdb_reader *r, const uint8_t *data, size_t size)
{
    dw_cursor c;

    dw_cursor_init(&c, data, size, 0);

    while(dw_left(&c) >= 4 && !c.error)
    {
        uint16_t  length = dw_u16(&c);
        dw_cursor rec;

        if(length < 2 || length - 2u > dw_left(&c) - 2) break;

        uint16_t kind = dw_u16(&c);

        dw_cursor_init(&rec, c.p, length - 2u, 0);
        dw_skip(&c, length - 2u);

        if(kind != S_PUB32) continue;

        dw_u32(&rec);  // Flags.

        uint32_t    offset  = dw_u32(&rec);
        uint16_t    section = dw_u16(&rec);
        const char *name    = dw_cstr(&rec);
        uint64_t    address = address_of(r, section, offset);

        if(rec.error || !address) continue;
        if(!grow((void **)&r->publics, r->public_count, sizeof(*r->publics))) return;

        const char *kept = dbg_info_keep(r->info, name, SIZE_MAX);

        if(kept) r->publics[r->public_count++] = (public_entry){address, kept};
    }

    if(r->public_count) qsort(r->publics, r->public_count, sizeof(*r->publics), compare_publics);
}

/** Reads the globals of the symbol records: the variables the linker moved there, and the typedefs. */
static void read_globals(pdb_reader *r, const uint8_t *data, size_t size)
{
    dw_cursor c;

    dw_cursor_init(&c, data, size, 0);

    while(dw_left(&c) >= 4 && !c.error && !r->failed)
    {
        uint32_t  at     = (uint32_t)dw_tell(&c);
        uint16_t  length = dw_u16(&c);
        dw_cursor rec;

        if(length < 2 || length - 2u > dw_left(&c) - 2) break;

        uint16_t kind = dw_u16(&c);

        dw_cursor_init(&rec, c.p, length - 2u, 0);
        dw_skip(&c, length - 2u);

        if(kind == S_GDATA32 || kind == S_LDATA32)
        {
            dw_cursor peek = rec;

            dw_u32(&peek);

            uint32_t offset  = dw_u32(&peek);
            uint16_t section = dw_u16(&peek);

            add_data(r, &rec, kind == S_GDATA32 ? DBG_VARIABLE_GLOBAL : DBG_VARIABLE_STATIC, NULL,
                     unit_at(r, address_of(r, section, offset)));
        }
        else if(kind == S_UDT)
        {
            uint32_t    type   = type_of(r, dw_u32(&rec));
            const char *name   = dw_cstr(&rec);
            const char *target = type != DBG_NONE ? r->info->types[type].qualified_name : NULL;

            // A typedef: a name other than the type's own.
            if(rec.error || !*name || (target && !strcmp(target, name))) continue;

            const char *kept = dbg_info_keep(r->info, name, SIZE_MAX);
            dbg_type    t    = {.kind           = DBG_TYPE_TYPEDEF,
                                .name           = kept ? last_component(kept) : NULL,
                                .qualified_name = kept,
                                .size           = type != DBG_NONE ? r->info->types[type].size : 0,
                                .target         = type,
                                .die            = (1ull << 32) | at};

            add_type(r, &t);
        }
    }
}

// ----- The model

static void add_symbols(pdb_reader *r)
{
    dbg_info *info = r->info;

    // The image's exports were read with it: they are read again, after these, and every symbol sorted.
    info->symbol_count = 0;

    for(size_t i = 0; i < info->function_count; i++)
    {
        const dbg_function *f = &info->functions[i];

        if(f->inlined) continue;
        if(!grow((void **)&info->symbols, info->symbol_count, sizeof(*info->symbols))) return;

        const dbg_range *range = &info->ranges[f->first_range];

        info->symbols[info->symbol_count++] = (dbg_symbol){.name    = f->display_name,
                                                           .address = range->low,
                                                           .size    = range->high - range->low,
                                                           .kind    = DBG_SYMBOL_FUNCTION};
    }

    for(size_t i = 0; i < info->variable_count; i++)
    {
        const dbg_variable *v = &info->variables[i];

        if(!v->address) continue;
        if(!grow((void **)&info->symbols, info->symbol_count, sizeof(*info->symbols))) return;

        info->symbols[info->symbol_count++] = (dbg_symbol){
            .name = v->name, .address = v->address, .size = size_of(info, v->type), .kind = DBG_SYMBOL_DATA};
    }

    dbg_info_add_exports(info, &info->pe);
}

static int compare_type_dies(const void *a, const void *b, void *context)
{
    const dbg_type *types = context;
    uint64_t        x = types[*(const uint32_t *)a].die, y = types[*(const uint32_t *)b].die;

    return x < y ? -1 : x > y;
}

/** The types' entries sorted, for dbg_type_at_die(): a CodeView type index finds its type. */
static void sort_types(dbg_info *info)
{
    size_t count = info->type_count;

    info->type_dies  = malloc((count ? count : 1) * sizeof(*info->type_dies));
    info->type_order = malloc((count ? count : 1) * sizeof(*info->type_order));

    if(!info->type_dies || !info->type_order) return;

    for(size_t i = 0; i < count; i++) info->type_order[i] = (uint32_t)i;

    // An insertion sort: the types were made in the order of their indices but for the simple ones.
    for(size_t i = 1; i < count; i++)
        for(size_t k = i; k > 0 && compare_type_dies(&info->type_order[k - 1], &info->type_order[k], info->types) > 0;
            k--)
        {
            uint32_t swap           = info->type_order[k];
            info->type_order[k]     = info->type_order[k - 1];
            info->type_order[k - 1] = swap;
        }

    for(size_t i = 0; i < count; i++) info->type_dies[i] = info->types[info->type_order[i]].die;
}

/** The functions' declarations: the file and line of their first row. */
static void declare_functions(dbg_info *info)
{
    for(size_t i = 0; i < info->function_count; i++)
    {
        dbg_function *f = &info->functions[i];
        dbg_line      line;

        if(f->inlined || !dbg_line_at(info, f->entry, &line)) continue;

        for(size_t file = 0; file < info->file_count; file++)
            if(info->files[file] == line.file) f->decl_file = (uint32_t)file;

        f->decl_line = line.line;
    }
}

/** Reads the DBI stream: the section headers, the contributions, the publics, the globals, then the modules. */
static bool read_dbi(pdb_reader *r, const uint8_t *dbi, size_t size)
{
    if(size < 64) return false;

    uint16_t symbols = le16(dbi + 20);
    int32_t  sizes[7];

    for(int i = 0; i < 6; i++) sizes[i] = (int32_t)le32(dbi + 24 + i * 4);

    sizes[6] = (int32_t)le32(dbi + 48);  // The optional debug header.

    int32_t ec = (int32_t)le32(dbi + 52);
    size_t  at = 64;

    for(int i = 0; i < 6; i++)
        if(sizes[i] < 0) return false;

    if(sizes[6] < 0 || ec < 0) return false;

    // Module information, section contributions, the section map, the files, the type servers, EC, the headers.
    size_t offsets[7], lengths[7] = {(size_t)sizes[0], (size_t)sizes[1], (size_t)sizes[2], (size_t)sizes[3],
                                     (size_t)sizes[4], (size_t)ec,       (size_t)sizes[6]};

    for(int i = 0; i < 7; i++)
    {
        if(lengths[i] > size - at) return false;

        offsets[i] = at;
        at += lengths[i];
    }

    // The section headers, which give each section's address; the image's own when the PDB has none.
    const uint8_t *headers = dbi + offsets[6];
    uint16_t sections = lengths[6] >= (DBI_SECTION_HEADERS + 1) * 2 ? le16(headers + DBI_SECTION_HEADERS * 2) : 0xFFFF;
    size_t   bytes;
    uint8_t *table = read_stream(r, sections, &bytes);

    if(table)
    {
        r->section_count = (uint32_t)(bytes / 40);
        r->section_rva   = calloc(r->section_count ? r->section_count : 1, sizeof(*r->section_rva));

        for(uint32_t i = 0; r->section_rva && i < r->section_count; i++) r->section_rva[i] = le32(table + i * 40 + 12);

        free(table);
    }
    else
    {
        r->section_count = r->info->pe.section_count;
        r->section_rva   = calloc(r->section_count ? r->section_count : 1, sizeof(*r->section_rva));

        for(uint32_t i = 0; r->section_rva && i < r->section_count; i++)
            r->section_rva[i] = r->info->pe.sections[i].virtual_address;
    }

    if(!r->section_rva) return false;

    // The section contributions, whose version gives the size of their entries.
    if(lengths[1] >= 4)
    {
        uint32_t version = le32(dbi + offsets[1]);

        r->contribution_size  = version == SECTION_CONTRIB_V2 ? 32 : 28;
        r->contributions      = (uint8_t *)dbi + offsets[1] + 4;
        r->contribution_count = version == SECTION_CONTRIB_V1 || version == SECTION_CONTRIB_V2
                                    ? (lengths[1] - 4) / r->contribution_size
                                    : 0;
    }

    uint8_t *records = read_stream(r, symbols, &bytes);

    if(records) read_publics(r, records, bytes);

    read_modules(r, dbi + offsets[0], lengths[0]);

    if(records) read_globals(r, records, bytes);

    free(records);

    return true;
}

static bool load(pdb_reader *r)
{
    dbg_info *info = r->info;
    size_t    size;
    uint8_t  *stream = read_stream(r, STREAM_INFO, &size);

    if(!stream || size < 28)
    {
        free(stream);
        return false;
    }

    // Matched by the GUID and the age, never by its name.
    bool     matches = info->pe.has_codeview && le32(stream + 8) == info->pe.age &&
                       !memcmp(stream + 12, info->pe.guid, sizeof(info->pe.guid));
    uint32_t names   = matches ? named_stream(stream, size, "/names") : MSF_NIL;

    free(stream);

    if(!matches) return false;

    r->names = read_stream(r, names, &r->names_size);

    if(r->names && (r->names_size < 12 || le32(r->names) != NAMES_SIGNATURE))
    {
        free(r->names);
        r->names = NULL;
    }

    r->tpi = read_stream(r, STREAM_TPI, &r->tpi_size);
    r->ipi = read_stream(r, STREAM_IPI, &r->ipi_size);

    index_records(r->ipi, r->ipi_size, &r->id_begin, &r->id_end, &r->id_offsets);

    uint8_t *dbi = read_stream(r, STREAM_DBI, &size);

    if(!dbi) return false;

    // What the image had read of itself goes: its exports come again after the PDB's symbols.
    free(info->symbols);
    info->symbols      = NULL;
    info->symbol_count = 0;
    info->has_pdb      = true;

    read_types(r);

    // What a damaged DBI stream lets be read is kept: the model has changed already.
    read_dbi(r, dbi, size);
    free(dbi);

    for(size_t i = 0; i < info->type_count; i++) info->types[i].cxx = r->any_cxx;

    sort_sequences(info);
    declare_functions(info);
    add_symbols(r);
    sort_types(info);

    // The location lists, kept by the model as DWARF 5's .debug_loclists.
    if(r->loclists_size)
    {
        const char *kept = dbg_info_keep(info, (const char *)r->loclists, r->loclists_size);

        info->dw.sections[DW_SECTION_LOCLISTS].data = (const uint8_t *)kept;
        info->dw.sections[DW_SECTION_LOCLISTS].size = kept ? r->loclists_size : 0;
    }

    return true;
}

bool dbg_pdb_load(dbg_info *info, const void *data, size_t size)
{
    pdb_reader r;

    memset(&r, 0, sizeof(r));
    r.info      = info;
    r.file      = data;
    r.file_size = size;

    bool ok = msf_open(&r) && load(&r);

    free(r.directory);
    free(r.stream_blocks);
    free(r.section_rva);
    free(r.names);
    free(r.tpi);
    free(r.type_offsets);
    free(r.type_map);
    free(r.type_core);
    free(r.ipi);
    free(r.id_offsets);
    free(r.publics);
    free(r.loclists);
    free(r.segments);
    free(r.base_rows);
    free(r.module_files);
    free(r.inlinees);

    return ok;
}

bool dbg_pdb_load_file(dbg_info *info, const char *path)
{
    FILE *f = fopen(path, "rb");

    if(!f) return false;

    uint8_t *data = NULL;
    size_t   size = 0, room = 0;

    for(;;)
    {
        if(size == room)
        {
            room            = room ? room * 2 : 65536;
            uint8_t *bigger = realloc(data, room);

            if(!bigger)
            {
                free(data);
                fclose(f);
                return false;
            }

            data = bigger;
        }

        size_t got = fread(data + size, 1, room - size, f);

        size += got;

        if(!got) break;
    }

    fclose(f);

    bool ok = dbg_pdb_load(info, data, size);

    free(data);

    return ok;
}