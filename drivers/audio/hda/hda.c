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
 * @file hda.c
 * @brief HDA.SYS: Intel High Definition Audio controllers and their codecs, as a DOS64 audio device (D164).
 *
 *     DEVICE=C:\DOS64\HDA.SYS [/Q]
 *
 * Written from Intel's High Definition Audio Specification 1.0a. The controller is reset and its codecs found; verbs
 * go through the CORB and their answers come back in the RIRB, which the driver polls. The first codec with an audio
 * function group and a way from a DAC to an output pin is used: the pins that play (line out, speaker, headphones),
 * connected as the BIOS's default configuration says, are searched back through mixers and selectors to a DAC, each
 * widget on the way selecting the next and its amplifiers unmuted; the other output pins are sent the same DAC's sound
 * where they can reach it. The device plays 16-bit stereo at 48 kHz from four periods of 1024 frames in a cyclic
 * buffer; each period's interrupt has the kernel fill the period that just played (D163). The master volume is the
 * DAC's output amplifier, else the pins'. /Q leaves out the announcement.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <stdint.h>
#include <string.h>

/// Controller registers.
#define GCAP      0x00
#define GCTL      0x08
#define STATESTS  0x0E
#define INTCTL    0x20
#define INTSTS    0x24
#define CORBLBASE 0x40
#define CORBUBASE 0x44
#define CORBWP    0x48
#define CORBRP    0x4A
#define CORBCTL   0x4C
#define CORBSIZE  0x4E
#define RIRBLBASE 0x50
#define RIRBUBASE 0x54
#define RIRBWP    0x58
#define RINTCNT   0x5A
#define RIRBCTL   0x5C
#define RIRBSTS   0x5D
#define RIRBSIZE  0x5E
#define SD_BASE   0x80
#define SD_SIZE   0x20
#define SD_CTL    0x00
#define SD_STS    0x03
#define SD_LPIB   0x04
#define SD_CBL    0x08
#define SD_LVI    0x0C
#define SD_FMT    0x12
#define SD_BDPL   0x18
#define SD_BDPU   0x1C

#define GCTL_CRST   0x01
#define SD_CTL_SRST 0x01
#define SD_CTL_RUN  0x02
#define SD_CTL_IOCE 0x04
#define SD_STS_BCIS 0x04
#define INTCTL_GIE  0x80000000u

/// Verbs and parameters.
#define GET_PARAMETER         0xF00
#define GET_CONNECTIONS       0xF02
#define GET_PIN_CONFIG        0xF1C
#define SET_CONNECTION        0x701
#define GET_CONNECTION_SELECT 0xF01
#define SET_POWER             0x705
#define SET_STREAM_CHANNEL    0x706
#define SET_PIN_CONTROL       0x707
#define SET_EAPD              0x70C
#define SET_FORMAT            0x2  ///< A 4-bit verb with 16 bits of payload.
#define SET_AMP               0x3

#define P_VENDOR       0x00
#define P_SUBORDINATES 0x04
#define P_GROUP_TYPE   0x05
#define P_WIDGET_CAPS  0x09
#define P_PIN_CAPS     0x0C
#define P_AMP_IN       0x0D
#define P_CONN_LENGTH  0x0E
#define P_AMP_OUT      0x12

#define WIDGET_OUTPUT     0
#define WIDGET_MIXER      2
#define WIDGET_SELECTOR   3
#define WIDGET_PIN        4
#define CAPS_IN_AMP       0x002u
#define CAPS_OUT_AMP      0x004u
#define CAPS_AMP_OVERRIDE 0x008u
#define CAPS_CONN_LIST    0x100u
#define CAPS_POWER        0x400u
#define PIN_CAPS_OUTPUT   0x010u
#define PIN_CAPS_HP       0x008u
#define PIN_CAPS_INPUT    0x020u
#define WIDGET_INPUT      1
#define PIN_CAPS_EAPD     0x10000u
#define AFG               0x01

#define RATE          48000
#define FORMAT_48K_16 0x0011  ///< 48 kHz, 16 bits, 2 channels.
#define PERIODS       4
#define PERIOD_FRAMES 1024
#define PERIOD_BYTES  (PERIOD_FRAMES * 4)
#define OUT_TAG       1
#define IN_TAG        2
#define NODES         128
#define PATH_MAX_LEN  6

typedef struct
{
    uint32_t caps;
    uint8_t  type;
    uint8_t  connections[16];
    uint8_t  count;
} widget;

