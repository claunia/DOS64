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
 * @file uac.h
 * @brief USB Audio Class 1 and 2: an audio function's descriptors, its samples and its volumes (D348).
 *
 * What USBAUDIO.SYS reads from a configuration descriptor, and what it does with samples and volumes, without touching
 * a device, so that the host's tests run it: the audio control interface's terminals and units, the streaming
 * interfaces' alternate settings and the one each direction uses, the path from a streaming terminal to the feature
 * unit whose volume and mute the mixer sets, and the conversion between the kernel's 16-bit stereo frames and the
 * device's channels and sample sizes.
 */

#ifndef DOS64_DRIVERS_AUDIO_USBAUDIO_UAC_H
#define DOS64_DRIVERS_AUDIO_USBAUDIO_UAC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define UAC_RATES    16  ///< The discrete rates of a setting kept at most.
#define UAC_RATE_MIN 8000
#define UAC_RATE_MAX 192000
#define UAC_CHANNELS 8  ///< A setting's channels at most.
#define UAC_FEATURES 9  ///< A feature unit's controls kept: the master's and 8 channels'.

/** Rates by preference: the kernel's mixer resamples from any, the closer to 48 kHz the better. */
#define UAC_PREFERRED_RATES {48000, 44100, 96000, 32000, 88200, 192000, 176400, 22050, 24000, 16000, 11025, 8000}

    /** An alternate setting of a streaming interface, of PCM in a type I format. */
    typedef struct
    {
        uint8_t interface;
        uint8_t alternate;
        uint8_t
            terminal;  ///< Its terminal link: the streaming input terminal (playing) or output terminal (recording).
        uint8_t  channels;
        uint8_t  subframe;  ///< Bytes a sample: 2, 3 or 4.
        uint8_t  bits;
        uint8_t  endpoint;    ///< Its isochronous data endpoint: number, and 0x80 for IN.
        uint16_t max_packet;  ///< As the descriptor says, a high speed endpoint's extra transactions in bits 11 and 12.
        uint8_t  interval;    ///< bInterval.
        uint8_t  sync;        ///< The endpoint's synchronization: 0 none, 1 asynchronous, 2 adaptive, 3 synchronous.
        uint8_t  feedback;    ///< An asynchronous OUT endpoint's feedback endpoint, 0 for none.
        uint16_t feedback_max_packet;
        uint8_t  feedback_interval;
        bool     rate_control;  ///< UAC 1: the endpoint's sampling frequency can be set.
        bool     continuous;    ///< UAC 1: any rate from rates[0] to rates[1]; UAC 2 asks the clock instead.
        uint8_t  rate_count;
        uint32_t rates[UAC_RATES];
    } uac_setting;

    /** A feature unit's controls: by channel, 0 the master, whether it has a mute, a volume and automatic gain. */
    typedef struct
    {
        uint8_t unit;  ///< 0 for none.
        bool    mute[UAC_FEATURES];
        bool    volume[UAC_FEATURES];
        bool    agc[UAC_FEATURES];
    } uac_feature;

    /** What a direction of an audio function uses. */
    typedef struct
    {
        bool        present;
        uac_setting setting;
        uac_feature feature;   ///< The first feature unit on the path from its output terminal.
        uint16_t    terminal;  ///< The device's own terminal's type: a speaker's, a microphone's, a line's.
        uint8_t     clock;     ///< UAC 2: the clock source of the streaming terminal, 0 for none.
        uint8_t     selector;  ///< UAC 2: the clock selector on the way to it, set to its first input; 0 for none.
    } uac_direction;

    /** An audio function, from its audio control interface. */
    typedef struct
    {
        uint8_t       version;  ///< 1 or 2.
        uint8_t       control;  ///< The audio control interface.
        uac_direction play, record;
    } uac_function;

    /**
     * Reads the audio function whose audio control interface is @p control from configuration descriptor @p config of
     * @p length bytes, of a device at high speed or not: its streaming interfaces (those its UAC 1 header names, or
     * those of its interface association for UAC 2, or else every streaming interface), the best setting of each
     * direction (PCM, type I, the most preferred rate its endpoint carries, stereo, then 16 bits), and the first
     * feature unit on each one's path from its output terminal. False when it is not one, or has nothing to play or
     * record.
     */
    bool uac_parse(const uint8_t *config, size_t length, uint8_t control, bool high_speed, uac_function *out);

    /** Whether @p setting takes @p rate. */
    bool uac_takes(const uac_setting *setting, uint32_t rate);

    /**
     * The rate to use for both directions of @p f: the most preferred that every direction there takes, else the most
     * preferred the player takes; @p record_rate gets the recorder's, the same or its own most preferred. 0 when none.
     */
    uint32_t uac_choose_rate(const uac_function *f, uint32_t *record_rate);

    /**
     * UAC 2: narrows @p setting's rates to those of a clock's RANGE answer, @p data of @p length bytes (wNumSubRanges,
     * then each subrange's dMIN, dMAX and dRES): those of the preferred rates that it holds.
     */
    void uac_clock_rates(uac_setting *setting, const uint8_t *data, size_t length);

    /// Samples.

    /** Bytes one of the device's frames takes. */
    static inline uint32_t uac_frame_bytes(const uac_setting *s) { return (uint32_t)s->channels * s->subframe; }

    /**
     * Writes @p frames of the kernel's 16-bit stereo frames, @p in, as the device's frames to @p out: left and right to
     * the first two channels, the others silent, or their mean to a single one; each sample in the high bytes of its
     * subframe, little endian.
     */
    void uac_to_device(const uac_setting *s, const int16_t *in, uint8_t *out, uint32_t frames);

    /** Reads @p frames of the device's frames, @p in, as the kernel's 16-bit stereo frames: a single channel to both.
     */
    void uac_from_device(const uac_setting *s, const uint8_t *in, int16_t *out, uint32_t frames);

    /**
     * The frames a packet moves, kept in 16.16 fixed point: @p step a packet, as @p rate frames a second over packets
     * of
     * @p microframes microframes give it, or as a feedback endpoint tells.
     */
    static inline uint32_t uac_step(uint32_t rate, uint32_t microframes)
    { return (uint32_t)(((uint64_t)rate * microframes << 16) / 8000); }

    /**
     * A feedback endpoint's value, @p data of @p length bytes, as a step: at full speed 10.14 frames a frame (3 bytes),
     * at high speed 16.16 frames a microframe (4 bytes), for packets of @p microframes. 0 when it makes no sense, more
     * than an eighth away from @p nominal.
     */
    uint32_t uac_feedback_step(const uint8_t *data, uint32_t length, bool high_speed, uint32_t microframes,
                               uint32_t nominal);

    /// Volumes.

    /**
     * A volume of 0 to 100 as a feature unit's volume, in 1/256 dB, between @p min and @p max that the unit says, in
     * its steps of @p res from @p min. 100 is the top: for an output, 0 dB, or the unit's maximum when it is below,
     * or the whole range is a gain; for an input (@p gain), the unit's maximum, as a microphone's preamplifier is
     * there to be raised. The rest is linear in decibels over the 48 dB below the top, or the unit's range when it is
     * smaller.
     */
    int16_t uac_volume(unsigned volume, int16_t min, int16_t max, int16_t res, bool gain);

    /**
     * Reads the first subrange of a UAC 2 RANGE answer of 2-byte values: its minimum, maximum and resolution. False
     * when short.
     */
    bool uac_range16(const uint8_t *data, size_t length, int16_t *min, int16_t *max, int16_t *res);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_USBAUDIO_UAC_H