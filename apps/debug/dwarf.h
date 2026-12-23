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
 * @file dwarf.h
 * @brief DWARF 4 and 5 for DEBUG: the reading primitives, compilation units, abbreviations, attribute forms, strings,
 * address and range tables, and the walk of a unit's tree of entries.
 *
 * The cursor is shared by every reader of DWARF in DEBUG (D379): the line programs, the symbols, the types, the call
 * frame information and the expression evaluator. Values that index a table (strx, addrx, rnglistx, loclistx) are
 * resolved through the unit's bases, so a reader sees strings, addresses and section offsets. Type units and split
 * DWARF (.dwo files) are not read: the SDK makes neither.
 */

#ifndef DOS64_DEBUG_DWARF_H
#define DOS64_DEBUG_DWARF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    // ----- Reading

    /** Bytes read in order. Reading past the end sets error and yields zeros, so a reader checks once at the end. */
    typedef struct
    {
        const uint8_t *start;  ///< The section's first byte: offsets are counted from it.
        const uint8_t *p;
        const uint8_t *end;
        bool           error;
    } dw_cursor;

    /** A cursor over @p size bytes at @p data, at @p offset; past the end it is in error at once. */
    void dw_cursor_init(dw_cursor *c, const uint8_t *data, size_t size, uint64_t offset);

    /** The offset of the next byte from the start. */
    uint64_t dw_tell(const dw_cursor *c);

    /** Bytes left. */
    size_t dw_left(const dw_cursor *c);

    uint8_t  dw_u8(dw_cursor *c);
    uint16_t dw_u16(dw_cursor *c);
    uint32_t dw_u32(dw_cursor *c);
    uint64_t dw_u64(dw_cursor *c);

    /** A little-endian unsigned number of @p bytes bytes, 1 to 8. */
    uint64_t dw_uint(dw_cursor *c, unsigned bytes);

    uint64_t dw_uleb(dw_cursor *c);
    int64_t  dw_sleb(dw_cursor *c);

    /** An offset of 4 bytes, or of 8 in 64-bit DWARF. */
    uint64_t dw_offset(dw_cursor *c, bool is64);

    /** A NUL-terminated string, or "" and an error when it does not end in the data. */
    const char *dw_cstr(dw_cursor *c);

    /** Skips @p bytes bytes. */
    void dw_skip(dw_cursor *c, uint64_t bytes);

    /**
     * An initial length: the unit's length after it, setting @p is64 for 64-bit DWARF. The end it gives is checked
     * against the data.
     */
    uint64_t dw_initial_length(dw_cursor *c, bool *is64);

    // ----- Sections

    typedef enum
    {
        DW_SECTION_INFO,
        DW_SECTION_ABBREV,
        DW_SECTION_STR,
        DW_SECTION_LINE_STR,
        DW_SECTION_STR_OFFSETS,
        DW_SECTION_ADDR,
        DW_SECTION_RNGLISTS,
        DW_SECTION_RANGES,
        DW_SECTION_LINE,
        DW_SECTION_LOCLISTS,
        DW_SECTION_LOC,
        DW_SECTION_FRAME,
        DW_SECTION_EH_FRAME,
        DW_SECTION_COUNT
    } dw_section_id;

    typedef struct
    {
        const uint8_t *data;
        size_t         size;
        uint64_t       address;  ///< Where it is in the image as linked; .eh_frame's pointers are relative to it.
    } dw_section;

    /** The name of section @p id in a PE32+ file: ".debug_info" and so on. */
    const char *dw_section_name(dw_section_id id);

    // ----- Abbreviations, units and entries

    typedef struct
    {
        uint16_t name;
        uint16_t form;
        int64_t  implicit;  ///< DW_FORM_implicit_const's value.
    } dw_attr_spec;

    typedef struct
    {
        uint64_t code;
        uint16_t tag;
        bool     children;
        uint32_t first;  ///< Its first attribute in the table's specs.
        uint32_t count;
    } dw_abbrev;

    typedef struct
    {
        uint64_t      offset;  ///< In .debug_abbrev.
        dw_abbrev    *list;
        size_t        count;
        dw_attr_spec *specs;
        size_t        spec_count;
        bool          sequential;  ///< Codes 1, 2, 3...: an abbreviation is found by its index.
    } dw_abbrevs;

    typedef struct
    {
        uint64_t    offset;      ///< The unit's header in .debug_info.
        uint64_t    end;         ///< The next unit's offset.
        uint64_t    die_offset;  ///< Its first entry.
        uint16_t    version;
        uint8_t     type;  ///< DW_UT_compile and so on; DWARF 4's units are DW_UT_compile.
        uint8_t     address_size;
        bool        is64;
        uint64_t    str_offsets_base;
        uint64_t    addr_base;
        uint64_t    rnglists_base;
        uint64_t    loclists_base;
        uint64_t    base_address;  ///< The unit entry's DW_AT_low_pc, where ranges and location lists start from.
        bool        has_lines;
        uint64_t    stmt_list;  ///< Its line program's offset in .debug_line.
        const char *name;
        const char *comp_dir;
        const char *producer;
        uint16_t    language;
        dw_abbrevs *abbrevs;
    } dw_unit;

    typedef struct
    {
        dw_section   sections[DW_SECTION_COUNT];
        dw_unit     *units;
        size_t       unit_count;
        dw_abbrevs **tables;
        size_t       table_count;
    } dwarf;

    typedef enum
    {
        DW_CLASS_NONE,
        DW_CLASS_ADDRESS,    ///< u: an address, addrx resolved.
        DW_CLASS_CONSTANT,   ///< u, and s as the same bits: data1 to data8, udata, implicit_const.
        DW_CLASS_SIGNED,     ///< s: sdata, and implicit_const's.
        DW_CLASS_STRING,     ///< str.
        DW_CLASS_REFERENCE,  ///< u: an entry's offset in .debug_info, from the section's start.
        DW_CLASS_BLOCK,      ///< block and size: blocks, exprloc and data16.
        DW_CLASS_FLAG,       ///< u: 0 or 1.
        DW_CLASS_OFFSET,     ///< u: an offset into another section, rnglistx and loclistx resolved.
        DW_CLASS_SIGNATURE,  ///< u: a type unit's signature (not followed).
    } dw_class;

    typedef struct
    {
        uint16_t       name;
        uint16_t       form;
        dw_class       cls;
        uint64_t       u;
        int64_t        s;
        const char    *str;
        const uint8_t *block;
        size_t         size;
    } dw_value;

    typedef struct
    {
        dw_unit         *unit;
        uint64_t         offset;  ///< In .debug_info.
        uint16_t         tag;     ///< 0 for the entry that ends a list of children.
        bool             children;
        const dw_abbrev *abbrev;
        uint64_t         attributes;  ///< Its attributes' offset.
        uint64_t         next;        ///< The offset after its attributes: its first child, or what follows it.
    } dw_die;

    /**
     * Reads the units of the sections in @p sections, which must stay in memory, with their abbreviations and their
     * unit entries' attributes. False when none could be read; a damaged unit ends the list.
     */
    bool dwarf_open(dwarf *dw, const dw_section sections[DW_SECTION_COUNT]);

    void dwarf_close(dwarf *dw);

    /** The unit holding the entry at @p offset in .debug_info, or NULL. */
    dw_unit *dwarf_unit_at(const dwarf *dw, uint64_t offset);

    /** Reads the entry at @p offset of @p unit. False when it is damaged or outside the unit. */
    bool dwarf_die_at(const dwarf *dw, dw_unit *unit, uint64_t offset, dw_die *die);

    /** The unit's own entry. */
    bool dwarf_unit_die(const dwarf *dw, dw_unit *unit, dw_die *die);

    /** Reads attribute @p name of @p die into @p value. False when it has none or it cannot be read. */
    bool dwarf_attr(const dwarf *dw, const dw_die *die, uint16_t name, dw_value *value);

    /** Calls @p visit for each attribute of @p die, in order, until it returns false. */
    bool dwarf_attrs(const dwarf *dw, const dw_die *die, bool (*visit)(const dw_value *value, void *context),
                     void *context);

    /** The string of attribute @p name, or NULL. */
    const char *dwarf_attr_string(const dwarf *dw, const dw_die *die, uint16_t name);

    /** The unsigned value of attribute @p name, or @p otherwise. */
    uint64_t dwarf_attr_uint(const dwarf *dw, const dw_die *die, uint16_t name, uint64_t otherwise);

    /** The entry attribute @p name refers to, which may be in another unit. */
    bool dwarf_attr_die(const dwarf *dw, const dw_die *die, uint16_t name, dw_die *target);

    /** The entry after @p die and all its children, at the same depth; its tag is 0 at the end of the list. */
    bool dwarf_sibling(const dwarf *dw, const dw_die *die, dw_die *sibling);

    /** A walk through a unit's entries in order, with their depth below the unit's entry, which is at 0. */
    typedef struct
    {
        const dwarf *dw;
        dw_unit     *unit;
        uint64_t     offset;
        int          depth;
    } dw_walk;

    void dwarf_walk_start(dw_walk *walk, const dwarf *dw, dw_unit *unit);

    /** The next entry and its depth, skipping the entries that end lists. False at the unit's end or on damage. */
    bool dwarf_walk_next(dw_walk *walk, dw_die *die, int *depth);

    /** An address range, [low, high). */
    typedef struct
    {
        uint64_t low;
        uint64_t high;
    } dw_range;

    /**
     * The address ranges of @p die, from DW_AT_low_pc and DW_AT_high_pc or DW_AT_ranges, up to @p max in @p out. The
     * number it has, which may be more than @p max; 0 for none.
     */
    size_t dwarf_ranges(const dwarf *dw, const dw_die *die, dw_range *out, size_t max);

    /** The ranges of the list at @p offset in .debug_rnglists (DWARF 5) or .debug_ranges (DWARF 4). */
    size_t dwarf_range_list(const dwarf *dw, const dw_unit *unit, uint64_t offset, dw_range *out, size_t max);

    /**
     * The expression that applies at @p address in the location list at @p offset in .debug_loclists (DWARF 5) or
     * .debug_loc (DWARF 4). False when none does.
     */
    bool dwarf_location_at(const dwarf *dw, const dw_unit *unit, uint64_t offset, uint64_t address,
                           const uint8_t **expression, size_t *size);

    /**
     * Reads a value of @p form at @p c, for @p unit, as an entry's attribute would be read: the line programs' headers
     * use it for their directories and files. @p implicit is DW_FORM_implicit_const's value.
     */
    bool dwarf_read_form(const dwarf *dw, const dw_unit *unit, dw_cursor *c, uint16_t form, int64_t implicit,
                         dw_value *value);

    /** The address of entry @p index of the unit's table in .debug_addr. */
    bool dwarf_address(const dwarf *dw, const dw_unit *unit, uint64_t index, uint64_t *address);

    /** The string of entry @p index of the unit's table in .debug_str_offsets. */
    const char *dwarf_string_index(const dwarf *dw, const dw_unit *unit, uint64_t index);

    // ----- Constants

    enum
    {
        DW_UT_compile       = 0x01,
        DW_UT_type          = 0x02,
        DW_UT_partial       = 0x03,
        DW_UT_skeleton      = 0x04,
        DW_UT_split_compile = 0x05,
        DW_UT_split_type    = 0x06,
    };

    enum
    {
        DW_TAG_array_type             = 0x01,
        DW_TAG_class_type             = 0x02,
        DW_TAG_entry_point            = 0x03,
        DW_TAG_enumeration_type       = 0x04,
        DW_TAG_formal_parameter       = 0x05,
        DW_TAG_imported_declaration   = 0x08,
        DW_TAG_label                  = 0x0a,
        DW_TAG_lexical_block          = 0x0b,
        DW_TAG_member                 = 0x0d,
        DW_TAG_pointer_type           = 0x0f,
        DW_TAG_reference_type         = 0x10,
        DW_TAG_compile_unit           = 0x11,
        DW_TAG_structure_type         = 0x13,
        DW_TAG_subroutine_type        = 0x15,
        DW_TAG_typedef                = 0x16,
        DW_TAG_union_type             = 0x17,
        DW_TAG_unspecified_parameters = 0x18,
        DW_TAG_variant                = 0x19,
        DW_TAG_inheritance            = 0x1c,
        DW_TAG_inlined_subroutine     = 0x1d,
        DW_TAG_ptr_to_member_type     = 0x1f,
        DW_TAG_subrange_type          = 0x21,
        DW_TAG_base_type              = 0x24,
        DW_TAG_const_type             = 0x26,
        DW_TAG_enumerator             = 0x28,
        DW_TAG_subprogram             = 0x2e,
        DW_TAG_template_type_param    = 0x2f,
        DW_TAG_template_value_param   = 0x30,
        DW_TAG_variable               = 0x34,
        DW_TAG_volatile_type          = 0x35,
        DW_TAG_restrict_type          = 0x37,
        DW_TAG_namespace              = 0x39,
        DW_TAG_imported_module        = 0x3a,
        DW_TAG_unspecified_type       = 0x3b,
        DW_TAG_partial_unit           = 0x3c,
        DW_TAG_imported_unit          = 0x3d,
        DW_TAG_rvalue_reference_type  = 0x42,
        DW_TAG_atomic_type            = 0x47,
        DW_TAG_call_site              = 0x48,
        DW_TAG_call_site_parameter    = 0x49,
        DW_TAG_skeleton_unit          = 0x4a,
        DW_TAG_GNU_call_site          = 0x4109,
    };

    enum
    {
        DW_AT_sibling              = 0x01,
        DW_AT_location             = 0x02,
        DW_AT_name                 = 0x03,
        DW_AT_byte_size            = 0x0b,
        DW_AT_stmt_list            = 0x10,
        DW_AT_low_pc               = 0x11,
        DW_AT_high_pc              = 0x12,
        DW_AT_language             = 0x13,
        DW_AT_comp_dir             = 0x1b,
        DW_AT_const_value          = 0x1c,
        DW_AT_inline               = 0x20,
        DW_AT_producer             = 0x25,
        DW_AT_prototyped           = 0x27,
        DW_AT_lower_bound          = 0x22,
        DW_AT_count                = 0x37,
        DW_AT_upper_bound          = 0x2f,
        DW_AT_abstract_origin      = 0x31,
        DW_AT_accessibility        = 0x32,
        DW_AT_artificial           = 0x34,
        DW_AT_data_member_location = 0x38,
        DW_AT_decl_file            = 0x3a,
        DW_AT_decl_line            = 0x3b,
        DW_AT_declaration          = 0x3c,
        DW_AT_encoding             = 0x3e,
        DW_AT_external             = 0x3f,
        DW_AT_frame_base           = 0x40,
        DW_AT_specification        = 0x47,
        DW_AT_type                 = 0x49,
        DW_AT_ranges               = 0x55,
        DW_AT_data_bit_offset      = 0x6b,
        DW_AT_bit_size             = 0x0d,
        DW_AT_call_column          = 0x57,
        DW_AT_call_file            = 0x58,
        DW_AT_call_line            = 0x59,
        DW_AT_entry_pc             = 0x52,
        DW_AT_linkage_name         = 0x6e,
        DW_AT_main_subprogram      = 0x6a,
        DW_AT_str_offsets_base     = 0x72,
        DW_AT_addr_base            = 0x73,
        DW_AT_rnglists_base        = 0x74,
        DW_AT_loclists_base        = 0x8c,
        DW_AT_bit_offset           = 0x0c,
        DW_AT_containing_type      = 0x1d,
        DW_AT_virtuality           = 0x4c,
        DW_AT_enum_class           = 0x6d,
        DW_AT_MIPS_linkage_name    = 0x2007,
    };

    enum
    {
        DW_FORM_addr           = 0x01,
        DW_FORM_block2         = 0x03,
        DW_FORM_block4         = 0x04,
        DW_FORM_data2          = 0x05,
        DW_FORM_data4          = 0x06,
        DW_FORM_data8          = 0x07,
        DW_FORM_string         = 0x08,
        DW_FORM_block          = 0x09,
        DW_FORM_block1         = 0x0a,
        DW_FORM_data1          = 0x0b,
        DW_FORM_flag           = 0x0c,
        DW_FORM_sdata          = 0x0d,
        DW_FORM_strp           = 0x0e,
        DW_FORM_udata          = 0x0f,
        DW_FORM_ref_addr       = 0x10,
        DW_FORM_ref1           = 0x11,
        DW_FORM_ref2           = 0x12,
        DW_FORM_ref4           = 0x13,
        DW_FORM_ref8           = 0x14,
        DW_FORM_ref_udata      = 0x15,
        DW_FORM_indirect       = 0x16,
        DW_FORM_sec_offset     = 0x17,
        DW_FORM_exprloc        = 0x18,
        DW_FORM_flag_present   = 0x19,
        DW_FORM_strx           = 0x1a,
        DW_FORM_addrx          = 0x1b,
        DW_FORM_ref_sup4       = 0x1c,
        DW_FORM_strp_sup       = 0x1d,
        DW_FORM_data16         = 0x1e,
        DW_FORM_line_strp      = 0x1f,
        DW_FORM_ref_sig8       = 0x20,
        DW_FORM_implicit_const = 0x21,
        DW_FORM_loclistx       = 0x22,
        DW_FORM_rnglistx       = 0x23,
        DW_FORM_ref_sup8       = 0x24,
        DW_FORM_strx1          = 0x25,
        DW_FORM_strx2          = 0x26,
        DW_FORM_strx3          = 0x27,
        DW_FORM_strx4          = 0x28,
        DW_FORM_addrx1         = 0x29,
        DW_FORM_addrx2         = 0x2a,
        DW_FORM_addrx3         = 0x2b,
        DW_FORM_addrx4         = 0x2c,
    };

    enum
    {
        DW_LANG_C89            = 0x01,
        DW_LANG_C              = 0x02,
        DW_LANG_C_plus_plus    = 0x04,
        DW_LANG_C99            = 0x0c,
        DW_LANG_C_plus_plus_11 = 0x1a,
        DW_LANG_C11            = 0x1d,
        DW_LANG_C_plus_plus_14 = 0x21,
        DW_LANG_C17            = 0x2c,
        DW_LANG_C_plus_plus_17 = 0x2a,
        DW_LANG_C_plus_plus_20 = 0x2b,
        DW_LANG_Mips_Assembler = 0x8001,
    };

    enum
    {
        DW_INL_not_inlined          = 0,
        DW_INL_inlined              = 1,
        DW_INL_declared_not_inlined = 2,
        DW_INL_declared_inlined     = 3,
    };

#ifdef __cplusplus
}
#endif

#endif