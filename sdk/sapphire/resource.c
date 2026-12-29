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
 * @brief Loads MENU and DIALOG resources into trees of sap_object's in the program's memory (D344, D403).
 *
 * SRSC compiles a .SRS script's MENU and DIALOG statements into resource data in the program's .rsrc section.
 * These loaders turn that data into the trees of sap_object's the host reads in place (D403): the program
 * supplies the storage, the loaders link it and point the texts into the resource data, which stays mapped for
 * the program's lifetime. Every offset, count and size read from the data is checked; corrupt data is refused,
 * not crashed on.
 *
 * The parsing is pure data transformation, like the string handling beside it: no drawing, no event handling,
 * no window management, which stay in the host. The wrappers take the sap_handle and fetch the data through
 * sap_resource_data(); the parsers take a blob the program already holds, the payload after the SRES header
 * the host has already validated.
 */

#include <string.h>

#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/resource.h>

/* ----- Little-endian readers; every multi-byte field in SRES data is little-endian. */

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)(p[1] << 8)); }

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

#define MENU_ENTRY_SIZE 12 /* depth(2), flags(2), command(4), text offset(4) */
#define DLG_OBJ_SIZE    40 /* links(6), kind(2), flags(2), state(2), x,y,w,h(8), text offset(4), value(4), key(2), modifiers(1), reserved(1), padding(8) */
#define LINK_NONE       0xFFFFu
#define TEXT_NONE       0xFFFFFFFFu

/** The text at payload offset @p off, or NULL when there is none. Sets @p ok to false when the offset or the
 *  termination is outside the payload. */
static const char *text_at(const uint8_t *payload, size_t size, uint32_t off, bool *ok)
{
    if(off == TEXT_NONE) return NULL;

    if(off >= size)
    {
        *ok = false;
        return NULL;
    }

    const char *s = (const char *)(payload + off);

    if(!memchr(s, 0, size - off))
    {
        *ok = false;
        return NULL;
    }

    return s;
}

/* ----- MENUS. */

/**
 * Builds a menu bar tree from a MENU resource's data into @p objects, at most @p capacity of them.
 * @p data is the payload after the SRES header: a count, then count entries of depth, flags, command and text
 * offset, then the texts. Depth 0 entries are the bar's titles, depth 1 their pull-down items; a separator is
 * an item with the separator flag. Returns the bar box (objects[0]), or NULL when the data is corrupt or does
 * not fit.
 *
 * The tree mirrors what a program builds by hand: a box holding a selectable box per title, each title's child
 * a pull-down box of selectable texts whose value is the item's command, and boxes with the separator flag
 * between items. Title and item sizes are measured from the font by the host, as with hand-built trees.
 */
sap_object *sap_resource_menu_parse(const void *data, size_t size, sap_object *objects, size_t capacity)
{
    const uint8_t *p = data;

    if(!p || !objects || capacity < 1 || size < 4) return NULL;

    uint32_t count = get32(p);

    if((uint64_t)count * MENU_ENTRY_SIZE + 4 > size) return NULL;

    /* First pass: validate the depths and count the objects the tree needs. */
    uint32_t titles = 0, items = 0;
    bool     in_title = false;

    for(uint32_t i = 0; i < count; i++)
    {
        const uint8_t *e = p + 4 + i * MENU_ENTRY_SIZE;
        uint16_t       depth = get16(e);
        uint16_t       flags = get16(e + 2);
        bool           ok = true;

        text_at(p, size, get32(e + 8), &ok);
        if(!ok) return NULL;

        if(depth == 0)
        {
            if(flags & SAP_OBJ_FLAG_SEPARATOR) return NULL; /* a separator is an item, not a title */
            titles++;
            in_title = true;
        }
        else if(depth == 1)
        {
            if(!in_title) return NULL; /* an item before any title */
            items++;
        }
        else
            return NULL;
    }

    uint64_t needed = 1 + (uint64_t)titles * 2 + items; /* the bar, each title and its pull-down, the items */

    if(needed > capacity) return NULL;

    /* Second pass: build the tree. */
    memset(objects, 0, (size_t)needed * sizeof(sap_object));

    sap_object *bar = &objects[0];
    bar->kind = SAP_OBJ_BOX;

    sap_object *title = NULL, *pulldown = NULL, *prev_item = NULL, *prev_title = NULL;
    size_t      slot = 1;

    for(uint32_t i = 0; i < count; i++)
    {
        const uint8_t *e = p + 4 + i * MENU_ENTRY_SIZE;
        uint16_t       depth = get16(e);
        uint16_t       flags = get16(e + 2);
        bool           ok = true;
        const char    *text = text_at(p, size, get32(e + 8), &ok);

        if(depth == 0)
        {
            title = &objects[slot++];
            title->kind  = SAP_OBJ_BOX; /* as hand-built titles are: a selectable box with its text */
            title->flags = SAP_OBJ_FLAG_SELECTABLE;
            title->text  = text;
            title->w     = 64; /* as hand-built titles carry; the host measures the text */
            title->h     = 17;

            pulldown = &objects[slot++];
            pulldown->kind = SAP_OBJ_BOX;

            title->child = pulldown;
            title->last  = pulldown;

            if(prev_title)
                prev_title->next = title;
            else
                bar->child = title;

            bar->last  = title;
            prev_title = title;
            prev_item  = NULL;
        }
        else
        {
            sap_object *item = &objects[slot++];

            if(flags & SAP_OBJ_FLAG_SEPARATOR)
            {
                item->kind  = SAP_OBJ_BOX;
                item->flags = SAP_OBJ_FLAG_SEPARATOR;
            }
            else
            {
                item->kind  = SAP_OBJ_TEXT;
                item->flags = SAP_OBJ_FLAG_SELECTABLE;
                item->text  = text;
                item->value = (uintptr_t)get32(e + 4);
            }

            if(prev_item)
                prev_item->next = item;
            else
                pulldown->child = item;

            pulldown->last = item;
            prev_item = item;
        }
    }

    return bar;
}

