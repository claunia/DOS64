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
 * @file hsp.h
 * @brief The Headset profile's audio gateway, what touches no radio (D383): the headset's AT commands answered, its
 * button and gains told, and the gateway's own gains and RING sent.
 *
 * Written from the Headset Profile 1.2. DOS64 is the audio gateway (AG) and the headset (HS) speaks AT commands on an
 * RFCOMM DLC: AT+CKPD=200 when its button is pressed, AT+VGS=n and AT+VGM=n when its speaker's or microphone's gain
 * changed by its own controls (0 to 15), each answered OK; anything else ERROR. The gateway sends +VGS=n and +VGM=n
 * as its volumes change, and RING to ask the user to press the button.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_HSP_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_HSP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "at.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define HSP_GAIN_MAX 15

/// What hsp_ops.event tells.
#define HSP_EVENT_BUTTON  1  ///< The headset's button was pressed (AT+CKPD=200).
#define HSP_EVENT_SPEAKER 2  ///< The headset changed its speaker's gain itself: value, 0 to 15 (AT+VGS).
#define HSP_EVENT_MIC     3  ///< And its microphone's (AT+VGM).

    typedef struct
    {
        /** Sends bytes on the DLC. */
        void (*send)(void *context, const char *data, size_t length);

        /** Tells what the headset did: HSP_EVENT_*. */
        void (*event)(void *context, int event, int value);
    } hsp_ops;

    typedef struct
    {
        at_reader      reader;
        const hsp_ops *ops;
        void          *context;
        int            speaker, mic;  ///< The gains last told either way, -1 before.
    } hsp_ag;

    void hsp_init(hsp_ag *ag, const hsp_ops *ops, void *context);

    /** Takes what came on the DLC, answering each command. */
    void hsp_input(hsp_ag *ag, const uint8_t *data, size_t length);

    /** Sends the speaker's (or, with @p mic, the microphone's) gain, 0 to 15, unless the headset has it already. */
    void hsp_gain(hsp_ag *ag, bool mic, int gain);

    /** Sends RING: the headset rings, for its user to press the button. */
    void hsp_ring(hsp_ag *ag);

    /** A volume of 0 to 100 as a gain of 0 to 15, and back. */
    int      hsp_gain_of_percent(unsigned percent);
    unsigned hsp_percent_of_gain(int gain);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_HSP_H