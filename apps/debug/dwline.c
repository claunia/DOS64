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
 * @file dwline.c
 * @brief DWARF 4 and 5 line programs read into DEBUG's model: the rows from addresses to files and lines, with their
 * statement, prologue and epilogue marks, and the queries from an address to its line and from a line to its
 * addresses.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "dbginfo.h"

enum
{
    DW_LNS_copy               = 1,
    DW_LNS_advance_pc         = 2,
    DW_LNS_advance_line       = 3,
    DW_LNS_set_file           = 4,
    DW_LNS_set_column         = 5,
    DW_LNS_negate_stmt        = 6,
    DW_LNS_set_basic_block    = 7,
    DW_LNS_const_add_pc       = 8,
    DW_LNS_fixed_advance_pc   = 9,
    DW_LNS_set_prologue_end   = 10,
    DW_LNS_set_epilogue_begin = 11,
    DW_LNS_set_isa            = 12,
    DW_LNE_end_sequence       = 1,
    DW_LNE_set_address        = 2,
    DW_LNE_define_file        = 3,
    DW_LNE_set_discriminator  = 4,
    DW_LNCT_path              = 1,
    DW_LNCT_directory_index   = 2,
};

#define MAX_FORMATS 16

/** A run of rows of one sequence, before the sequences are put in order of their addresses. */
typedef struct
{
    size_t   first;
    size_t   count;
    uint64_t address;
} sequence;

typedef struct
{
    dbg_info *info;
    dbg_row  *rows;  ///< The rows as read, sequence after sequence.
    size_t    row_count;
    sequence *sequences;
    size_t    sequence_count;
} reading;

static bool grow(void **array, size_t count, size_t size)
{
    if(count && (count & (count - 1))) return true;

    void *bigger = realloc(*array, (count ? count * 2 : 64) * size);

    if(!bigger) return false;

    *array = bigger;

    return true;
}

static bool is_separator(char c) { return c == '/' || c == '\\'; }

static bool is_absolute(const char *path)
{ return is_separator(path[0]) || (isalpha((unsigned char)path[0]) && path[1] == ':'); }

/** @p directory and @p name joined, with the slash @p directory uses. */
static const char *join(dbg_info *info, const char *directory, const char *name)
{
    if(!directory || !*directory || is_absolute(name)) return dbg_info_keep(info, name, SIZE_MAX);

    size_t length    = strlen(directory);
    char   separator = strchr(directory, '\\') && !strchr(directory, '/') ? '\\' : '/';
    size_t total     = length + 1 + strlen(name);
    char  *path      = malloc(total + 1);

    if(!path) return NULL;

    memcpy(path, directory, length);

    if(!is_separator(directory[length - 1])) path[length++] = separator;

    strcpy(path + length, name);

    const char *kept = dbg_info_keep(info, path, SIZE_MAX);

    free(path);

    return kept;
}

/** The model's file of path @p path, added when it is new. */
static uint32_t file_index(dbg_info *info, const char *path)
{
    if(!path) return DBG_NONE;

    for(size_t i = 0; i < info->file_count; i++)
        if(!strcmp(info->files[i], path)) return (uint32_t)i;

    if(!grow((void **)&info->files, info->file_count, sizeof(*info->files))) return DBG_NONE;

    info->files[info->file_count] = path;

    return (uint32_t)info->file_count++;
}

static bool map_file(dbg_info *info, uint32_t file)
{
    if(!grow((void **)&info->file_map, info->file_map_count, sizeof(*info->file_map))) return false;

    info->file_map[info->file_map_count++] = file;

    return true;
}

typedef struct
{
    uint16_t content;
    uint16_t form;
} entry_format;

/** DWARF 5's entry formats: a count, then pairs of content type and form. */
static size_t read_formats(dw_cursor *c, entry_format *formats)
{
    size_t count = dw_u8(c);

    for(size_t i = 0; i < count; i++)
    {
        uint16_t content = (uint16_t)dw_uleb(c), form = (uint16_t)dw_uleb(c);

        if(i < MAX_FORMATS) formats[i] = (entry_format){content, form};
    }

    if(count > MAX_FORMATS) c->error = true;

    return count;
}