/** A stream descriptor and its cyclic buffer. */
typedef struct
{
    unsigned  index;   ///< The descriptor's.
    uint8_t   tag;     ///< The stream's number on the link, which its converter listens for.
    uint8_t  *buffer;  ///< PERIODS periods.
    uint64_t *bdl;
    unsigned  next;  ///< The next period to fill, or to hand over: the one the engine is not on.
    bool      running;
} stream;

typedef struct
{
    uint32_t           pci;
    volatile uint8_t  *mmio;
    uint32_t          *corb;
    uint64_t          *rirb;
    uint16_t           rirb_read;
    unsigned           codec;
    uint8_t            afg;
    widget             widgets[NODES];
    uint8_t            dac;
    uint8_t            pins[8];
    unsigned           pin_count;
    stream             out, in;
    uint8_t            adc;            ///< The ADC that records, or 0.
    uint8_t            input_pin;      ///< The pin it records from.
    unsigned           input_control;  ///< DOS64_AUDIO_VOLUME_MIC or _LINE, by that pin.
    char               name[96];
    dos64_audio_device device;
} hda;

static hda card;

static uint8_t r8(unsigned at) { return card.mmio[at]; }

static uint16_t r16(unsigned at) { return *(volatile uint16_t *)(card.mmio + at); }

static uint32_t r32(unsigned at) { return *(volatile uint32_t *)(card.mmio + at); }

static void w8(unsigned at, uint8_t v) { card.mmio[at] = v; }

static void w16(unsigned at, uint16_t v) { *(volatile uint16_t *)(card.mmio + at) = v; }

static void w32(unsigned at, uint32_t v) { *(volatile uint32_t *)(card.mmio + at) = v; }

static unsigned sd(const stream *st, unsigned reg) { return SD_BASE + st->index * SD_SIZE + reg; }

/** Waits up to @p ms milliseconds for @p reg & @p mask to read @p value. */
static bool wait_for(unsigned reg, unsigned bytes, uint32_t mask, uint32_t value, unsigned ms)
{
    for(uint64_t until = dos64k_ticks() + ms;;)
    {
        uint32_t v = bytes == 1 ? r8(reg) : bytes == 2 ? r16(reg) : r32(reg);

        if((v & mask) == value) return true;

        if(dos64k_ticks() > until) return false;
    }
}

/// Verbs through the CORB, answers through the RIRB.

/** Sends @p verb (already with its payload) to @p nid: its answer, or 0xFFFFFFFF when none came. */
static uint32_t command(uint8_t nid, uint32_t verb)
{
    uint16_t wp    = (uint16_t)((r16(CORBWP) + 1) & 0xFF);
    uint32_t value = (uint32_t)card.codec << 28 | (uint32_t)nid << 20 | (verb & 0xFFFFF);

    card.corb[wp] = value;
    w16(CORBWP, wp);

    for(uint64_t until = dos64k_ticks() + 100; dos64k_ticks() <= until;)
        if((r16(RIRBWP) & 0xFF) != card.rirb_read)
        {
            card.rirb_read = (uint16_t)((card.rirb_read + 1) & 0xFF);
            w8(RIRBSTS, 0x05);
            return (uint32_t)card.rirb[card.rirb_read];
        }

    dos64k_log("hda: no answer to verb %08X", value);
    return 0xFFFFFFFFu;
}

static uint32_t verb12(uint8_t nid, unsigned verb, uint8_t payload)
{ return command(nid, (uint32_t)verb << 8 | payload); }

static uint32_t parameter(uint8_t nid, uint8_t which) { return verb12(nid, GET_PARAMETER, which); }

/** Sets an amplifier: @p output or input @p index, both sides, to @p gain, unmuted unless @p mute. */
static void set_amp(uint8_t nid, bool output, unsigned index, unsigned gain, bool mute, bool left, bool right)
{
    uint32_t payload = (output ? 0x8000u : 0x4000u) | (left ? 0x2000u : 0) | (right ? 0x1000u : 0) |
                       (index & 0xF) << 8 | (mute ? 0x80u : 0) | (gain & 0x7F);

    command(nid, (uint32_t)SET_AMP << 16 | payload);
}

/// The codec's widgets and the path from a DAC to the pins.

