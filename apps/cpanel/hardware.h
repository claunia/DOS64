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
 * @file hardware.h
 * @brief CPANEL's Hardware category: CONFIG.SYS's drivers and the ISA network cards' settings (D409).
 */

#ifndef CPANEL_HARDWARE_H
#define CPANEL_HARDWARE_H

#include <hwmatch/hwmatch.h>

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Hardware dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_HW_TAB_DRIVERS,
        CP_HW_TAB_NE2000,
        CP_HW_TAB_WD8003,
        CP_HW_TAB_TG3
    };

#define CP_HW_DRIVERS (HW_DRIVERS + 1) /* the catalog's drivers, and WD8003.SYS, which declares no hardware */

    /** An ISA card's switches, and what else the driver's line has. */
    typedef struct
    {
        char port[8], irq[4], memory[8];
        char rest[128];
    } cp_isa_card;

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file config;
        char         directory[300];  ///< C:\DOS64, for hw_catalog_read() and the DEVICE= lines.
        hw_catalog   catalog;         ///< The drivers that declare hardware, and the machine's hardware.

        char     names[CP_HW_DRIVERS][13];       ///< As "NE2000.SYS".
        char     labels[CP_HW_DRIVERS][80];      ///< The list's lines, without their check mark.
        char     list_text[CP_HW_DRIVERS * 84];  ///< The lines joined with \n, each with its "[X] " or "[ ] " mark.
        bool     checks[CP_HW_DRIVERS], was_checks[CP_HW_DRIVERS];
        bool     fits[CP_HW_DRIVERS];  ///< It fits hardware of the computer.
        bool     visited;              ///< The Drivers tab was shown: the drivers that fit are checked then.
        unsigned count;
        int      selected;  ///< The list's selected driver, for the Check/clear button.
        sap_list list;

        cp_isa_card ne2000, was_ne2000, wd8003, was_wd8003;

        unsigned tg3_no_msi, was_tg3_no_msi;  ///< TG3.SYS's interrupts: 0 MSI where the card has it, 1 /NOMSI.
        char     tg3_rest[128];               ///< What else TG3.SYS's line has.

        sap_field fields[5];   ///< NE2000's port and IRQ, WD8003's port, IRQ and memory.
        char      alert[160];  ///< The validation message being shown.
    } cp_hardware_state;

    extern cp_hardware_state hardware_state;

    /** Opens CONFIG.SYS and sets the DOS64 directory; the catalog is left for the caller to fill, so the host's tests
     *  can hand it one. Reads nothing else. */
    bool cp_hardware_open_files(cp_hardware_state *state, const char *config, const char *config_backup,
                                const char *directory);

    /** Builds the driver list from @p state's catalog and CONFIG.SYS, and reads the ISA cards' lines. */
    void cp_hardware_read_settings(cp_hardware_state *state);

    /** Frees the open file's texts. */
    void cp_hardware_close(cp_hardware_state *state);

    int  cp_hardware_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_hardware_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_hardware_apply(sap_handle *h, const cpanel_category *cat);
    void cp_hardware_open(sap_handle *h, const cpanel_category *cat);
    void cp_hardware_command(sap_handle *h, const cpanel_category *cat, int tab, int command);

#ifdef __cplusplus
}
#endif

#endif