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
 * @file cfi.c
 * @brief The call frame information's entries, pointer encodings and CFA programs, and the unwinder.
 *
 * Written from the DWARF 4 and 5 specifications (section 6.4) and the Linux Standard Base's description of .eh_frame
 * and .eh_frame_hdr. DW_CFA_remember_state keeps the CFA's rule with the registers', as compilers expect when they
 * restore it after an epilogue in the middle of a function. Registers past XMM15 (x87, MMX, flags, segments) may have
 * rules, which are read and dropped: nothing DEBUG shows is unwound through them.
 */

#include "cfi.h"

#include <stdlib.h>
#include <string.h>

// DW_EH_PE_*: the pointer encodings of .eh_frame.
enum
{
    PE_ABSPTR   = 0x00,
    PE_ULEB128  = 0x01,
    PE_UDATA2   = 0x02,
    PE_UDATA4   = 0x03,
    PE_UDATA8   = 0x04,
    PE_SLEB128  = 0x09,
    PE_SDATA2   = 0x0A,
    PE_SDATA4   = 0x0B,
    PE_SDATA8   = 0x0C,
    PE_PCREL    = 0x10,
    PE_TEXTREL  = 0x20,
    PE_DATAREL  = 0x30,
    PE_FUNCREL  = 0x40,
    PE_ALIGNED  = 0x50,
    PE_INDIRECT = 0x80,
    PE_OMIT     = 0xFF,
};

// DW_CFA_*.
enum
{
    CFA_ADVANCE_LOC            = 0x40,
    CFA_OFFSET                 = 0x80,
    CFA_RESTORE                = 0xC0,
    CFA_NOP                    = 0x00,
    CFA_SET_LOC                = 0x01,
    CFA_ADVANCE_LOC1           = 0x02,
    CFA_ADVANCE_LOC2           = 0x03,
    CFA_ADVANCE_LOC4           = 0x04,
    CFA_OFFSET_EXTENDED        = 0x05,
    CFA_RESTORE_EXTENDED       = 0x06,
    CFA_UNDEFINED              = 0x07,
    CFA_SAME_VALUE             = 0x08,
    CFA_REGISTER               = 0x09,
    CFA_REMEMBER_STATE         = 0x0A,
    CFA_RESTORE_STATE          = 0x0B,
    CFA_DEF_CFA                = 0x0C,
    CFA_DEF_CFA_REGISTER       = 0x0D,
    CFA_DEF_CFA_OFFSET         = 0x0E,
    CFA_DEF_CFA_EXPRESSION     = 0x0F,
    CFA_EXPRESSION             = 0x10,
    CFA_OFFSET_EXTENDED_SF     = 0x11,
    CFA_DEF_CFA_SF             = 0x12,
    CFA_DEF_CFA_OFFSET_SF      = 0x13,
    CFA_VAL_OFFSET             = 0x14,
    CFA_VAL_OFFSET_SF          = 0x15,
    CFA_VAL_EXPRESSION         = 0x16,
    CFA_MIPS_ADVANCE_LOC8      = 0x1D,
    CFA_GNU_ARGS_SIZE          = 0x2E,
    CFA_GNU_NEGATIVE_OFFSET_EX = 0x2F,
    CFA_LLVM_DEF_ASPACE_CFA    = 0x30,
};

#define STATE_DEPTH 16
#define OVERLAP_MAX 8  // FDEs before the one found looked at, should an earlier one be longer

void cfi_regs_set(cfi_regs *regs, unsigned reg, uint64_t value)
{
    if(reg >= CFI_REGS) return;
    memset(regs->value[reg], 0, 16);
    for(unsigned i = 0; i < 8; i++) regs->value[reg][i] = (uint8_t)(value >> (8 * i));
    regs->known |= 1ull << reg;
}

bool cfi_regs_get(const cfi_regs *regs, unsigned reg, uint64_t *value)
{
    if(reg >= CFI_REGS || !(regs->known & (1ull << reg))) return false;
    *value = 0;
    for(unsigned i = 0; i < 8; i++) *value |= (uint64_t)regs->value[reg][i] << (8 * i);
    return true;
}

static bool read_u64_at(const cfi_table *table, uint64_t address, uint64_t *value)
{
    uint8_t bytes[8];
    if(!table->read_memory || !table->read_memory(table->user, address, bytes, 8)) return false;
    *value = 0;
    for(unsigned i = 0; i < 8; i++) *value |= (uint64_t)bytes[i] << (8 * i);
    return true;
}

