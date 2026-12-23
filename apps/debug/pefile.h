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
 * @file pefile.h
 * @brief PE32+ files as DEBUG reads them for their debugging information: sections, long names, the debug directory
 * and the exports.
 *
 * A program, a DLL or a debug file split from one (D379). Section names longer than eight characters are the COFF
 * string table's, which the header names as /n; a section the linker cut to eight characters is found by its full
 * name too, as .eh_frame is .eh_fram in an image. Every offset is checked against the file.
 */

#ifndef DOS64_DEBUG_PEFILE_H
#define DOS64_DEBUG_PEFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PEFILE_NAME_MAX 64

    typedef enum
    {
        PEFILE_OK,
        PEFILE_NOT_PE,     ///< No MZ or PE signature, or not AMD64 PE32+.
        PEFILE_TRUNCATED,  ///< A header lies outside the file.
        PEFILE_NO_MEMORY,
    } pefile_status;

    typedef struct
    {
        char     name[PEFILE_NAME_MAX];  ///< The full name, from the string table for a /n name.
        uint32_t virtual_address;        ///< Its RVA.
        uint32_t virtual_size;
        uint32_t raw_offset;  ///< Where its bytes are in the file.
        uint32_t raw_size;    ///< Bytes in the file: 0 for the sections a debug file emptied.
        uint32_t characteristics;
    } pefile_section;

    typedef struct
    {
        const char *name;     ///< NULL for one exported by ordinal alone.
        uint32_t    rva;      ///< Its address, relative to the image's base; 0 for a forwarder.
        uint32_t    ordinal;  ///< With the export table's base added.
        const char *forward;  ///< The DLL and name it forwards to, or NULL.
    } pefile_export;

    typedef struct
    {
        const uint8_t  *data;
        size_t          size;
        uint64_t        image_base;  ///< The base it was linked at.
        uint32_t        image_size;
        uint32_t        entry;  ///< The entry point's RVA, 0 for none.
        bool            dll;
        pefile_section *sections;
        uint16_t        section_count;
        bool            has_codeview;  ///< The debug directory has an RSDS entry: guid, age and pdb_name are valid.
        uint8_t         guid[16];      ///< As stored: its first three fields little-endian.
        uint32_t        age;
        const char     *pdb_name;  ///< The PDB the entry names, "" when none.
        const char     *dll_name;  ///< The name the export table gives, or NULL.
        pefile_export  *exports;   ///< Sorted by RVA.
        size_t          export_count;
    } pefile;

    /** Reads the headers, sections, debug directory and exports of the file in @p data, which must stay in memory. */
    pefile_status pefile_parse(pefile *pe, const void *data, size_t size);

    /** Frees what pefile_parse() allocated. */
    void pefile_free(pefile *pe);

    /** The section of that name: its full name, or the eight characters the linker cut it to. NULL when none. */
    const pefile_section *pefile_find(const pefile *pe, const char *name);

    /**
     * The bytes of the section named @p name in the file, as many as it holds and its virtual size says are used.
     * False when there is no such section or it has no bytes in the file.
     */
    bool pefile_section_bytes(const pefile *pe, const char *name, const uint8_t **bytes, size_t *size);

    /** The file's bytes at @p rva and how many follow in its section; NULL when the file has none there. */
    const uint8_t *pefile_at_rva(const pefile *pe, uint32_t rva, size_t *available);

    /**
     * The name of an image's directory in a symbol tree (D379): the GUID's 32 hexadecimal digits and the age in
     * hexadecimal, in @p out of at least 41 bytes. False when the file has no CodeView entry.
     */
    bool pefile_symbol_key(const pefile *pe, char *out, size_t size);

    /** The export at or before @p rva, or NULL. */
    const pefile_export *pefile_export_at(const pefile *pe, uint32_t rva);

#ifdef __cplusplus
}
#endif

#endif