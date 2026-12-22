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
 * @file codec.h
 * @brief HDA.SYS's codecs: the audio function group's widgets, the ways from a DAC to the pins and from the pins to an
 * ADC, a display's HDMI or DisplayPort pin, and the amplifiers that set the volumes (D164, D360).
 *
 * The codec is reached only through the verb function its caller gives, so that the unit tests can answer for a codec
 * of a real machine, as Linux dumped it.
 */

#ifndef DOS64_DRIVERS_AUDIO_HDA_CODEC_H
#define DOS64_DRIVERS_AUDIO_HDA_CODEC_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define HDA_NODES 128
#define HDA_PINS  8

/// Verbs: 12-bit verbs take 8 bits of payload, 4-bit ones (SET_FORMAT, SET_AMP) 16.
#define HDA_GET_PARAMETER         0xF00
#define HDA_GET_CONNECTION_SELECT 0xF01
#define HDA_GET_CONNECTIONS       0xF02
#define HDA_GET_POWER             0xF05
#define HDA_GET_PIN_SENSE         0xF09
#define HDA_GET_PIN_CONFIG        0xF1C
#define HDA_GET_ELD               0xF2F
#define HDA_SET_CONNECTION        0x701
#define HDA_SET_POWER             0x705
#define HDA_SET_STREAM_CHANNEL    0x706
#define HDA_SET_PIN_CONTROL       0x707
#define HDA_SET_PIN_SENSE         0x709
#define HDA_SET_EAPD              0x70C
#define HDA_SET_DIGITAL           0x70D
#define HDA_SET_CHANNEL_COUNT     0x72D
#define HDA_SET_DIP_INDEX         0x730
#define HDA_SET_DIP_DATA          0x731
#define HDA_SET_DIP_TRANSMIT      0x732
#define HDA_SET_DEVICE            0x735
#define HDA_SET_FORMAT            0x2
#define HDA_SET_AMP               0x3
#define HDA_SET_PROC_COEF         0x4
#define HDA_SET_COEF_INDEX        0x5
#define HDA_GET_PROC_COEF         0xC

#define HDA_P_VENDOR       0x00
#define HDA_P_SUBORDINATES 0x04
#define HDA_P_GROUP_TYPE   0x05
#define HDA_P_WIDGET_CAPS  0x09
#define HDA_P_PIN_CAPS     0x0C
#define HDA_P_AMP_IN       0x0D
#define HDA_P_CONN_LENGTH  0x0E
#define HDA_P_AMP_OUT      0x12
#define HDA_P_DEVICES      0x15

#define HDA_WIDGET_OUTPUT   0
#define HDA_WIDGET_INPUT    1
#define HDA_WIDGET_MIXER    2
#define HDA_WIDGET_SELECTOR 3
#define HDA_WIDGET_PIN      4

    /** How a display is connected, as its ELD says. */
    enum
    {
        HDA_DISPLAY_NONE,
        HDA_DISPLAY_HDMI,
        HDA_DISPLAY_DP
    };

    /** What the codec's input records from, as the default configuration calls its pin. */
    enum
    {
        HDA_INPUT_NONE,
        HDA_INPUT_MIC,
        HDA_INPUT_LINE
    };

    /**
     * Sends @p verb, with its payload, to node @p nid of the codec: its answer, or 0xFFFFFFFF when none came.
     */
    typedef uint32_t (*hda_verb_function)(void *context, uint8_t nid, uint32_t verb);

    typedef struct
    {
        uint32_t caps;
        uint8_t  type;
        uint8_t  connections[16];
        uint8_t  count;
    } hda_widget;

    typedef struct
    {
        hda_verb_function verb;
        void             *context;
        uint32_t          vendor;  ///< Vendor and device, as parameter 0 of the root node says.
        uint8_t           afg;     ///< The audio function group's node, 0 when it has none.
        uint8_t           first;   ///< Its first widget's node.
        uint8_t           count;   ///< Its widgets.
        hda_widget        widgets[HDA_NODES];
        uint8_t           dac;  ///< The DAC that plays.
        uint8_t           pins[HDA_PINS];
        unsigned          pin_count;    ///< The output pins, the first the DAC's.
        bool              displays;     ///< It has HDMI or DisplayPort pins, a display on them or not.
        unsigned          display;      ///< HDA_DISPLAY_*: the pin is a display's, HDMI or DisplayPort.
        uint8_t           device;       ///< The display's device on its pin, which may have several.
        char              monitor[17];  ///< The display's name, as its ELD gives it, or "".
        uint8_t           adc;          ///< The ADC that records, or 0.
        uint8_t           input_pin;    ///< The pin it records from.
        unsigned          input;        ///< HDA_INPUT_*, by that pin.
    } hda_codec;

    /** Sends @p verb, a 12-bit verb, with payload @p payload, to @p nid. */
    uint32_t hda_verb(hda_codec *c, uint8_t nid, unsigned verb, uint8_t payload);

    /**
     * Reads the codec's audio function group and sets its ways to play and to record up: false when it has none, or
     * no way to play. @p c's verb and context are set; the rest is cleared first.
     */
    bool hda_codec_probe(hda_codec *c);

    /** Sets the DAC, and the ADC when there is one, to take stream @p out (and @p in) in format @p format. */
    void hda_codec_set_streams(hda_codec *c, uint8_t out, uint8_t in, uint16_t format);

    /** Whether the output has an amplifier, the DAC's or the pins', for its volume. */
    bool hda_codec_output_volume(const hda_codec *c);

    /** Sets the output's volume, both sides from 0 to 100: the DAC's output amplifier, else the pins'. */
    void hda_codec_set_output_volume(hda_codec *c, unsigned left, unsigned right);

    /** Sets the input's volume: the ADC's input amplifier on the connection it records from, else the pin's. */
    void hda_codec_set_input_volume(hda_codec *c, unsigned left, unsigned right);

#ifdef __cplusplus
}
#endif

#endif