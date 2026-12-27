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
 * @file network.h
 * @brief CPANEL's Network category: the cards' addresses, the Wi-Fi networks, the client and the server (D409).
 */

#ifndef CPANEL_NETWORK_H
#define CPANEL_NETWORK_H

#include <wificfg/wificfg.h>

#include "cpanel.h"
#include "settings.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The Network dialog's tabs, in the category descriptor's order. */
    enum
    {
        CP_NET_TAB_CARD1,
        CP_NET_TAB_CARD2,
        CP_NET_TAB_CARD3,
        CP_NET_TAB_CARD4,
        CP_NET_TAB_WIFI,
        CP_NET_TAB_CLIENT,
        CP_NET_TAB_SERVER
    };

    /** The Wi-Fi tab's own buttons, answered from CP_CMD_BASE. */
    enum
    {
        CP_NET_CMD_REMOVE = CP_CMD_BASE,
        CP_NET_CMD_UP,
        CP_NET_CMD_DOWN,
        CP_NET_CMD_ADD
    };

#define CP_NET_CARDS  4   ///< NET.CFG has four Protocol TCPIP sections.
#define CP_NET_WIFI   16  ///< The Wi-Fi networks the tab keeps, as many as NET.CFG's sections have.
#define CP_NET_EXTRAS 8   ///< The other options of a card's section that are kept.

    /** One card's address settings. */
    typedef struct
    {
        unsigned fixed;  ///< 0 DHCP, 1 a fixed address.
        char     address[16], netmask[16], router[16], dns[52];
    } cp_net_card;

    /** The working settings and the dialog's data, kept while the modal tabs are rebuilt. Zero-initialize before use.
     */
    typedef struct
    {
        cp_text_file netcfg, config, autoexec;
        char         directory[300];  ///< C:\DOS64, for NET.CFG and the IFS= line.

        char        names[CP_NET_CARDS][16];  ///< The loaded drivers, without extension, as "E1000E".
        cp_net_card cards[CP_NET_CARDS], was[CP_NET_CARDS];
        char        extras[CP_NET_CARDS][CP_NET_EXTRAS][80];  ///< The other options of each card's section, as written.
        unsigned    extra_count[CP_NET_CARDS];
        unsigned    count;           ///< The cards of the drivers CONFIG.SYS loads, at most four.
        char        card_label[80];  ///< The card tab's label, with its driver's name.

        unsigned client, was_client;  ///< Whether CONFIG.SYS loads SMB.IFS, the network client.
        unsigned server, was_server;  ///< Whether AUTOEXEC.BAT starts SERVER, the file server.
        bool     has_wifi;            ///< A Wi-Fi card's driver is loaded.

        wificfg_network wifi[CP_NET_WIFI];  ///< The networks of NET.CFG's first Wi-Fi section without Bind.
        unsigned        wifi_count;
        bool            wifi_changed;
        int             wifi_selected;
        char            wifi_labels[CP_NET_WIFI][72];
        char            wifi_list_text[CP_NET_WIFI * 72];  ///< The labels joined with \n.
        sap_list        wifi_list;
        sap_field       wifi_name_field, wifi_pass_field;
        char            wifi_name[WIFICFG_SSID_MAX + 2], wifi_pass[WIFICFG_PASSPHRASE_MAX + 2];

        sap_field fields[CP_NET_CARDS][4];  ///< Each card's address, netmask, router and DNS servers.
        char      alert[160];               ///< The validation message being shown.
    } cp_network_state;

    extern cp_network_state network_state;

    /** Opens NET.CFG, CONFIG.SYS and AUTOEXEC.BAT and sets the DOS64 directory; reads nothing else, so the host's
     *  tests can hand the state its files. */
    bool cp_network_open_files(cp_network_state *state, const char *netcfg, const char *netcfg_backup,
                               const char *config, const char *config_backup, const char *autoexec,
                               const char *autoexec_backup, const char *directory);

    /** Detects the cards from CONFIG.SYS, reads their NET.CFG sections, the client, the server and the Wi-Fi
     *  networks, and fills the fields. */
    void cp_network_read_settings(cp_network_state *state);

    /** Frees the open files' texts. */
    void cp_network_close(cp_network_state *state);

    int  cp_network_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap);
    void cp_network_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count);
    int  cp_network_apply(sap_handle *h, const cpanel_category *cat);
    void cp_network_open(sap_handle *h, const cpanel_category *cat);
    void cp_network_command(sap_handle *h, const cpanel_category *cat, int tab, int command);

#ifdef __cplusplus
}
#endif

#endif