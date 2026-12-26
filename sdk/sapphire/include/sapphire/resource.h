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
 * @brief Sapphire's resources, as programs see them: the .rsrc trees and .icon sections of D344.
 *
 * Resources are inside the executable, in PE's .rsrc section with Sapphire's named types. Every call takes the
 * sap_handle first and goes to the host through the function table (D343); the host walks the tree in place.
 *
 * The type (sap_resource_type) is defined in <sapphire/sapphire.h>, which includes this header.
 */

#ifndef DOS64_SDK_SAPPHIRE_RESOURCE_H
#define DOS64_SDK_SAPPHIRE_RESOURCE_H

#include <stddef.h>
#include <stdint.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A string from a string table, by its number. Returns NULL when it is not there. */
    const char *sap_resource_string(sap_handle *h, int table_id, int string_id);

    /** A resource's data and size. Returns NULL when it is not there. */
    const void *sap_resource_data(sap_handle *h, sap_resource_type type, int number, size_t *size);

    /** Loads a font from a resource. Returns NULL when the font is corrupt. */
    sap_font *sap_resource_font(sap_handle *h, int resource_id);

    /** Frees a font. */
    void sap_resource_font_free(sap_handle *h, sap_font *f);

    /** Loads an image from a resource. Returns NULL when the image is corrupt. */
    sap_bitmap *sap_resource_image(sap_handle *h, int resource_id);

    /** Loads an icon from the .icon section at the size asked for. Returns NULL when there is none. */
    sap_bitmap *sap_resource_icon(sap_handle *h, int icon_id, int width, int height);

    /**
     * Builds a menu bar tree from a MENU resource into @p objects, at most @p capacity of them, and returns
     * the bar box. The tree is the one the host reads in place (D403): a selectable box per title, each
     * title's child a pull-down box of selectable texts whose value is the item's command, and separator
     * boxes between items. The texts point into the program's mapped image, so the tree stays valid as long
     * as the program runs. Returns NULL when the resource is missing, corrupt, or does not fit in @p objects.
     */
    sap_object *sap_resource_menu(sap_handle *h, int menu_id, sap_object *objects, size_t capacity);

    /**
     * Builds a dialog tree from a DIALOG resource into @p objects, at most @p capacity of them, and returns
     * the root, the first object. A FIELD object keeps its maximum length in value until the program points
     * it at its own sap_field, and a LIST object at its sap_list, as with hand-built trees. Returns NULL when
     * the resource is missing, corrupt, or does not fit in @p objects.
     */
    sap_object *sap_resource_dialog(sap_handle *h, int dialog_id, sap_object *objects, size_t capacity);

    /**
     * The parsers behind the loaders above, for a blob the program already holds: the resource's payload,
     * after the SRES header the host validates. Every offset, count and size is checked; corrupt data is
     * refused, not crashed on.
     */
    sap_object *sap_resource_menu_parse(const void *data, size_t size, sap_object *objects, size_t capacity);
    sap_object *sap_resource_dialog_parse(const void *data, size_t size, sap_object *objects, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_RESOURCE_H