// Reads an encoded pointer at r, whose data start at section_address in the program.
static cfi_status read_pointer(const cfi_table *table, dwreader *r, uint8_t encoding, uint64_t section_address,
                               uint64_t func_base, uint64_t *value)
{
    if(encoding == PE_OMIT)
    {
        *value = 0;
        return CFI_OK;
    }
    uint64_t at = section_address + dwreader_offset(r), v;
    if((encoding & 0x70) == PE_ALIGNED)
    {
        size_t misaligned = (size_t)(at % 8);
        if(misaligned) dwreader_skip(r, 8 - misaligned);
        at = section_address + dwreader_offset(r);
    }
    switch(encoding & 0x0F)
    {
        case PE_ABSPTR:
            v = dwreader_u64(r);
            break;
        case PE_ULEB128:
            v = dwreader_uleb(r);
            break;
        case PE_UDATA2:
            v = dwreader_u16(r);
            break;
        case PE_UDATA4:
            v = dwreader_u32(r);
            break;
        case PE_UDATA8:
            v = dwreader_u64(r);
            break;
        case PE_SLEB128:
            v = (uint64_t)dwreader_sleb(r);
            break;
        case PE_SDATA2:
            v = (uint64_t)dwreader_signed(r, 2);
            break;
        case PE_SDATA4:
            v = (uint64_t)dwreader_signed(r, 4);
            break;
        case PE_SDATA8:
            v = dwreader_u64(r);
            break;
        default:
            return CFI_UNSUPPORTED;
    }
    if(r->error) return CFI_MALFORMED;
    switch(encoding & 0x70)
    {
        case PE_ABSPTR:
        case PE_ALIGNED:
            v += table->bias;
            break;
        case PE_PCREL:
            v += at;
            break;
        case PE_TEXTREL:
            v += table->text_base;
            break;
        case PE_DATAREL:
            v += table->data_base;
            break;
        case PE_FUNCREL:
            v += func_base;
            break;
        default:
            return CFI_UNSUPPORTED;
    }
    *value = v;
    if((encoding & PE_INDIRECT) && !read_u64_at(table, v, value)) return CFI_MEMORY;
    return CFI_OK;
}

// Reads an entry's length and identifier: what it holds, from where, to where.
typedef struct
{
    uint64_t offset;
    uint64_t body;  // after the length
    uint64_t end;
    uint64_t id;
    uint64_t id_offset;
    bool     dwarf64;
    bool     terminator;
} entry_header;

static cfi_status read_header(const cfi_table *table, uint64_t offset, entry_header *h)
{
    dwreader r;
    memset(h, 0, sizeof(*h));
    if(offset >= table->size) return CFI_MALFORMED;
    dwreader_init(&r, table->data, table->size);
    r.p           = table->data + offset;
    h->offset     = offset;
    uint64_t size = dwreader_u32(&r);
    if(size == 0xFFFFFFFF)
    {
        h->dwarf64 = true;
        size       = dwreader_u64(&r);
    }
    if(r.error) return CFI_MALFORMED;
    h->body = dwreader_offset(&r);
    if(size > table->size - h->body) return CFI_MALFORMED;
    h->end = h->body + size;
    if(!size)
    {
        h->terminator = true;
        return CFI_OK;
    }
    h->id_offset = h->body;
    h->id        = h->dwarf64 ? dwreader_u64(&r) : dwreader_u32(&r);
    return r.error ? CFI_MALFORMED : CFI_OK;
}

static bool header_is_cie(const cfi_table *table, const entry_header *h)
{
    if(table->eh) return h->id == 0;
    return h->dwarf64 ? h->id == ~0ull : h->id == 0xFFFFFFFF;
}

static cfi_status parse_cie(const cfi_table *table, const entry_header *h, cfi_cie *cie)
{
    dwreader r;
    memset(cie, 0, sizeof(*cie));
    dwreader_init(&r, table->data, (size_t)h->end);
    r.p                = table->data + h->id_offset + (h->dwarf64 ? 8 : 4);
    cie->offset        = h->offset;
    cie->version       = dwreader_u8(&r);
    cie->address_size  = 8;
    cie->fde_encoding  = PE_ABSPTR;
    cie->lsda_encoding = PE_OMIT;
    if(r.error) return CFI_MALFORMED;
    if(cie->version != 1 && cie->version != 3 && cie->version != 4) return CFI_UNSUPPORTED;

    const char *augmentation = (const char *)r.p;
    while(r.p < r.end && *r.p) r.p++;
    if(r.p >= r.end) return CFI_MALFORMED;
    r.p++;
    cie->augmentation = augmentation;
    // GCC's old "eh" augmentation: a pointer to the exception table, of no use here.
    if(augmentation[0] == 'e' && augmentation[1] == 'h') dwreader_skip(&r, 8);
    if(cie->version >= 4)
    {
        cie->address_size = dwreader_u8(&r);
        cie->segment_size = dwreader_u8(&r);
        if(cie->address_size != 4 && cie->address_size != 8) return CFI_UNSUPPORTED;
    }
    cie->code_align = dwreader_uleb(&r);
    cie->data_align = dwreader_sleb(&r);
    cie->ra_reg     = cie->version == 1 ? dwreader_u8(&r) : (uint32_t)dwreader_uleb(&r);
    if(r.error) return CFI_MALFORMED;
    if(cie->ra_reg >= CFI_REGS) return CFI_UNSUPPORTED;

    if(augmentation[0] == 'z')
    {
        cie->has_augmentation_data = true;
        uint64_t length            = dwreader_uleb(&r);
        if(r.error || length > (uint64_t)(r.end - r.p)) return CFI_MALFORMED;
        const uint8_t *data_end = r.p + length;
        bool           known    = true;
        for(const char *a = augmentation + 1; *a && known; a++)
        {
            cfi_status status;
            switch(*a)
            {
                case 'L':
                    cie->lsda_encoding = dwreader_u8(&r);
                    break;
                case 'R':
                    cie->fde_encoding = dwreader_u8(&r);
                    break;
                case 'P':
                {
                    // Unwinding needs no personality: an indirect one that cannot be read is left as the
                    // address of its pointer.
                    uint8_t encoding     = dwreader_u8(&r);
                    cie->has_personality = encoding != PE_OMIT;
                    if(!cie->has_personality) return CFI_MALFORMED;
                    status = read_pointer(table, &r, encoding & ~PE_INDIRECT, table->address, 0, &cie->personality);
                    if(status != CFI_OK) return status;
                    if(encoding & PE_INDIRECT)
                        cie->personality_indirect = !read_u64_at(table, cie->personality, &cie->personality);
                    break;
                }
                case 'S':
                    cie->signal_frame = true;
                    break;
                case 'B':  // AArch64's B key; nothing in the data
                case 'G':  // memory tagging
                    break;
                default:
                    // The data's length lets the rest be skipped.
                    known = false;
                    break;
            }
            if(r.error || r.p > data_end) return CFI_MALFORMED;
        }
        r.p = data_end;
    }
    else if(augmentation[0] && strcmp(augmentation, "eh") != 0)
        return CFI_UNSUPPORTED;

    cie->instructions      = r.p;
    cie->instructions_size = (size_t)(r.end - r.p);
    return CFI_OK;
}

