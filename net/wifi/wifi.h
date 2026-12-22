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
 * @brief The kernel's 802.11 layer (D289, D290, D291, D297): the Wi-Fi devices drivers add through driver ABI 15,
 * their scans, the networks they join, and the Wi-Fi system calls.
 */

#ifndef DOS64_NET_WIFI_WIFI_H
#define DOS64_NET_WIFI_WIFI_H

#include <dos64/driver.h>
#include <net/wifi.h>

/** Registers the Wi-Fi system calls, group 0x0C from 0x70. */
void wifi_syscalls_init(void);

/// ABI 15's growth for 802.11n (peer.c, D297): the fields a driver's dos64_wifi_device has, read by its size.

/** Tells the station what the device does of 802.11n, 802.11ax and QoS, and logs it. */
void wifi_device_caps(const dos64_wifi_device *device, wifi_sta *sta);

/** The device's set_peer, or NULL for none or a driver built before it. */
int (*wifi_device_set_peer(const dos64_wifi_device *device))(void *, const dos64_wifi_peer *);

/** The device's update_peer (D317), or NULL when its dos64_wifi_device has none. */
int (*wifi_device_update_peer(const dos64_wifi_device *device))(void *, const dos64_wifi_peer *);

/** The device's scan (D345), or NULL when its dos64_wifi_device has none, or no scan_status with it. */
int (*wifi_device_scan(const dos64_wifi_device *device))(void *, const dos64_wifi_scan *);

/** The device's scan_status, or NULL when it has no scan. */
int (*wifi_device_scan_status(const dos64_wifi_device *device))(void *);

/** The device's set_country, or NULL for none or a driver built before it (D305). */
int (*wifi_device_set_country(const dos64_wifi_device *device))(void *, const char[2]);

/** Whether the device keeps the regulatory rules itself: DOS64_WIFI_DEVICE_REGULATORY. */
bool wifi_device_regulatory(const dos64_wifi_device *device);

/** The access point of the station's connection, as set_peer takes it. */
void wifi_peer_fill(const wifi_sta *s, dos64_wifi_peer *peer);

/** Logs what set_peer was told, NULL as the connection ends, and its @p result. */
void wifi_peer_log(const dos64_wifi_device *device, const dos64_wifi_peer *peer, int result);

/** The rate transmit is given for data frames to the access point: 0 for a device that chooses it. */
unsigned wifi_device_data_rate(const dos64_wifi_device *device, const wifi_sta *s);

/** The rate the device tells with get_rate: false when it has none or does not know. */
bool wifi_device_rate(const dos64_wifi_device *device, dos64_wifi_rate *rate);

/** Fills in the rate, the MCS and the link's flags of DOS64_SYS_WIFI_STATE's answer. */
void wifi_peer_state(const dos64_wifi_device *device, const wifi_sta *s, dos64_wifi_state *state);

/** Logs the connection's 802.11n and QoS, with the rate, beside its counters. */
void wifi_peer_log_counts(const dos64_wifi_device *device, const wifi_sta *s);

#endif  // DOS64_NET_WIFI_WIFI_H