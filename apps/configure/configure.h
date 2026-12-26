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
 * @file configure.h
 * @brief What CONFIGURE's subjects share: the files it edits, the wizard's pages, and their buttons and lists.
 *
 * Each subject, in a file of its own, reads what the files set now into its own state when CONFIGURE starts, shows
 * its pages, which change only that state, and puts the choices into the files' texts when the summary is made: so
 * Back and Next go anywhere and every choice is kept, and nothing is written before the last page.
 */

#ifndef DOS64_CONFIGURE_H
#define DOS64_CONFIGURE_H

#include <stdbool.h>
#include <stddef.h>

#include <tui/tui.h>

#include "edit.h"
#include "sap_theme.h"

/** The files CONFIGURE edits. */
typedef enum
{
    FILE_CONFIG,    ///< CONFIG.SYS, in the boot drive's root.
    FILE_AUTOEXEC,  ///< AUTOEXEC.BAT, in the boot drive's root.
    FILE_UNDELETE,  ///< UNDELETE.INI, in \DOS64: the drives' delete protection.
    FILE_NETCFG,    ///< NET.CFG, in \DOS64: the network cards' addresses.
    FILE_VDM,       ///< VDM.INI, in \DOS64\VDM: the VDM's settings.
    FILE_COMMAND,   ///< COMMAND.INI, beside COMMAND.COM or in the boot drive's root: the shell's settings.
    FILE_LOADER,    ///< LOADER.INI, \EFI\DOS64 where the loader is: the EFI System partition, usually (D262).
    FILE_SAPPHIRE,  ///< SAPPHIRE.INI, in \DOS64: the system theme and the directory of Sapphire's programs (D269).
    FILE_COUNT
} configure_file_id;

typedef struct
{
    const char *name;       ///< As the summary shows it: "CONFIG.SYS".
    char        path[300];  ///< Where it is.
    char        backup[300];
    bool        exists;    ///< Whether it was there; one that was not is made when something goes in it.
    bool        loader;    ///< On the loader's volume, through lib/efiboot, not a DOS file.
    config_text original;  ///< As it was read.
    config_text text;      ///< As it will be written: the original with the choices put in.
} configure_file;

/** A page: shows itself and returns what was pressed. */
typedef struct
{
    const char *title;
    int (*show)(bool first);  ///< CONFIGURE_NEXT, CONFIGURE_BACK or CONFIGURE_CANCEL; @p first: no Back.
    bool (*applies)(void);    ///< Whether the page is shown now; NULL for always.
} configure_page;

/** A subject, a category of settings: its pages, as many as it needs, and how it reads and writes the files. */
typedef struct
{
    const char *name;     ///< The category, on the top line: "Regional settings".
    void (*read)(void);   ///< What the files set now, into the subject's state.
    void (*apply)(void);  ///< The choices that differ from what the files set, into the files' texts.
    const configure_page *pages;
    unsigned              page_count;

    /**
     * What the subject does itself when the changes are written, besides changing the files, as the summary lists it:
     * NULL for nothing. Optional.
     */
    const char *(*action)(void);

    /** Does the action, before any file is written: false, with why in @p why, stops the writing. Optional. */
    bool (*act)(char *why, size_t size);
} configure_subject;

enum
{
    CONFIGURE_NEXT = 1,
    CONFIGURE_BACK,
    CONFIGURE_CANCEL,
    CONFIGURE_SUMMARY,  ///< Ctrl+End, or End but on a page with a field: to the last page, the changes.
    CONFIGURE_INDEX,    ///< Ctrl+Home, or Home but on a page with a field: to the first, the index of categories.
    CONFIGURE_GOTO,     ///< The index: to the page in configure.go_to.
};

/** CONFIGURE's own state. */
extern struct configure
{
    tui_screen     screen;
    char           directory[260];  ///< \DOS64, where CONFIGURE and the system's files are.
    char           boot;            ///< The drive DOS64 started from, COMMAND.COM's.
    configure_file files[FILE_COUNT];
    int            go_to;  ///< The page the index chose.
} configure;

/** A file's text, as it will be written. */
static inline config_text *configure_text(configure_file_id id) { return &configure.files[id].text; }

/** A file's text, as it was read. */
static inline const config_text *configure_original(configure_file_id id) { return &configure.files[id].original; }

/** Reads a whole file, its length in @p size: NULL when it is not there or memory is short. */
void *configure_read_file(const char *path, size_t *size);