static cfi_status parse_fde(const cfi_table *table, const entry_header *h, cfi_fde *fde)
{
    uint64_t     cie_offset;
    entry_header ch;
    cfi_status   status;
    memset(fde, 0, sizeof(*fde));
    fde->offset = h->offset;
    if(table->eh)
    {
        // The distance back from the identifier to the CIE.
        if(h->id > h->id_offset) return CFI_MALFORMED;
        cie_offset = h->id_offset - h->id;
    }
    else
        cie_offset = h->id;
    if((status = read_header(table, cie_offset, &ch)) != CFI_OK) return status;
    if(ch.terminator || !header_is_cie(table, &ch)) return CFI_MALFORMED;
    if((status = parse_cie(table, &ch, &fde->cie)) != CFI_OK) return status;

    dwreader r;
    dwreader_init(&r, table->data, (size_t)h->end);
    r.p = table->data + h->id_offset + (h->dwarf64 ? 8 : 4);
    if(table->eh)
    {
        uint64_t range;
        if((status = read_pointer(table, &r, fde->cie.fde_encoding, table->address, 0, &fde->pc_begin)) != CFI_OK)
            return status;
        // The range is a size: the encoding's format without its application or indirection.
        cfi_table plain = *table;
        plain.bias      = 0;
        if((status = read_pointer(&plain, &r, fde->cie.fde_encoding & 0x0F, table->address, 0, &range)) != CFI_OK)
            return status;
        fde->pc_end = fde->pc_begin + range;
    }
    else
    {
        dwreader_skip(&r, fde->cie.segment_size);
        fde->pc_begin = dwreader_unsigned(&r, fde->cie.address_size) + table->bias;
        fde->pc_end   = fde->pc_begin + dwreader_unsigned(&r, fde->cie.address_size);
    }
    if(r.error) return CFI_MALFORMED;
    if(fde->cie.has_augmentation_data)
    {
        uint64_t length = dwreader_uleb(&r);
        if(r.error || length > (uint64_t)(r.end - r.p)) return CFI_MALFORMED;
        const uint8_t *data_end = r.p + length;
        if(fde->cie.lsda_encoding != PE_OMIT && length)
        {
            if((status = read_pointer(table, &r, fde->cie.lsda_encoding, table->address, fde->pc_begin, &fde->lsda)) !=
               CFI_OK)
                return status;
            fde->has_lsda = true;
            if(r.p > data_end) return CFI_MALFORMED;
        }
        r.p = data_end;
    }
    fde->instructions      = r.p;
    fde->instructions_size = (size_t)(r.end - r.p);
    return CFI_OK;
}

cfi_status cfi_read_entry(const cfi_table *table, uint64_t offset, bool *is_cie, cfi_cie *cie, cfi_fde *fde,
                          uint64_t *next)
{
    entry_header h;
    cfi_status   status = read_header(table, offset, &h);
    if(status != CFI_OK) return status;
    *next = h.end;
    if(h.terminator)
    {
        // .eh_frame ends at a zero length; .debug_frame has no such thing, and it is skipped there.
        if(table->eh) *next = table->size;
        return CFI_END;
    }
    *is_cie = header_is_cie(table, &h);
    if(*is_cie) return parse_cie(table, &h, cie);
    return parse_fde(table, &h, fde);
}

static int compare_entries(const void *a, const void *b)
{
    const cfi_index_entry *x = a, *y = b;
    if(x->begin != y->begin) return x->begin < y->begin ? -1 : 1;
    return x->offset < y->offset ? -1 : x->offset > y->offset;
}