static uint32_t amp_caps(uint8_t nid, bool output)
{
    widget  *w    = &card.widgets[nid];
    uint32_t caps = (w->caps & CAPS_AMP_OVERRIDE) ? parameter(nid, output ? P_AMP_OUT : P_AMP_IN)
                                                  : parameter(card.afg, output ? P_AMP_OUT : P_AMP_IN);

    return caps;
}

/** Unmutes @p nid's output amplifier at 0 dB, its offset. */
static void unmute_output(uint8_t nid)
{
    if(!(card.widgets[nid].caps & CAPS_OUT_AMP)) return;

    set_amp(nid, true, 0, amp_caps(nid, true) & 0x7F, false, true, true);
}

static void read_connections(uint8_t nid)
{
    widget  *w      = &card.widgets[nid];
    uint32_t length = parameter(nid, P_CONN_LENGTH);
    bool     wide   = (length & 0x80) != 0;
    unsigned count  = length & 0x7F;

    w->count = 0;

    for(unsigned i = 0; i < count && w->count < sizeof(w->connections);)
    {
        uint32_t entries = verb12(nid, GET_CONNECTIONS, (uint8_t)i);

        for(unsigned e = 0; e < (wide ? 2u : 4u) && i < count; e++, i++)
        {
            uint32_t entry = wide ? (entries >> (16 * e)) & 0xFFFF : (entries >> (8 * e)) & 0xFF;
            uint32_t node  = entry & (wide ? 0x7FFF : 0x7F);

            // A range: the previous entry up to this one.
            if(entry & (wide ? 0x8000 : 0x80))
                for(uint32_t n = w->count ? w->connections[w->count - 1] + 1u : node; n <= node && w->count < 16; n++)
                    w->connections[w->count++] = (uint8_t)n;
            else if(node < NODES)
                w->connections[w->count++] = (uint8_t)node;
        }
    }
}

/** Finds a way from @p nid back to a DAC, @p depth deep at most, into @p path: its length, 0 when there is none. */
static unsigned find_dac(uint8_t nid, uint8_t *path, unsigned depth, uint8_t want)
{
    widget *w = &card.widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == WIDGET_OUTPUT) return want && nid != want ? 0 : 1;

    if(w->type != WIDGET_PIN && w->type != WIDGET_MIXER && w->type != WIDGET_SELECTOR) return 0;

    for(unsigned i = 0; i < w->count; i++)
    {
        unsigned n = find_dac(w->connections[i], path + 1, depth - 1, want);

        if(n) return n + 1;
    }

    return 0;
}

/** Sets the path @p path of @p length nodes, pin first, DAC last, up: selections, amplifiers and power. */
static void set_path(const uint8_t *path, unsigned length)
{
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t nid = path[i];
        widget *w   = &card.widgets[nid];

        if(w->caps & CAPS_POWER) verb12(nid, SET_POWER, 0);

        unmute_output(nid);

        if(i + 1 < length)
        {
            unsigned index = 0;

            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            // A mixer sums its inputs: the one taken is unmuted; a selector or a pin picks it.
            if(w->type == WIDGET_MIXER && (w->caps & CAPS_IN_AMP))
                set_amp(nid, false, index, amp_caps(nid, false) & 0x7F, false, true, true);
            else if(w->count > 1)
                verb12(nid, SET_CONNECTION, (uint8_t)index);
        }
    }

    // The pin plays, into headphones too when it can drive them, with its external amplifier on.
    uint32_t pin_caps = parameter(path[0], P_PIN_CAPS);

    verb12(path[0], SET_PIN_CONTROL, (uint8_t)(0x40 | (pin_caps & PIN_CAPS_HP ? 0x80 : 0)));

    if(pin_caps & PIN_CAPS_EAPD) verb12(path[0], SET_EAPD, 0x02);
}

/** Finds a way from ADC @p nid to an input pin of default device @p device, @p depth deep at most: its length. */
static unsigned find_pin(uint8_t nid, uint8_t *path, unsigned depth, unsigned device)
{
    widget *w = &card.widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == WIDGET_PIN)
    {
        uint32_t config = verb12(nid, GET_PIN_CONFIG, 0);

        return (parameter(nid, P_PIN_CAPS) & PIN_CAPS_INPUT) && (config >> 30) != 1 && ((config >> 20) & 0xF) == device;
    }

    if(w->type != WIDGET_INPUT && w->type != WIDGET_MIXER && w->type != WIDGET_SELECTOR) return 0;

    for(unsigned i = 0; i < w->count; i++)
    {
        unsigned n = find_pin(w->connections[i], path + 1, depth - 1, device);

        if(n) return n + 1;
    }

    return 0;
}

