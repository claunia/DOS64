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
 * @file codec.c
 * @brief HDA.SYS's codecs: the ways from a DAC to the output pins and from an input pin to an ADC, and the volumes.
 *
 * Written from Intel's High Definition Audio Specification 1.0a. The pins that play (line out, speaker, headphones),
 * connected as the BIOS's default configuration says, are searched back through mixers and selectors to a DAC, each
 * widget on the way selecting the next and its amplifiers unmuted; the other output pins are sent the same DAC's sound
 * where they can reach it.
 */

#include "codec.h"

#include <string.h>

#define CAPS_IN_AMP       0x002u
#define CAPS_OUT_AMP      0x004u
#define CAPS_AMP_OVERRIDE 0x008u
#define CAPS_CONN_LIST    0x100u
#define CAPS_POWER        0x400u
#define PIN_CAPS_OUTPUT   0x010u
#define PIN_CAPS_HP       0x008u
#define PIN_CAPS_INPUT    0x020u
#define PIN_CAPS_EAPD     0x10000u
#define PIN_CAPS_TRIGGER  0x002u
#define PIN_CAPS_PRESENCE 0x004u
#define PIN_CAPS_HDMI     0x080u
#define PIN_CAPS_DP       0x1000000u
#define SENSE_PRESENT     0x80000000u
#define SENSE_ELD_VALID   0x40000000u
#define ELD_VALID         0x80000000u
#define NVIDIA            0x10DE
#define AFG               0x01
#define DEVICE_HP         0x2  ///< The default configuration's headphones.
#define PATH_MAX_LEN      6
#define POWER_POLLS       10000

/**
 * A vendor's coefficient that a codec needs changed before it plays: its processing widget's coefficient @p index,
 * with the bits of @p clear cleared and those of @p set set.
 */
typedef struct
{
    uint32_t vendor;
    uint8_t  nid;
    uint8_t  index;
    uint16_t clear, set;
} coefficient;

/**
 * Realtek's ALC899, ALC900, ALCS1200A and ALC1220 have bit 1 of coefficient 7 of widget 0x20 cleared, as Linux's
 * driver, read as a reference, does first, among the coefficients for the external amplifier's (EAPD) control that it
 * sets on Realtek's codecs.
 */
static const coefficient coefficients[] = {
    {0x10EC0899, 0x20, 0x07, 0x0002, 0},
    {0x10EC0900, 0x20, 0x07, 0x0002, 0},
    {0x10EC0B00, 0x20, 0x07, 0x0002, 0},
    {0x10EC1168, 0x20, 0x07, 0x0002, 0},
    {0x10EC1220, 0x20, 0x07, 0x0002, 0},
};

uint32_t hda_verb(hda_codec *c, uint8_t nid, unsigned verb, uint8_t payload)
{ return c->verb(c->context, nid, (uint32_t)verb << 8 | payload); }

static uint32_t parameter(hda_codec *c, uint8_t nid, uint8_t which)
{ return hda_verb(c, nid, HDA_GET_PARAMETER, which); }

/** Sets an amplifier: @p output or input @p index, the sides asked for, to @p gain, unmuted unless @p mute. */
static void set_amp(hda_codec *c, uint8_t nid, bool output, unsigned index, unsigned gain, bool mute, bool left,
                    bool right)
{
    uint32_t payload = (output ? 0x8000u : 0x4000u) | (left ? 0x2000u : 0) | (right ? 0x1000u : 0) |
                       (index & 0xF) << 8 | (mute ? 0x80u : 0) | (gain & 0x7F);

    c->verb(c->context, nid, (uint32_t)HDA_SET_AMP << 16 | payload);
}

static uint32_t amp_caps(hda_codec *c, uint8_t nid, bool output)
{
    hda_widget *w = &c->widgets[nid];

    return parameter(c, (w->caps & CAPS_AMP_OVERRIDE) ? nid : c->afg, output ? HDA_P_AMP_OUT : HDA_P_AMP_IN);
}