cfi_status cfi_table_index(cfi_table *table)
{
    size_t           capacity = 0, count = 0;
    cfi_index_entry *index = NULL;
    cfi_table_free(table);
    for(uint64_t offset = 0, next; offset < table->size; offset = next)
    {
        bool       is_cie = false;
        cfi_cie    cie;
        cfi_fde    fde;
        cfi_status status = cfi_read_entry(table, offset, &is_cie, &cie, &fde, &next);
        if(status == CFI_END) continue;
        if(status == CFI_UNSUPPORTED)
        {
            // An entry DEBUG cannot read does not stop the others from being.
            if(next <= offset) break;
            continue;
        }
        if(status != CFI_OK)
        {
            free(index);
            return status;
        }
        if(is_cie || fde.pc_end <= fde.pc_begin) continue;
        if(count == capacity)
        {
            size_t           grown = capacity ? capacity * 2 : 64;
            cfi_index_entry *more  = realloc(index, grown * sizeof(*index));
            if(!more)
            {
                free(index);
                return CFI_NO_MEMORY;
            }
            index    = more;
            capacity = grown;
        }
        index[count++] = (cfi_index_entry){fde.pc_begin, fde.pc_end, offset};
    }
    if(count) qsort(index, count, sizeof(*index), compare_entries);
    table->index       = index;
    table->index_count = count;
    return CFI_OK;
}

void cfi_table_free(cfi_table *table)
{
    free(table->index);
    table->index       = NULL;
    table->index_count = 0;
}

static cfi_status fde_at(const cfi_table *table, uint64_t offset, uint64_t pc, cfi_fde *fde)
{
    bool       is_cie = false;
    cfi_cie    cie;
    uint64_t   next;
    cfi_status status = cfi_read_entry(table, offset, &is_cie, &cie, fde, &next);
    if(status == CFI_END || (status == CFI_OK && is_cie)) return CFI_MALFORMED;
    if(status != CFI_OK) return status;
    return pc >= fde->pc_begin && pc < fde->pc_end ? CFI_OK : CFI_NOT_FOUND;
}

// .eh_frame_hdr: version 1, the encodings of eh_frame_ptr, fde_count and the table, then they.
static cfi_status find_in_hdr(const cfi_table *table, uint64_t pc, cfi_fde *fde)
{
    dwreader   r;
    cfi_status status;
    uint64_t   eh_frame, count;
    cfi_table  hdr = *table;
    hdr.data_base  = table->hdr_address;
    dwreader_init(&r, table->hdr, table->hdr_size);
    uint8_t version = dwreader_u8(&r), ptr_encoding = dwreader_u8(&r), count_encoding = dwreader_u8(&r),
            table_encoding = dwreader_u8(&r);
    if(r.error || version != 1) return CFI_UNSUPPORTED;
    if((status = read_pointer(&hdr, &r, ptr_encoding, table->hdr_address, 0, &eh_frame)) != CFI_OK) return status;
    if(count_encoding == PE_OMIT || table_encoding != (PE_DATAREL | PE_SDATA4)) return CFI_UNSUPPORTED;
    if((status = read_pointer(&hdr, &r, count_encoding, table->hdr_address, 0, &count)) != CFI_OK) return status;
    const uint8_t *entries = r.p;
    if(count > (uint64_t)(r.end - r.p) / 8) return CFI_MALFORMED;

    // The last entry whose address is at most pc.
    uint64_t low = 0, high = count;
    while(low < high)
    {
        uint64_t mid = low + (high - low) / 2;
        dwreader e;
        dwreader_init(&e, entries + mid * 8, 4);
        uint64_t start = table->hdr_address + (uint64_t)(int64_t)dwreader_signed(&e, 4);
        if(start <= pc)
            low = mid + 1;
        else
            high = mid;
    }
    if(!low) return CFI_NOT_FOUND;
    dwreader e;
    dwreader_init(&e, entries + (low - 1) * 8 + 4, 4);
    uint64_t address = table->hdr_address + (uint64_t)(int64_t)dwreader_signed(&e, 4);
    if(address < table->address || address - table->address >= table->size) return CFI_MALFORMED;
    return fde_at(table, address - table->address, pc, fde);
}

cfi_status cfi_find_fde(const cfi_table *table, uint64_t pc, cfi_fde *fde)
{
    if(table->index)
    {
        // The last FDE that starts at or before pc; those before it may be longer, after a discarded one.
        size_t low = 0, high = table->index_count;
        while(low < high)
        {
            size_t mid = low + (high - low) / 2;
            if(table->index[mid].begin <= pc)
                low = mid + 1;
            else
                high = mid;
        }
        for(size_t i = low; i-- > 0 && low - i <= OVERLAP_MAX;)
            if(pc < table->index[i].end) return fde_at(table, table->index[i].offset, pc, fde);
        return CFI_NOT_FOUND;
    }
    if(table->hdr && table->eh)
    {
        cfi_status status = find_in_hdr(table, pc, fde);
        if(status != CFI_UNSUPPORTED) return status;
    }
    for(uint64_t offset = 0, next; offset < table->size; offset = next)
    {
        bool       is_cie = false;
        cfi_cie    cie;
        cfi_status status = cfi_read_entry(table, offset, &is_cie, &cie, fde, &next);
        if(status == CFI_END || status == CFI_UNSUPPORTED)
        {
            if(next <= offset) break;
            continue;
        }
        if(status != CFI_OK) return status;
        if(!is_cie && pc >= fde->pc_begin && pc < fde->pc_end) return CFI_OK;
    }
    return CFI_NOT_FOUND;
}

