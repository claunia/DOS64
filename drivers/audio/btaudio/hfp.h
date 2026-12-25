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
 * @file hfp.h
 * @brief The Hands-Free Profile's Audio Gateway for BTAUDIO.SYS: DOS64 is the gateway, the headset the hands-free
 * unit (D384).
 *
 * Written from the Hands-Free Profile 1.8's specification. What goes over the RFCOMM channel is AT commands from the
 * headset and result codes from DOS64; this file is the state machine between them, fed the bytes received and giving
 * the bytes to send, with no channel of its own, so that the host tests drive it as a headset would. It sets up the
 * Service Level Connection (+BRSF, +BAC, +CIND, +CMER, +CHLD, +BIND), takes the headset's battery (AT+BIEV, and
 * Apple's AT+XAPL and AT+IPHONEACCEV), agrees the audio connection's codec (+BCS,
 * mSBC when both have it and the controller carries it, else CVSD), follows the volumes (+VGS, +VGM), turns the
 * headset's buttons into events, and answers what DOS64, which has no calls, cannot do with ERROR, or with +CME ERROR
 * once the headset asks for it. It also gives the eSCO settings of each codec (section 5.7).
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_HFP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_HFP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The Audio Gateway's features, which +BRSF gives the headset (section 4.34.1).
#define HFP_AG_THREE_WAY          (1u << 0)
#define HFP_AG_EC_NR              (1u << 1)
#define HFP_AG_VOICE_RECOGNITION  (1u << 2)
#define HFP_AG_INBAND_RING        (1u << 3)
#define HFP_AG_VOICE_TAG          (1u << 4)
#define HFP_AG_REJECT_CALL        (1u << 5)
#define HFP_AG_ENHANCED_STATUS    (1u << 6)
#define HFP_AG_ENHANCED_CONTROL   (1u << 7)
#define HFP_AG_EXTENDED_ERRORS    (1u << 8)
#define HFP_AG_CODEC_NEGOTIATION  (1u << 9)
#define HFP_AG_HF_INDICATORS      (1u << 10)
#define HFP_AG_ESCO_S4            (1u << 11)
#define HFP_AG_ENHANCED_VR_STATUS (1u << 12)
#define HFP_AG_VR_TEXT            (1u << 13)

/// What DOS64 offers: extended errors, codec negotiation, the headset's indicators (its battery) and eSCO's S4. No
/// calls, so no three-way calling, rejection or in-band ringing.
#define HFP_AG_FEATURES_DOS64 \
    (HFP_AG_EXTENDED_ERRORS | HFP_AG_CODEC_NEGOTIATION | HFP_AG_HF_INDICATORS | HFP_AG_ESCO_S4)

/// The hands-free unit's features, which AT+BRSF gives DOS64 (section 4.34.1).
#define HFP_HF_EC_NR             (1u << 0)
#define HFP_HF_THREE_WAY         (1u << 1)
#define HFP_HF_CLI               (1u << 2)
#define HFP_HF_VOICE_RECOGNITION (1u << 3)
#define HFP_HF_REMOTE_VOLUME     (1u << 4)
#define HFP_HF_ENHANCED_STATUS   (1u << 5)
#define HFP_HF_ENHANCED_CONTROL  (1u << 6)
#define HFP_HF_CODEC_NEGOTIATION (1u << 7)
#define HFP_HF_HF_INDICATORS     (1u << 8)
#define HFP_HF_ESCO_S4           (1u << 9)

/// The codecs' identifiers (appendix B).
#define HFP_CODEC_CVSD 1
#define HFP_CODEC_MSBC 2

/// The gateway's indicators, in the order AT+CIND=? lists them, from 1.
#define HFP_INDICATOR_SERVICE   1
#define HFP_INDICATOR_CALL      2
#define HFP_INDICATOR_CALLSETUP 3
#define HFP_INDICATOR_CALLHELD  4
#define HFP_INDICATOR_SIGNAL    5
#define HFP_INDICATOR_ROAM      6
#define HFP_INDICATOR_BATTCHG   7
#define HFP_INDICATORS          7

/// The headset's indicators DOS64 knows (the Bluetooth SIG's assigned numbers): enhanced safety and battery level.
#define HFP_HF_INDICATOR_SAFETY  1
#define HFP_HF_INDICATOR_BATTERY 2

