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
 * @file serial.h
 * @brief CPANEL's Serial ports category: the ports' MODE lines and QEMU's guest agent (D409).
 */

#ifndef CPANEL_SERIAL_H
#define CPANEL_SERIAL_H

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Serial ports dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_SER_TAB_COM1,
        CP_SER_TAB_COM2,
        CP_SER_TAB_COM3,
        CP_SER_TAB_COM4,
        CP_SER_TAB_AGENT
    };

#define CP_SER_PORTS 4

    /** A port's settings, as typed: fields of one size, as the tab edits them. */
    typedef struct
    {
        char baud[8], parity[8], data[8], stop[8], flow[8], timeout[8];
    } cp_port_settings;

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file autoexec;

        bool             present[CP_SER_PORTS];  ///< The kernel finds the port.
        bool             com1_log;               ///< The kernel's log writes to COM1 (LOADER.INI's log=, D068).
        cp_port_settings ports[CP_SER_PORTS], was[CP_SER_PORTS];
        char             rest[CP_SER_PORTS][80];  ///< The MODE line's other switches, kept.
        unsigned         agent, was_agent;        ///< QEMUGA: 0 none, 1 virtio console, 2 to 5 on COM1 to COM4.

        sap_field fields[CP_SER_PORTS][6];  ///< Each port's speed, parity, data, stop, flow and timeout.
        char      alert[160];               ///< The validation message being shown.
    } cp_serial_state;

    extern cp_serial_state serial_state;

    /** Opens AUTOEXEC.BAT; reads nothing else, so the host's tests can hand the state its file and ports. */
    bool cp_serial_open_files(cp_serial_state *state, const char *autoexec, const char *autoexec_backup);

    /** Sets whether the kernel's log writes to COM1 from LOADER.INI's bytes (NULL @p data is an absent file, whose
     *  default is the log to COM1). Pure: the host's tests call it with their own bytes. */
    void cp_serial_read_log(cp_serial_state *state, const void *data, size_t size);

    /** Reads the ports the kernel finds, their MODE lines, and QEMUGA's line, and fills the fields. */
    void cp_serial_read_settings(cp_serial_state *state);

    /** Frees the open file's texts. */
    void cp_serial_close(cp_serial_state *state);

    int  cp_serial_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_serial_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_serial_apply(sap_handle *h, const cpanel_category *cat);
    void cp_serial_open(sap_handle *h, const cpanel_category *cat);

#ifdef __cplusplus
}
#endif

#endif