/**
 * Finds the input: an ADC with a way back to a microphone, else to a line input, as the default configuration names
 * them. Each widget on the way selects the next, its amplifiers unmuted, and the pin takes input.
 */
static void find_input(unsigned first, unsigned count)
{
    static const unsigned devices[2] = {0xA, 0x8}, controls[2] = {DOS64_AUDIO_VOLUME_MIC, DOS64_AUDIO_VOLUME_LINE};
    uint8_t               path[PATH_MAX_LEN];
    unsigned              length = 0;

    for(unsigned i = 0; i < 2 && !card.adc; i++)
        for(unsigned n = first; n < first + count && n < NODES && !card.adc; n++)
            if(card.widgets[n].type == WIDGET_INPUT && (length = find_pin((uint8_t)n, path, PATH_MAX_LEN, devices[i])))
            {
                card.adc           = (uint8_t)n;
                card.input_pin     = path[length - 1];
                card.input_control = controls[i];
            }

    if(!card.adc) return;

    // ADC first, pin last: each takes the next.
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t  nid   = path[i];
        widget  *w     = &card.widgets[nid];
        unsigned index = 0;

        if(w->caps & CAPS_POWER) verb12(nid, SET_POWER, 0);

        if(i + 1 < length)
        {
            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            if(w->type != WIDGET_MIXER && w->count > 1) verb12(nid, SET_CONNECTION, (uint8_t)index);
        }

        if(w->caps & CAPS_IN_AMP) set_amp(nid, false, index, amp_caps(nid, false) & 0x7F, false, true, true);

        unmute_output(nid);
    }

    verb12(card.input_pin, SET_PIN_CONTROL, 0x20);
}

/** Reads the codec's audio function group: false when it has none, or no way to play. */
static bool probe_codec(unsigned codec)
{
    card.codec = codec;

    uint32_t root = parameter(0, P_SUBORDINATES);

    if(root == 0xFFFFFFFFu) return false;

    for(unsigned g = (root >> 16) & 0xFF, end = g + (root & 0xFF); g < end; g++)
        if((parameter((uint8_t)g, P_GROUP_TYPE) & 0xFF) == AFG)
        {
            card.afg = (uint8_t)g;
            break;
        }

    if(!card.afg) return false;

    verb12(card.afg, SET_POWER, 0);

    uint32_t nodes = parameter(card.afg, P_SUBORDINATES);
    unsigned first = (nodes >> 16) & 0xFF, count = nodes & 0xFF;

    for(unsigned n = first; n < first + count && n < NODES; n++)
    {
        widget *w = &card.widgets[n];

        w->caps = parameter((uint8_t)n, P_WIDGET_CAPS);
        w->type = (uint8_t)((w->caps >> 20) & 0xF);

        if(w->caps & CAPS_CONN_LIST) read_connections((uint8_t)n);
    }

    // The pins that play, as the default configuration describes them: line out, speaker, headphones, in that order.
    static const unsigned devices[] = {0, 1, 2};

    for(unsigned d = 0; d < 3; d++)
        for(unsigned n = first; n < first + count && n < NODES; n++)
        {
            uint32_t config = verb12((uint8_t)n, GET_PIN_CONFIG, 0);

            if(card.widgets[n].type != WIDGET_PIN || !(parameter((uint8_t)n, P_PIN_CAPS) & PIN_CAPS_OUTPUT) ||
               (config >> 30) == 1 || ((config >> 20) & 0xF) != devices[d] || card.pin_count == 8)
                continue;

            card.pins[card.pin_count++] = (uint8_t)n;
        }

    // The first pin with a way to a DAC chooses it; the others take that DAC when they can reach it.
    uint8_t  path[PATH_MAX_LEN];
    unsigned length;

    for(unsigned p = 0; p < card.pin_count && !card.dac; p++)
        if((length = find_dac(card.pins[p], path, PATH_MAX_LEN, 0)))
        {
            card.dac = path[length - 1];
            set_path(path, length);
        }

    if(!card.dac) return false;

    for(unsigned p = 0; p < card.pin_count; p++)
        if((length = find_dac(card.pins[p], path, PATH_MAX_LEN, card.dac))) set_path(path, length);

    find_input(first, count);
    return true;
}

