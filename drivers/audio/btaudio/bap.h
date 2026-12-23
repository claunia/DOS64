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
 * @file bap.h
 * @brief BTAUDIO.SYS's LE Audio client (D386): the Basic Audio Profile's unicast client over GATT, as the central,
 * with the Published Audio Capabilities, Audio Stream Control, Volume Control and Coordinated Set Identification
 * services, as a state machine with no transport of its own.
 *
 * Written from the Basic Audio Profile 1.0.1, PACS 1.0.1, ASCS 1.0.1, VCP and VCS 1.0, CSIP and CSIS 1.0.1, and the
 * Assigned Numbers (their UUIDs, the LC3 codec's capabilities and configurations, audio locations and contexts). It
 * drives gatt.c's procedures as hogp.c does: bap_start() writes the first request, bap_receive() takes each ATT PDU
 * and writes the next, and bap_poll() gives what the client has to send when nothing waits.
 *
 * - **Discovery**: the services, their characteristics and descriptors; the sink and source PAC records (the LC3
 *   capabilities), the audio locations, available and supported contexts, the ASEs and their states, the volume and,
 *   for a set, its size and the device's rank; then notifications of the ASE Control Point, the ASEs, the volume and
 *   the available contexts.
 * - **The configuration**, chosen once: the sink ASEs for stereo (one ASE of both front channels, or two of one each,
 *   on two CISes, or one mono one), LC3 at 48 kHz where the device takes it, 10 ms frames where it takes them (else
 *   7.5), 120 bytes a frame (96 kbit/s a channel) within its range; one source ASE, mono, at the highest of 48, 32, 24
 *   and 16 kHz it takes, on the first CIS, both ways.
 * - **The stream**: bap_want() says whether it should stream; bap_poll() takes the ASEs there, one ASE Control Point
 *   operation at a time, through Config Codec, Config QoS, Enable and Receiver Start Ready, and back through Disable
 * and Receiver Stop Ready, Release when let go. The CIG and its CISes are the caller's (they are HCI's): BAP_EVENT_CIG
 *   asks it to set the CIG up with bap_cig() and give the CISes' handles to bap_cig_set(); BAP_EVENT_CIS to create the
 *   CISes and call bap_cis_up() once established.
 * - **Volume**: the device's Volume State notified, and set with Set Absolute Volume, its change counter kept.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_BAP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_BAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "gatt.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The services' and characteristics' UUIDs (Assigned Numbers).
#define BAP_UUID_PACS             0x1850
#define BAP_UUID_ASCS             0x184E
#define BAP_UUID_VCS              0x1844
#define BAP_UUID_CSIS             0x1846
#define BAP_UUID_SINK_PAC         0x2BC9
#define BAP_UUID_SINK_LOCATIONS   0x2BCA
#define BAP_UUID_SOURCE_PAC       0x2BCB
#define BAP_UUID_SOURCE_LOCATIONS 0x2BCC
#define BAP_UUID_AVAILABLE        0x2BCD
#define BAP_UUID_SUPPORTED        0x2BCE
#define BAP_UUID_SINK_ASE         0x2BC4
#define BAP_UUID_SOURCE_ASE       0x2BC5
#define BAP_UUID_ASE_CONTROL      0x2BC6
#define BAP_UUID_VOLUME_STATE     0x2B7D
#define BAP_UUID_VOLUME_CONTROL   0x2B7E
#define BAP_UUID_CSIS_SIZE        0x2B85
#define BAP_UUID_CSIS_RANK        0x2B87

/// ASE states (ASCS, 4.1).
#define BAP_ASE_IDLE      0
#define BAP_ASE_CODEC     1
#define BAP_ASE_QOS       2
#define BAP_ASE_ENABLING  3
#define BAP_ASE_STREAMING 4
#define BAP_ASE_DISABLING 5
#define BAP_ASE_RELEASING 6

/// ASE Control Point operations (ASCS, 5).
#define BAP_OP_CONFIG_CODEC    0x01
#define BAP_OP_CONFIG_QOS      0x02
#define BAP_OP_ENABLE          0x03
#define BAP_OP_RECEIVER_START  0x04
#define BAP_OP_DISABLE         0x05
#define BAP_OP_RECEIVER_STOP   0x06
#define BAP_OP_UPDATE_METADATA 0x07
#define BAP_OP_RELEASE         0x08

