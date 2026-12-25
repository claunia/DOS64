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

sap_tree *sap_control_tree_load(sap_handle *h, int resource_id)
{
    (void)h; (void)resource_id;
    return 0;
}

void sap_control_tree_free(sap_handle *h, sap_tree *t)
{
    (void)h; (void)t;
}

void sap_control_tree_draw(sap_handle *h, sap_surface *s, sap_tree *t, sap_rect r)
{
    (void)h; (void)s; (void)t; (void)r;
}

sap_object *sap_control_tree_find(sap_handle *h, sap_tree *t, int x, int y)
{
    (void)h; (void)t; (void)x; (void)y;
    return 0;
}

bool sap_control_tree_key(sap_handle *h, sap_tree *t, uint16_t key, uint8_t modifiers)
{
    (void)h; (void)t; (void)key; (void)modifiers;
    return false;
}

int sap_control_get_state(sap_handle *h, sap_object *o)
{
    (void)h; (void)o;
    return 0;
}

void sap_control_set_state(sap_handle *h, sap_object *o, int state)
{
    (void)h; (void)o; (void)state;
}

const char *sap_control_get_text(sap_handle *h, sap_object *o)
{
    (void)h; (void)o;
    return 0;
}

void sap_control_set_text(sap_handle *h, sap_object *o, const char *text)
{
    (void)h; (void)o; (void)text;
}

int sap_menu_run(sap_handle *h, sap_window *w, const sap_menubar *bar, int menu, bool by_mouse)
{
    (void)h; (void)w; (void)bar; (void)menu; (void)by_mouse;
    return 0;
}

void sap_menu_draw(sap_handle *h, sap_surface *s, const sap_menubar *bar, int open)
{
    (void)h; (void)s; (void)bar; (void)open;
}

int sap_dialog_run(sap_handle *h, sap_tree *t)
{
    (void)h; (void)t;
    return -1;
}

int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
{
    (void)h; (void)icon; (void)text; (void)buttons; (void)default_button;
    return -1;
}