static void set_rule(cfi_row *row, uint64_t reg, cfi_rule rule)
{
    // Registers DEBUG does not unwind keep no rule.
    if(reg < CFI_REGS) row->regs[reg] = rule;
}

// Runs a CFA program; stops before the advance past pc. initial is the CIE's row, for DW_CFA_restore.
static cfi_status execute(const cfi_table *table, const cfi_fde *fde, const uint8_t *program, size_t size, uint64_t pc,
                          bool limited, cfi_row *row, const cfi_row *initial)
{
    const cfi_cie *cie = &fde->cie;
    cfi_row        stack[STATE_DEPTH];
    size_t         depth = 0;
    dwreader       r;
    uint64_t       loc = row->begin;
    dwreader_init(&r, program, size);

    while(r.p < r.end)
    {
        uint8_t  op = dwreader_u8(&r), low = op & 0x3F;
        uint64_t reg, delta = 0, next = loc;
        bool     advance = false;
        int64_t  offset;

        switch(op & 0xC0)
        {
            case CFA_ADVANCE_LOC:
                delta   = low;
                advance = true;
                break;
            case CFA_OFFSET:
                offset = (int64_t)dwreader_uleb(&r) * cie->data_align;
                set_rule(row, low, (cfi_rule){.kind = CFI_RULE_OFFSET, .offset = offset});
                break;
            case CFA_RESTORE:
                if(!initial) return CFI_MALFORMED;
                if(low < CFI_REGS) row->regs[low] = initial->regs[low];
                break;
            default:
                switch(op)
                {
                    case CFA_NOP:
                        break;
                    case CFA_SET_LOC:
                    {
                        cfi_status status;
                        if(table->eh)
                        {
                            uint64_t section = table->address + (uint64_t)(program - table->data);
                            status = read_pointer(table, &r, cie->fde_encoding, section, fde->pc_begin, &next);
                            if(status != CFI_OK) return status;
                        }
                        else
                            next = dwreader_unsigned(&r, cie->address_size) + table->bias;
                        if(r.error) return CFI_MALFORMED;
                        if(next < loc) return CFI_MALFORMED;
                        // The address is not scaled by the code alignment factor.
                        if(limited && next > pc)
                        {
                            row->end = next;
                            return CFI_OK;
                        }
                        loc        = next;
                        row->begin = loc;
                        break;
                    }
                    case CFA_ADVANCE_LOC1:
                        delta   = dwreader_u8(&r);
                        advance = true;
                        break;
                    case CFA_ADVANCE_LOC2:
                        delta   = dwreader_u16(&r);
                        advance = true;
                        break;
                    case CFA_ADVANCE_LOC4:
                        delta   = dwreader_u32(&r);
                        advance = true;
                        break;
                    case CFA_MIPS_ADVANCE_LOC8:
                        delta   = dwreader_u64(&r);
                        advance = true;
                        break;
                    case CFA_OFFSET_EXTENDED:
                        reg    = dwreader_uleb(&r);
                        offset = (int64_t)dwreader_uleb(&r) * cie->data_align;
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_OFFSET, .offset = offset});
                        break;
                    case CFA_OFFSET_EXTENDED_SF:
                        reg    = dwreader_uleb(&r);
                        offset = dwreader_sleb(&r) * cie->data_align;
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_OFFSET, .offset = offset});
                        break;
                    case CFA_GNU_NEGATIVE_OFFSET_EX:
                        reg    = dwreader_uleb(&r);
                        offset = -(int64_t)dwreader_uleb(&r) * cie->data_align;
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_OFFSET, .offset = offset});
                        break;
                    case CFA_VAL_OFFSET:
                        reg    = dwreader_uleb(&r);
                        offset = (int64_t)dwreader_uleb(&r) * cie->data_align;
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_VAL_OFFSET, .offset = offset});
                        break;
                    case CFA_VAL_OFFSET_SF:
                        reg    = dwreader_uleb(&r);
                        offset = dwreader_sleb(&r) * cie->data_align;
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_VAL_OFFSET, .offset = offset});
                        break;
                    case CFA_RESTORE_EXTENDED:
                        reg = dwreader_uleb(&r);
                        if(!initial) return CFI_MALFORMED;
                        if(reg < CFI_REGS) row->regs[reg] = initial->regs[reg];
                        break;
                    case CFA_UNDEFINED:
                        set_rule(row, dwreader_uleb(&r), (cfi_rule){.kind = CFI_RULE_UNDEFINED});
                        break;
                    case CFA_SAME_VALUE:
                        set_rule(row, dwreader_uleb(&r), (cfi_rule){.kind = CFI_RULE_SAME});
                        break;
                    case CFA_REGISTER:
                        reg = dwreader_uleb(&r);
                        set_rule(row, reg, (cfi_rule){.kind = CFI_RULE_REGISTER, .reg = (uint32_t)dwreader_uleb(&r)});
                        break;
                    case CFA_REMEMBER_STATE:
                        if(depth >= STATE_DEPTH) return CFI_UNSUPPORTED;
                        stack[depth++] = *row;
                        break;
                    case CFA_RESTORE_STATE:
                        if(!depth) return CFI_MALFORMED;
                        depth--;
                        memcpy(row->regs, stack[depth].regs, sizeof(row->regs));
                        row->cfa       = stack[depth].cfa;
                        row->args_size = stack[depth].args_size;
                        break;
                    case CFA_DEF_CFA:
                        reg      = dwreader_uleb(&r);
                        row->cfa = (cfi_rule){
                            .kind = CFI_RULE_REGISTER, .reg = (uint32_t)reg, .offset = (int64_t)dwreader_uleb(&r)};
                        break;
                    case CFA_LLVM_DEF_ASPACE_CFA:
                        reg      = dwreader_uleb(&r);
                        row->cfa = (cfi_rule){
                            .kind = CFI_RULE_REGISTER, .reg = (uint32_t)reg, .offset = (int64_t)dwreader_uleb(&r)};
                        dwreader_uleb(&r);  // the address space: x86-64 has one
                        break;
                    case CFA_DEF_CFA_SF:
                        reg      = dwreader_uleb(&r);
                        row->cfa = (cfi_rule){.kind   = CFI_RULE_REGISTER,
                                              .reg    = (uint32_t)reg,
                                              .offset = dwreader_sleb(&r) * cie->data_align};
                        break;
                    case CFA_DEF_CFA_REGISTER:
                        reg = dwreader_uleb(&r);
                        if(row->cfa.kind != CFI_RULE_REGISTER) return CFI_MALFORMED;
                        row->cfa.reg = (uint32_t)reg;
                        break;
                    case CFA_DEF_CFA_OFFSET:
                        offset = (int64_t)dwreader_uleb(&r);
                        if(row->cfa.kind != CFI_RULE_REGISTER) return CFI_MALFORMED;
                        row->cfa.offset = offset;
                        break;
                    case CFA_DEF_CFA_OFFSET_SF:
                        offset = dwreader_sleb(&r) * cie->data_align;
                        if(row->cfa.kind != CFI_RULE_REGISTER) return CFI_MALFORMED;
                        row->cfa.offset = offset;
                        break;
                    case CFA_DEF_CFA_EXPRESSION:
                    {
                        uint64_t       length = dwreader_uleb(&r);
                        const uint8_t *expr   = dwreader_skip(&r, length);
                        row->cfa = (cfi_rule){.kind = CFI_RULE_VAL_EXPRESSION, .expr = expr, .size = (size_t)length};
                        break;
                    }
                    case CFA_EXPRESSION:
                    case CFA_VAL_EXPRESSION:
                    {
                        reg                   = dwreader_uleb(&r);
                        uint64_t       length = dwreader_uleb(&r);
                        const uint8_t *expr   = dwreader_skip(&r, length);
                        set_rule(
                            row, reg,
                            (cfi_rule){.kind = op == CFA_EXPRESSION ? CFI_RULE_EXPRESSION : CFI_RULE_VAL_EXPRESSION,
                                       .expr = expr,
                                       .size = (size_t)length});
                        break;
                    }
                    case CFA_GNU_ARGS_SIZE:
                        row->args_size = dwreader_uleb(&r);
                        break;
                    default:
                        return CFI_UNSUPPORTED;
                }
                break;
        }
        if(r.error) return CFI_MALFORMED;
        if(advance)
        {
            next = loc + delta * cie->code_align;
            if(limited && next > pc)
            {
                row->end = next;
                return CFI_OK;
            }
            loc        = next;
            row->begin = loc;
        }
    }
    return CFI_OK;
}