/** Sets the vendor's coefficients the codec needs. */
static void set_coefficients(hda_codec *c)
{
    for(unsigned i = 0; i < sizeof(coefficients) / sizeof(coefficients[0]); i++)
    {
        const coefficient *k = &coefficients[i];

        if(k->vendor != c->vendor) continue;

        c->verb(c->context, k->nid, (uint32_t)HDA_SET_COEF_INDEX << 16 | k->index);

        uint32_t value = c->verb(c->context, k->nid, (uint32_t)HDA_GET_PROC_COEF << 16);

        c->verb(c->context, k->nid, (uint32_t)HDA_SET_COEF_INDEX << 16 | k->index);
        c->verb(c->context, k->nid, (uint32_t)HDA_SET_PROC_COEF << 16 | (((value & ~k->clear) | k->set) & 0xFFFF));
    }
}

/** Unmutes @p nid's output amplifier at 0 dB, its offset. */
static void unmute_output(hda_codec *c, uint8_t nid)
{
    if(!(c->widgets[nid].caps & CAPS_OUT_AMP)) return;

    set_amp(c, nid, true, 0, amp_caps(c, nid, true) & 0x7F, false, true, true);
}

static void read_connections(hda_codec *c, uint8_t nid)
{
    hda_widget *w      = &c->widgets[nid];
    uint32_t    length = parameter(c, nid, HDA_P_CONN_LENGTH);
    bool        wide   = (length & 0x80) != 0;
    unsigned    count  = length & 0x7F;

    w->count = 0;

    for(unsigned i = 0; i < count && w->count < sizeof(w->connections);)
    {
        uint32_t entries = hda_verb(c, nid, HDA_GET_CONNECTIONS, (uint8_t)i);

        for(unsigned e = 0; e < (wide ? 2u : 4u) && i < count; e++, i++)
        {
            uint32_t entry = wide ? (entries >> (16 * e)) & 0xFFFF : (entries >> (8 * e)) & 0xFF;
            uint32_t node  = entry & (wide ? 0x7FFF : 0x7F);

            // A range: the previous entry up to this one.
            if(entry & (wide ? 0x8000 : 0x80))
                for(uint32_t n = w->count ? w->connections[w->count - 1] + 1u : node; n <= node && w->count < 16; n++)
                    w->connections[w->count++] = (uint8_t)n;
            else if(node < HDA_NODES)
                w->connections[w->count++] = (uint8_t)node;
        }
    }
}

/** A pin's place among the pins of its kind: its association, then its sequence in it. */
static uint32_t order(hda_codec *c, uint8_t pin) { return hda_verb(c, pin, HDA_GET_PIN_CONFIG, 0) & 0xFF; }

/** Finds a way from @p nid back to a DAC, @p depth deep at most, into @p path: its length, 0 when there is none. */
static unsigned find_dac(hda_codec *c, uint8_t nid, uint8_t *path, unsigned depth, uint8_t want)
{
    hda_widget *w = &c->widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == HDA_WIDGET_OUTPUT) return want && nid != want ? 0 : 1;

    if(w->type != HDA_WIDGET_PIN && w->type != HDA_WIDGET_MIXER && w->type != HDA_WIDGET_SELECTOR) return 0;

    // Only the first widget is a pin: a mixer's connection to another pin takes that pin's input, which is no way to
    // a DAC, as in the analog loopback mixers of Realtek's codecs, whose inputs are the jacks.
    for(unsigned i = 0; i < w->count; i++)
    {
        if(c->widgets[w->connections[i]].type == HDA_WIDGET_PIN) continue;

        unsigned n = find_dac(c, w->connections[i], path + 1, depth - 1, want);

        if(n) return n + 1;
    }

    return 0;
}