/// Apple's extension: AT+XAPL's feature of the battery's reports, and AT+IPHONEACCEV's key of the battery's level.
#define HFP_XAPL_BATTERY      0x02u
#define HFP_ACCESSORY_BATTERY 1

/// What hfp_ag_events() reports.
#define HFP_EVENT_CONNECTED     0x0001u  ///< The Service Level Connection is up.
#define HFP_EVENT_AUDIO         0x0002u  ///< The codec is agreed (codec): open the audio connection.
#define HFP_EVENT_AUDIO_FAILED  0x0004u  ///< The headset refused the codec, or did not answer.
#define HFP_EVENT_AUDIO_REQUEST 0x0008u  ///< The headset asked for the audio connection (AT+BCC).
#define HFP_EVENT_SPEAKER       0x0010u  ///< The headset changed its speaker's gain (speaker_gain).
#define HFP_EVENT_MICROPHONE    0x0020u  ///< The headset changed its microphone's gain (microphone_gain).
#define HFP_EVENT_BUTTON        0x0040u  ///< A button was pressed: hfp_ag_button() tells which.
#define HFP_EVENT_BATTERY       0x0080u  ///< The headset told its battery's level (battery): AT+BIEV, AT+IPHONEACCEV.

/// The buttons, as the commands a headset sends for them.
#define HFP_BUTTON_HEADSET   1  ///< AT+CKPD=200, the Headset Profile's one button.
#define HFP_BUTTON_ANSWER    2  ///< ATA.
#define HFP_BUTTON_HANG_UP   3  ///< AT+CHUP.
#define HFP_BUTTON_REDIAL    4  ///< AT+BLDN.
#define HFP_BUTTON_VOICE_ON  5  ///< AT+BVRA=1.
#define HFP_BUTTON_VOICE_OFF 6  ///< AT+BVRA=0.
#define HFP_BUTTON_DIAL      7  ///< ATD, a number or memory dialled.

/// The +CME ERROR codes DOS64 gives (section 4.34.2).
#define HFP_CME_NOT_ALLOWED   3
#define HFP_CME_NOT_SUPPORTED 4
#define HFP_CME_INVALID_INDEX 21

#define HFP_SDP_WIDE_BAND 0x0020u  ///< Wide band speech in both sides' SDP SupportedFeatures.