/// The streams.

/** Fills period @p period to play, or hands over the one recorded. */
static void period_done(stream *st, unsigned period)
{
    int16_t *samples = (int16_t *)(st->buffer + period * PERIOD_BYTES);

    if(st == &card.out)
        dos64k_audio_fill(&card.device, samples, PERIOD_FRAMES);
    else
        dos64k_audio_captured(&card.device, samples, PERIOD_FRAMES);
}

/** A stream's interrupt: every period the engine has left since the last, filled or handed over. */
static void serve(stream *st, uint32_t status)
{
    if(!(status & (1u << st->index))) return;

    w8(sd(st, SD_STS), r8(sd(st, SD_STS)));

    if(!st->running) return;

    uint32_t current = r32(sd(st, SD_LPIB)) / PERIOD_BYTES;

    while(st->next != current)
    {
        period_done(st, st->next);
        st->next = (st->next + 1) % PERIODS;
    }
}

static void interrupt(void *context)
{
    (void)context;

    uint32_t status = r32(INTSTS);

    serve(&card.out, status);

    if(card.adc) serve(&card.in, status);
}

static void run(stream *st)
{
    st->next    = 0;
    st->running = true;
    w32(INTCTL, r32(INTCTL) | INTCTL_GIE | 1u << st->index);
    w32(sd(st, SD_CTL), r32(sd(st, SD_CTL)) | SD_CTL_RUN | SD_CTL_IOCE);
}

static void halt(stream *st)
{
    st->running = false;
    w32(sd(st, SD_CTL), r32(sd(st, SD_CTL)) & ~(uint32_t)(SD_CTL_RUN | SD_CTL_IOCE));
    wait_for(sd(st, SD_CTL), 4, SD_CTL_RUN, 0, 10);
    w32(INTCTL, r32(INTCTL) & ~(1u << st->index));
}

static bool start(dos64_audio_device *device)
{
    (void)device;

    // The whole buffer is filled first: the engine starts on period 0.
    for(unsigned p = 0; p < PERIODS; p++) period_done(&card.out, p);

    run(&card.out);
    return true;
}

static void stop(dos64_audio_device *device)
{
    (void)device;
    halt(&card.out);
}

static bool start_input(dos64_audio_device *device)
{
    (void)device;
    run(&card.in);
    return true;
}

static void stop_input(dos64_audio_device *device)
{
    (void)device;
    halt(&card.in);
}

/** Sets the gain of @p nid's output, or input @p index, amplifier, both sides from 0 to 100. */
static void set_gain(uint8_t nid, bool output, unsigned index, unsigned left, unsigned right)
{
    unsigned steps = (amp_caps(nid, output) >> 8) & 0x7F;

    set_amp(nid, output, index, left * steps / 100, left == 0, true, false);
    set_amp(nid, output, index, right * steps / 100, right == 0, false, true);
}

/**
 * The master volume is the DAC's output amplifier, else the pins'; the input's, MIC or LINE by its pin, is the ADC's
 * input amplifier on the connection it records from, else the pin's. Left and right from 0 to 100.
 */
static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    (void)device;

    if(control == DOS64_AUDIO_VOLUME_MASTER)
    {
        uint8_t  nodes[9] = {card.dac};
        unsigned count    = 1;

        if(!(card.widgets[card.dac].caps & CAPS_OUT_AMP))
            for(unsigned p = 0; p < card.pin_count; p++) nodes[count++] = card.pins[p];

        for(unsigned i = 0; i < count; i++)
            if(card.widgets[nodes[i]].caps & CAPS_OUT_AMP) set_gain(nodes[i], true, 0, left, right);
    }
    else if(card.adc && control == card.input_control)
    {
        widget *adc = &card.widgets[card.adc];

        if(adc->caps & CAPS_IN_AMP)
            set_gain(card.adc, false, adc->count > 1 ? verb12(card.adc, GET_CONNECTION_SELECT, 0) & 0xFF : 0, left,
                     right);
        else if(card.widgets[card.input_pin].caps & CAPS_IN_AMP)
            set_gain(card.input_pin, false, 0, left, right);
    }
}