/** Sets the path @p path of @p length nodes, pin first, DAC last, up: selections, amplifiers and power. */
static void set_path(hda_codec *c, const uint8_t *path, unsigned length)
{
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t     nid = path[i];
        hda_widget *w   = &c->widgets[nid];

        if(w->caps & CAPS_POWER) hda_verb(c, nid, HDA_SET_POWER, 0);

        unmute_output(c, nid);

        if(i + 1 < length)
        {
            unsigned index = 0;

            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            // A mixer sums its inputs: the one taken is unmuted; a selector or a pin picks it.
            if(w->type == HDA_WIDGET_MIXER && (w->caps & CAPS_IN_AMP))
                set_amp(c, nid, false, index, amp_caps(c, nid, false) & 0x7F, false, true, true);
            else if(w->count > 1)
                hda_verb(c, nid, HDA_SET_CONNECTION, (uint8_t)index);
        }
    }

    // The pin plays, with its headphone amplifier when the default configuration calls it headphones, as a line
    // out's jack is not meant to drive them, and with its external amplifier on.
    uint32_t pin_caps   = parameter(c, path[0], HDA_P_PIN_CAPS);
    bool     headphones = ((hda_verb(c, path[0], HDA_GET_PIN_CONFIG, 0) >> 20) & 0xF) == DEVICE_HP;

    hda_verb(c, path[0], HDA_SET_PIN_CONTROL, (uint8_t)(0x40 | (headphones && (pin_caps & PIN_CAPS_HP) ? 0x80 : 0)));

    if(pin_caps & PIN_CAPS_EAPD) hda_verb(c, path[0], HDA_SET_EAPD, 0x02);
}

/** Finds a way from ADC @p nid to an input pin of default device @p device, @p depth deep at most: its length. */
static unsigned find_pin(hda_codec *c, uint8_t nid, uint8_t *path, unsigned depth, unsigned device)
{
    hda_widget *w = &c->widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == HDA_WIDGET_PIN)
    {
        uint32_t config = hda_verb(c, nid, HDA_GET_PIN_CONFIG, 0);

        return (parameter(c, nid, HDA_P_PIN_CAPS) & PIN_CAPS_INPUT) && (config >> 30) != 1 &&
               ((config >> 20) & 0xF) == device;
    }

    if(w->type != HDA_WIDGET_INPUT && w->type != HDA_WIDGET_MIXER && w->type != HDA_WIDGET_SELECTOR) return 0;

    for(unsigned i = 0; i < w->count; i++)
    {
        unsigned n = find_pin(c, w->connections[i], path + 1, depth - 1, device);

        if(n) return n + 1;
    }

    return 0;
}

/**
 * Finds the input: an ADC with a way back to a microphone, else to a line input, as the default configuration names
 * them. Each widget on the way selects the next, its amplifiers unmuted, and the pin takes input.
 */
static void find_input(hda_codec *c)
{
    static const unsigned devices[2] = {0xA, 0x8}, inputs[2] = {HDA_INPUT_MIC, HDA_INPUT_LINE};
    uint8_t               path[PATH_MAX_LEN];
    unsigned              length = 0;

    for(unsigned i = 0; i < 2 && !c->adc; i++)
        for(unsigned n = c->first; n < c->first + c->count && n < HDA_NODES && !c->adc; n++)
            if(c->widgets[n].type == HDA_WIDGET_INPUT &&
               (length = find_pin(c, (uint8_t)n, path, PATH_MAX_LEN, devices[i])))
            {
                c->adc       = (uint8_t)n;
                c->input_pin = path[length - 1];
                c->input     = inputs[i];
            }

    if(!c->adc) return;

    // ADC first, pin last: each takes the next.
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t     nid   = path[i];
        hda_widget *w     = &c->widgets[nid];
        unsigned    index = 0;

        if(w->caps & CAPS_POWER) hda_verb(c, nid, HDA_SET_POWER, 0);

        if(i + 1 < length)
        {
            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            if(w->type != HDA_WIDGET_MIXER && w->count > 1) hda_verb(c, nid, HDA_SET_CONNECTION, (uint8_t)index);
        }

        if(w->caps & CAPS_IN_AMP) set_amp(c, nid, false, index, amp_caps(c, nid, false) & 0x7F, false, true, true);

        unmute_output(c, nid);
    }

    // A microphone's pin takes input with the bias voltage an electret microphone needs: 80% of the reference,
    // else 50%, else 100%, as it has them. A line input takes none.
    uint32_t vrefs   = parameter(c, c->input_pin, HDA_P_PIN_CAPS) >> 8;
    uint8_t  control = 0x20;

    if(c->input == HDA_INPUT_MIC) control |= vrefs & 0x10 ? 0x4 : vrefs & 0x02 ? 0x1 : vrefs & 0x20 ? 0x5 : 0;

    hda_verb(c, c->input_pin, HDA_SET_PIN_CONTROL, control);
}

