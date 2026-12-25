// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file control.c
 * @brief Sapphire's controls: trees of objects, menus, dialogs, alerts.
 *
 * Grown from MAXVIEW's ui.c (D402). The components live in SAPPHIRE.EXE, the host.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <sapphire/control.h>

/* TODO(D402): move MAXVIEW's ui.c here, under Sapphire's names. */

struct sap_object
{
    int unused;
};

struct sap_tree
{
    int unused;
};

sap_theme sap_theme_default(void)
{
    sap_theme t = {0};

    t.text      = SAP_BLACK;
    t.paper     = SAP_WHITE;
    t.mnemonic  = SAP_BLACK;
    t.highlight = SAP_WHITE;
    t.shadow    = SAP_DARK_GRAY;

    t.desktop_pattern = sap_half;
    t.desktop_fg      = SAP_BLUE;
    t.desktop_bg      = SAP_BLACK;

    t.face_pattern = sap_solid;
    t.face_fg      = SAP_LIGHT_GRAY;
    t.face_bg      = SAP_LIGHT_GRAY;

    t.title_pattern = sap_solid;
    t.title_fg      = SAP_WHITE;
    t.title_bg      = SAP_BLUE;

    t.inactive_pattern = sap_half;
    t.inactive_fg      = SAP_LIGHT_GRAY;
    t.inactive_bg      = SAP_WHITE;

    t.info_pattern = sap_solid;
    t.info_fg      = SAP_BLACK;
    t.info_bg      = SAP_LIGHT_GRAY;

    t.track_pattern = sap_half;
    t.track_fg      = SAP_DARK_GRAY;
    t.track_bg      = SAP_LIGHT_GRAY;

    return t;
}

size_t sap_label(const char *label, char *out, size_t size, int *underline)
{
    size_t n = 0;

    if(underline) *underline = -1;

    for(const char *p = label; *p && n + 1 < size; p++)
    {
        if(*p == '&' && p[1])
        {
            if(underline) *underline = (int)n;
            p++;
        }

        out[n++] = *p;
    }

    out[n] = 0;

    return n;
}

char sap_mnemonic(const char *label)
{
    for(const char *p = label; *p; p++)
        if(*p == '&' && p[1]) return (char)toupper((unsigned char)p[1]);

    return 0;
}

int sap_label_width(const char *label)
{
    int    w = 0;
    char   buf[256];
    int    underline;

    sap_label(label, buf, sizeof(buf), &underline);

    for(const char *p = buf; *p; p++) w += 8;

    return w;
}

void sap_field_set(sap_field *f, const char *text, int max)
{
    f->max = max > 79 ? 79 : max;
    strncpy(f->text, text, (size_t)f->max);
    f->text[f->max] = 0;
    f->length = (int)strlen(f->text);
    f->cursor = f->length;
}

bool sap_field_key(sap_field *f, uint16_t key, unsigned shift)
{
    (void)shift;

    /* TODO(D402): as MAXVIEW's ui_field_key did: characters, Backspace, Delete, arrows, Home, End. */
    if(key >= 32 && key < 127 && f->length < f->max)
    {
        f->text[f->cursor] = (char)key;
        f->cursor++;
        f->length++;
        f->text[f->length] = 0;
        return true;
    }

    return false;
}

sap_rect sap_menubar_title(const sap_menubar *bar, int menu, int width)
{
    (void)bar; (void)menu; (void)width;
    sap_rect r = {0, 0, 0, 0};
    return r;
}

sap_rect sap_menu_box(const sap_menubar *bar, int menu, int width)
{
    (void)bar; (void)menu; (void)width;
    sap_rect r = {0, 0, 0, 0};
    return r;
}

sap_rect sap_menu_item_rect(const sap_menubar *bar, int menu, int item, int width)
{
    (void)bar; (void)menu; (void)item; (void)width;
    sap_rect r = {0, 0, 0, 0};
    return r;
}

int sap_menubar_at(const sap_menubar *bar, int x, int y, int width)
{
    (void)bar; (void)x; (void)y; (void)width;
    return -1;
}

int sap_menu_item_at(const sap_menubar *bar, int menu, int x, int y, int width)
{
    (void)bar; (void)menu; (void)x; (void)y; (void)width;
    return -1;
}

int sap_menubar_find(const sap_menubar *bar, char letter)
{
    (void)bar; (void)letter;
    return -1;
}
