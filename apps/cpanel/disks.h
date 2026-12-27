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
 * @file disks.h
 * @brief CPANEL's Disks category: file system drivers, delete protection, MIRROR, XDF and disk security (D409).
 */

#ifndef CPANEL_DISKS_H
#define CPANEL_DISKS_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Disks dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_DISK_TAB_FSDS,
        CP_DISK_TAB_PROTECT,
        CP_DISK_TAB_MIRROR,
        CP_DISK_TAB_XDF,
        CP_DISK_TAB_SECURITY,
        CP_DISK_TAB_MASTER,
        CP_DISK_TAB_KEYS
    };

    /** Delete protection's choices. */
    enum
    {
        CP_DISK_PROTECT_NONE,
        CP_DISK_PROTECT_SENTRY,
        CP_DISK_PROTECT_TRACKER
    };

    /** What the Security tab chooses: keeping it as it is, whether on or off, is 0. */
    enum
    {
        CP_DISK_SECURITY_KEEP,
        CP_DISK_SECURITY_ON,  ///< Turn it on, or change the keys when it is on.
        CP_DISK_SECURITY_OFF
    };

#define CP_DISK_FSDS 32  ///< The file system drivers offered.

    /** The fields of the tabs, in their index order. */
    enum
    {
        CP_DISK_FIELD_DRIVES,
        CP_DISK_FIELD_DAYS,
        CP_DISK_FIELD_PERCENT,
        CP_DISK_FIELD_MIRROR_DRIVES,
        CP_DISK_FIELD_MASTER,
        CP_DISK_FIELD_NEW_MASTER,
        CP_DISK_FIELD_AGAIN_MASTER,
        CP_DISK_FIELD_NEW_USER,
        CP_DISK_FIELD_AGAIN_USER,
        CP_DISK_FIELDS
    };

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file config, autoexec, undelete;
        char         directory[300];  ///< C:\DOS64, for the IFS= and INSTALL= lines and UNDELETE.INI.

        char     fsd_names[CP_DISK_FSDS][13];  ///< The .IFS files of \DOS64, as "NAME.IFS", filled at open.
        char     boot_fsd[13];                 ///< The boot drive's file system's driver, "FAT.IFS".
        unsigned fsd_count;
        bool     fsd_checks[CP_DISK_FSDS], was_fsd_checks[CP_DISK_FSDS];
        char     fsd_labels[CP_DISK_FSDS][48];
        char     fsd_list_text[CP_DISK_FSDS * 52];  ///< The labels joined with \n, each with its mark.
        int      fsd_selected;
        sap_list fsd_list;

        unsigned protect, was_protect;        ///< CP_DISK_PROTECT_*.
        char     drives[40], was_drives[40];  ///< As typed: "C: D:".
        char     days[8], was_days[8], percent[8], was_percent[8];

        unsigned mirror, was_mirror;  ///< 0 no, 1 at start-up.
        char     mirror_drives[40], was_mirror_drives[40];
        char     mirror_rest[80];  ///< MIRROR's switches, kept.

        bool     floppy;  ///< A drive of the floppy controller, which XDF needs.
        unsigned xdf, was_xdf;

        bool     secured;   ///< Security is on: DOS64 started from a disk with a Master Key.
        unsigned security;  ///< CP_DISK_SECURITY_*.
        char     master[16], new_master[16], again_master[16], new_user[16], again_user[16];

        sap_field fields[CP_DISK_FIELDS];
        char      alert[160];  ///< The validation message being shown.
    } cp_disks_state;

    extern cp_disks_state disks_state;

    /** Opens CONFIG.SYS, AUTOEXEC.BAT and UNDELETE.INI and sets the DOS64 directory; reads nothing else, so the
     *  host's tests can hand the state its files and its driver list. */
    bool cp_disks_open_files(cp_disks_state *state, const char *config, const char *config_backup, const char *autoexec,
                             const char *autoexec_backup, const char *undelete, const char *undelete_backup,
                             const char *directory);

    /** Checks the drivers of @p state's fsd_names against CONFIG.SYS and reads delete protection, MIRROR, XDF and
     *  the security state, and fills the fields. The kernel's calls are the caller's to stub in tests. */
    void cp_disks_read_settings(cp_disks_state *state);

    /** Frees the open files' texts. */
    void cp_disks_close(cp_disks_state *state);

    int  cp_disks_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_disks_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_disks_apply(sap_handle *h, const cpanel_category *cat);
    void cp_disks_open(sap_handle *h, const cpanel_category *cat);
    void cp_disks_command(sap_handle *h, const cpanel_category *cat, int tab, int command);

#ifdef __cplusplus
}
#endif

#endif