/**
 * Reads the display's ELD, which its pin has from the display's EDID: how it is connected, in bits 3 and 2 of byte 5,
 * and its name, from byte 20, as long as bits 4 to 0 of byte 4 say.
 */
static void read_eld(hda_codec *c, uint8_t pin)
{
    uint8_t  eld[20 + 16];
    unsigned length = 20;

    for(unsigned i = 0; i < length; i++)
    {
        uint32_t byte = hda_verb(c, pin, HDA_GET_ELD, (uint8_t)i);

        if(byte == 0xFFFFFFFFu || !(byte & ELD_VALID)) return;

        eld[i] = (uint8_t)byte;

        if(i == 4) length = 20 + ((eld[4] & 0x1Fu) < 16 ? (eld[4] & 0x1Fu) : 16);
    }

    c->display = ((eld[5] >> 2) & 3) == 1 ? HDA_DISPLAY_DP : HDA_DISPLAY_HDMI;

    for(unsigned i = 20; i < length && eld[i] >= ' ' && eld[i] < 0x7F; i++)
    {
        c->monitor[i - 20] = (char)eld[i];
        c->monitor[i - 19] = 0;
    }
}

/**
 * Sends the display the audio InfoFrame, which HDMI requires and DisplayPort takes as a secondary data packet: two
 * channels of PCM, front left and right, the stream's header telling the rest. NVIDIA's DisplayPort pins take HDMI's
 * layout with DisplayPort's version and length, as Linux's driver, read as a reference, says.
 */
static void send_infoframe(hda_codec *c, uint8_t pin)
{
    uint8_t  frame[9] = {0x84, 0x01, 0x0A, 0, 0x01, 0, 0, 0, 0};
    unsigned length   = sizeof(frame);

    if(c->display == HDA_DISPLAY_DP && c->vendor >> 16 == NVIDIA)
    {
        frame[1] = 0x1B;
        frame[2] = 0x11 << 2;
    }
    else if(c->display == HDA_DISPLAY_DP)
    {
        // DisplayPort's own: no checksum.
        static const uint8_t dp[8] = {0x84, 0x1B, 0x11 << 2, 0x01, 0, 0, 0, 0};

        memcpy(frame, dp, sizeof(dp));
        length = sizeof(dp);
    }

    if(length == sizeof(frame))
    {
        uint8_t sum = 0;

        for(unsigned i = 0; i < length; i++) sum = (uint8_t)(sum + frame[i]);

        frame[3] = (uint8_t)-sum;
    }

    hda_verb(c, pin, HDA_SET_DIP_TRANSMIT, 0x00);
    hda_verb(c, pin, HDA_SET_DIP_INDEX, 0);

    for(unsigned i = 0; i < length; i++) hda_verb(c, pin, HDA_SET_DIP_DATA, frame[i]);

    hda_verb(c, pin, HDA_SET_DIP_TRANSMIT, 0xC0);  // Sent in every frame, as best it can.
}

/**
 * Finds a display: the first HDMI or DisplayPort pin, or device of a pin that has several, as DisplayPort's
 * multi-stream pins have, whose presence detect sees a display. Its first converter plays: the pin selects it, plays,
 * and sends the InfoFrame; the converter takes digital PCM in two channels. False when no display is connected.
 */