/* ----- DIALOGS. */

/**
 * Builds a dialog tree from a DIALOG resource's data into @p objects, at most @p capacity of them.
 * @p data is the payload after the SRES header: a count, then count objects of 40 bytes (next, child and last
 * as object indices or 0xFFFF, kind, flags, state, x, y, w, h, text offset, value, key, modifiers), then the
 * texts. Returns the root (objects[0]), or NULL when the data is corrupt or does not fit.
 *
 * When every link is 0xFFFF, as SRSC writes them, the objects form a flat tree: the first is the root and the
 * rest its children, in order. Otherwise the indices are honoured. A FIELD object keeps its maximum length in
 * value until the program points it at its own sap_field, and a LIST object at its sap_list, as with
 * hand-built trees.
 */
sap_object *sap_resource_dialog_parse(const void *data, size_t size, sap_object *objects, size_t capacity)
{
    const uint8_t *p = data;

    if(!p || !objects || capacity < 1 || size < 4) return NULL;

    uint32_t count = get32(p);

    if(count < 1 || (uint64_t)count * DLG_OBJ_SIZE + 4 > size || count > capacity) return NULL;

    bool flat = true;

    for(uint32_t i = 0; i < count; i++)
    {
        const uint8_t *o = p + 4 + i * DLG_OBJ_SIZE;

        if(get16(o) != LINK_NONE || get16(o + 2) != LINK_NONE || get16(o + 4) != LINK_NONE) flat = false;
    }

    memset(objects, 0, count * sizeof(sap_object));

    for(uint32_t i = 0; i < count; i++)
    {
        const uint8_t *o = p + 4 + i * DLG_OBJ_SIZE;
        uint16_t       kind = get16(o + 6);
        bool           ok = true;
        const char    *text = text_at(p, size, get32(o + 20), &ok);

        if(!ok || kind > SAP_OBJ_COMBO) return NULL; /* the last kind */

        objects[i].kind  = kind;
        objects[i].flags = get16(o + 8);
        objects[i].state = get16(o + 10);
        objects[i].x     = get16(o + 12);
        objects[i].y     = get16(o + 14);
        objects[i].w     = get16(o + 16);
        objects[i].h     = get16(o + 18);
        objects[i].text  = text;
        objects[i].value = (uintptr_t)get32(o + 24);
        objects[i].key   = get16(o + 28);
        objects[i].modifiers = (uint8_t)o[30];
        objects[i].reserved  = (uint8_t)o[31];

        if(!flat)
        {
            uint16_t next = get16(o), child = get16(o + 2), last = get16(o + 4);

            if(next != LINK_NONE && next >= count) return NULL;
            if(child != LINK_NONE && child >= count) return NULL;
            if(last != LINK_NONE && last >= count) return NULL;

            objects[i].next  = next == LINK_NONE ? NULL : &objects[next];
            objects[i].child = child == LINK_NONE ? NULL : &objects[child];
            objects[i].last  = last == LINK_NONE ? NULL : &objects[last];
        }
    }

    if(flat && count > 1)
    {
        objects[0].child = &objects[1];
        objects[0].last  = &objects[count - 1];

        for(uint32_t i = 1; i + 1 < count; i++) objects[i].next = &objects[i + 1];
    }

    return &objects[0];
}

/* ----- The wrappers, which fetch the data through the host. */

sap_object *sap_resource_menu(sap_handle *h, int menu_id, sap_object *objects, size_t capacity)
{
    size_t      size = 0;
    const void *data = sap_resource_data(h, SAP_RESTYPE_MENU, menu_id, &size);

    if(!data) return NULL;

    return sap_resource_menu_parse(data, size, objects, capacity);
}

sap_object *sap_resource_dialog(sap_handle *h, int dialog_id, sap_object *objects, size_t capacity)
{
    size_t      size = 0;
    const void *data = sap_resource_data(h, SAP_RESTYPE_TREE, dialog_id, &size);

    if(!data) return NULL;

    return sap_resource_dialog_parse(data, size, objects, capacity);
}
