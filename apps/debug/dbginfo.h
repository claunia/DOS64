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
 * @file dbginfo.h
 * @brief The debugging information of one image as DEBUG holds it, whatever format it came from (D379).
 *
 * Every reader fills this model: DWARF's (dwline.c, dwsym.c, dwtype.c) and CodeView's (pdb.c). Addresses are the
 * image's as linked, at its preferred base; DEBUG adds the difference to where it was loaded. Indices into the
 * model's arrays count from 0, and DBG_NONE marks none. Locations stay DWARF expressions or location lists, which
 * dwexpr.c evaluates; CodeView's are written as DWARF ones: a model read from a PDB has its location lists in
 * DWARF 5's form in dw.sections[DW_SECTION_LOCLISTS], and a unit of DWARF 5 in dw.units for each of its units, so
 * that a list is read the same way whatever it came from. Its entries' "die" are then CodeView's type indices.
 */

#ifndef DOS64_DEBUG_DBGINFO_H
#define DOS64_DEBUG_DBGINFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dwarf.h"
#include "pefile.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define DBG_NONE UINT32_MAX

    typedef struct
    {
        uint64_t low;   ///< First address.
        uint64_t high;  ///< The address after the last.
    } dbg_range;

    typedef struct
    {
        const char *name;  ///< As the compiler was given it.
        const char *comp_dir;
        const char *producer;
        uint16_t    language;  ///< DW_LANG_*.
        uint32_t    first_range;
        uint32_t    range_count;
        uint32_t    first_file;  ///< Its file table, in the model's file_map: the unit's file numbers to files.
        uint32_t    file_count;
        uint64_t    die;  ///< Its entry's offset in .debug_info.
    } dbg_unit;

    enum
    {
        DBG_ROW_STMT           = 0x01,  ///< A place for a breakpoint on the line.
        DBG_ROW_PROLOGUE_END   = 0x02,  ///< Where the function's body starts.
        DBG_ROW_EPILOGUE_BEGIN = 0x04,
        DBG_ROW_END_SEQUENCE   = 0x08,  ///< The address after a run of code: no line.
        DBG_ROW_BASIC_BLOCK    = 0x10,
    };

    typedef struct
    {
        uint64_t address;
        uint32_t file;  ///< Index in the model's files, or DBG_NONE.
        uint32_t line;  ///< 0 for code of no line.
        uint16_t column;
        uint8_t  flags;  ///< DBG_ROW_*.
    } dbg_row;

    typedef enum
    {
        DBG_LOCATION_NONE,  ///< Optimised away, or unknown.
        DBG_LOCATION_EXPRESSION,
        DBG_LOCATION_LIST,
    } dbg_location_kind;

    typedef struct
    {
        dbg_location_kind kind;
        const uint8_t    *expression;  ///< DBG_LOCATION_EXPRESSION: its bytes.
        size_t            size;
        uint64_t          list;  ///< DBG_LOCATION_LIST: its offset in .debug_loclists or .debug_loc.
        uint32_t          unit;  ///< The unit whose bases the list and the expression take.
    } dbg_location;

    typedef struct
    {
        const char  *name;          ///< Its name in the source, or NULL.
        const char  *linkage_name;  ///< The symbol's name, mangled in C++, or NULL.
        const char  *display_name;  ///< The name to show: demangled and qualified in C++, else the name.
        uint32_t     first_range;
        uint32_t     range_count;
        uint64_t     entry;  ///< Its entry: DW_AT_entry_pc, or its first range's start.
        uint64_t     body;   ///< Where its own variables are first in place, from CodeView's ranges; 0 when unknown.
        uint32_t     unit;
        uint32_t     decl_file;  ///< Index in the files, or DBG_NONE.
        uint32_t     decl_line;
        uint32_t     parent;  ///< For an inlined call, the function it was inlined into; else DBG_NONE.
        uint32_t     call_file;
        uint32_t     call_line;
        uint32_t     call_column;
        uint16_t     depth;  ///< 0 for a function, 1 and more for calls inlined into it.
        bool         inlined;
        bool         external;
        dbg_location frame_base;
        uint64_t     type_die;  ///< Its return type's entry, 0 for none.
        uint32_t     type;      ///< Its return type in the types, DBG_NONE for void.
        uint64_t     die;
    } dbg_function;

    typedef struct
    {
        uint32_t function;  ///< The function or inlined call holding it.
        uint32_t parent;    ///< The scope holding it, or DBG_NONE.
        uint32_t first_range;
        uint32_t range_count;
    } dbg_scope;

    typedef enum
    {
        DBG_VARIABLE_GLOBAL,  ///< Seen by other units.
        DBG_VARIABLE_STATIC,  ///< A file's, or a function's static.
        DBG_VARIABLE_ARGUMENT,
        DBG_VARIABLE_LOCAL,
    } dbg_variable_kind;

    typedef struct
    {
        const char       *name;
        const char       *linkage_name;
        dbg_variable_kind kind;
        uint32_t          function;  ///< The function or inlined call holding it, or DBG_NONE.
        uint32_t          scope;     ///< The scope holding it, or DBG_NONE.
        uint32_t          unit;
        uint32_t          decl_file;
        uint32_t          decl_line;
        dbg_location      location;
        uint64_t          address;  ///< For a global or static at a fixed address (DW_OP_addr), else 0.
        uint64_t          type_die;
        uint32_t          type;  ///< Index in the types once read, or DBG_NONE.
        uint64_t          die;
    } dbg_variable;

    typedef enum
    {
        DBG_TYPE_BASE,         ///< int, char, double, bool...: its encoding says which.
        DBG_TYPE_UNSPECIFIED,  ///< void as C++ names it, decltype(nullptr).
        DBG_TYPE_TYPEDEF,
        DBG_TYPE_CONST,
        DBG_TYPE_VOLATILE,
        DBG_TYPE_RESTRICT,
        DBG_TYPE_ATOMIC,
        DBG_TYPE_POINTER,
        DBG_TYPE_REFERENCE,
        DBG_TYPE_RVALUE_REFERENCE,
        DBG_TYPE_POINTER_TO_MEMBER,
        DBG_TYPE_ARRAY,  ///< Its members are its dimensions.
        DBG_TYPE_ENUMERATION,
        DBG_TYPE_STRUCTURE,
        DBG_TYPE_UNION,
        DBG_TYPE_CLASS,
        DBG_TYPE_FUNCTION,  ///< Its target is what it returns, its members its parameters.
    } dbg_type_kind;

    typedef enum
    {
        DBG_MEMBER_FIELD,
        DBG_MEMBER_BASE,  ///< A base class.
        DBG_MEMBER_ENUMERATOR,
        DBG_MEMBER_DIMENSION,  ///< An array's: value is its count of elements, -1 when unknown.
        DBG_MEMBER_PARAMETER,
        DBG_MEMBER_VARIADIC,  ///< A function's "...".
        DBG_MEMBER_TEMPLATE_TYPE,
        DBG_MEMBER_TEMPLATE_VALUE,
    } dbg_member_kind;

    typedef struct
    {
        dbg_member_kind kind;
        const char     *name;
        uint32_t        type;        ///< Index in the types, or DBG_NONE (void, or none).
        uint64_t        offset;      ///< A field's or base's offset in bytes; a bit field's storage starts there.
        uint32_t        bit_offset;  ///< A bit field's first bit from the structure's start.
        uint16_t        bit_size;    ///< A bit field's width, 0 for other fields.
        int64_t         value;       ///< An enumerator's or template value's value, a dimension's count.
        bool            is_virtual;  ///< A virtual base.
        bool            artificial;  ///< Made by the compiler, as a vtable pointer.
    } dbg_member;

    enum
    {
        DW_ATE_address       = 0x01,
        DW_ATE_boolean       = 0x02,
        DW_ATE_float         = 0x04,
        DW_ATE_signed        = 0x05,
        DW_ATE_signed_char   = 0x06,
        DW_ATE_unsigned      = 0x07,
        DW_ATE_unsigned_char = 0x08,
        DW_ATE_UTF           = 0x10,
    };

    typedef struct
    {
        dbg_type_kind kind;
        const char   *name;            ///< As declared: "point", "buffer<long, 4>"; NULL for none.
        const char   *qualified_name;  ///< With its namespaces and classes: "shapes::buffer<long, 4>".
        uint64_t      size;            ///< In bytes, 0 when unknown.
        uint32_t      target;          ///< What it qualifies, names or points to, its elements; DBG_NONE for void.
        uint16_t      encoding;        ///< A base type's DW_ATE_*.
        uint32_t      first_member;
        uint32_t      member_count;
        bool          declaration;  ///< Declared, not defined here.
        bool          cxx;          ///< From C++: its name needs no struct, union or enum before it.
        uint64_t      die;
    } dbg_type;

    typedef enum
    {
        DBG_SYMBOL_FUNCTION,
        DBG_SYMBOL_DATA,
        DBG_SYMBOL_EXPORT,  ///< From the export table: no debugging information says what it is.
    } dbg_symbol_kind;

    typedef struct
    {
        const char     *name;
        uint64_t        address;
        uint64_t        size;  ///< 0 when unknown.
        dbg_symbol_kind kind;
        uint32_t        ordinal;  ///< For an export.
    } dbg_symbol;

    /** A string kept by the model: joined paths and demangled names. */
    typedef struct dbg_string_block dbg_string_block;

    typedef struct
    {
        pefile        pe;  ///< The file the information came from: the image, or its debug file.
        uint64_t      image_base;
        bool          has_dwarf;
        bool          has_pdb;  ///< Read from a PDB beside the image (pdb.c), the image being pe.
        dwarf         dw;
        dbg_unit     *units;
        size_t        unit_count;
        const char  **files;  ///< Full paths, each once.
        size_t        file_count;
        uint32_t     *file_map;  ///< Each unit's file numbers to files.
        size_t        file_map_count;
        dbg_row      *rows;  ///< Sorted by address, each sequence ending with DBG_ROW_END_SEQUENCE.
        size_t        row_count;
        dbg_range    *ranges;
        size_t        range_count;
        dbg_function *functions;
        size_t        function_count;
        dbg_scope    *scopes;
        size_t        scope_count;
        dbg_variable *variables;
        size_t        variable_count;
        dbg_symbol   *symbols;  ///< Sorted by address.
        size_t        symbol_count;
        dbg_type     *types;
        size_t        type_count;
        dbg_member   *members;
        size_t        member_count;
        uint64_t     *type_dies;  ///< The types' entries' offsets, sorted, beside type_order.
        uint32_t     *type_order;

        dbg_string_block *strings;
        void             *owned;  ///< The file's bytes, when the model read them.
    } dbg_info;

    /** A source position. */
    typedef struct
    {
        uint64_t    address;  ///< Where the row for it starts.
        const char *file;     ///< The full path, or NULL.
        uint32_t    line;
        uint16_t    column;
        uint8_t     flags;
    } dbg_line;

    // ----- Loading

    /**
     * Reads the debugging information in the PE32+ file @p data of @p size bytes, which must stay in memory while the
     * model is used: its DWARF, and its exports. False when it is no PE32+ file; a file without DWARF still gives its
     * exports.
     */
    bool dbg_info_load(dbg_info *info, const void *data, size_t size);

    /** Reads the file at @p path with dbg_info_load(), and keeps its bytes until dbg_info_free(). */
    bool dbg_info_load_file(dbg_info *info, const char *path);

    /** Adds the exports of @p image, the program or DLL a debug file was split from, as symbols. */
    void dbg_info_add_exports(dbg_info *info, const pefile *image);

    void dbg_info_free(dbg_info *info);

    /** Keeps a copy of @p text of @p length bytes (or all of it with SIZE_MAX) in the model. NULL without memory. */
    const char *dbg_info_keep(dbg_info *info, const char *text, size_t length);

    /** Adds a range to the model; the index of the first range of a run. */
    uint32_t dbg_info_add_range(dbg_info *info, uint64_t low, uint64_t high);

    // ----- Readers, filled by dbg_info_load()

    /** Reads every unit's line program into the rows and files (dwline.c). */
    bool dbg_dwarf_lines(dbg_info *info);

    /** Reads every unit's functions, inlined calls, scopes and variables (dwsym.c). */
    bool dbg_dwarf_symbols(dbg_info *info);

    /** Reads every unit's types, and gives the functions and variables theirs (dwtype.c). */
    bool dbg_dwarf_types(dbg_info *info);

    /**
     * Reads the PDB file in @p data of @p size bytes into @p info, which holds the image it was made for, as
     * dbg_info_load() read it: its lines, functions, inlined calls, scopes, variables and types (pdb.c), and the
     * image's exports again. The PDB's bytes may be freed afterwards. False, and @p info unchanged, when it is no PDB
     * or its GUID and age, in its info stream, are not the image's.
     */
    bool dbg_pdb_load(dbg_info *info, const void *data, size_t size);

    /** Reads the PDB file at @p path with dbg_pdb_load(). */
    bool dbg_pdb_load_file(dbg_info *info, const char *path);

    /** The model's file for file number @p number of unit @p unit, or DBG_NONE. */
    uint32_t dbg_unit_file(const dbg_info *info, uint32_t unit, uint64_t number);

    // ----- Queries

    /** The source position of @p address: the row holding it. False for an address of no line. */
    bool dbg_line_at(const dbg_info *info, uint64_t address, dbg_line *line);

    /**
     * The addresses where line @p line of the file @p file starts, its statements' first rows, up to @p max in @p out;
     * a file is named by its path or by its end, as "hello.c" or "src\hello.c", in any case and with either slash.
     * When the line has no code, the next line that has is taken, and given in @p found. The number found.
     */
    size_t dbg_line_addresses(const dbg_info *info, const char *file, uint32_t line, uint64_t *out, size_t max,
                              uint32_t *found);

    /** The model's full path of the file @p name, named as dbg_line_addresses() takes it; NULL when it has none. */
    const char *dbg_file_named(const dbg_info *info, const char *name);

    /** The innermost function or inlined call holding @p address, or NULL. */
    const dbg_function *dbg_function_at(const dbg_info *info, uint64_t address);

    /** The function named @p name: its name, its linkage name or its name as shown. Not an inlined call. */
    const dbg_function *dbg_function_named(const dbg_info *info, const char *name);

    /**
     * Where a breakpoint on @p function goes: the end of its prologue, as the line table marks it; else its second
     * line; else, for a function on one line, where its variables are first in place, as CodeView's ranges give it.
     */
    uint64_t dbg_function_body(const dbg_info *info, const dbg_function *function);

    /** Whether @p function's ranges hold @p address. */
    bool dbg_function_holds(const dbg_info *info, const dbg_function *function, uint64_t address);

    /** The global or static variable named @p name, or NULL. */
    const dbg_variable *dbg_variable_named(const dbg_info *info, const char *name);

    /** The symbol at or before @p address within its size, or the nearest before when its size is unknown. */
    const dbg_symbol *dbg_symbol_at(const dbg_info *info, uint64_t address);

    /** The type of the entry at @p die in .debug_info, or DBG_NONE. */
    uint32_t dbg_type_at_die(const dbg_info *info, uint64_t die);

    /** The type named @p name, defined rather than only declared when it is both, or DBG_NONE. */
    uint32_t dbg_type_named(const dbg_info *info, const char *name);

    /** A type skipping its typedefs and qualifiers: what its values are. */
    uint32_t dbg_type_strip(const dbg_info *info, uint32_t type);

    /**
     * Writes @p type as C or C++ writes it into @p out, of @p size bytes, with @p name declared of it when not NULL:
     * "const char [6]", "int (*)(int)", "const point_t *a". The number of characters it needed.
     */
    size_t dbg_type_text(const dbg_info *info, uint32_t type, const char *name, char *out, size_t size);

    /** The index of @p function in the model. */
    uint32_t dbg_function_index(const dbg_info *info, const dbg_function *function);

#ifdef __cplusplus
}
#endif

#endif