#define HFP_GAIN_MAX 15
#define HFP_LINE_MAX 128
#define HFP_OUT_MAX  512

    /** One Audio Gateway, for one headset's RFCOMM channel. */
    typedef struct
    {
        uint32_t features;                        ///< The gateway's, HFP_AG_*.
        uint32_t hf_features;                     ///< The headset's, HFP_HF_*, from AT+BRSF.
        bool     msbc_allowed;                    ///< The controller carries transparent eSCO, as mSBC needs.
        uint8_t  steps;                           ///< The Service Level Connection's steps done.
        bool     connected;                       ///< The Service Level Connection is up.
        uint8_t  hf_codecs;                       ///< Bit n: the headset has codec n (AT+BAC).
        uint8_t  codec;                           ///< The codec agreed, 0 before any.
        uint8_t  proposed;                        ///< The codec +BCS proposed, awaiting AT+BCS; 0 if none.
        bool     reporting;                       ///< AT+CMER asked for +CIEV.
        bool     cme;                             ///< AT+CMEE=1: errors as +CME ERROR.
        uint8_t  indicators[HFP_INDICATORS + 1];  ///< The gateway's indicators' values, from 1.
        uint8_t  inactive;                        ///< Bit n: AT+BIA switched indicator n's reports off.
        uint8_t  hf_indicators;                   ///< Bit n: the headset has HF indicator n (AT+BIND=).
        uint8_t  battery;                         ///< The headset's battery, 0 to 100; 0FFh unknown.
        uint8_t  speaker_gain, microphone_gain;   ///< 0 to 15.
        unsigned events;                          ///< HFP_EVENT_* not yet taken.
        uint8_t  buttons[8];                      ///< Buttons not yet taken, oldest first.
        uint8_t  button_count;
        char     line[HFP_LINE_MAX];  ///< A command being gathered.
        size_t   line_length;
        bool     overlong;          ///< The command being gathered did not fit: it is answered ERROR.
        uint8_t  out[HFP_OUT_MAX];  ///< Result codes to send.
        size_t   out_length;
    } hfp_ag;

    /** One of section 5.7's audio connection settings: what HCI's Setup Synchronous Connection asks for. */
    typedef struct
    {
        char     name[3];         ///< "T2", "T1", "S4", "S3", "S1" or "D1".
        uint16_t packet_types;    ///< HCI's packet types: the allowed ones set, the EDR ones not allowed set.
        uint16_t max_latency;     ///< In milliseconds; 0FFFFh for SCO's "don't care".
        uint8_t  retransmission;  ///< 0 none, 1 for power, 2 for link quality, 0FFh don't care.
        uint16_t voice_setting;   ///< 0060h: CVSD over the air, 16-bit linear from the host; 0063h: transparent.
    } hfp_audio_setting;

    /** Starts a gateway for a new RFCOMM channel: @p features to announce, and whether mSBC can be carried. */
    void hfp_ag_init(hfp_ag *ag, uint32_t features, bool msbc_allowed);

    /** Takes bytes received on the RFCOMM channel: each whole command is answered into the output. */
    void hfp_ag_receive(hfp_ag *ag, const uint8_t *data, size_t length);

    /** Takes up to @p size bytes of the result codes to send, and returns how many. */
    size_t hfp_ag_output(hfp_ag *ag, uint8_t *data, size_t size);

    /** The HFP_EVENT_* that happened since the last call. */
    unsigned hfp_ag_events(hfp_ag *ag);

    /** The oldest button pressed and not yet taken, HFP_BUTTON_*, or 0. */
    unsigned hfp_ag_button(hfp_ag *ag);

    /**
     * Starts the audio connection from DOS64's side, with no call (section 4.11.3): with codec negotiation, proposes
     * mSBC (when both have it and the controller carries it) or CVSD with +BCS, HFP_EVENT_AUDIO following the
     * headset's AT+BCS; without it, CVSD at once. False if the Service Level Connection is not up.
     */
    bool hfp_ag_connect_audio(hfp_ag *ag);

    /** The headset did not answer +BCS in time: the proposal is dropped, HFP_EVENT_AUDIO_FAILED. */
    void hfp_ag_codec_timeout(hfp_ag *ag);

    /** Sets the headset's speaker gain, 0 to 15, with +VGS, if it has remote volume control. */
    bool hfp_ag_set_speaker_gain(hfp_ag *ag, unsigned gain);

    /** Sets the headset's microphone gain, 0 to 15, with +VGM, if it has remote volume control. */
    bool hfp_ag_set_microphone_gain(hfp_ag *ag, unsigned gain);

    /** Changes one of the gateway's indicators, sent as +CIEV when the headset asked for them and has not switched
     * it off. DOS64 has no calls: call, callsetup and callheld stay 0, and it never sends RING. */
    void hfp_ag_set_indicator(hfp_ag *ag, unsigned indicator, unsigned value);

    /** The SupportedFeatures attribute of DOS64's SDP record of the gateway (section 5.3, table 5.3): the first five
     * features as +BRSF has them, wide band speech when @p msbc, and the two of voice recognition's status and text. */
    uint16_t hfp_ag_sdp_features(uint32_t features, bool msbc);

    /** Whether a headset's SDP record's SupportedFeatures (table 5.2) say it has wide band speech: mSBC. */
    bool hfp_hf_sdp_wide_band(uint16_t features);

    /** The gain, 0 to 15, of a mixer's volume, 0 to 100, and back. */
    unsigned hfp_gain_from_volume(unsigned volume);
    unsigned hfp_volume_from_gain(unsigned gain);

    /** The audio connection's settings to try in turn for @p codec (section 5.7.1, table 5.8): T2 then T1 for mSBC;
     * S4 (when both have it), S3, S1 and SCO's D1 for CVSD. Returns how many, at most 4, written to @p out. */
    size_t hfp_audio_settings(const hfp_ag *ag, unsigned codec, hfp_audio_setting out[4]);

#ifdef __cplusplus
}
#endif

#endif