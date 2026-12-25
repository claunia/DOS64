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
 * @file configure.c
 * @brief MAXVIEW's Configure Application dialog: an application's document types, whether it takes parameters, and
 *        its icon set.
 *
 * Laid out as the ViewMAX User Guide's chapter 6 shows it: the application's name and type, Takes parameters, the
 * Icon type window, which shows a set's application and document icons and scrolls through the sets, and eight
 * Documents fields, with Remove, Cancel and Install.
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <sapphire/control.h>
#include <sapphire/draw.h>

#include "configure.h"
#include "fs.h"
#include "icons.h"

/** The transparent colour, for text backgrounds that leave what is under them (gfx_text's background -1). */
#define TRANS ((sap_colour){0, 0, 0, 0})

/** Ensures @p font is uploaded to the host and returns its handle, uploading on first use as gfx_text did. */
static sap_font *ensure_font(gfx_surface *g, const gfx_font *font)
{
    gfx_font *f = (gfx_font *)font;

    if(!f->handle && f->glyphs)
        f->handle = sap_font_upload(g->h, f->height, f->glyphs);

    return f->handle;
}

/** Links @p obj into its parent's child list, after @p prev (NULL for first). */
static void link_child(sap_object *parent, sap_object *obj, sap_object *prev)
{
    obj->next = NULL;

    if(prev)
        prev->next = obj;
    else
        parent->child = obj;

    parent->last = obj;
}

bool configure_possible(view *v)
{
    item *chosen[1];

    return view_chosen(v, chosen, 1) == 1 && (chosen[0]->kind == ITEM_APPLICATION || chosen[0]->kind == ITEM_DOCUMENT);
}

/** The context the icon-set painter needs, passed through sap_list's paint_data (D403). */
typedef struct
{
    gfx_surface    *g;
    const gfx_font *font;
    uint8_t         text_colour;
} paint_ctx;

/** An icon set in the Icon type window: its application and its documents, named under them.
 *  Called by the host for each visible line of the list box (D403). Draws through sap_draw_* calls,
 *  which send fire-and-forget commands through the pipe; the host drains the pipe after this returns. */
static void paint_set(int x, int y, int w, int h, int line, void *data)
{
    paint_ctx *ctx = (paint_ctx *)data;

    gfx_surface *g  = ctx->g;
    sap_handle  *sh = g->h;
    sap_surface *ss = g->screen;
    sap_colour   fg = g->palette[ctx->text_colour & 0x0F];

    static const char *const labels[2] = {"application", "files"};

    for(int k = 0; k < 2; k++)
    {
        int cx = x + w * (1 + 2 * k) / 4, iy = y + (h - 24 - 16 - 4) / 2;

        icons_draw(ctx->g, line, k == 1, cx - 16, iy, false);
        sap_draw_text(sh, ss, ensure_font(g, ctx->font), cx - (int)strlen(labels[k]) * 4, iy + 28, labels[k],
                      strlen(labels[k]), fg, TRANS);
    }
}

/* Button values returned by sap_dialog_run. */
#define BTN_CANCEL  0
#define BTN_INSTALL 1
#define BTN_REMOVE  2

