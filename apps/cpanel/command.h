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
 * @file command.h
 * @brief CPANEL's COMMAND.COM category: the prompt with its $ codes and preview, and COMMAND.INI's directives (D409).
 */

#ifndef CPANEL_COMMAND_H
#define CPANEL_COMMAND_H

#include "cpanel.h"
#include "settings.h"

#include <shell/directives.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The COMMAND.COM dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_CMD_TAB_PROMPT,
        CP_CMD_TAB_DIRECTIVES
    };

#define CP_CMD_DIRECTIVES 64  ///< The most directives listed, as CONFIGURE caps them.
#define CP_CMD_CODES      28  ///< The prompt's $ codes offered.
#define CP_CMD_LINE       80  ///< A directive list line's slot.
#define CP_CMD_CHOICES    8   ///< The most choices a directive offers in the change dialog, as CONFIGURE caps them.
#define CP_CMD_PREVIEW_W  46  ///< The preview's width in characters.
#define CP_CMD_PREVIEW_L  3   ///< The preview's lines.

    /** The working settings and the dialogs' data, kept while the modal dialogs are rebuilt. Zero-initialize before
     *  use. */
    typedef struct
    {
        cp_text_file autoexec, config, command_ini;
        char         directory[300];  ///< C:\\DOS64.

        /* The prompt. */
        char      prompt[128], was_prompt[128];  ///< "" for COMMAND.COM's own.
        char      shown_prompt[80];              ///< What the field shows; longer prompts keep their unedited value.
        sap_field prompt_field;
        int       code_selected;
        char      codes_text[CP_CMD_CODES * 40];  ///< The codes' texts joined with \n.
        sap_list  codes_list;
        char      preview[CP_CMD_PREVIEW_L][CP_CMD_PREVIEW_W + 1];
        bool      preview_escaped;  ///< Escape sequences were left out of the preview.

        /* COMMAND.INI's directives, but those DOS64 leaves. */
        const shell_directive *directives[CP_CMD_DIRECTIVES];
        char                   values[CP_CMD_DIRECTIVES][128], was[CP_CMD_DIRECTIVES][128];
        const char            *sections[CP_CMD_DIRECTIVES];  ///< The section that gives each, NULL for none.
        char                   lines[CP_CMD_DIRECTIVES][CP_CMD_LINE];
        char                   list_text[CP_CMD_DIRECTIVES * CP_CMD_LINE];
        sap_list               list;
        unsigned               count;
        int                    selected;

        /* The directive change dialog's working data. */
        unsigned  editing;
        char      default_line[160];
        char      edit[128];
        sap_field field;
        char      choice_lines[CP_CMD_CHOICES][40];
        char      choice_text[CP_CMD_CHOICES * 40];
        sap_list  choice_list;
        char      alert[2048];
    } cp_command_state;

    extern cp_command_state command_state;

    /** Opens AUTOEXEC.BAT and CONFIG.SYS; reads nothing else, so the host's tests can hand the state its files. */
    bool cp_command_open_files(cp_command_state *state, const char *autoexec, const char *autoexec_backup,
                               const char *config, const char *config_backup, const char *directory);

    /** Opens COMMAND.INI. */
    bool cp_command_open_ini(cp_command_state *state, const char *ini, const char *ini_backup);

    /** COMMAND.INI's path: beside the shell CONFIG.SYS's SHELL= names when it has one there, else the boot drive's
     *  root, as CONFIGURE finds it through COMSPEC. The kernel's calls are the caller's to stub in tests. */
    void cp_command_ini_path(cp_command_state *state, char boot, char *path, size_t path_size, char *backup,
                             size_t backup_size);

    /** Reads the prompt from AUTOEXEC.BAT and the directives from COMMAND.INI and rebuilds both lists. Pure: no
     *  kernel calls. */
    void cp_command_read_settings(cp_command_state *state);

    /** Expands the prompt into the preview's lines, as COMMAND.COM shows it, with escape sequences left out. The
     *  kernel's calls are the caller's to stub in tests. */
    void cp_command_preview(cp_command_state *state);

    /** Frees the open files' texts. */
    void cp_command_close(cp_command_state *state);

    int  cp_command_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_command_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_command_apply(sap_handle *h, const cpanel_category *cat);
    void cp_command_open(sap_handle *h, const cpanel_category *cat);
    void cp_command_command(sap_handle *h, const cpanel_category *cat, int tab, int command);

    /** Starts changing directive @p i: the working value, the field and the choice list are initialized from its
     *  current value. Returns false when a free value is too long for a field (79 characters at most). */
    bool cp_command_change_begin(cp_command_state *state, unsigned i);

    /** Fills objs[0..] with the directive change dialog's tree and returns their number. The root is a box; the
     *  caller links the children and runs the tree. */
    int cp_command_build_change(cp_command_state *state, sap_object *objs, int cap);

    /** The Default button: the working value becomes the directive's default. */
    void cp_command_change_default(cp_command_state *state);

    /** OK in the change dialog: validates the working value, saying why not in the state's alert when it is not one
     *  the directive takes; commits it and redraws the list line when it is. Returns whether it was committed. */
    bool cp_command_change_accept(cp_command_state *state);

    /** Commits the working value without validation and redraws the list line: the Default button's path. */
    void cp_command_change_commit(cp_command_state *state);

    /** Builds the What it does text: the directive's help, then the selected choice's. */
    void cp_command_help_text(cp_command_state *state);

#ifdef __cplusplus
}
#endif

#endif