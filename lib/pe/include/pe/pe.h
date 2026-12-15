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
 * @file pe.h
 * @brief PE32+ image parsing, loading and relocation.
 *
 * Used by the loader for the kernel, by the kernel for drivers and programs, and on the host for tests and tools. Only
 * AMD64 PE32+ images are accepted. Every offset read from the file is checked against the file or image size, so a
 * malformed file yields an error instead of a fault.
 */

#ifndef DOS64_PE_PE_H
#define DOS64_PE_PE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Result of the PE functions. */
    typedef enum
    {
        PE_OK = 0,
        PE_TRUNCATED,        ///< The file ends inside a header or a section.
        PE_BAD_DOS_HEADER,   ///< No MZ signature, or e_lfanew is out of range.
        PE_BAD_SIGNATURE,    ///< No PE signature where e_lfanew points.
        PE_NOT_AMD64,        ///< The machine is not AMD64.
        PE_NOT_PE32_PLUS,    ///< The optional header is not PE32+ or is too small.
        PE_BAD_LAYOUT,       ///< Image size, header size or entry point are inconsistent.
        PE_BAD_SECTION,      ///< A section lies outside the file or the image.
        PE_BAD_RELOCATION,   ///< The relocation directory is malformed or has an unsupported type.
        PE_NO_RELOCATIONS,   ///< The image must move but its relocations were stripped.
        PE_BUFFER_TOO_SMALL  ///< The destination is smaller than the image.
    } pe_status;

/// Subsystems DOS64 uses.
#define PE_SUBSYSTEM_NATIVE          1
#define PE_SUBSYSTEM_EFI_APPLICATION 10

/// COFF characteristics.
#define PE_FILE_RELOCS_STRIPPED 0x0001

    /** What pe_parse() found in a file. The file must stay in memory while the structure is used. */
    typedef struct
    {
        const uint8_t *file;
        size_t         file_size;

        uint64_t image_base;    ///< Preferred load address.
        uint32_t image_size;    ///< Bytes the image takes in memory.
        uint32_t headers_size;  ///< Bytes of headers copied to the start of the image.
        uint32_t entry_rva;     ///< Entry point, relative to the image start; 0 when there is none.

        uint16_t subsystem;
        uint16_t dll_characteristics;
        uint16_t characteristics;
        uint16_t section_count;
        uint32_t section_table;  ///< File offset of the section table.

        uint32_t relocations_rva;   ///< Base relocation directory, relative to the image start.
        uint32_t relocations_size;  ///< Size of the base relocation directory, 0 when there is none.
    } pe_image;

    /** Returns a short English description of @p status. */
    const char *pe_status_text(pe_status status);

    /** Checks that @p file is an AMD64 PE32+ image and fills @p image. */
    pe_status pe_parse(pe_image *image, const void *file, size_t size);

    /**
     * Lays out the image in @p memory: copies the headers and every section to their relative addresses and fills the
     * rest with zeros. @p memory_size must be at least image->image_size.
     */
    pe_status pe_load(const pe_image *image, void *memory, size_t memory_size);

    /**
     * Applies the base relocations of an image laid out by pe_load(), so it can run at @p new_base instead of its
     * preferred address.
     */
    pe_status pe_relocate(const pe_image *image, void *memory, uint64_t new_base);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PE_PE_H