/// Audio locations and contexts (Assigned Numbers, 6.1 and 6.12.3).
#define BAP_LOCATION_FRONT_LEFT  0x00000001u
#define BAP_LOCATION_FRONT_RIGHT 0x00000002u
#define BAP_CONTEXT_UNSPECIFIED  0x0001
#define BAP_CONTEXT_CONVERSATION 0x0002
#define BAP_CONTEXT_MEDIA        0x0004

#define BAP_ASES     6  ///< ASEs kept of a device.
#define BAP_JOBS     24
#define BAP_PAC_ROOM 256

/// Events.
#define BAP_EVENT_READY     1  ///< Discovered: bap.config tells what will stream.
#define BAP_EVENT_FAILED    2  ///< bap.error: an ATT error, or BAP_ERROR_*.
#define BAP_EVENT_CIG       3  ///< The ASEs are configured: set the CIG up (bap_cig()), then bap_cig_set().
#define BAP_EVENT_CIS       4  ///< The ASEs are enabling: create the CISes, then bap_cis_up().
#define BAP_EVENT_STREAMING 5  ///< Every ASE streams.
#define BAP_EVENT_STOPPED   6  ///< No ASE streams or is enabling: the CISes may go.
#define BAP_EVENT_RELEASED  7  ///< Every ASE is released.
#define BAP_EVENT_VOLUME    8  ///< bap.volume and bap.mute changed, by the device.
#define BAP_EVENT_REFUSED   9  ///< The device refused an ASE Control Point operation: bap.error is its response code.