/** A page's buttons, at its foot on row @p row: Back, @p next and Cancel; Back is off on the first page. */
unsigned configure_buttons(tui_control *controls, unsigned at, int row, bool first, const char *next);

/** Runs a page's dialog of @p rows rows, @p focus its first focused control: what was pressed. */
int configure_run(const char *title, tui_control *controls, unsigned count, int rows, int focus);

/**
 * Puts @p explanation, what a page's setting does, as label controls from @p row, wrapped to the dialog's width:
 * the controls added are counted in @p at, and the rows they take returned.
 */
int configure_explain(tui_control *controls, unsigned *at, int row, const char *explanation);

/** A page with a list, its setting explained above it: the item chosen in @p selected. */
int configure_list_page(const char *title, const char *explanation, const char *text, char *const *items,
                        unsigned count, int *selected, bool first);

/** A page of choices, its setting explained above them, one of which is taken: @p chosen is its index. */
int configure_choice_page(const char *title, const char *explanation, const char *text, const char *const *choices,
                          unsigned count, unsigned *chosen, bool first);

/**
 * A page with a value to type, its setting explained above it: @p value, of @p size bytes, edited in place. Next
 * passes only when @p valid, if given, takes the value; otherwise it says why, in @p why, and the page stays.
 */
int configure_field_page(const char *title, const char *explanation, const char *text, char *value, size_t size,
                         bool (*valid)(const char *value, char *why, size_t why_size), bool first);

/** A page of check boxes, its setting explained above them: @p checked, one for each label, changed in place. */
int configure_check_page(const char *title, const char *explanation, const char *text, const char *const *labels,
                         bool *checked, unsigned count, bool first);

/**
 * A page of up to 6 values to type, each after its label, its settings explained above them: @p values, each of
 * @p size bytes, edited in place, shown as stars when @p secret. Next passes only when @p valid, if given, takes them
 * all; otherwise it says why.
 */
int configure_fields_page(const char *title, const char *explanation, const char *const *labels, char **values,
                          size_t size, unsigned count, bool (*valid)(char **values, char *why, size_t why_size),
                          bool secret, bool first);

/** A page of a list of check boxes, its setting explained above it: @p checks says which of @p items are checked. */
int configure_check_list_page(const char *title, const char *explanation, const char *text, char *const *items,
                              bool *checks, unsigned count, bool first);

/** A value a setting takes, and what it does. */
typedef struct
{
    const char *value;
    const char *help;
} configure_choice;

/**
 * The dialog that changes a setting of many, as the VDM's: its help, its default, then its @p count choices, with what
 * the one highlighted does, or a field when it has none. @p value, of @p size bytes, is changed by OK, or by Default to
 * @p default_value, "" when NULL: true then. @p valid, if given, checks a typed value with @p context, saying why
 * not. The help's paragraphs are joined, and broken again at the dialog's width.
 */
bool configure_setting_dialog(const char *title, const char *help, const char *default_value,
                              const configure_choice *choices, unsigned count, char *value, size_t size,
                              bool (*valid)(const void *context, const char *value, char *why, size_t why_size),
                              const void *context);

/** Whether a network card's driver is chosen in the Hardware category, or loaded by CONFIG.SYS before it is seen. */
bool configure_network(void);

/** Whether a Wi-Fi card's driver is chosen in the Hardware category, or loaded by CONFIG.SYS before it is seen. */
bool configure_wifi(void);

/** Whether a sound card's driver is chosen in the Hardware category, or loaded by CONFIG.SYS before it is seen. */
bool configure_sound(void);

/** Puts @p theme into SAPPHIRE.INI's @p text: every line that sets a Theme key out — a key this CONFIGURE
 *  does not know kept — and the new block in at the end, every other line as it was (D269). Makes no system
 *  call, so the host's unit tests check it. */
void configure_theme_write(config_text *text, const sap_theme *theme);

/** Whether ANSI.SYS is chosen in the Screen category, or loaded by CONFIG.SYS before it is seen. */
bool configure_ansi(void);

/** Whether the kernel's log is to write to COM1, as the Loader category chooses: the Serial ports leave COM1 to it. */
bool configure_log_serial(void);

/** The network card drivers chosen, as configure_network() takes them, by name without extension: their number. */
unsigned configure_network_drivers(const char **names, unsigned max);

/** The subjects, in the order of their pages. */
extern const configure_subject configure_command, configure_country, configure_loader, configure_disks,
    configure_hardware, configure_network_subject, configure_startup, configure_screen, configure_serial,
    configure_system, configure_theme, configure_time, configure_vdm;

#endif  // DOS64_CONFIGURE_H