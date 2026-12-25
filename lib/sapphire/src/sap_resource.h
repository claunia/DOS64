// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file resource.h
 * @brief Sapphire's resources: the .rsrc trees and .icon sections of D344.
 *
 * Resources are inside the executable, in PE's .rsrc section with Sapphire's named types (SAPPTREE, SAPPMENU,
 * SAPPSTR, SAPPIMG, SAPPCURS, SAPPFONT, SAPPDATA), a copy per language chosen by COUNTRY=. Icons are in the .icon
 * section, SVG and PNG. The host walks the tree in place, copying nothing it only reads. These are the components
 * inside SAPPHIRE.EXE; programs never include this header.
 */

#ifndef DOS64_SAPPHIRE_RESOURCE_H
#define DOS64_SAPPHIRE_RESOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The resource types (D344). */
    typedef enum
    {
        SAP_RESTYPE_TREE = 1,   ///< A tree of objects: a dialog, a form, a toolbar.
        SAP_RESTYPE_MENU = 2,   ///< A menu bar and its menus.
        SAP_RESTYPE_STRING = 3, ///< A table of strings.
        SAP_RESTYPE_IMAGE = 4,  ///< An image (PNG).
        SAP_RESTYPE_CURSOR = 6, ///< A mouse pointer.
        SAP_RESTYPE_FONT = 7,   ///< A font.
        SAP_RESTYPE_DATA = 8    ///< Bytes the program reads itself.
    } sap_resource_type;

    /** A resource, found by number and language. */
    typedef struct sap_resource sap_resource;

    /** Sets the preferred language identifier for sap_resource_find(), as a Windows LANGID (D344).
     *  The host calls this at start-up with the language of COUNTRY=. The default is US English (0x0409). */
    void sap_resource_set_language(uint16_t langid);

    /** The preferred language identifier sap_resource_find() uses. */
    uint16_t sap_resource_language(void);

    /** Maps a DOS country code to a Windows LANGID (D344). Returns 0x0409 (US English) when the country is
     *  not in the table. */
    uint16_t sap_resource_country_langid(uint16_t country);

    /** Finds a resource by its type and number in the image, choosing the language by COUNTRY= (D344).
     *  Returns NULL when it is not there. */
    sap_resource *sap_resource_find(const void *image_base, sap_resource_type type, int number);

    /** Finds a resource by its type, number and language identifier in the image.
     *  A @p lang of -1 chooses by COUNTRY= as sap_resource_find() does. Returns NULL when it is not there. */
    sap_resource *sap_resource_find_lang(const void *image_base, sap_resource_type type, int number, int lang);

    /** A resource's data and size. */
    const void *sap_resource_data(const sap_resource *r, size_t *size);

    /** A string from a string table resource, by its number. Returns NULL when it is not there. */
    const char *sap_resource_string(const sap_resource *table, int string_id);

    /** The .icon section's header. */
    typedef struct
    {
        uint8_t  signature[4];  ///< "ICON".
        uint16_t version;       ///< 1.
        uint16_t count;         ///< The number of entries.
    } sap_icon_header;

    /** An .icon section entry, 16 bytes (D344). */
    typedef struct
    {
        uint16_t number;       ///< The icon's number; 1 is the program's own.
        uint16_t kind;         ///< 1 SVG, 2 PNG.
        uint16_t width, height;///< The picture's size in pixels.
        uint32_t offset;       ///< From the start of the section.
        uint32_t size;
    } sap_icon_entry;

    /** Finds the .icon section in an image. Returns NULL when there is none. */
    const void *sap_icon_section(const void *image_base, size_t *size);

    /** Finds an icon entry by number and kind. Returns NULL when there is none. */
    const sap_icon_entry *sap_icon_find(const void *section, size_t section_size, int number, int kind);

    /** What sap_icon_choose() decided for an icon at a requested size (D344). */
    typedef enum
    {
        SAP_ICON_CHOICE_NONE = 0,   ///< No entry with the number.
        SAP_ICON_CHOICE_PNG_EXACT, ///< A PNG of exactly the size asked: decode it as it is.
        SAP_ICON_CHOICE_SVG,       ///< An SVG: rasterize it at the size asked.
        SAP_ICON_CHOICE_PNG_SCALED ///< The nearest PNG: decode it and scale it to the size asked.
    } sap_icon_choice;

    /** Chooses the .icon entry for @p number at @p width by @p height (D344): a PNG of the exact size first, then
     *  an SVG rasterized at the size, then the nearest PNG scaled. Returns the choice and, unless NONE, the entry
     *  in @p entry_out. */
    sap_icon_choice sap_icon_choose(const void *section, size_t section_size, int number, int width, int height,
                                    const sap_icon_entry **entry_out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_RESOURCE_H