static bool find_display(hda_codec *c)
{
    for(unsigned n = c->first; n < c->first + c->count && n < HDA_NODES; n++)
    {
        hda_widget *w   = &c->widgets[n];
        uint8_t     pin = (uint8_t)n;

        if(w->type != HDA_WIDGET_PIN) continue;

        uint32_t caps = parameter(c, pin, HDA_P_PIN_CAPS), config = hda_verb(c, pin, HDA_GET_PIN_CONFIG, 0);

        if(!(caps & (PIN_CAPS_HDMI | PIN_CAPS_DP)) || !(caps & PIN_CAPS_OUTPUT) || !(caps & PIN_CAPS_PRESENCE) ||
           (config >> 30) == 1)
            continue;

        unsigned devices = (parameter(c, pin, HDA_P_DEVICES) & 0x3F) + 1, converter = 0;

        while(converter < w->count && c->widgets[w->connections[converter]].type != HDA_WIDGET_OUTPUT) converter++;

        if(converter == w->count) continue;

        c->displays = true;

        for(unsigned d = 0; d < devices && !c->dac; d++)
        {
            if(devices > 1) hda_verb(c, pin, HDA_SET_DEVICE, (uint8_t)d);

            if(caps & PIN_CAPS_TRIGGER) hda_verb(c, pin, HDA_SET_PIN_SENSE, 0);

            uint32_t sense = hda_verb(c, pin, HDA_GET_PIN_SENSE, 0);

            if(sense == 0xFFFFFFFFu || !(sense & SENSE_PRESENT)) continue;

            c->dac       = w->connections[converter];
            c->device    = (uint8_t)d;
            c->pins[0]   = pin;
            c->pin_count = 1;
            c->display   = HDA_DISPLAY_HDMI;

            if(sense & SENSE_ELD_VALID) read_eld(c, pin);
        }

        if(!c->dac) continue;

        if(c->widgets[c->dac].caps & CAPS_POWER) hda_verb(c, c->dac, HDA_SET_POWER, 0);

        if(w->caps & CAPS_POWER) hda_verb(c, pin, HDA_SET_POWER, 0);

        if(w->count > 1) hda_verb(c, pin, HDA_SET_CONNECTION, (uint8_t)converter);

        unmute_output(c, pin);
        hda_verb(c, pin, HDA_SET_PIN_CONTROL, 0x40);
        hda_verb(c, c->dac, HDA_SET_DIGITAL, 0x01);  // Digital output on, as PCM.
        hda_verb(c, c->dac, HDA_SET_CHANNEL_COUNT, 1);
        send_infoframe(c, pin);
        return true;
    }

    return false;
}

bool hda_codec_probe(hda_codec *c)
{
    hda_verb_function verb    = c->verb;
    void             *context = c->context;

    memset(c, 0, sizeof(*c));
    c->verb    = verb;
    c->context = context;

    uint32_t root = parameter(c, 0, HDA_P_SUBORDINATES);

    if(root == 0xFFFFFFFFu) return false;

    c->vendor = parameter(c, 0, HDA_P_VENDOR);

    for(unsigned g = (root >> 16) & 0xFF, end = g + (root & 0xFF); g < end; g++)
        if((parameter(c, (uint8_t)g, HDA_P_GROUP_TYPE) & 0xFF) == AFG)
        {
            c->afg = (uint8_t)g;
            break;
        }

    if(!c->afg) return false;

    // The function group wakes from D3, where a codec left by an operating system may be, before its widgets answer
    // as they should: its actual state, in bits 7 to 4, says when it is in D0. A verb takes a frame of the link at
    // least, 21 microseconds: some 200 ms at most.
    hda_verb(c, c->afg, HDA_SET_POWER, 0);

    for(unsigned n = 0; n < POWER_POLLS; n++)
    {
        uint32_t state = hda_verb(c, c->afg, HDA_GET_POWER, 0);

        if(state == 0xFFFFFFFFu || !(state & 0xF0)) break;
    }

    set_coefficients(c);

    uint32_t nodes = parameter(c, c->afg, HDA_P_SUBORDINATES);

    c->first = (uint8_t)(nodes >> 16);
    c->count = (uint8_t)nodes;

    for(unsigned n = c->first; n < c->first + c->count && n < HDA_NODES; n++)
    {
        hda_widget *w = &c->widgets[n];

        w->caps = parameter(c, (uint8_t)n, HDA_P_WIDGET_CAPS);
        w->type = (uint8_t)((w->caps >> 20) & 0xF);

        if(w->caps & CAPS_CONN_LIST) read_connections(c, (uint8_t)n);
    }

    // The pins that play, as the default configuration describes them: line out, speaker, headphones, in that order,
    // and among those of a kind by their association and their sequence in it, the front of a line out's first.
    for(unsigned device = 0; device < 3; device++)
    {
        unsigned first_of_kind = c->pin_count;

        for(unsigned n = c->first; n < c->first + c->count && n < HDA_NODES && c->pin_count < HDA_PINS; n++)
        {
            if(c->widgets[n].type != HDA_WIDGET_PIN) continue;

            uint32_t config = hda_verb(c, (uint8_t)n, HDA_GET_PIN_CONFIG, 0);

            if(!(parameter(c, (uint8_t)n, HDA_P_PIN_CAPS) & PIN_CAPS_OUTPUT) || (config >> 30) == 1 ||
               ((config >> 20) & 0xF) != device)
                continue;

            unsigned at = c->pin_count++;

            for(; at > first_of_kind && order(c, c->pins[at - 1]) > (config & 0xFF); at--)
                c->pins[at] = c->pins[at - 1];

            c->pins[at] = (uint8_t)n;
        }
    }

    // The first pin with a way to a DAC chooses it; the others take that DAC when they can reach it.
    uint8_t  path[PATH_MAX_LEN];
    unsigned length;

    for(unsigned p = 0; p < c->pin_count && !c->dac; p++)
        if((length = find_dac(c, c->pins[p], path, PATH_MAX_LEN, 0)))
        {
            c->dac = path[length - 1];
            set_path(c, path, length);
        }

    // A codec without analog outputs, a graphics card's, plays on a display.
    if(!c->dac && !c->pin_count) return find_display(c);

    if(!c->dac) return false;

    for(unsigned p = 0; p < c->pin_count; p++)
        if((length = find_dac(c, c->pins[p], path, PATH_MAX_LEN, c->dac))) set_path(c, path, length);

    find_input(c);
    return true;
}