cfi_status cfi_row_at(const cfi_table *table, const cfi_fde *fde, uint64_t pc, cfi_row *row)
{
    cfi_row    initial;
    cfi_status status;
    if(pc < fde->pc_begin || pc >= fde->pc_end) return CFI_NOT_FOUND;
    memset(&initial, 0, sizeof(initial));
    initial.begin  = fde->pc_begin;
    initial.end    = fde->pc_end;
    initial.ra_reg = fde->cie.ra_reg;
    // The CIE's program sets the rules every FDE of it starts from; it does not advance.
    status         = execute(table, fde, fde->cie.instructions, fde->cie.instructions_size, pc, false, &initial, NULL);
    if(status != CFI_OK) return status;
    initial.begin = fde->pc_begin;
    *row          = initial;
    return execute(table, fde, fde->instructions, fde->instructions_size, pc, true, row, &initial);
}

void cfi_frame_start(cfi_frame *frame, const cfi_regs *regs)
{
    memset(frame, 0, sizeof(*frame));
    frame->regs  = *regs;
    frame->kind  = CFI_FRAME_START;
    frame->exact = true;
    cfi_regs_get(regs, DW_X86_RA, &frame->pc);
}

// What the expressions of the rules read: the frame's registers and the program's memory.
typedef struct
{
    const cfi_unwinder *unwinder;
    const cfi_regs     *regs;
} rule_context;

