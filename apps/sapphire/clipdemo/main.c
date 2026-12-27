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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file main.c
 * @brief CLIPDEMO.ACC: a demo of the host's multi-format clipboard (D402).
 *
 * Lists the formats the clipboard holds, offers the same hyperlink in three formats at once
 * (text/uri-list, text/html and text/plain), and pastes by order of preference (text/html first,
 * then text/plain), so one copy pastes as a clickable link, as rich text, or as plain text,
 * whichever the receiver supports. The clipboard is the host's, not the program's: what this
 * accessory copies stays on the clipboard for the next program SAPPHIRE runs, this one included,
 * so running it twice shows the first run's formats still there.
 */

#include <stdio.h>
#include <string.h>

#include <sapphire/sapphire.h>
#include <sapphire/control.h>
#include <sapphire/clipboard.h>

/** The .ACC's entry point, which sapcrt1.cpp's dos64_sap_start calls with the host's function table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1; /* No host: sap_init returns NULL (D343). */

    /* The hyperlink this demo copies, in three formats at once. */
    static const char uri[]   = "https://www.dos64.example/";
    static const char html[]  = "<a href=\"https://www.dos64.example/\">DOS64</a>";
    static const char plain[] = "DOS64 (https://www.dos64.example/)";

    /* The receiver's order of preference: rich text first, plain text when there is no rich text. */
    static const char *preference[] = {"text/html", "text/plain", "text/uri-list"};

    static sap_object root, title_obj, list_obj, btn_copy, btn_paste, btn_close;
    static sap_list   list_state;
    static char       list_text[512];

    for(;;)
    {
        /* The formats the clipboard holds now, named, in offer order, one per list line. */
        int count = sap_clipboard_count(h);
        int off   = 0;

        list_text[0] = 0;

        if(count <= 0)
            snprintf(list_text, sizeof(list_text), "(the clipboard is empty)");
        else
            for(int i = 0; i < count && off < (int)sizeof(list_text) - 2; i++)
            {
                const char *name = sap_clipboard_name(h, i);

                if(i > 0) list_text[off++] = '\n';

                off += snprintf(list_text + off, sizeof(list_text) - (size_t)off, "%s", name ? name : "?");
            }

        list_state.top      = 0;
        list_state.selected = -1;

        /* The dialog tree in the program's memory (D403): a title, the formats list, and the buttons. */
        memset(&root, 0, sizeof(root));
        root.kind = SAP_OBJ_BOX;
        root.text = "Clipboard demo";
        root.w    = 380;
        root.h    = 170;

        sap_object *prev = NULL;

        memset(&title_obj, 0, sizeof(title_obj));
        title_obj.kind = SAP_OBJ_TEXT;
        title_obj.x = 10; title_obj.y = 6; title_obj.w = 360; title_obj.h = 16;
        title_obj.text = "The clipboard holds, in offer order:";
        root.child = &title_obj; root.last = &title_obj; prev = &title_obj;

        memset(&list_obj, 0, sizeof(list_obj));
        list_obj.kind  = SAP_OBJ_LIST;
        list_obj.flags = SAP_OBJ_FLAG_SELECTABLE;
        list_obj.x = 10; list_obj.y = 26; list_obj.w = 360; list_obj.h = 84;
        list_obj.text  = list_text;
        list_obj.value = (uintptr_t)&list_state;
        prev->next = &list_obj; root.last = &list_obj; prev = &list_obj;

        memset(&btn_copy, 0, sizeof(btn_copy));
        btn_copy.kind  = SAP_OBJ_BUTTON;
        btn_copy.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT;
        btn_copy.text  = "&Copy link";
        btn_copy.x = 10; btn_copy.y = 120; btn_copy.w = 88; btn_copy.h = SAP_BUTTON_MIN_H;
        btn_copy.value = 1;
        prev->next = &btn_copy; root.last = &btn_copy; prev = &btn_copy;

        memset(&btn_paste, 0, sizeof(btn_paste));
        btn_paste.kind  = SAP_OBJ_BUTTON;
        btn_paste.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
        btn_paste.text  = "&Paste";
        btn_paste.x = 106; btn_paste.y = 120; btn_paste.w = SAP_BUTTON_MIN_W; btn_paste.h = SAP_BUTTON_MIN_H;
        btn_paste.value = 2;
        prev->next = &btn_paste; root.last = &btn_paste; prev = &btn_paste;

        memset(&btn_close, 0, sizeof(btn_close));
        btn_close.kind  = SAP_OBJ_BUTTON;
        btn_close.flags = SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT;
        btn_close.text  = "&Close";
        btn_close.x = 186; btn_close.y = 120; btn_close.w = SAP_BUTTON_MIN_W; btn_close.h = SAP_BUTTON_MIN_H;
        btn_close.value = 0;
        prev->next = &btn_close; root.last = &btn_close;

        int r = sap_dialog_run(h, &root);

        if(r == 1)
        {
            /* Copy: one hyperlink, offered in three formats at once. A copy replaces the clipboard. */
            sap_clipboard_clear(h);
            sap_clipboard_offer(h, "text/uri-list", uri, sizeof(uri) - 1);
            sap_clipboard_offer(h, "text/html", html, sizeof(html) - 1);
            sap_clipboard_offer(h, "text/plain", plain, sizeof(plain) - 1);
            continue;
        }

        if(r == 2)
        {
            /* Paste: the first format of the receiver's preference the clipboard holds. */
            char data[256];
            int  picked = -1;

            for(int i = 0; i < 3 && picked < 0; i++)
            {
                int size = sap_clipboard_get(h, preference[i], NULL, 0);

                if(size > 0)
                {
                    if(size >= (int)sizeof(data)) size = (int)sizeof(data) - 1;

                    sap_clipboard_get(h, preference[i], data, size);
                    data[size] = 0;
                    picked     = i;
                }
            }

            if(picked < 0)
                sap_dialog_alert(h, SAP_ICON_NOTE, "The clipboard holds none of the formats this demo pastes.",
                                 "&OK", 0);
            else
            {
                char text[384];

                snprintf(text, sizeof(text), "Pasted as %s, the first format of its preference the clipboard holds:\n%s",
                         preference[picked], data);
                sap_dialog_alert(h, SAP_ICON_NOTE, text, "&OK", 0);
            }

            continue;
        }

        break; /* Close, or Escape. */
    }

    sap_exit(h);
    return 0;
}