/// BAP_EVENT_FAILED's errors beside ATT's.
#define BAP_ERROR_NOT_LE_AUDIO 0xE0  ///< No PACS, ASCS, ASE Control Point or sink ASE.
#define BAP_ERROR_NO_CONFIG    0xE1  ///< No LC3 configuration of the device's that DOS64 takes.

    /** An ASE of the device. */
    typedef struct
    {
        uint16_t handle, ccc;
        uint8_t  id;
        bool     sink;  ///< A sink ASE (DOS64 sends to it), else a source ASE (the microphone).
        uint8_t  state;
        bool     used;        ///< One of the configuration's.
        uint8_t  cis;         ///< Its CIS in the configuration: 0 or 1.
        uint32_t allocation;  ///< The audio locations it carries, 0 for mono.
        uint8_t  channels;
        bool     waiting;  ///< Named in the last operation: its notification has not come yet.

        // Its preferences in the Codec Configured state.
        uint8_t  framing;  ///< 0: unframed PDUs taken; 1: framed only.
        uint8_t  phy;      ///< Preferred PHYs, bit 0 1M, bit 1 2M, bit 2 Coded.
        uint8_t  rtn;
        uint16_t latency;                                             ///< Max_Transport_Latency, ms.
        uint32_t delay_min, delay_max, preferred_min, preferred_max;  ///< µs.
    } bap_ase;

    /** LC3's capabilities in a direction's PAC records. */
    typedef struct
    {
        bool     present;
        uint16_t rates;      ///< Supported_Sampling_Frequencies: bit 7 48 kHz, 5 32, 4 24, 2 16.
        uint8_t  durations;  ///< Bit 0 7.5 ms, bit 1 10 ms.
        uint8_t  counts;     ///< Audio channel counts: bit 0 one, bit 1 two; 1 when not given.
        uint16_t octets_min, octets_max;
        uint8_t  frames;  ///< Codec frames per SDU at most, 1 when not given.
    } bap_caps;

    /** What streams, chosen from the capabilities. */
    typedef struct
    {
        uint32_t rate, source_rate;  ///< Hz; source_rate 0 without a microphone.
        uint32_t duration;           ///< µs: 7500 or 10000.
        uint16_t octets;             ///< A sink frame's, a channel's.
        uint16_t source_octets;
        uint8_t  sink_ases;           ///< 1 or 2.
        uint8_t  channels;            ///< Channels of sound sent: 1 (mono, the device mixing nothing) or 2.
        uint8_t  cises;               ///< 1 or 2.
        uint16_t sdu[2], source_sdu;  ///< Each CIS's SDU to the device, and the microphone's.
    } bap_config;

    /** The CIG to set up, as bap_cig() describes it: what LE Set CIG Parameters takes. */
    typedef struct
    {
        uint32_t interval;  ///< SDU interval both ways, µs.
        uint8_t  framing;   ///< 1 when an ASE takes only framed PDUs.
        uint8_t  phy;       ///< 2M (2) where every ASE prefers it, else 1M (1).
        uint8_t  rtn, source_rtn;
        uint16_t latency, source_latency;  ///< Max_Transport_Latency, ms.
        uint8_t  count;
        uint16_t sdu[2], source_sdu[2];  ///< Each CIS's Max_SDU both ways.
    } bap_cig_params;

    typedef struct bap bap;

    typedef void (*bap_callback)(void *context, bap *b, int event);

    typedef struct
    {
        uint8_t  kind;  ///< BAP_JOB_*.
        uint8_t  what;  ///< What the value read is.
        uint16_t handle;
    } bap_job;

    struct bap
    {
        gatt_client  gatt;
        bap_callback callback;
        void        *context;
        uint8_t      step;
        uint8_t      error;
        bool         ready, failed;

        // What discovery found.
        uint16_t pacs, pacs_end, ascs, ascs_end, vcs, vcs_end, csis, csis_end;
        uint16_t sink_pac[2], source_pac[2], sink_locations, source_locations, available, supported;
        uint16_t available_ccc, control, control_ccc, volume_state, volume_ccc, volume_control, set_size, set_rank;
        uint16_t value_handles[32];
        uint8_t  value_count;

        bap_ase ases[BAP_ASES];
        uint8_t ase_count;

        bap_caps   sink, source;
        uint32_t   sink_location_bits, source_location_bits;
        uint16_t   available_sink, available_source, supported_sink, supported_source;
        uint8_t    size, rank;  ///< A coordinated set's size and this device's rank: 0 when it is none.
        bap_config config;

        // The jobs after discovery: reads and notifications enabled.
        bap_job jobs[BAP_JOBS];
        uint8_t job_count, job_next;
        uint8_t read[BAP_PAC_ROOM];

        // The stream.
        bool     want, cig_ready, cis_ready, cig_asked, cis_asked, streaming_told, stopped_told, released_told;
        bool     release;
        uint8_t  cig_id;
        uint8_t  waiting_op;  ///< The operation whose Control Point notification is awaited, 0 for none.
        uint64_t waiting_since;

        // Volume.
        bool    has_volume, volume_known, volume_pending, volume_writing;
        uint8_t volume, mute, counter, volume_wanted;
    };

    /** A client over a link of ATT_MTU @p mtu, which the kernel exchanged. */
    void bap_init(bap *b, uint16_t mtu, bap_callback callback, void *context);

    /** Starts discovery: the first request. */
    size_t bap_start(bap *b, uint8_t *out);

    /** Takes an ATT PDU from the device: the next request, or 0. Confirmations are left out: the kernel's. */
    size_t bap_receive(bap *b, const uint8_t *pdu, size_t length, uint8_t *out);

    /** What to send now that nothing waits, or 0: the next step of the stream, or the volume. */
    size_t bap_poll(bap *b, uint8_t *out);

    /** Whether it should stream. */
    void bap_want(bap *b, bool streaming);

    /** Lets the stream go: its ASEs released, after a Disable if they stream. */
    void bap_release(bap *b);

    /** The CIG to set up, as BAP_EVENT_CIG asks, from the ASEs' preferences. */
    void bap_cig(const bap *b, bap_cig_params *out);

    /** The CIG was set up as @p cig_id: Config QoS follows. */
    void bap_cig_set(bap *b, uint8_t cig_id);

    /** The CISes are established (true), or went (false). */
    void bap_cis_up(bap *b, bool up);

    /** Sets the device's volume, 0 to 255, sent when nothing waits. */
    void bap_set_volume(bap *b, uint8_t volume);

    /** The ATT transaction timed out (30 s): the procedure waiting ends, as failed. */
    void bap_timeout(bap *b);

    /** LC3's configuration type and value of a sampling rate, 0 for none. */
    uint8_t bap_rate_code(uint32_t rate);

    /** Builds a Codec Specific Configuration's LTVs: their length. */
    size_t bap_lc3_config(uint8_t *out, uint32_t rate, uint32_t duration, uint32_t allocation, uint16_t octets);

    /** Parses a PAC characteristic's records into the LC3 capabilities they give: false when malformed. */
    bool bap_parse_pac(const uint8_t *value, size_t length, bap_caps *caps);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_BAP_H