void configure_application(view *v)
{
    item *chosen[1];

    if(!v->apps || !configure_possible(v))
    {
        sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE, "Select the application to configure,\nor one of its documents.", "&OK", 0);
        return;
    }

    view_chosen(v, chosen, 1);

    // The application: the one selected, or the one configured for the document selected.
    app        a       = {.parameters = true, .app_icon = ICONS_GENERIC, .doc_icon = ICONS_GENERIC};
    const app *current = NULL;

    if(chosen[0]->kind == ITEM_DOCUMENT)
    {
        current = apps_for_document(v->apps, chosen[0]->name);

        if(!current)
        {
            sap_dialog_alert(v->u->g->h, SAP_ICON_NOTE,
                     "No application is configured for this\ndocument. Select its application and\nconfigure it.",
                     "&OK", 0);
            return;
        }
    }
    else
    {
        current = apps_find(v->apps, chosen[0]->name, false);

        // One not configured takes what the programs of its type do.
        const app *pattern = current ? NULL : apps_find(v->apps, chosen[0]->name, true);

        if(pattern) a.parameters = pattern->parameters;

        snprintf(a.name, sizeof(a.name), "%s", chosen[0]->name);
    }

    if(current) a = *current;

    if(a.app_icon == APPS_GENERIC) a.app_icon = ICONS_GENERIC;

    // The name, its type apart, as the guide shows it: in the screen's code page, the application selected as the
    // window shows it, by its alias where the code page does not spell its name.
    char named[ITEM_NAME];

    if(chosen[0]->kind == ITEM_DOCUMENT)
        fs_screen_text(a.name, named, sizeof(named));
    else
        snprintf(named, sizeof(named), "%s", chosen[0]->shown);

    char        label[APPS_NAME + 40], stem[APPS_NAME];
    const char *type = items_type(named);
    size_t      n    = *type ? (size_t)(type - named - 1) : strlen(named);

    snprintf(stem, sizeof(stem), "%.*s", (int)n, named);
    snprintf(label, sizeof(label), "Application name:  %-8.40s  %s%s", stem, *type ? "." : "", type);

    // && shows an & in a label.
    static char shown[sizeof(label) * 2];
    int  k = 0;

    for(const char *p = label; *p && k < (int)sizeof(shown) - 2; p++)
    {
        if(*p == '&') shown[k++] = '&';

        shown[k++] = *p;
    }

    shown[k] = '\0';

    /* Build the newline-separated icon set names for the list box. */
    static char icon_names[ICONS_SETS * 32];
    icon_names[0] = '\0';
    for(int i = 0; i < ICONS_SETS; i++)
    {
        if(i > 0) strcat(icon_names, "\n");
        strcat(icon_names, icons_name(i));
    }

    /* The dialog as a tree of sap_object's (D344, D402). */
    static sap_object root, text_name, chk_params, list_icons;
    static sap_object field_objs[APPS_TYPES];
    static sap_object btn_remove, btn_cancel, btn_install;
    static sap_field  fields[APPS_TYPES];
    static sap_list   list_state;
    static paint_ctx  ctx;

    ctx.g           = v->u->g;
    ctx.font        = v->u->font;
    ctx.text_colour = v->u->theme.text;

    memset(&list_state, 0, sizeof(list_state));
    list_state.selected   = a.app_icon;
    list_state.top        = a.app_icon;
    list_state.paint      = paint_set;
    list_state.paint_data = &ctx;

    for(int i = 0; i < APPS_TYPES; i++)
    {
        memset(&fields[i], 0, sizeof(fields[i]));
        fields[i].max = 3;
        if(i < a.type_count)
        {
            snprintf(fields[i].text, sizeof(fields[i].text), "%s", a.types[i]);
            fields[i].length = (int)strlen(fields[i].text);
            fields[i].cursor = fields[i].length;
        }
    }

    memset(&root, 0, sizeof(root));
    root.kind = SAP_OBJ_BOX;
    root.text = "Configure Application";
    root.w    = 418;
    root.h    = 250;

    sap_object *prev = NULL;

    memset(&text_name, 0, sizeof(text_name));
    text_name.kind = SAP_OBJ_TEXT;
    text_name.x = 16; text_name.y = 14; text_name.h = 16;
    text_name.text = shown;
    link_child(&root, &text_name, prev); prev = &text_name;

    memset(&chk_params, 0, sizeof(chk_params));
    chk_params.kind  = SAP_OBJ_CHECK;
    chk_params.flags = SAP_OBJ_FLAG_SELECTABLE;
    chk_params.x = 168; chk_params.y = 40; chk_params.w = 180; chk_params.h = 16;
    chk_params.text = "&Takes parameters";
    if(a.parameters) chk_params.state |= SAP_OBJ_STATE_CHECKED;
    link_child(&root, &chk_params, prev); prev = &chk_params;

    memset(&list_icons, 0, sizeof(list_icons));
    list_icons.kind  = SAP_OBJ_LIST;
    list_icons.flags = SAP_OBJ_FLAG_SELECTABLE;
    list_icons.x = 16; list_icons.y = 66; list_icons.w = 234; list_icons.h = 132;
    list_icons.text  = icon_names;
    list_icons.value = (uintptr_t)&list_state;
    link_child(&root, &list_icons, prev); prev = &list_icons;

    for(int i = 0; i < APPS_TYPES; i++)
    {
        memset(&field_objs[i], 0, sizeof(field_objs[i]));
        field_objs[i].kind  = SAP_OBJ_FIELD;
        field_objs[i].flags = SAP_OBJ_FLAG_SELECTABLE;
        field_objs[i].x = i ? 344 : 264;
        field_objs[i].y = 66 + 22 * i;
        field_objs[i].w = 60;
        field_objs[i].h = 20;
        field_objs[i].text  = i ? "" : "&Documents:";
        field_objs[i].value = (uintptr_t)&fields[i];
        link_child(&root, &field_objs[i], prev); prev = &field_objs[i];
    }

    memset(&btn_remove, 0, sizeof(btn_remove));
    btn_remove.kind  = SAP_OBJ_BUTTON;
    btn_remove.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    if(!current) btn_remove.state |= SAP_OBJ_STATE_DISABLED;
    btn_remove.text  = "&Remove";
    btn_remove.w = 70; btn_remove.h = 20;
    btn_remove.x = 8; btn_remove.y = 250 - 28;
    btn_remove.value = BTN_REMOVE;
    link_child(&root, &btn_remove, prev); prev = &btn_remove;

    memset(&btn_cancel, 0, sizeof(btn_cancel));
    btn_cancel.kind  = SAP_OBJ_BUTTON;
    btn_cancel.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
    btn_cancel.text  = "&Cancel";
    btn_cancel.w = 70; btn_cancel.h = 20;
    btn_cancel.x = 418 - 70 - 80 - 16; btn_cancel.y = 250 - 28;
    btn_cancel.value = BTN_CANCEL;
    link_child(&root, &btn_cancel, prev); prev = &btn_cancel;

    memset(&btn_install, 0, sizeof(btn_install));
    btn_install.kind  = SAP_OBJ_BUTTON;
    btn_install.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
    btn_install.text  = "&Install";
    btn_install.w = 70; btn_install.h = 20;
    btn_install.x = 418 - 70 - 8; btn_install.y = 250 - 28;
    btn_install.value = BTN_INSTALL;
    link_child(&root, &btn_install, prev);

    int chosen_button = sap_dialog_run(v->u->g->h, &root);

    if(chosen_button == BTN_REMOVE)
        apps_remove(v->apps, a.name);
    else if(chosen_button == BTN_INSTALL)
    {
        a.parameters = (chk_params.state & SAP_OBJ_STATE_CHECKED) != 0;
        a.app_icon = a.doc_icon = list_state.selected == ICONS_GENERIC ? APPS_GENERIC : list_state.selected;
        a.type_count            = 0;

        for(int i = 0; i < APPS_TYPES; i++)
        {
            // TXT, .TXT and *.TXT are all the type TXT.
            const char *t = fields[i].text;

            while(*t == '*' || *t == '.' || *t == ' ') t++;

            if(!*t) continue;

            snprintf(a.types[a.type_count], sizeof(a.types[0]), "%.3s", t);

            for(char *p = a.types[a.type_count]; *p; p++) *p = (char)toupper((unsigned char)*p);

            a.type_count++;
        }

        if(!apps_configure(v->apps, &a))
        {
            sap_dialog_alert(v->u->g->h, SAP_ICON_STOP, "MAXVIEW cannot configure more\napplications.", "&OK", 0);
            return;
        }
    }
    else
        return;

    view_draw(v);
}