void hda_codec_set_streams(hda_codec *c, uint8_t out, uint8_t in, uint16_t format)
{
    c->verb(c->context, c->dac, (uint32_t)HDA_SET_FORMAT << 16 | format);
    hda_verb(c, c->dac, HDA_SET_STREAM_CHANNEL, (uint8_t)(out << 4));

    if(!c->adc) return;

    c->verb(c->context, c->adc, (uint32_t)HDA_SET_FORMAT << 16 | format);
    hda_verb(c, c->adc, HDA_SET_STREAM_CHANNEL, (uint8_t)(in << 4));
}

/** Sets the gain of @p nid's output, or input @p index, amplifier, both sides from 0 to 100. */
static void set_gain(hda_codec *c, uint8_t nid, bool output, unsigned index, unsigned left, unsigned right)
{
    unsigned steps = (amp_caps(c, nid, output) >> 8) & 0x7F;

    set_amp(c, nid, output, index, left * steps / 100, left == 0, true, false);
    set_amp(c, nid, output, index, right * steps / 100, right == 0, false, true);
}

bool hda_codec_output_volume(const hda_codec *c)
{
    if(c->widgets[c->dac].caps & CAPS_OUT_AMP) return true;

    for(unsigned p = 0; p < c->pin_count; p++)
        if(c->widgets[c->pins[p]].caps & CAPS_OUT_AMP) return true;

    return false;
}

void hda_codec_set_output_volume(hda_codec *c, unsigned left, unsigned right)
{
    uint8_t  nodes[HDA_PINS + 1] = {c->dac};
    unsigned count               = 1;

    if(!(c->widgets[c->dac].caps & CAPS_OUT_AMP))
        for(unsigned p = 0; p < c->pin_count; p++) nodes[count++] = c->pins[p];

    for(unsigned i = 0; i < count; i++)
        if(c->widgets[nodes[i]].caps & CAPS_OUT_AMP) set_gain(c, nodes[i], true, 0, left, right);
}

void hda_codec_set_input_volume(hda_codec *c, unsigned left, unsigned right)
{
    hda_widget *adc = &c->widgets[c->adc];

    if(!c->adc) return;

    if(adc->caps & CAPS_IN_AMP)
        set_gain(c, c->adc, false, adc->count > 1 ? hda_verb(c, c->adc, HDA_GET_CONNECTION_SELECT, 0) & 0xFF : 0, left,
                 right);
    else if(c->widgets[c->input_pin].caps & CAPS_IN_AMP)
        set_gain(c, c->input_pin, false, 0, left, right);
}