static bool rule_read_memory(void *user, uint64_t address, void *buffer, size_t size)
{
    const rule_context *rc = user;
    return rc->unwinder->read_memory && rc->unwinder->read_memory(rc->unwinder->user, address, buffer, size);
}

static bool rule_read_register(void *user, unsigned reg, void *buffer, size_t size)
{
    const rule_context *rc = user;
    if(reg >= CFI_REGS || size > 16 || !(rc->regs->known & (1ull << reg))) return false;
    memcpy(buffer, rc->regs->value[reg], size);
    return true;
}

static cfi_status from_dwexpr(dwexpr_status status)
{
    switch(status)
    {
        case DWEXPR_OK:
            return CFI_OK;
        case DWEXPR_MEMORY:
            return CFI_MEMORY;
        case DWEXPR_REGISTER:
            return CFI_REGISTER;
        case DWEXPR_UNSUPPORTED:
            return CFI_UNSUPPORTED;
        default:
            return CFI_MALFORMED;
    }
}

static cfi_status rule_expression(const cfi_unwinder *unwinder, const cfi_regs *regs, const cfi_rule *rule,
                                  const uint64_t *cfa, uint64_t *value)
{
    rule_context   rc  = {unwinder, regs};
    dwexpr_context ctx = {.user          = &rc,
                          .address_size  = 8,
                          .offset_size   = 4,
                          .version       = 5,
                          .read_memory   = rule_read_memory,
                          .read_register = rule_read_register};
    return from_dwexpr(dwexpr_value(&ctx, rule->expr, rule->size, cfa, cfa ? 1 : 0, value));
}

static cfi_status compute_cfa(const cfi_unwinder *unwinder, const cfi_regs *regs, const cfi_row *row, uint64_t *cfa)
{
    if(row->cfa.kind == CFI_RULE_VAL_EXPRESSION) return rule_expression(unwinder, regs, &row->cfa, NULL, cfa);
    if(row->cfa.kind != CFI_RULE_REGISTER) return CFI_MALFORMED;
    uint64_t base;
    if(!cfi_regs_get(regs, row->cfa.reg, &base)) return CFI_REGISTER;
    *cfa = base + (uint64_t)row->cfa.offset;
    return CFI_OK;
}

static bool lookup(const cfi_unwinder *unwinder, const cfi_frame *frame, const cfi_table **table, cfi_fde *fde)
{
    // A return address may be past the end of a function that ends in a call; the call is one byte before.
    uint64_t pc = frame->exact ? frame->pc : frame->pc - 1;
    return unwinder->find_fde && unwinder->find_fde(unwinder->user, pc, table, fde);
}

static cfi_status frame_row(const cfi_unwinder *unwinder, const cfi_frame *frame, cfi_fde *fde, cfi_row *row,
                            bool *found)
{
    const cfi_table *table = NULL;
    *found                 = lookup(unwinder, frame, &table, fde);
    if(!*found) return CFI_NOT_FOUND;
    return cfi_row_at(table, fde, frame->exact ? frame->pc : frame->pc - 1, row);
}

cfi_status cfi_frame_cfa(const cfi_unwinder *unwinder, cfi_frame *frame, uint64_t *cfa)
{
    if(!frame->cfa_known)
    {
        cfi_fde    fde;
        cfi_row    row;
        bool       found;
        cfi_status status = frame_row(unwinder, frame, &fde, &row, &found);
        if(status != CFI_OK) return status;
        if((status = compute_cfa(unwinder, &frame->regs, &row, &frame->cfa)) != CFI_OK) return status;
        frame->cfa_known = true;
    }
    *cfa = frame->cfa;
    return CFI_OK;
}

static bool read_u64(const cfi_unwinder *unwinder, uint64_t address, uint64_t *value)
{
    uint8_t bytes[8];
    if(!unwinder->read_memory || !unwinder->read_memory(unwinder->user, address, bytes, 8)) return false;
    *value = 0;
    for(unsigned i = 0; i < 8; i++) *value |= (uint64_t)bytes[i] << (8 * i);
    return true;
}

static bool outside_stack(const cfi_unwinder *unwinder, uint64_t sp)
{
    if(!unwinder->stack_low && !unwinder->stack_high) return false;
    return sp < unwinder->stack_low || sp > unwinder->stack_high;
}

