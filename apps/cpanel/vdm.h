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
 * @file vdm.h
 * @brief CPANEL's VDM category: the VDM's settings in VDM.INI, each with what it does (D409).
 */

#ifndef CPANEL_VDM_H
#define CPANEL_VDM_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CP_VDM_SETTINGS 256  ///< The most settings listed, as CONFIGURE caps them.
#define CP_VDM_LINE     68   ///< A list line's slot: the mark, [section], name and value, cut to fit.
#define CP_VDM_CHOICES  32   ///< The most choices a setting offers in the change dialog.

    /** The change dialog's own buttons, answered to its own sap_dialog_run loop. */
    enum
    {
        CP_VDM_CMD_OK = 1,
        CP_VDM_CMD_CANCEL,
        CP_VDM_CMD_DEFAULT,
        CP_VDM_CMD_WHAT
    };

    /** The working settings and the dialogs' data, kept while the modal dialogs are rebuilt. Zero-initialize before
     *  use. */
    typedef struct
    {
        cp_text_file ini;
        char         directory[300];  ///< C:\\DOS64, where VDM\\VDM.INI lives.

        unsigned count;
        char     values[CP_VDM_SETTINGS][128], was[CP_VDM_SETTINGS][128];
        bool     in_ini[CP_VDM_SETTINGS];  ///< VDM.INI sets it: the list line's * mark.
        int      selected;
        char     lines[CP_VDM_SETTINGS][CP_VDM_LINE];
        char     list_text[CP_VDM_SETTINGS * CP_VDM_LINE];  ///< The lines joined with \n.
        sap_list list;

        unsigned  editing;            ///< The setting the change dialog is on.
        char      title[80];          ///< The change dialog's title, "[section] name".
        char      default_line[160];  ///< Its "Default: ..." line.
        char      edit[128];          ///< The working value: typed, chosen or defaulted.
        sap_field field;
        char      choice_lines[CP_VDM_CHOICES][40];
        char      choice_text[CP_VDM_CHOICES * 40];  ///< The choices' values joined with \n.
        sap_list  choice_list;
        char      alert[2048];  ///< The What it does text being shown.
    } cp_vdm_state;

    extern cp_vdm_state vdm_state;

    /** Opens VDM.INI and sets the DOS64 directory; reads nothing else, so the host's tests can hand the state its
     *  file. */
    bool cp_vdm_open_files(cp_vdm_state *state, const char *ini, const char *backup, const char *directory);

    /** Reads every setting's value from VDM.INI or its default and rebuilds the list's lines. Pure: no kernel calls.
     */
    void cp_vdm_read_settings(cp_vdm_state *state);

    /** Frees the open file's texts. */
    void cp_vdm_close(cp_vdm_state *state);

    int  cp_vdm_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_vdm_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_vdm_apply(sap_handle *h, const cpanel_category *cat);
    void cp_vdm_open(sap_handle *h, const cpanel_category *cat);
    void cp_vdm_command(sap_handle *h, const cpanel_category *cat, int tab, int command);

    /** Fills objs[0..] with the change dialog's tree for the state's editing setting and returns their number. The
     *  root is a box; the caller links the children and runs the tree. */
    int cp_vdm_build_change(cp_vdm_state *state, sap_object *objs, int cap);

    /** Starts changing setting @p i: the working value, the field and the choice list are initialized from its
     *  current value. Returns false when a free value is too long for a field (79 characters at most). */
    bool cp_vdm_change_begin(cp_vdm_state *state, unsigned i);

    /** The Default button: the editing value becomes the setting's default. */
    void cp_vdm_change_default(cp_vdm_state *state);

    /** OK in the change dialog: the working value is committed to the setting and its list line redrawn. */
    void cp_vdm_change_accept(cp_vdm_state *state);

    /** Builds the What it does text: the setting's help, then the selected choice's. */
    void cp_vdm_help_text(cp_vdm_state *state);

#ifdef __cplusplus
}
#endif

#endif