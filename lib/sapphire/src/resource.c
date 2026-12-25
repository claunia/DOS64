// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file resource.c
 * @brief Sapphire's resources: the .rsrc trees and .icon sections of D344.
 *
 * The host walks the .rsrc tree in place, copying nothing it only reads (D344). The components live in SAPPHIRE.EXE,
 * the host.
 */

#include <sapphire/resource.h>

/* TODO(D402): implement the .rsrc tree walk and .icon section reader of D344. */

struct sap_resource
{
    int unused;
};

sap_resource *sap_resource_find(sap_handle *h, sap_resource_type type, int number)
{
    (void)h; (void)type; (void)number;
    return 0;
}

const void *sap_resource_data(sap_handle *h, sap_resource *r, size_t *size)
{
    (void)h; (void)r;
    if(size)
        *size = 0;
    return 0;
}

const char *sap_resource_string(sap_handle *h, int table_id, int string_id)
{
    (void)h; (void)table_id; (void)string_id;
    return 0;
}

sap_font *sap_resource_font(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return 0;
}

void sap_resource_font_free(sap_handle *h, sap_font *f)
{
    (void)h; (void)f;
}

sap_bitmap *sap_resource_image(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return 0;
}

sap_bitmap *sap_resource_icon(sap_handle *h, int icon_id, int width, int height)
{
    (void)h; (void)icon_id; (void)width; (void)height;
    return 0;
}
