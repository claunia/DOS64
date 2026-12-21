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
 * @file wifi.h
 * @brief IPCONFIG's lines, and the Wi-Fi side of a wireless adapter: made without a system call, so that the host's
 * tests build them as they are.
 *
 * A Wi-Fi card is a network interface of the stack only while it has joined a network: IPCONFIG then shows it as a
 * "Wireless LAN adapter", its addresses with the network joined, its channel and band, signal, security, data rate and
 * how long it has been connected; /ALL adds the access point and the counters. A Wi-Fi card that has joined no network
 * is shown by its own name, wlan0, as "Media disconnected", with where its join is or why it failed.
 */

#ifndef DOS64_IPCONFIG_WIFI_H
#define DOS64_IPCONFIG_WIFI_H

#include <dos64/syscalls.h>
#include <stdbool.h>
#include <stddef.h>

/** Told each line, without its end. */
typedef void (*ipconfig_print)(void *context, const char *line);

/** A line of an adapter: @p label padded with dots to the column of the values, then @p value. */
void ipconfig_line(char *out, size_t size, const char *label, const char *value);

/** A network's name to show: '?' for the bytes that are not printable ASCII. */
void ipconfig_ssid(const char *ssid, unsigned length, char out[33]);

/** A connection's security in words: Open, WPA2-Personal, WPA3-Personal, WPA-Personal, Enterprise or WEP. */
const char *ipconfig_security(unsigned security);

/** A signal in dBm, and how good it is: "-52 dBm (excellent)"; "Unknown" for DOS64_WIFI_NO_SIGNAL. */
void ipconfig_signal(int signal, char *out, size_t size);

/**
 * A channel, its band, with @p all its frequency, and its @p width when wider than 20 MHz (0 for unknown): "6 (2.4
 * GHz)", "36 (5 GHz, 5180 MHz)", "1 (2.4 GHz, 40 MHz)", "85 (6 GHz, 6375 MHz, 160 MHz)".
 */
void ipconfig_channel(unsigned channel, unsigned mhz, unsigned width, bool all, char *out, size_t size);

/** The country whose rules a card follows: "ES", "None: the world's rules"; "" from a kernel that does not tell. */
void ipconfig_country(const dos64_wifi_interface *wifi, char *out, size_t size);

/** A rate in kbit/s, to 100 kbit/s: "54 Mbit/s", "5.5 Mbit/s", "72.2 Mbit/s", "433.3 Mbit/s". */
void ipconfig_rate(uint32_t kbps, char *out, size_t size);

/** The connection's channel width in MHz, or 0 from a kernel that does not tell it. */
unsigned ipconfig_width(const dos64_wifi_state *state);

/**
 * The rate a connection sends data at, as exact as the kernel tells it, with its MCS when the card chose it: "24
 * Mbit/s", "144.4 Mbit/s, MCS 15", "325 Mbit/s, VHT-MCS 7", "2402 Mbit/s, HE-MCS 11". Within IPCONFIG's 79 columns.
 */
void ipconfig_link_rate(const dos64_wifi_state *state, char *out, size_t size);

/** The spatial streams of a rate the card chose: "1", "2"; false when the card tells none. */
bool ipconfig_streams(const dos64_wifi_state *state, char *out, size_t size);

/** The guard interval of a rate the card chose: "0.8 us", "0.4 us (short)", "3.2 us"; false when it tells none. */
bool ipconfig_guard_interval(const dos64_wifi_state *state, char *out, size_t size);

/** How long, from milliseconds: "45 seconds", "12 minutes", "1 hour 5 minutes", "2 days 3 hours". */
void ipconfig_connected_for(uint32_t ms, char *out, size_t size);

/** Where a join is, or how it ended, at most 33 characters: "Checking the passphrase", "Join failed". */
const char *ipconfig_wifi_state(const dos64_wifi_state *state);

/** Why it failed or ended, at most 33 characters, as "Wrong passphrase": empty when it did not. */
void ipconfig_wifi_reason(const dos64_wifi_state *state, char *out, size_t size);

/**
 * The Wi-Fi lines of an adapter that is a Wi-Fi card's, @p wifi with its connection @p state: the card, the network,
 * the channel and band, signal, security, data rate and time connected; with @p all, the access point.
 */
void ipconfig_wifi_joined(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, bool all,
                          ipconfig_print print, void *context);

/** /ALL's counters of a Wi-Fi card: the 802.11 frames, the data frames and those refused. */
void ipconfig_wifi_counters(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, ipconfig_print print,
                            void *context);

/**
 * A Wi-Fi card that is no network interface, as it has joined no network: its heading, "Media disconnected", where
 * its join is or why it failed, and the card; with @p all, its description, address, counters and the networks heard.
 */
void ipconfig_wifi_disconnected(const dos64_wifi_interface *wifi, const dos64_wifi_state *state, bool all,
                                ipconfig_print print, void *context);

#endif  // DOS64_IPCONFIG_WIFI_H