/** One entry of DWARF 5's directory or file table: its path and directory index. */
static bool read_entry(const dwarf *dw, const dw_unit *unit, dw_cursor *c, const entry_format *formats,
                       size_t format_count, const char **path, uint64_t *directory)
{
    *path      = NULL;
    *directory = 0;

    for(size_t f = 0; f < format_count; f++)
    {
        dw_value v;

        if(!dwarf_read_form(dw, unit, c, formats[f].form, 0, &v)) return false;

        if(formats[f].content == DW_LNCT_path && v.cls == DW_CLASS_STRING)
            *path = v.str;
        else if(formats[f].content == DW_LNCT_directory_index)
            *directory = v.u;
    }

    return true;
}

static bool add_row(reading *r, const dbg_row *row)
{
    if(!grow((void **)&r->rows, r->row_count, sizeof(*r->rows))) return false;

    r->rows[r->row_count++] = *row;

    return true;
}

static void end_sequence(reading *r, size_t first)
{
    if(r->row_count == first) return;
    if(!grow((void **)&r->sequences, r->sequence_count, sizeof(*r->sequences))) return;

    r->sequences[r->sequence_count++] = (sequence){first, r->row_count - first, r->rows[first].address};
}

static void read_program(reading *r, uint32_t unit_index)
{
    dbg_info      *info = r->info;
    const dwarf   *dw   = &info->dw;
    const dw_unit *unit = &dw->units[unit_index];
    dbg_unit      *m    = &info->units[unit_index];
    dw_cursor      c;
    bool           is64;

    m->first_file = (uint32_t)info->file_map_count;
    m->file_count = 0;

    dw_cursor_init(&c, dw->sections[DW_SECTION_LINE].data, dw->sections[DW_SECTION_LINE].size, unit->stmt_list);

    uint64_t length = dw_initial_length(&c, &is64);
    uint64_t end    = dw_tell(&c) + length;

    if(c.error) return;

    // The program ends where its length says.
    c.end = c.start + end;

    uint16_t version      = dw_u16(&c);
    uint8_t  address_size = unit->address_size;

    if(version >= 5)
    {
        address_size = dw_u8(&c);
        dw_u8(&c);  // segment_selector_size
    }

    uint64_t header_length   = dw_offset(&c, is64);
    uint64_t program         = dw_tell(&c) + header_length;
    uint8_t  min_length      = dw_u8(&c);
    uint8_t  max_ops         = version >= 4 ? dw_u8(&c) : 1;
    bool     default_is_stmt = dw_u8(&c) != 0;
    int8_t   line_base       = (int8_t)dw_u8(&c);
    uint8_t  line_range      = dw_u8(&c);
    uint8_t  opcode_base     = dw_u8(&c);
    uint8_t  lengths[256]    = {0};

    (void)max_ops;

    for(unsigned i = 1; i < opcode_base; i++) lengths[i] = dw_u8(&c);

    if(c.error || version < 2 || version > 5 || !line_range || (address_size != 4 && address_size != 8)) return;

    // The files: DWARF 5 numbers them from 0, the first being the unit's; DWARF 4 from 1, with 0 the unit's.
    const char *directories[256];
    size_t      directory_count = 0;

    if(version >= 5)
    {
        entry_format formats[MAX_FORMATS];
        size_t       format_count = read_formats(&c, formats);
        uint64_t     count        = dw_uleb(&c);

        for(uint64_t i = 0; i < count && !c.error; i++)
        {
            const char *path;
            uint64_t    unused;

            if(!read_entry(dw, unit, &c, formats, format_count, &path, &unused)) return;

            // The first directory is the unit's; the others may be relative to it.
            if(!path) path = "";

            if(directory_count == 256) continue;

            if(!i)
                directories[directory_count++] = *path ? path : unit->comp_dir;
            else
                directories[directory_count++] = is_absolute(path) ? path : join(info, directories[0], path);
        }

        format_count = read_formats(&c, formats);
        count        = dw_uleb(&c);

        for(uint64_t i = 0; i < count && !c.error; i++)
        {
            const char *path;
            uint64_t    directory;

            if(!read_entry(dw, unit, &c, formats, format_count, &path, &directory)) return;

            const char *dir = directory < directory_count ? directories[directory] : NULL;

            if(map_file(info, path ? file_index(info, join(info, dir, path)) : DBG_NONE)) m->file_count++;
        }
    }
    else
    {
        directories[directory_count++] = unit->comp_dir;

        for(;;)
        {
            const char *path = dw_cstr(&c);

            if(!*path || c.error) break;

            if(directory_count < 256)
                directories[directory_count++] = is_absolute(path) ? path : join(info, unit->comp_dir, path);
        }

        // File 0 is the unit's own.
        if(map_file(info, unit->name ? file_index(info, join(info, unit->comp_dir, unit->name)) : DBG_NONE))
            m->file_count++;

        for(;;)
        {
            const char *path = dw_cstr(&c);

            if(!*path || c.error) break;

            uint64_t directory = dw_uleb(&c);

            dw_uleb(&c);  // modification time
            dw_uleb(&c);  // length

            const char *dir = directory < directory_count ? directories[directory] : NULL;

            if(map_file(info, file_index(info, join(info, dir, path)))) m->file_count++;
        }
    }

    if(c.error || program > end) return;

    dw_skip(&c, program - dw_tell(&c));

    // The state machine (DWARF 5, 6.2.2).
    uint64_t address = 0;
    uint64_t file    = 1;
    uint64_t line    = 1;
    uint64_t column  = 0;
    bool     is_stmt = default_is_stmt;
    uint8_t  flags   = 0;
    size_t   first   = r->row_count;

    while(dw_left(&c) && !c.error)
    {
        uint8_t opcode = dw_u8(&c);
        bool    emit   = false;

        if(opcode >= opcode_base)
        {
            unsigned adjusted = (unsigned)(opcode - opcode_base);

            address += (uint64_t)(adjusted / line_range) * min_length;
            line += (uint64_t)(int64_t)(line_base + (int)(adjusted % line_range));
            emit = true;
        }
        else if(opcode == 0)
        {
            uint64_t size  = dw_uleb(&c);
            uint64_t start = dw_tell(&c);
            uint8_t  sub   = dw_u8(&c);

            if(sub == DW_LNE_end_sequence)
            {
                dbg_row row = {address, dbg_unit_file(info, unit_index, file), (uint32_t)line, (uint16_t)column,
                               (uint8_t)(flags | DBG_ROW_END_SEQUENCE | (is_stmt ? DBG_ROW_STMT : 0))};

                add_row(r, &row);
                end_sequence(r, first);
                first   = r->row_count;
                address = 0;
                file    = 1;
                line    = 1;
                column  = 0;
                is_stmt = default_is_stmt;
                flags   = 0;
            }
            else if(sub == DW_LNE_set_address)
                address = dw_uint(&c, address_size);

            // DW_LNE_define_file and set_discriminator, and others, are skipped by their size.
            if(size) dw_skip(&c, start + size - dw_tell(&c));
        }
        else
            switch(opcode)
            {
                case DW_LNS_copy:
                    emit = true;
                    break;
                case DW_LNS_advance_pc:
                    address += dw_uleb(&c) * min_length;
                    break;
                case DW_LNS_advance_line:
                    line += (uint64_t)dw_sleb(&c);
                    break;
                case DW_LNS_set_file:
                    file = dw_uleb(&c);
                    break;
                case DW_LNS_set_column:
                    column = dw_uleb(&c);
                    break;
                case DW_LNS_negate_stmt:
                    is_stmt = !is_stmt;
                    break;
                case DW_LNS_set_basic_block:
                    flags |= DBG_ROW_BASIC_BLOCK;
                    break;
                case DW_LNS_const_add_pc:
                    address += (uint64_t)((255 - opcode_base) / line_range) * min_length;
                    break;
                case DW_LNS_fixed_advance_pc:
                    address += dw_u16(&c);
                    break;
                case DW_LNS_set_prologue_end:
                    flags |= DBG_ROW_PROLOGUE_END;
                    break;
                case DW_LNS_set_epilogue_begin:
                    flags |= DBG_ROW_EPILOGUE_BEGIN;
                    break;
                default:
                    // DW_LNS_set_isa, and opcodes of later versions: their operands are ULEB128s.
                    for(unsigned i = 0; i < lengths[opcode]; i++) dw_uleb(&c);
                    break;
            }

        if(emit)
        {
            dbg_row row = {address, dbg_unit_file(info, unit_index, file), (uint32_t)line, (uint16_t)column,
                           (uint8_t)(flags | (is_stmt ? DBG_ROW_STMT : 0))};

            add_row(r, &row);
            flags = 0;
        }
    }

    // A program cut short ends its last sequence where it stopped.
    end_sequence(r, first);
}