// Without CFI: RBP points at the caller's RBP, the return address above it.
static cfi_status step_frame_pointer(const cfi_unwinder *unwinder, cfi_frame *frame, cfi_frame *caller)
{
    uint64_t rbp, rsp, saved_rbp, ra;
    if(!cfi_regs_get(&frame->regs, DW_X86_RBP, &rbp)) return CFI_NOT_FOUND;
    if(!rbp) return CFI_END;
    if(rbp % 8 || (cfi_regs_get(&frame->regs, DW_X86_RSP, &rsp) && rbp < rsp) || outside_stack(unwinder, rbp))
        return CFI_NOT_FOUND;
    if(!read_u64(unwinder, rbp, &saved_rbp) || !read_u64(unwinder, rbp + 8, &ra)) return CFI_NOT_FOUND;
    frame->cfa       = rbp + 16;
    frame->cfa_known = true;
    if(!ra) return CFI_END;
    memset(caller, 0, sizeof(*caller));
    cfi_regs_set(&caller->regs, DW_X86_RBP, saved_rbp);
    cfi_regs_set(&caller->regs, DW_X86_RSP, rbp + 16);
    cfi_regs_set(&caller->regs, DW_X86_RA, ra);
    caller->pc   = ra;
    caller->kind = CFI_FRAME_FRAME_POINTER;
    return CFI_OK;
}

cfi_status cfi_step(const cfi_unwinder *unwinder, cfi_frame *frame, cfi_frame *caller)
{
    cfi_fde    fde;
    cfi_row    row;
    bool       found;
    uint64_t   cfa, sp;
    cfi_status status = frame_row(unwinder, frame, &fde, &row, &found);
    if(!found) return step_frame_pointer(unwinder, frame, caller);
    if(status != CFI_OK) return status;
    if((status = compute_cfa(unwinder, &frame->regs, &row, &cfa)) != CFI_OK) return status;
    frame->cfa       = cfa;
    frame->cfa_known = true;

    cfi_frame next;
    memset(&next, 0, sizeof(next));
    for(unsigned reg = 0; reg < CFI_REGS; reg++)
    {
        const cfi_rule *rule = &row.regs[reg];
        unsigned        size = reg >= DW_X86_XMM0 ? 16 : 8;
        uint64_t        value, address;
        switch(rule->kind)
        {
            case CFI_RULE_UNSPECIFIED:
                if(reg == DW_X86_RSP)
                    cfi_regs_set(&next.regs, reg, cfa);
                else if(reg != row.ra_reg && (unwinder->preserved & (1ull << reg)) &&
                        (frame->regs.known & (1ull << reg)))
                {
                    memcpy(next.regs.value[reg], frame->regs.value[reg], 16);
                    next.regs.known |= 1ull << reg;
                }
                break;
            case CFI_RULE_UNDEFINED:
                break;
            case CFI_RULE_SAME:
                if(frame->regs.known & (1ull << reg))
                {
                    memcpy(next.regs.value[reg], frame->regs.value[reg], 16);
                    next.regs.known |= 1ull << reg;
                }
                break;
            case CFI_RULE_OFFSET:
            case CFI_RULE_EXPRESSION:
                if(rule->kind == CFI_RULE_OFFSET)
                    address = cfa + (uint64_t)rule->offset;
                else if((status = rule_expression(unwinder, &frame->regs, rule, &cfa, &address)) != CFI_OK)
                    return status;
                memset(next.regs.value[reg], 0, 16);
                if(!unwinder->read_memory ||
                   !unwinder->read_memory(unwinder->user, address, next.regs.value[reg], size))
                    return CFI_MEMORY;
                next.regs.known |= 1ull << reg;
                break;
            case CFI_RULE_VAL_OFFSET:
                cfi_regs_set(&next.regs, reg, cfa + (uint64_t)rule->offset);
                break;
            case CFI_RULE_VAL_EXPRESSION:
                if((status = rule_expression(unwinder, &frame->regs, rule, &cfa, &value)) != CFI_OK) return status;
                cfi_regs_set(&next.regs, reg, value);
                break;
            case CFI_RULE_REGISTER:
                if(rule->reg >= CFI_REGS || !(frame->regs.known & (1ull << rule->reg))) return CFI_REGISTER;
                memcpy(next.regs.value[reg], frame->regs.value[rule->reg], 16);
                next.regs.known |= 1ull << reg;
                break;
        }
    }

    // The return address column is the caller's RIP; a column that is undefined, or 0, ends the stack.
    if(row.regs[row.ra_reg].kind == CFI_RULE_UNDEFINED || !cfi_regs_get(&next.regs, row.ra_reg, &next.pc) || !next.pc)
        return CFI_END;
    if(row.ra_reg != DW_X86_RA)
    {
        next.regs.known &= ~(1ull << row.ra_reg);
        cfi_regs_set(&next.regs, DW_X86_RA, next.pc);
    }
    // A stack that does not go up would be walked for ever.
    uint64_t frame_sp;
    if(cfi_regs_get(&next.regs, DW_X86_RSP, &sp))
    {
        if(outside_stack(unwinder, sp)) return CFI_END;
        if(cfi_regs_get(&frame->regs, DW_X86_RSP, &frame_sp) &&
           (sp < frame_sp || (sp == frame_sp && next.pc == frame->pc)))
            return CFI_MALFORMED;
    }
    next.kind  = CFI_FRAME_CFI;
    next.exact = fde.cie.signal_frame;
    *caller    = next;
    return CFI_OK;
}