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
 * section, SVG and PNG. The host walks the tree in place, copying nothing it only reads.
 */

#ifndef DOS64_SAPPHIRE_RESOURCE_H
#define DOS64_SAPPHIRE_RESOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <sapphire/draw.h>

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

    /** Finds a resource by its number. Returns NULL when it is not there. */
    sap_resource *sap_resource_find(sap_handle *h, sap_resource_type type, int number);

    /** A resource's data and size. */
    const void *sap_resource_data(sap_handle *h, sap_resource *r, size_t *size);

    /** A string from a string table, by its number. Returns NULL when it is not there. */
    const char *sap_resource_string(sap_handle *h, int table_id, int string_id);

    /** Loads a font from a resource. Returns NULL when the font is corrupt. */
    sap_font *sap_resource_font(sap_handle *h, int resource_id);

    /** Frees a font. */
    void sap_resource_font_free(sap_handle *h, sap_font *f);

    /** Loads an image from a resource. Returns NULL when the image is corrupt. */
    sap_bitmap *sap_resource_image(sap_handle *h, int resource_id);

    /** Loads an icon from the .icon section at the size asked for. Returns NULL when there is none. */
    sap_bitmap *sap_resource_icon(sap_handle *h, int icon_id, int width, int height);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SAPPHIRE_RESOURCE_H