static int compare_sequences(const void *a, const void *b)
{
    const sequence *x = a, *y = b;

    if(x->address != y->address) return x->address < y->address ? -1 : 1;

    return x->first < y->first ? -1 : x->first > y->first;
}

bool dbg_dwarf_lines(dbg_info *info)
{
    reading r = {.info = info};

    for(size_t u = 0; u < info->dw.unit_count; u++)
    {
        if(info->dw.units[u].has_lines)
            read_program(&r, (uint32_t)u);
        else
            info->units[u].first_file = (uint32_t)info->file_map_count;
    }

    if(r.sequence_count) qsort(r.sequences, r.sequence_count, sizeof(*r.sequences), compare_sequences);

    info->rows      = malloc((r.row_count ? r.row_count : 1) * sizeof(*info->rows));
    info->row_count = 0;

    if(info->rows)
        for(size_t s = 0; s < r.sequence_count; s++)
        {
            // Code the linker discarded keeps its rows at address 0, below every image.
            if(r.sequences[s].address < info->image_base) continue;

            memcpy(info->rows + info->row_count, r.rows + r.sequences[s].first,
                   r.sequences[s].count * sizeof(*info->rows));
            info->row_count += r.sequences[s].count;
        }

    free(r.rows);
    free(r.sequences);

    return info->rows != NULL;
}

