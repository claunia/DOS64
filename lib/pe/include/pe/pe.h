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
        PE_TRUNCATED,         ///< The file ends inside a header or a section.
        PE_BAD_DOS_HEADER,    ///< No MZ signature, or e_lfanew is out of range.
        PE_BAD_SIGNATURE,     ///< No PE signature where e_lfanew points.
        PE_NOT_AMD64,         ///< The machine is not AMD64.
        PE_NOT_PE32_PLUS,     ///< The optional header is not PE32+ or is too small.
        PE_BAD_LAYOUT,        ///< Image size, header size or entry point are inconsistent.
        PE_BAD_SECTION,       ///< A section lies outside the file or the image.
        PE_BAD_RELOCATION,    ///< The relocation directory is malformed or has an unsupported type.
        PE_NO_RELOCATIONS,    ///< The image must move but its relocations were stripped.
        PE_BUFFER_TOO_SMALL,  ///< The destination is smaller than the image.
        PE_BAD_IMPORTS,       ///< The import directory is malformed.
        PE_BAD_EXPORTS,       ///< The export directory is malformed.
        PE_BAD_TLS,           ///< The TLS directory is malformed.
        PE_NOT_FOUND,         ///< No such export, or no such directory.
        PE_END                ///< Past the last import module or entry.
    } pe_status;

/// Subsystems DOS64 uses.
#define PE_SUBSYSTEM_NATIVE          1
#define PE_SUBSYSTEM_EFI_APPLICATION 10
#define PE_SUBSYSTEM_SAPPHIRE        0x5341  ///< A Sapphire .APP program (D343, D403).

/// COFF characteristics.
#define PE_FILE_RELOCS_STRIPPED 0x0001
#define PE_FILE_DLL             0x2000

/// Data directories.
#define PE_DIRECTORY_EXPORT       0
#define PE_DIRECTORY_IMPORT       1
#define PE_DIRECTORY_BASERELOC    5
#define PE_DIRECTORY_TLS          9
#define PE_DIRECTORY_DELAY_IMPORT 13
#define PE_DIRECTORIES            16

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

        uint64_t stack_reserve;                  ///< The stack size the image asks for.
        uint32_t directory_rva[PE_DIRECTORIES];  ///< Every data directory; 0 for those the image lacks.
        uint32_t directory_size[PE_DIRECTORIES];
    } pe_image;

    /** A DLL an image imports from, in an image laid out by pe_load(). */
    typedef struct
    {
        const char *dll;          ///< Its name, inside the image.
        uint32_t    lookup_rva;   ///< The import lookup table, or the address table when there is none.
        uint32_t    address_rva;  ///< The import address table, which the loader fills.
    } pe_import_module;

    /** One import of a module. */
    typedef struct
    {
        uint32_t    slot_rva;  ///< Where its address goes.
        const char *name;      ///< Its name, inside the image, or NULL when imported by ordinal.
        uint16_t    hint;      ///< For a name: where in the export name table to look first.
        uint16_t    ordinal;   ///< For an ordinal import.
    } pe_import;

    /** The TLS directory of a laid-out, relocated image: addresses, not RVAs. */
    typedef struct
    {
        uint64_t start;  ///< The template of the TLS block.
        uint64_t end;
        uint64_t index_address;  ///< Where the loader writes the image's TLS index.
        uint64_t callbacks;      ///< A list of callback addresses ending with 0, or 0.
        uint32_t zero_fill;      ///< Zero bytes after the template.
        uint32_t alignment;      ///< Of the block, from the characteristics; 1 when not given.
    } pe_tls;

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

    /**
     * The @p index th DLL the image imports from, counting from 0, in an image laid out by pe_load(). PE_END past the
     * last one, and for an image without imports.
     */
    pe_status pe_import_module_at(const pe_image *image, const void *memory, uint32_t index, pe_import_module *module);

    /** The @p index th import of a module, counting from 0; PE_END past the last one. */
    pe_status pe_import_at(const pe_image *image, const void *memory, const pe_import_module *module, uint32_t index,
                           pe_import *import);

    /**
     * Finds an export of a laid-out image by name, trying @p hint first, or by ordinal when @p name is NULL. Gives its
     * RVA, or, for an export forwarded to another DLL, sets @p forwarder to the "DLL.name" or "DLL.#ordinal" string
     * inside the image. PE_NOT_FOUND when there is no such export.
     */
    pe_status pe_find_export(const pe_image *image, const void *memory, const char *name, uint16_t hint,
                             uint16_t ordinal, uint32_t *rva, const char **forwarder);

    /** The TLS directory of a laid-out, relocated image; PE_NOT_FOUND when it has none. */
    pe_status pe_tls_directory(const pe_image *image, const void *memory, pe_tls *tls);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PE_PE_H