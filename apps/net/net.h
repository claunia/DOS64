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
 * @file net.h
 * @brief What NET's files share: its messages, its switches, the password prompt, and the Wi-Fi commands.
 */

#ifndef DOS64_NET_NET_H
#define DOS64_NET_NET_H

#include <dos64/dos64.h>
#include <stdbool.h>
#include <stddef.h>

#include "wifi.h"

#define SMB_FSD    "SMB"     ///< SMB.IFS's FS_NAME: the file system driver NET USE attaches shares and printers to.
#define NFS_FSD    "NFS"     ///< NFS.IFS's FS_NAME: the one NET USE attaches NFS exports, server:/export, to.
#define AFP_FSD    "AFP"     ///< AFP.IFS's FS_NAME: the one NET USE attaches AFP volumes, server:volume, to.
#define VBOXSF_FSD "VBOXSF"  ///< VBOXSF.IFS's FS_NAME: the one NET USE attaches vboxsf://folder to.
#define VMHGFS_FSD "VMHGFS"  ///< VMHGFS.IFS's FS_NAME: the one NET USE attaches VMware's folders, .host:/share, to.

/** Prints @p line, broken between words so that no line passes 79 columns, the width of the screen less one. */
void print_wrapped(const char *line);

/** Whether @p argument is the switch /name or -name, alone or with a colon and a value. */
bool option(const char *argument, const char *name);

/** Asks for a password at the console, without showing it; Esc gives an empty one. */
void ask_password(const char *prompt, char *password, size_t size);

// ----- Wi-Fi: wifi_cmd.c

#define WIFI_NETWORKS_MAX DOS64_WIFI_NETWORKS_MAX

/** A join that goes on: dos64_wifi_join() called, and its state followed until it ends. */
typedef struct
{
    unsigned         index;    ///< The Wi-Fi interface.
    int64_t          started;  ///< dos64_ticks() when it was asked for.
    dos64_wifi_state state;    ///< As last read.
    uint32_t         address;  ///< The network interface's address, once it has one.
    wifi_phase       phase;
} wifi_joining;

/**
 * Starts joining the network of @p ssid with Wi-Fi interface @p index, with @p passphrase, empty for an open network,
 * which is wiped, as are its @p passphrase_size bytes, once the layer has it. The layer's result: below 0 an error.
 */
int64_t wifi_join_begin(wifi_joining *join, unsigned index, const char *ssid, size_t ssid_length, char *passphrase,
                        size_t passphrase_size);

/** Reads the join's state and its network interface's address: the phase it is in. */
wifi_phase wifi_join_step(wifi_joining *join);

/** Starts a scan and waits up to 15 seconds for it, or until @p stop says to: 0, or the scan's error. */
int64_t wifi_scan_wait(unsigned index, bool (*stop)(void *context, unsigned waited_ms), void *context);

/** The access points heard, grouped by name into @p entries: how many entries. */
unsigned wifi_heard(unsigned index, wifi_entry *entries, unsigned max);

/** Whether the interface has joined a network, or is joining one: then @p state is its connection. */
bool wifi_joined(unsigned index, dos64_wifi_state *state);

/** The address of the network interface the Wi-Fi interface is once connected, or 0. */
uint32_t wifi_address(const dos64_wifi_state *state);

/** NET SCAN [interface] [/LIST]: the networks heard, in a dialog to join one, or as a table. */
int net_scan(int argc, char **argv);

/** NET JOIN name [/KEY:file | /PASSWORD:?] [/INTERFACE:n] [/SAVE]. */
int net_join(int argc, char **argv);

/** NET LEAVE [/INTERFACE:n]. */
int net_leave(int argc, char **argv);

// ----- NET.CFG's Wi-Fi networks: netcfg.c

/** Whether NET.CFG saves the network for Wi-Fi interface @p index, with this passphrase. */
bool wifi_is_saved(unsigned index, const dos64_wifi_interface *info, const char *ssid, size_t ssid_length,
                   const char *passphrase);

/**
 * Saves the network in NET.CFG, in the Wi-Fi section that Wi-Fi interface @p index joins, so that DOS64 joins it when
 * it starts and when the card is added. What was done, or why not, in @p why: true when it was saved.
 */
bool wifi_save(unsigned index, const dos64_wifi_interface *info, const char *ssid, size_t ssid_length,
               const char *passphrase, char *why, size_t size);

/** NET FORGET network: takes the network out of NET.CFG. */
int net_forget(int argc, char **argv);

// ----- Wi-Fi: wifi_ui.c

/**
 * The dialog of NET SCAN on the Wi-Fi interface @p index: scans, lists the networks, joins and leaves them. 0, or -1
 * when the screen cannot be used, for the table instead. A join that connected is told on the console once
 * the screen is back as it was.
 */
int wifi_dialog(unsigned index, const dos64_wifi_interface *info);

#endif  // DOS64_NET_NET_H