// ----- Queries

/** The index of the last row at or before @p address, or SIZE_MAX. */
static size_t row_at(const dbg_info *info, uint64_t address)
{
    size_t low = 0, high = info->row_count;

    while(low < high)
    {
        size_t mid = (low + high) / 2;

        if(info->rows[mid].address <= address)
            low = mid + 1;
        else
            high = mid;
    }

    return low ? low - 1 : SIZE_MAX;
}

bool dbg_line_at(const dbg_info *info, uint64_t address, dbg_line *line)
{
    size_t i = row_at(info, address);

    if(i == SIZE_MAX) return false;

    const dbg_row *row = &info->rows[i];

    // The end of a sequence is the address after its code.
    if(row->flags & DBG_ROW_END_SEQUENCE || !row->line) return false;

    line->address = row->address;
    line->file    = row->file != DBG_NONE ? info->files[row->file] : NULL;
    line->line    = row->line;
    line->column  = row->column;
    line->flags   = row->flags;

    return true;
}

/** Whether @p path ends in @p name, a whole name or more, in any case, with either slash. */
static bool path_matches(const char *path, const char *name)
{
    size_t p = strlen(path), n = strlen(name);

    if(!n || n > p) return false;

    for(size_t i = 1; i <= n; i++)
    {
        char a = path[p - i], b = name[n - i];

        if(is_separator(a) && is_separator(b)) continue;
        if(toupper((unsigned char)a) != toupper((unsigned char)b)) return false;
    }

    return n == p || is_separator(path[p - n - 1]) || is_separator(name[0]);
}

const char *dbg_file_named(const dbg_info *info, const char *name)
{
    for(size_t f = 0; f < info->file_count; f++)
        if(path_matches(info->files[f], name)) return info->files[f];

    return NULL;
}

static int compare_addresses(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;

    return x < y ? -1 : x > y;
}

size_t dbg_line_addresses(const dbg_info *info, const char *file, uint32_t line, uint64_t *out, size_t max,
                          uint32_t *found)
{
    bool    *matches = calloc(info->file_count ? info->file_count : 1, sizeof(*matches));
    uint32_t best    = 0;
    size_t   count   = 0;

    if(!matches) return 0;

    for(size_t f = 0; f < info->file_count; f++) matches[f] = path_matches(info->files[f], file);

    // The line itself, or the first after it that has code.
    for(size_t i = 0; i < info->row_count; i++)
    {
        const dbg_row *row = &info->rows[i];

        if(row->file == DBG_NONE || !matches[row->file] || row->flags & DBG_ROW_END_SEQUENCE) continue;
        if(!(row->flags & DBG_ROW_STMT) || row->line < line) continue;
        if(!best || row->line < best) best = row->line;
    }

    // Each run of rows of that line starts a place for a breakpoint.
    for(size_t i = 0; best && i < info->row_count; i++)
    {
        const dbg_row *row = &info->rows[i];

        if(row->file == DBG_NONE || !matches[row->file] || row->line != best || !(row->flags & DBG_ROW_STMT)) continue;
        if(row->flags & DBG_ROW_END_SEQUENCE) continue;

        const dbg_row *previous = i ? &info->rows[i - 1] : NULL;

        if(previous && !(previous->flags & DBG_ROW_END_SEQUENCE) && previous->line == best &&
           previous->file == row->file)
            continue;

        bool seen = false;

        for(size_t k = 0; k < count && k < max; k++) seen |= out[k] == row->address;

        if(seen) continue;
        if(count < max) out[count] = row->address;

        count++;
    }

    free(matches);

    if(count) qsort(out, count < max ? count : max, sizeof(*out), compare_addresses);
    if(found) *found = best;

    return count;
}