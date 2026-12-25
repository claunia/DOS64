// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file control.h
 * @brief Sapphire's controls, as programs see them: trees of objects, menus, dialogs, alerts.
 *
 * The AES's object, form and menu parts (D402). Every call takes the sap_handle first and goes to the host over
 * the pipe.
 */

#ifndef DOS64_SDK_SAPPHIRE_CONTROL_H
#define DOS64_SDK_SAPPHIRE_CONTROL_H

#include <stdbool.h>
#include <stdint.h>

#include <sapphire/draw.h>
#include <sapphire/sapphire.h>
#include <sapphire/window.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** A menu item. */
    typedef struct
    {
        const char *label;   ///< NULL for a separator. & marks the underlined letter.
        int         command; ///< The command number the program is sent.
        bool        enabled;
        bool        checked;
    } sap_menu_item;

    /** A menu: a title and its items. */
    typedef struct
    {
        const char    *title;
        sap_menu_item *items;
        int            count;
    } sap_menu;

    /** A menu bar. */
    typedef struct
    {
        sap_menu *menus;
        int       count;
        int       right;  ///< The menus from this one on are at the bar's right end.
    } sap_menubar;

    /** Registers the program's menubar with the host (D404). The host draws the bar and its pull-down menus and
     *  sends SAP_EVENT_MENU with the command when the user picks an item. Call once at start-up; call again to
     *  replace the bar. */
    void sap_menu_bar_set(sap_handle *h, const sap_menubar *bar);

    /** Runs a dialog from a resource until an exit button is chosen. Returns its index, or -1 for Esc. */
    int sap_dialog_run(sap_handle *h, int resource_id);

    /** An alert: an icon, text in lines separated by \n, and buttons separated by |, as "&Cancel|&Retry".
     *  Returns the button chosen, from 0, or -1 for Esc. */
    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button);

    /** The alert icons. */
#define SAP_ICON_NOTE 1  ///< Make note, and go on.
#define SAP_ICON_READ 2  ///< Read the text: help.
#define SAP_ICON_STOP 3  ///< An error.

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_SAPPHIRE_CONTROL_H
