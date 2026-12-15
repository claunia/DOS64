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
 * @file pe.c
 * @brief PE32+ image parsing, loading and relocation.
 */

#include <base/string.h>

#include <pe/pe.h>

#define MACHINE_AMD64        0x8664
#define OPTIONAL_MAGIC_PE32P 0x20B
#define OPTIONAL_HEADER_MIN  112  // PE32+ optional header up to and including NumberOfRvaAndSizes
#define SECTION_HEADER_SIZE  40

#define RELOC_ABSOLUTE 0
#define RELOC_HIGHLOW  3
#define RELOC_DIR64    10

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return (uint32_t)get16(p) | (uint32_t)get16(p + 2) << 16; }

static uint64_t get64(const uint8_t *p) { return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32; }

static void put32(uint8_t *p, uint32_t v)
{
    for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void put64(uint8_t *p, uint64_t v)
{
    for(int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}

/** True when [offset, offset + length) fits in size bytes, without overflowing. */
static int fits(uint64_t offset, uint64_t length, uint64_t size) { return offset <= size && length <= size - offset; }

const char *pe_status_text(pe_status status)
{
    switch(status)
    {
        case PE_OK:
            return "success";
        case PE_TRUNCATED:
            return "file is truncated";
        case PE_BAD_DOS_HEADER:
            return "not an MZ executable";
        case PE_BAD_SIGNATURE:
            return "no PE signature";
        case PE_NOT_AMD64:
            return "not an AMD64 image";
        case PE_NOT_PE32_PLUS:
            return "not a PE32+ image";
        case PE_BAD_LAYOUT:
            return "inconsistent image layout";
        case PE_BAD_SECTION:
            return "section outside the file or image";
        case PE_BAD_RELOCATION:
            return "invalid base relocations";
        case PE_NO_RELOCATIONS:
            return "image cannot be moved, relocations stripped";
        case PE_BUFFER_TOO_SMALL:
            return "destination too small for the image";
        case PE_BAD_IMPORTS:
            return "invalid import directory";
        case PE_BAD_EXPORTS:
            return "invalid export directory";
        case PE_BAD_TLS:
            return "invalid TLS directory";
        case PE_NOT_FOUND:
            return "not found";
        case PE_END:
            return "no more entries";
    }

    return "unknown error";
}

/** Bytes of a section to copy from the file, and bytes it takes in memory. */
static void section_sizes(const uint8_t *header, uint32_t *copy, uint32_t *span)
{
    uint32_t virtual_size = get32(header + 8);
    uint32_t raw_size     = get32(header + 16);

    // Some linkers leave VirtualSize zero; then the raw size is the size in memory.
    if(virtual_size == 0) virtual_size = raw_size;

    *copy = raw_size < virtual_size ? raw_size : virtual_size;
    *span = virtual_size;
}

pe_status pe_parse(pe_image *image, const void *file, size_t size)
{
    const uint8_t *f = file;

    base_memset(image, 0, sizeof(*image));

    if(size < 64 || f[0] != 'M' || f[1] != 'Z') return size < 2 ? PE_TRUNCATED : PE_BAD_DOS_HEADER;

    uint32_t pe = get32(f + 0x3C);

    if(!fits(pe, 4 + 20, size)) return PE_BAD_DOS_HEADER;
    if(f[pe] != 'P' || f[pe + 1] != 'E' || f[pe + 2] != 0 || f[pe + 3] != 0) return PE_BAD_SIGNATURE;

    const uint8_t *coff = f + pe + 4;

    if(get16(coff) != MACHINE_AMD64) return PE_NOT_AMD64;

    uint16_t optional_size = get16(coff + 16);
    uint32_t optional      = pe + 4 + 20;

    if(optional_size < OPTIONAL_HEADER_MIN) return PE_NOT_PE32_PLUS;
    if(!fits(optional, optional_size, size)) return PE_TRUNCATED;

    const uint8_t *opt = f + optional;

    if(get16(opt) != OPTIONAL_MAGIC_PE32P) return PE_NOT_PE32_PLUS;

    image->file                = f;
    image->file_size           = size;
    image->characteristics     = get16(coff + 18);
    image->section_count       = get16(coff + 2);
    image->entry_rva           = get32(opt + 16);
    image->image_base          = get64(opt + 24);
    image->image_size          = get32(opt + 56);
    image->headers_size        = get32(opt + 60);
    image->subsystem           = get16(opt + 68);
    image->dll_characteristics = get16(opt + 70);
    image->section_table       = optional + optional_size;

    uint32_t directories = get32(opt + 108);

    if(directories > (optional_size - OPTIONAL_HEADER_MIN) / 8) return PE_NOT_PE32_PLUS;

    image->stack_reserve = get64(opt + 72);

    for(uint32_t i = 0; i < directories && i < PE_DIRECTORIES; i++)
    {
        image->directory_rva[i]  = get32(opt + OPTIONAL_HEADER_MIN + i * 8);
        image->directory_size[i] = get32(opt + OPTIONAL_HEADER_MIN + i * 8 + 4);
    }

    image->relocations_rva  = image->directory_rva[PE_DIRECTORY_BASERELOC];
    image->relocations_size = image->directory_size[PE_DIRECTORY_BASERELOC];

    if(image->headers_size > size) return PE_TRUNCATED;
    if(image->headers_size > image->image_size || image->entry_rva >= image->image_size) return PE_BAD_LAYOUT;

    if(!fits(image->section_table, (uint64_t)image->section_count * SECTION_HEADER_SIZE, size)) return PE_TRUNCATED;

    for(uint16_t i = 0; i < image->section_count; i++)
    {
        const uint8_t *s = f + image->section_table + (uint32_t)i * SECTION_HEADER_SIZE;
        uint32_t       copy, span;

        section_sizes(s, &copy, &span);

        if(!fits(get32(s + 12), span, image->image_size)) return PE_BAD_SECTION;
        if(copy && !fits(get32(s + 20), copy, size)) return PE_BAD_SECTION;
    }

    if(image->relocations_size && !fits(image->relocations_rva, image->relocations_size, image->image_size))
        return PE_BAD_RELOCATION;

    return PE_OK;
}

pe_status pe_load(const pe_image *image, void *memory, size_t memory_size)
{
    uint8_t *m = memory;

    if(memory_size < image->image_size) return PE_BUFFER_TOO_SMALL;

    base_memset(m, 0, image->image_size);
    base_memcpy(m, image->file, image->headers_size);

    for(uint16_t i = 0; i < image->section_count; i++)
    {
        const uint8_t *s = image->file + image->section_table + (uint32_t)i * SECTION_HEADER_SIZE;
        uint32_t       copy, span;

        section_sizes(s, &copy, &span);

        if(copy) base_memcpy(m + get32(s + 12), image->file + get32(s + 20), copy);
    }

    return PE_OK;
}

pe_status pe_relocate(const pe_image *image, void *memory, uint64_t new_base)
{
    uint8_t *m     = memory;
    uint64_t delta = new_base - image->image_base;

    if(image->relocations_size == 0)
    {
        // Without relocations the image has no absolute addresses, unless the linker stripped them.
        if(delta && (image->characteristics & PE_FILE_RELOCS_STRIPPED)) return PE_NO_RELOCATIONS;

        return PE_OK;
    }

    uint32_t offset = 0;

    while(offset < image->relocations_size)
    {
        if(image->relocations_size - offset < 8) return PE_BAD_RELOCATION;

        const uint8_t *block      = m + image->relocations_rva + offset;
        uint32_t       page       = get32(block);
        uint32_t       block_size = get32(block + 4);

        if(block_size < 8 || block_size % 2 || block_size > image->relocations_size - offset) return PE_BAD_RELOCATION;

        for(uint32_t entry = 8; entry < block_size; entry += 2)
        {
            uint16_t value  = get16(block + entry);
            unsigned type   = value >> 12;
            uint64_t target = (uint64_t)page + (value & 0xFFF);

            switch(type)
            {
                case RELOC_ABSOLUTE:
                    break;
                case RELOC_HIGHLOW:
                    if(!fits(target, 4, image->image_size)) return PE_BAD_RELOCATION;

                    put32(m + target, get32(m + target) + (uint32_t)delta);
                    break;
                case RELOC_DIR64:
                    if(!fits(target, 8, image->image_size)) return PE_BAD_RELOCATION;

                    put64(m + target, get64(m + target) + delta);
                    break;
                default:
                    return PE_BAD_RELOCATION;
            }
        }

        offset += block_size;
    }

    return PE_OK;
}

/** The string at @p rva, when it ends inside the image; NULL otherwise. */
static const char *string_at(const pe_image *image, const uint8_t *m, uint32_t rva)
{
    if(rva == 0 || rva >= image->image_size) return NULL;

    for(uint32_t at = rva; at < image->image_size; at++)
        if(m[at] == 0) return (const char *)m + rva;

    return NULL;
}

#define IMPORT_DESCRIPTOR_SIZE 20
#define IMPORT_BY_ORDINAL      0x8000000000000000ULL

pe_status pe_import_module_at(const pe_image *image, const void *memory, uint32_t index, pe_import_module *module)
{
    const uint8_t *m   = memory;
    uint32_t       rva = image->directory_rva[PE_DIRECTORY_IMPORT];
    uint64_t       at  = (uint64_t)rva + (uint64_t)index * IMPORT_DESCRIPTOR_SIZE;

    if(!rva || !image->directory_size[PE_DIRECTORY_IMPORT]) return PE_END;
    if(!fits(at, IMPORT_DESCRIPTOR_SIZE, image->image_size)) return PE_BAD_IMPORTS;

    // The list ends with an all-zero descriptor; a zero name or address table ends it too.
    uint32_t lookup = get32(m + at), name = get32(m + at + 12), address = get32(m + at + 16);

    if(!name && !address) return PE_END;

    module->dll         = string_at(image, m, name);
    module->lookup_rva  = lookup ? lookup : address;
    module->address_rva = address;

    if(!module->dll || !address || !fits(address, 8, image->image_size) ||
       !fits(module->lookup_rva, 8, image->image_size))
        return PE_BAD_IMPORTS;

    return PE_OK;
}

pe_status pe_import_at(const pe_image *image, const void *memory, const pe_import_module *module, uint32_t index,
                       pe_import *import)
{
    const uint8_t *m      = memory;
    uint64_t       lookup = (uint64_t)module->lookup_rva + (uint64_t)index * 8;
    uint64_t       slot   = (uint64_t)module->address_rva + (uint64_t)index * 8;

    if(!fits(lookup, 8, image->image_size)) return PE_BAD_IMPORTS;

    uint64_t entry = get64(m + lookup);

    if(entry == 0) return PE_END;
    if(!fits(slot, 8, image->image_size)) return PE_BAD_IMPORTS;

    import->slot_rva = (uint32_t)slot;
    import->name     = NULL;
    import->hint     = 0;
    import->ordinal  = 0;

    if(entry & IMPORT_BY_ORDINAL)
    {
        import->ordinal = (uint16_t)entry;
        return PE_OK;
    }

    // A hint/name entry: the hint, then the name.
    uint32_t hint_name = (uint32_t)entry;

    if((entry >> 32) || !fits(hint_name, 3, image->image_size)) return PE_BAD_IMPORTS;

    import->hint = get16(m + hint_name);
    import->name = string_at(image, m, hint_name + 2);

    return import->name ? PE_OK : PE_BAD_IMPORTS;
}

#define EXPORT_DIRECTORY_SIZE 40

pe_status pe_find_export(const pe_image *image, const void *memory, const char *name, uint16_t hint, uint16_t ordinal,
                         uint32_t *rva, const char **forwarder)
{
    const uint8_t *m    = memory;
    uint32_t       dir  = image->directory_rva[PE_DIRECTORY_EXPORT];
    uint32_t       size = image->directory_size[PE_DIRECTORY_EXPORT];

    *forwarder = NULL;

    if(!dir || !size) return PE_NOT_FOUND;
    if(!fits(dir, EXPORT_DIRECTORY_SIZE, image->image_size)) return PE_BAD_EXPORTS;

    uint32_t base = get32(m + dir + 16), functions = get32(m + dir + 20), names = get32(m + dir + 24);
    uint32_t function_table = get32(m + dir + 28), name_table = get32(m + dir + 32),
             ordinal_table = get32(m + dir + 36);
    uint32_t index;

    if(!fits(function_table, (uint64_t)functions * 4, image->image_size) ||
       !fits(name_table, (uint64_t)names * 4, image->image_size) ||
       !fits(ordinal_table, (uint64_t)names * 2, image->image_size))
        return PE_BAD_EXPORTS;

    if(name)
    {
        // The hint first, then a binary search, as the names are sorted.
        int found = 0;

        if(hint < names)
        {
            const char *candidate = string_at(image, m, get32(m + name_table + hint * 4));

            found = candidate && !base_strcmp(candidate, name);
        }

        uint32_t low = 0, high = names;

        while(!found && low < high)
        {
            uint32_t    middle    = low + (high - low) / 2;
            const char *candidate = string_at(image, m, get32(m + name_table + middle * 4));

            if(!candidate) return PE_BAD_EXPORTS;

            int order = base_strcmp(candidate, name);

            if(order == 0)
            {
                hint  = (uint16_t)middle;
                found = 1;
            }
            else if(order < 0)
                low = middle + 1;
            else
                high = middle;
        }

        if(!found) return PE_NOT_FOUND;

        index = get16(m + ordinal_table + (uint32_t)hint * 2);
    }
    else
    {
        if(ordinal < base) return PE_NOT_FOUND;

        index = ordinal - base;
    }

    if(index >= functions) return PE_NOT_FOUND;

    uint32_t target = get32(m + function_table + index * 4);

    if(target == 0) return PE_NOT_FOUND;

    // An address inside the export directory is a forwarder string.
    if(target >= dir && target - dir < size)
    {
        *forwarder = string_at(image, m, target);
        return *forwarder ? PE_OK : PE_BAD_EXPORTS;
    }

    if(target >= image->image_size) return PE_BAD_EXPORTS;

    *rva = target;

    return PE_OK;
}

#define TLS_DIRECTORY_SIZE 40

pe_status pe_tls_directory(const pe_image *image, const void *memory, pe_tls *tls)
{
    const uint8_t *m   = memory;
    uint32_t       dir = image->directory_rva[PE_DIRECTORY_TLS];

    if(!dir || !image->directory_size[PE_DIRECTORY_TLS]) return PE_NOT_FOUND;
    if(!fits(dir, TLS_DIRECTORY_SIZE, image->image_size)) return PE_BAD_TLS;

    tls->start         = get64(m + dir);
    tls->end           = get64(m + dir + 8);
    tls->index_address = get64(m + dir + 16);
    tls->callbacks     = get64(m + dir + 24);
    tls->zero_fill     = get32(m + dir + 32);

    // IMAGE_SCN_ALIGN_*: bits 20 to 23 give 1 << (n - 1) bytes.
    uint32_t align = (get32(m + dir + 36) >> 20) & 0xF;

    tls->alignment = align ? 1U << (align - 1) : 1;

    return tls->end < tls->start ? PE_BAD_TLS : PE_OK;
}