/** Resets the controller and its CORB and RIRB: false when it does not come out of reset. */
static bool reset_controller(void)
{
    w32(GCTL, r32(GCTL) & ~(uint32_t)GCTL_CRST);

    if(!wait_for(GCTL, 4, GCTL_CRST, 0, 100)) return false;

    w32(GCTL, r32(GCTL) | GCTL_CRST);

    if(!wait_for(GCTL, 4, GCTL_CRST, GCTL_CRST, 100)) return false;

    // The codecs ask for their addresses within 521 microseconds of the reset's end.
    dos64k_sleep(2);

    uint64_t corb_physical, rirb_physical;

    card.corb = dos64k_dma_alloc(1024, &corb_physical);
    card.rirb = dos64k_dma_alloc(2048, &rirb_physical);

    if(!card.corb || !card.rirb) return false;

    memset(card.corb, 0, 1024);
    memset(card.rirb, 0, 2048);

    w8(CORBCTL, 0);
    w8(RIRBCTL, 0);
    wait_for(CORBCTL, 1, 0x02, 0, 10);
    wait_for(RIRBCTL, 1, 0x02, 0, 10);
    w8(CORBSIZE, 0x02);
    w8(RIRBSIZE, 0x02);
    w32(CORBLBASE, (uint32_t)corb_physical);
    w32(CORBUBASE, (uint32_t)(corb_physical >> 32));
    w32(RIRBLBASE, (uint32_t)rirb_physical);
    w32(RIRBUBASE, (uint32_t)(rirb_physical >> 32));

    // The read pointer's reset: set, seen set, cleared, seen clear.
    w16(CORBRP, 0x8000);
    wait_for(CORBRP, 2, 0x8000, 0x8000, 10);
    w16(CORBRP, 0);
    wait_for(CORBRP, 2, 0x8000, 0, 10);
    w16(CORBWP, 0);
    w16(RIRBWP, 0x8000);
    card.rirb_read = 0;
    w16(RINTCNT, 1);
    w8(CORBCTL, 0x02);

    // The RIRB's interrupt is on, though the controller's (INTCTL's CIE) is not: a controller that counts responses
    // up to RINTCNT, as QEMU's does, then waits for its status to be cleared, which the driver does after each.
    w8(RIRBCTL, 0x03);
    return true;
}

/** Sets descriptor @p index up as @p st, with stream tag @p tag: false when memory is short. */
static bool setup_stream(stream *st, unsigned index, uint8_t tag)
{
    uint64_t buffer_physical, bdl_physical;

    st->index  = index;
    st->tag    = tag;
    st->buffer = dos64k_dma_alloc(PERIODS * PERIOD_BYTES, &buffer_physical);
    st->bdl    = dos64k_dma_alloc(PERIODS * 16, &bdl_physical);

    if(!st->buffer || !st->bdl) return false;

    memset(st->buffer, 0, PERIODS * PERIOD_BYTES);

    for(unsigned p = 0; p < PERIODS; p++)
    {
        st->bdl[2 * p]     = buffer_physical + p * PERIOD_BYTES;
        st->bdl[2 * p + 1] = PERIOD_BYTES | 1ull << 32;  // Its length, then IOC: an interrupt at its end.
    }

    w32(sd(st, SD_CTL), SD_CTL_SRST);
    wait_for(sd(st, SD_CTL), 4, SD_CTL_SRST, SD_CTL_SRST, 10);
    w32(sd(st, SD_CTL), 0);
    wait_for(sd(st, SD_CTL), 4, SD_CTL_SRST, 0, 10);
    w32(sd(st, SD_CTL), (uint32_t)tag << 20);
    w32(sd(st, SD_CBL), PERIODS * PERIOD_BYTES);
    w16(sd(st, SD_LVI), PERIODS - 1);
    w16(sd(st, SD_FMT), FORMAT_48K_16);
    w32(sd(st, SD_BDPL), (uint32_t)bdl_physical);
    w32(sd(st, SD_BDPU), (uint32_t)(bdl_physical >> 32));
    return true;
}

/** The output stream from the DAC, and the input stream to the ADC when there is one: false without an output. */
static bool setup_streams(void)
{
    uint16_t gcap   = r16(GCAP);
    unsigned inputs = (gcap >> 8) & 0xF, outputs = (gcap >> 12) & 0xF;

    if(!outputs || !setup_stream(&card.out, inputs, OUT_TAG)) return false;

    // The converters take the streams' samples, in the same format.
    command(card.dac, (uint32_t)SET_FORMAT << 16 | FORMAT_48K_16);
    verb12(card.dac, SET_STREAM_CHANNEL, OUT_TAG << 4);

    if(card.adc && (!inputs || !setup_stream(&card.in, 0, IN_TAG))) card.adc = 0;

    if(card.adc)
    {
        command(card.adc, (uint32_t)SET_FORMAT << 16 | FORMAT_48K_16);
        verb12(card.adc, SET_STREAM_CHANNEL, IN_TAG << 4);
    }

    return true;
}

