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
 * @file avrcp.h
 * @brief AVRCP's absolute volume for BTAUDIO.SYS, what touches no channel (D358, D372): the commands that set a sink's
 * volume and ask to hear of its changes, and their answers taken apart.
 *
 * Written from the Audio/Video Remote Control Profile's specification (AVRCP 1.6), sections 6.3, 6.4.1, 6.7.2 and
 * 6.13, with its examples in 25.16 and 25.17. DOS64, the source, is the controller (CT) of absolute volume and the
 * headphones its target (TG): MIXER's volume is sent as Set Absolute Volume, and the volume changed on the headphones
 * comes back through the volume changed notification. The device's PLAY and PAUSE buttons, PASS THROUGH commands to
 * DOS64, are taken as its button (D383). A message is an AVCTP packet (its single packet's header and
 * AVRCP's profile identifier) around an AV/C vendor dependent frame of the Bluetooth SIG's company.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_AVRCP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_AVRCP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define AVRCP_PSM 0x0017  ///< AVCTP's control channel.
#define AVRCP_PID 0x110E  ///< The A/V Remote Control service class, AVCTP's profile identifier.

/// AV/C command types and response codes.
#define AVRCP_CONTROL         0x0
#define AVRCP_STATUS          0x1
#define AVRCP_NOTIFY          0x3
#define AVRCP_NOT_IMPLEMENTED 0x8
#define AVRCP_ACCEPTED        0x9
#define AVRCP_REJECTED        0xA
#define AVRCP_STABLE          0xC
#define AVRCP_CHANGED         0xD
#define AVRCP_INTERIM         0xF

/// PDU identifiers.
#define AVRCP_GET_CAPABILITIES      0x10
#define AVRCP_REGISTER_NOTIFICATION 0x31
#define AVRCP_SET_ABSOLUTE_VOLUME   0x50

#define AVRCP_EVENTS_SUPPORTED     0x03  ///< GetCapabilities' capability of the events a target supports.
#define AVRCP_EVENT_VOLUME_CHANGED 0x0D

#define AVRCP_VOLUME_MAX 0x7F  ///< 100% (6.13.1).
#define AVRCP_HEADER     13    ///< AVCTP's 3 bytes and the AV/C vendor dependent frame's 10 before the parameters.
#define AVRCP_EVENTS_MAX 16    ///< Events of a GetCapabilities answer kept at most.

    /** An AVRCP message taken apart. */
    typedef struct
    {
        uint8_t        label;     ///< AVCTP's transaction label.
        bool           response;  ///< AVCTP's C/R bit.
        uint8_t        ctype;     ///< The AV/C command type or response code.
        uint8_t        pdu;       ///< The PDU identifier.
        const uint8_t *params;
        size_t         length;  ///< The parameters' length, as the PDU says and the packet holds.
    } avrcp_message;

    /** Set Absolute Volume, a CONTROL command: @p volume from 0 to 127. Returns the packet's bytes, 0 if @p size is too
     * small. */
    size_t avrcp_set_absolute_volume(uint8_t *out, size_t size, uint8_t label, uint8_t volume);

    /** Register Notification of the volume's changes, a NOTIFY command. */
    size_t avrcp_register_volume_changed(uint8_t *out, size_t size, uint8_t label);

    /** GetCapabilities of the events a target supports, a STATUS command, to tell whether it has absolute volume. */
    size_t avrcp_get_events(uint8_t *out, size_t size, uint8_t label);

    /** Takes apart an AVRCP packet: an AVCTP single packet of AVRCP's PID, with a vendor dependent AV/C frame of the
     * panel subunit and the Bluetooth SIG's company, unfragmented. False for anything else. */
    bool avrcp_parse(const uint8_t *packet, size_t length, avrcp_message *message);

    /** The volume an answer gives: Set Absolute Volume's ACCEPTED, or the volume changed notification's INTERIM and
     * CHANGED. False if the message is neither. */
    bool avrcp_volume(const avrcp_message *message, uint8_t *volume);

    /** Whether a GetCapabilities answer of the events supported lists the volume's changes. */
    bool avrcp_supports_volume(const avrcp_message *message);

    /**
     * The answer to a command DOS64 does not take (a headphones' CT asking its source's TG, say): the command's AVCTP
     * packet made a response, its AV/C frame given the NOT IMPLEMENTED code, as AV/C answers what it does not
     * implement. Returns its bytes, 0 if the command is not one (too short, or a response).
     */
    size_t avrcp_not_implemented(const uint8_t *command, size_t length, uint8_t *out, size_t size);

#define AVRCP_PLAY             0x44  ///< PASS THROUGH's operation_id values (AV/C Panel Subunit).
#define AVRCP_PAUSE            0x46
#define AVRCP_RELEASED         0x80  ///< The state flag of an operation's release.
#define AVRCP_BUTTON_REPEAT_MS 2500  ///< A press this long after the last, its release unheard, is a new press.

    /** A device's button, as its PASS THROUGH commands tell it. */
    typedef struct
    {
        bool     down;
        uint64_t pressed;  ///< When the last press came, in ms.
    } avrcp_button;

    /**
     * A PASS THROUGH command of a headset's or headphones' button to DOS64 (AVRCP 1.6's category 1 and the AV/C
     * Panel Subunit's PASS THROUGH): PLAY and PAUSE, pressed and released, are answered ACCEPTED in @p out, @p *answer
     * its bytes; any other command leaves @p *answer 0, for avrcp_not_implemented(). Returns true once for each press,
     * a press repeated while the button is held (within AVRCP_BUTTON_REPEAT_MS of the last) not counted, the release
     * never.
     */
    bool avrcp_button_command(avrcp_button *button, const uint8_t *command, size_t length, uint64_t now, uint8_t *out,
                              size_t size, size_t *answer);

    /** MIXER's volume, 0 to 100, as AVRCP's, 0 to 127; and back. */
    uint8_t  avrcp_volume_of_percent(unsigned percent);
    unsigned avrcp_percent_of_volume(uint8_t volume);

#ifdef __cplusplus
}
#endif

#endif