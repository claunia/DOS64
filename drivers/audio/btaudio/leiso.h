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
 * @file leiso.h
 * @brief BTAUDIO.SYS's HCI commands and events of LE's connected isochronous channels (D386): a CIG set up from the
 * Basic Audio Profile's choice, its CISes created, their ISO data paths over HCI, and their ends.
 *
 * Written from the Bluetooth Core Specification 5.4, volume 4, part E: 7.8.97 (LE Set CIG Parameters), 7.8.99 (LE
 * Create CIS), 7.8.100 (LE Remove CIG), 7.8.109 and 7.8.110 (LE Setup and Remove ISO Data Path), 7.1.6 (Disconnect),
 * 7.7.65.25 and 7.7.65.42 (LE CIS Established, and its second version), 7.7.5 (Disconnection Complete). The kernel
 * sends them for the driver (dos64k_bluetooth_iso_command()); these build their parameters and read their events.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_LEISO_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_LEISO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bap.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define LEISO_SET_CIG     0x2062
#define LEISO_CREATE_CIS  0x2064
#define LEISO_REMOVE_CIG  0x2065
#define LEISO_SETUP_PATH  0x206E
#define LEISO_REMOVE_PATH 0x206F
#define LEISO_DISCONNECT  0x0406

#define LEISO_INPUT  0  ///< Data_Path_Direction: from the host to the controller, as DOS64 sends.
#define LEISO_OUTPUT 1  ///< From the controller to the host, as a microphone's comes.

#define LEISO_PARAMETERS_MAX (15 + 9 * 2)  ///< LE Set CIG Parameters of two CISes, the longest.

    /** A CIS established, as LE CIS Established tells it. */
    typedef struct
    {
        uint8_t  status;
        uint16_t handle;
        uint32_t cig_sync_delay, cis_sync_delay;  ///< µs.
        uint32_t latency_c_to_p, latency_p_to_c;  ///< Transport latencies, µs.
        uint8_t  phy_c_to_p, phy_p_to_c, nse, bn_c_to_p, bn_p_to_c, ft_c_to_p, ft_p_to_c;
        uint16_t max_pdu_c_to_p, max_pdu_p_to_c;
        uint16_t iso_interval;  ///< In 1.25 ms units.
    } leiso_cis;

    /**
     * LE Set CIG Parameters for @p cig_id, from the profile's CIG: its length. CIS IDs are 0 and 1; the worst sleep
     * clock accuracy is taken (251 to 500 ppm), the CISes packed one after the other.
     */
    size_t leiso_set_cig(uint8_t *out, uint8_t cig_id, const bap_cig_params *cig);

    /** LE Create CIS of @p count CISes, each with its ACL connection's handle: its length. */
    size_t leiso_create_cis(uint8_t *out, unsigned count, const uint16_t *cis, const uint16_t *acl);

    /** LE Setup ISO Data Path over HCI, of transparent data (the codec in the host), in @p direction: its length. */
    size_t leiso_setup_path(uint8_t *out, uint16_t handle, uint8_t direction);

    /** LE Remove ISO Data Path of @p directions (bit 0 input, bit 1 output): its length. */
    size_t leiso_remove_path(uint8_t *out, uint16_t handle, uint8_t directions);

    size_t leiso_remove_cig(uint8_t *out, uint8_t cig_id);

    size_t leiso_disconnect(uint8_t *out, uint16_t handle, uint8_t reason);

    /** LE Set CIG Parameters' return parameters after the status: the CIG and its handles, their count, or -1. */
    int leiso_cig_handles(const uint8_t *reply, size_t length, uint8_t *cig_id, uint16_t *handles, int max);

    /** An LE CIS Established event (either version), whole: false when it is none or malformed. */
    bool leiso_cis_established(const uint8_t *event, size_t length, leiso_cis *out);

    /** A Disconnection Complete event, whole: false when it is none. */
    bool leiso_disconnected(const uint8_t *event, size_t length, uint16_t *handle, uint8_t *reason);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_LEISO_H