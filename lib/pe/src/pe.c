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
#define DIRECTORY_BASERELOC  5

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

    if(directories > DIRECTORY_BASERELOC)
    {
        image->relocations_rva  = get32(opt + OPTIONAL_HEADER_MIN + DIRECTORY_BASERELOC * 8);
        image->relocations_size = get32(opt + OPTIONAL_HEADER_MIN + DIRECTORY_BASERELOC * 8 + 4);
    }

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