static bool quiet(const char *arguments)
{
    for(const char *a = arguments; *a; a++)
        if(a[0] == '/' && (a[1] == 'Q' || a[1] == 'q')) return true;

    return false;
}

int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi < DOS64_DRIVER_ABI) return -DOS64_E_BAD_FORMAT;

    dos64_pci_info pci;
    bool           found = false;

    for(uint32_t i = 0; !found && dos64k_pci_get(i, &pci) == 0; i++)
        if(pci.class_code == 0x04 && pci.subclass == 0x03 && !pci.claimed && dos64k_pci_claim(i))
        {
            card.pci = i;
            found    = true;
        }

    if(!found)
    {
        dos64k_print("HDA.SYS: no High Definition Audio controller was found");
        return -DOS64_E_FILE_NOT_FOUND;
    }

    uint64_t address, size;
    bool     io;

    if(!dos64k_pci_bar(card.pci, 0, &address, &size, &io) || io ||
       !(card.mmio = dos64k_map_device(address, size < 0x4000 ? 0x4000 : size)))
    {
        dos64k_print("HDA.SYS: the controller's registers cannot be mapped");
        return -DOS64_E_GENERAL_FAILURE;
    }

    dos64k_pci_enable(card.pci);

    if(!reset_controller())
    {
        dos64k_print("HDA.SYS: the controller does not come out of reset");
        return -DOS64_E_GENERAL_FAILURE;
    }

    uint16_t codecs = r16(STATESTS);
    bool     usable = false;

    for(unsigned c = 0; c < 15 && !usable; c++)
        if(codecs & (1u << c))
        {
            memset(card.widgets, 0, sizeof(card.widgets));
            card.afg = card.dac = card.adc = 0;
            card.pin_count                 = 0;
            usable                         = probe_codec(c);
        }

    if(!usable || !setup_streams())
    {
        dos64k_print("HDA.SYS: no codec of the controller has a way to play");
        return -DOS64_E_GENERAL_FAILURE;
    }

    int mode = dos64k_pci_interrupt(card.pci, interrupt, NULL);

    if(mode < 0)
    {
        dos64k_print("HDA.SYS: the controller's interrupt cannot be had");
        return mode;
    }

    uint32_t vendor = parameter(0, P_VENDOR);

    dos64k_format(card.name, sizeof(card.name), "Intel HD Audio, codec %04X:%04X", vendor >> 16, vendor & 0xFFFF);
    card.device.name        = card.name;
    card.device.rate        = RATE;
    card.device.volumes     = 1u << DOS64_AUDIO_VOLUME_MASTER | (card.adc ? 1u << card.input_control : 0);
    card.device.input       = card.adc != 0;
    card.device.start_input = card.adc ? start_input : NULL;
    card.device.stop_input  = card.adc ? stop_input : NULL;
    card.device.start       = start;
    card.device.stop        = stop;
    card.device.set_volume  = set_volume;

    int index = dos64k_audio_register(&card.device);

    if(index < 0)
    {
        dos64k_pci_interrupt_free(card.pci);
        return index;
    }

    static const char *const modes[] = {"polled", "MSI", "MSI-X", "INTx"};

    // Each line of the announcement is a call of its own.
    if(!quiet(info->arguments))
    {
        dos64k_print("HDA.SYS: audio device %d, %s, DAC %u, %u pin%s%s", index, card.name, card.dac, card.pin_count,
                     card.pin_count == 1 ? "" : "s",
                     !card.adc                                      ? ""
                     : card.input_control == DOS64_AUDIO_VOLUME_MIC ? ", microphone"
                                                                    : ", line in");
        dos64k_print("    PCI %02X:%02X.%u, memory %llXh-%llXh, %s", pci.bus, pci.device, pci.function,
                     (unsigned long long)address, (unsigned long long)(address + size - 1), modes[mode]);
    }

    dos64k_log("hda: codec %u, AFG %u, DAC %u, %u output pins, ADC %u from pin %u", card.codec, card.afg, card.dac,
               card.pin_count, card.adc, card.input_pin);
    return 0;
}