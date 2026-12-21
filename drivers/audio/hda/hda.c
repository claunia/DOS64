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
 * @brief HDA.SYS: Intel High Definition Audio controllers and their codecs, as DOS64 audio devices (D164).
 *
 *     DEVICE=C:\DOS64\HDA.SYS [/Q]
 *
 * Written from Intel's High Definition Audio Specification 1.0a. Every controller, up to four, is a device of its own
 * (D166). Each controller is reset and its codecs found; verbs go through the CORB and their answers come back in the
 * RIRB, which the driver polls. The first codec with an audio function group and a way from a DAC to an output pin is
 * used: the pins that play (line out, speaker, headphones), connected as the BIOS's default configuration says, are
 * searched back through mixers and selectors to a DAC, each widget on the way selecting the next and its amplifiers
 * unmuted; the other output pins are sent the same DAC's sound where they can reach it. The device plays 16-bit stereo
 * at 48 kHz from four periods of 1024 frames in a cyclic buffer; each period's interrupt has the kernel fill the period
 * that just played (D163). The master volume is the DAC's output amplifier, else the pins'. /Q leaves out the
 * announcement.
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
#define CARDS         4  ///< As many as the kernel has audio devices.

/**
 * The reads of a register a wait inside start and stop makes at most, which the kernel calls with interrupts off, so
 * that the ticks stand still there. A read of the controller's memory takes about a microsecond: some 10 ms in all.
 */
#define WAIT_READS 10000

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

static hda cards[CARDS];

static uint8_t r8(hda *c, unsigned at) { return c->mmio[at]; }

static uint16_t r16(hda *c, unsigned at) { return *(volatile uint16_t *)(c->mmio + at); }

static uint32_t r32(hda *c, unsigned at) { return *(volatile uint32_t *)(c->mmio + at); }

static void w8(hda *c, unsigned at, uint8_t v) { c->mmio[at] = v; }

static void w16(hda *c, unsigned at, uint16_t v) { *(volatile uint16_t *)(c->mmio + at) = v; }

static void w32(hda *c, unsigned at, uint32_t v) { *(volatile uint32_t *)(c->mmio + at) = v; }

static unsigned sd(const stream *st, unsigned reg) { return SD_BASE + st->index * SD_SIZE + reg; }

/** Waits up to @p ms milliseconds for @p reg & @p mask to read @p value. */
static bool wait_for(hda *c, unsigned reg, unsigned bytes, uint32_t mask, uint32_t value, unsigned ms)
{
    for(uint64_t until = dos64k_ticks() + ms;;)
    {
        uint32_t v = bytes == 1 ? r8(c, reg) : bytes == 2 ? r16(c, reg) : r32(c, reg);

        if((v & mask) == value) return true;

        if(dos64k_ticks() > until) return false;
    }
}

/// Verbs through the CORB, answers through the RIRB.

/** Sends @p verb (already with its payload) to @p nid: its answer, or 0xFFFFFFFF when none came. */
static uint32_t command(hda *c, uint8_t nid, uint32_t verb)
{
    uint16_t wp    = (uint16_t)((r16(c, CORBWP) + 1) & 0xFF);
    uint32_t value = (uint32_t)c->codec << 28 | (uint32_t)nid << 20 | (verb & 0xFFFFF);

    c->corb[wp] = value;
    w16(c, CORBWP, wp);

    for(uint64_t until = dos64k_ticks() + 100; dos64k_ticks() <= until;)
        if((r16(c, RIRBWP) & 0xFF) != c->rirb_read)
        {
            c->rirb_read = (uint16_t)((c->rirb_read + 1) & 0xFF);
            w8(c, RIRBSTS, 0x05);
            return (uint32_t)c->rirb[c->rirb_read];
        }

    dos64k_log("hda: no answer to verb %08X", value);
    return 0xFFFFFFFFu;
}

static uint32_t verb12(hda *c, uint8_t nid, unsigned verb, uint8_t payload)
{ return command(c, nid, (uint32_t)verb << 8 | payload); }

static uint32_t parameter(hda *c, uint8_t nid, uint8_t which) { return verb12(c, nid, GET_PARAMETER, which); }

/** Sets an amplifier: @p output or input @p index, both sides, to @p gain, unmuted unless @p mute. */
static void set_amp(hda *c, uint8_t nid, bool output, unsigned index, unsigned gain, bool mute, bool left, bool right)
{
    uint32_t payload = (output ? 0x8000u : 0x4000u) | (left ? 0x2000u : 0) | (right ? 0x1000u : 0) |
                       (index & 0xF) << 8 | (mute ? 0x80u : 0) | (gain & 0x7F);

    command(c, nid, (uint32_t)SET_AMP << 16 | payload);
}

/// The codec's widgets and the path from a DAC to the pins.

static uint32_t amp_caps(hda *c, uint8_t nid, bool output)
{
    widget  *w    = &c->widgets[nid];
    uint32_t caps = (w->caps & CAPS_AMP_OVERRIDE) ? parameter(c, nid, output ? P_AMP_OUT : P_AMP_IN)
                                                  : parameter(c, c->afg, output ? P_AMP_OUT : P_AMP_IN);

    return caps;
}

/** Unmutes @p nid's output amplifier at 0 dB, its offset. */
static void unmute_output(hda *c, uint8_t nid)
{
    if(!(c->widgets[nid].caps & CAPS_OUT_AMP)) return;

    set_amp(c, nid, true, 0, amp_caps(c, nid, true) & 0x7F, false, true, true);
}

static void read_connections(hda *c, uint8_t nid)
{
    widget  *w      = &c->widgets[nid];
    uint32_t length = parameter(c, nid, P_CONN_LENGTH);
    bool     wide   = (length & 0x80) != 0;
    unsigned count  = length & 0x7F;

    w->count = 0;

    for(unsigned i = 0; i < count && w->count < sizeof(w->connections);)
    {
        uint32_t entries = verb12(c, nid, GET_CONNECTIONS, (uint8_t)i);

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
static unsigned find_dac(hda *c, uint8_t nid, uint8_t *path, unsigned depth, uint8_t want)
{
    widget *w = &c->widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == WIDGET_OUTPUT) return want && nid != want ? 0 : 1;

    if(w->type != WIDGET_PIN && w->type != WIDGET_MIXER && w->type != WIDGET_SELECTOR) return 0;

    for(unsigned i = 0; i < w->count; i++)
    {
        unsigned n = find_dac(c, w->connections[i], path + 1, depth - 1, want);

        if(n) return n + 1;
    }

    return 0;
}

/** Sets the path @p path of @p length nodes, pin first, DAC last, up: selections, amplifiers and power. */
static void set_path(hda *c, const uint8_t *path, unsigned length)
{
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t nid = path[i];
        widget *w   = &c->widgets[nid];

        if(w->caps & CAPS_POWER) verb12(c, nid, SET_POWER, 0);

        unmute_output(c, nid);

        if(i + 1 < length)
        {
            unsigned index = 0;

            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            // A mixer sums its inputs: the one taken is unmuted; a selector or a pin picks it.
            if(w->type == WIDGET_MIXER && (w->caps & CAPS_IN_AMP))
                set_amp(c, nid, false, index, amp_caps(c, nid, false) & 0x7F, false, true, true);
            else if(w->count > 1)
                verb12(c, nid, SET_CONNECTION, (uint8_t)index);
        }
    }

    // The pin plays, into headphones too when it can drive them, with its external amplifier on.
    uint32_t pin_caps = parameter(c, path[0], P_PIN_CAPS);

    verb12(c, path[0], SET_PIN_CONTROL, (uint8_t)(0x40 | (pin_caps & PIN_CAPS_HP ? 0x80 : 0)));

    if(pin_caps & PIN_CAPS_EAPD) verb12(c, path[0], SET_EAPD, 0x02);
}

/** Finds a way from ADC @p nid to an input pin of default device @p device, @p depth deep at most: its length. */
static unsigned find_pin(hda *c, uint8_t nid, uint8_t *path, unsigned depth, unsigned device)
{
    widget *w = &c->widgets[nid];

    if(!depth) return 0;

    path[0] = nid;

    if(w->type == WIDGET_PIN)
    {
        uint32_t config = verb12(c, nid, GET_PIN_CONFIG, 0);

        return (parameter(c, nid, P_PIN_CAPS) & PIN_CAPS_INPUT) && (config >> 30) != 1 &&
               ((config >> 20) & 0xF) == device;
    }

    if(w->type != WIDGET_INPUT && w->type != WIDGET_MIXER && w->type != WIDGET_SELECTOR) return 0;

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
static void find_input(hda *c, unsigned first, unsigned count)
{
    static const unsigned devices[2] = {0xA, 0x8}, controls[2] = {DOS64_AUDIO_VOLUME_MIC, DOS64_AUDIO_VOLUME_LINE};
    uint8_t               path[PATH_MAX_LEN];
    unsigned              length = 0;

    for(unsigned i = 0; i < 2 && !c->adc; i++)
        for(unsigned n = first; n < first + count && n < NODES && !c->adc; n++)
            if(c->widgets[n].type == WIDGET_INPUT && (length = find_pin(c, (uint8_t)n, path, PATH_MAX_LEN, devices[i])))
            {
                c->adc           = (uint8_t)n;
                c->input_pin     = path[length - 1];
                c->input_control = controls[i];
            }

    if(!c->adc) return;

    // ADC first, pin last: each takes the next.
    for(unsigned i = 0; i < length; i++)
    {
        uint8_t  nid   = path[i];
        widget  *w     = &c->widgets[nid];
        unsigned index = 0;

        if(w->caps & CAPS_POWER) verb12(c, nid, SET_POWER, 0);

        if(i + 1 < length)
        {
            while(index < w->count && w->connections[index] != path[i + 1]) index++;

            if(w->type != WIDGET_MIXER && w->count > 1) verb12(c, nid, SET_CONNECTION, (uint8_t)index);
        }

        if(w->caps & CAPS_IN_AMP) set_amp(c, nid, false, index, amp_caps(c, nid, false) & 0x7F, false, true, true);

        unmute_output(c, nid);
    }

    verb12(c, c->input_pin, SET_PIN_CONTROL, 0x20);
}

/** Reads the codec's audio function group: false when it has none, or no way to play. */
static bool probe_codec(hda *c, unsigned codec)
{
    c->codec = codec;

    uint32_t root = parameter(c, 0, P_SUBORDINATES);

    if(root == 0xFFFFFFFFu) return false;

    for(unsigned g = (root >> 16) & 0xFF, end = g + (root & 0xFF); g < end; g++)
        if((parameter(c, (uint8_t)g, P_GROUP_TYPE) & 0xFF) == AFG)
        {
            c->afg = (uint8_t)g;
            break;
        }

    if(!c->afg) return false;

    verb12(c, c->afg, SET_POWER, 0);

    uint32_t nodes = parameter(c, c->afg, P_SUBORDINATES);
    unsigned first = (nodes >> 16) & 0xFF, count = nodes & 0xFF;

    for(unsigned n = first; n < first + count && n < NODES; n++)
    {
        widget *w = &c->widgets[n];

        w->caps = parameter(c, (uint8_t)n, P_WIDGET_CAPS);
        w->type = (uint8_t)((w->caps >> 20) & 0xF);

        if(w->caps & CAPS_CONN_LIST) read_connections(c, (uint8_t)n);
    }

    // The pins that play, as the default configuration describes them: line out, speaker, headphones, in that order.
    static const unsigned devices[] = {0, 1, 2};

    for(unsigned d = 0; d < 3; d++)
        for(unsigned n = first; n < first + count && n < NODES; n++)
        {
            uint32_t config = verb12(c, (uint8_t)n, GET_PIN_CONFIG, 0);

            if(c->widgets[n].type != WIDGET_PIN || !(parameter(c, (uint8_t)n, P_PIN_CAPS) & PIN_CAPS_OUTPUT) ||
               (config >> 30) == 1 || ((config >> 20) & 0xF) != devices[d] || c->pin_count == 8)
                continue;

            c->pins[c->pin_count++] = (uint8_t)n;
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

    if(!c->dac) return false;

    for(unsigned p = 0; p < c->pin_count; p++)
        if((length = find_dac(c, c->pins[p], path, PATH_MAX_LEN, c->dac))) set_path(c, path, length);

    find_input(c, first, count);
    return true;
}

/// The streams.

/** Fills period @p period to play, or hands over the one recorded. */
static void period_done(hda *c, stream *st, unsigned period)
{
    int16_t *samples = (int16_t *)(st->buffer + period * PERIOD_BYTES);

    if(st == &c->out)
        dos64k_audio_fill(&c->device, samples, PERIOD_FRAMES);
    else
        dos64k_audio_captured(&c->device, samples, PERIOD_FRAMES);
}

/** A stream's interrupt: every period the engine has left since the last, filled or handed over. */
static void serve(hda *c, stream *st, uint32_t status)
{
    if(!(status & (1u << st->index))) return;

    w8(c, sd(st, SD_STS), r8(c, sd(st, SD_STS)));

    if(!st->running) return;

    uint32_t current = r32(c, sd(st, SD_LPIB)) / PERIOD_BYTES;

    while(st->next != current)
    {
        period_done(c, st, st->next);
        st->next = (st->next + 1) % PERIODS;
    }
}

/** A controller's interrupt, which may share its line with another's: its own streams' status says what is its. */
static void interrupt(void *context)
{
    hda *c = context;

    uint32_t status = r32(c, INTSTS);

    serve(c, &c->out, status);

    if(c->adc) serve(c, &c->in, status);
}

static void run(hda *c, stream *st)
{
    st->next    = 0;
    st->running = true;
    w32(c, INTCTL, r32(c, INTCTL) | INTCTL_GIE | 1u << st->index);
    w32(c, sd(st, SD_CTL), r32(c, sd(st, SD_CTL)) | SD_CTL_RUN | SD_CTL_IOCE);
}

static void halt(hda *c, stream *st)
{
    st->running = false;
    w32(c, sd(st, SD_CTL), r32(c, sd(st, SD_CTL)) & ~(uint32_t)(SD_CTL_RUN | SD_CTL_IOCE));

    for(unsigned n = 0; n < WAIT_READS && (r32(c, sd(st, SD_CTL)) & SD_CTL_RUN); n++) {}
    w32(c, INTCTL, r32(c, INTCTL) & ~(1u << st->index));
}

static bool start(dos64_audio_device *device)
{
    hda *c = device->context;

    // The whole buffer is filled first: the engine starts on period 0.
    for(unsigned p = 0; p < PERIODS; p++) period_done(c, &c->out, p);

    run(c, &c->out);
    return true;
}

static void stop(dos64_audio_device *device)
{
    hda *c = device->context;
    halt(c, &c->out);
}

static bool start_input(dos64_audio_device *device)
{
    hda *c = device->context;
    run(c, &c->in);
    return true;
}

static void stop_input(dos64_audio_device *device)
{
    hda *c = device->context;
    halt(c, &c->in);
}

/** Sets the gain of @p nid's output, or input @p index, amplifier, both sides from 0 to 100. */
static void set_gain(hda *c, uint8_t nid, bool output, unsigned index, unsigned left, unsigned right)
{
    unsigned steps = (amp_caps(c, nid, output) >> 8) & 0x7F;

    set_amp(c, nid, output, index, left * steps / 100, left == 0, true, false);
    set_amp(c, nid, output, index, right * steps / 100, right == 0, false, true);
}

/**
 * The master volume is the DAC's output amplifier, else the pins'; the input's, MIC or LINE by its pin, is the ADC's
 * input amplifier on the connection it records from, else the pin's. Left and right from 0 to 100.
 */
static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    hda *c = device->context;

    if(control == DOS64_AUDIO_VOLUME_MASTER)
    {
        uint8_t  nodes[9] = {c->dac};
        unsigned count    = 1;

        if(!(c->widgets[c->dac].caps & CAPS_OUT_AMP))
            for(unsigned p = 0; p < c->pin_count; p++) nodes[count++] = c->pins[p];

        for(unsigned i = 0; i < count; i++)
            if(c->widgets[nodes[i]].caps & CAPS_OUT_AMP) set_gain(c, nodes[i], true, 0, left, right);
    }
    else if(c->adc && control == c->input_control)
    {
        widget *adc = &c->widgets[c->adc];

        if(adc->caps & CAPS_IN_AMP)
            set_gain(c, c->adc, false, adc->count > 1 ? verb12(c, c->adc, GET_CONNECTION_SELECT, 0) & 0xFF : 0, left,
                     right);
        else if(c->widgets[c->input_pin].caps & CAPS_IN_AMP)
            set_gain(c, c->input_pin, false, 0, left, right);
    }
}

/** Resets the controller and its CORB and RIRB: false when it does not come out of reset. */
static bool reset_controller(hda *c)
{
    w32(c, GCTL, r32(c, GCTL) & ~(uint32_t)GCTL_CRST);

    if(!wait_for(c, GCTL, 4, GCTL_CRST, 0, 100)) return false;

    w32(c, GCTL, r32(c, GCTL) | GCTL_CRST);

    if(!wait_for(c, GCTL, 4, GCTL_CRST, GCTL_CRST, 100)) return false;

    // The codecs ask for their addresses within 521 microseconds of the reset's end.
    dos64k_sleep(2);

    uint64_t corb_physical, rirb_physical;

    c->corb = dos64k_dma_alloc(1024, &corb_physical);
    c->rirb = dos64k_dma_alloc(2048, &rirb_physical);

    if(!c->corb || !c->rirb) return false;

    memset(c->corb, 0, 1024);
    memset(c->rirb, 0, 2048);

    w8(c, CORBCTL, 0);
    w8(c, RIRBCTL, 0);
    wait_for(c, CORBCTL, 1, 0x02, 0, 10);
    wait_for(c, RIRBCTL, 1, 0x02, 0, 10);
    w8(c, CORBSIZE, 0x02);
    w8(c, RIRBSIZE, 0x02);
    w32(c, CORBLBASE, (uint32_t)corb_physical);
    w32(c, CORBUBASE, (uint32_t)(corb_physical >> 32));
    w32(c, RIRBLBASE, (uint32_t)rirb_physical);
    w32(c, RIRBUBASE, (uint32_t)(rirb_physical >> 32));

    // The read pointer's reset: set, seen set, cleared, seen clear.
    w16(c, CORBRP, 0x8000);
    wait_for(c, CORBRP, 2, 0x8000, 0x8000, 10);
    w16(c, CORBRP, 0);
    wait_for(c, CORBRP, 2, 0x8000, 0, 10);
    w16(c, CORBWP, 0);
    w16(c, RIRBWP, 0x8000);
    c->rirb_read = 0;
    w16(c, RINTCNT, 1);
    w8(c, CORBCTL, 0x02);

    // The RIRB's interrupt is on, though the controller's (INTCTL's CIE) is not: a controller that counts responses
    // up to RINTCNT, as QEMU's does, then waits for its status to be cleared, which the driver does after each.
    w8(c, RIRBCTL, 0x03);
    return true;
}

/** Sets descriptor @p index up as @p st, with stream tag @p tag: false when memory is short. */
static bool setup_stream(hda *c, stream *st, unsigned index, uint8_t tag)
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

    w32(c, sd(st, SD_CTL), SD_CTL_SRST);
    wait_for(c, sd(st, SD_CTL), 4, SD_CTL_SRST, SD_CTL_SRST, 10);
    w32(c, sd(st, SD_CTL), 0);
    wait_for(c, sd(st, SD_CTL), 4, SD_CTL_SRST, 0, 10);
    w32(c, sd(st, SD_CTL), (uint32_t)tag << 20);
    w32(c, sd(st, SD_CBL), PERIODS * PERIOD_BYTES);
    w16(c, sd(st, SD_LVI), PERIODS - 1);
    w16(c, sd(st, SD_FMT), FORMAT_48K_16);
    w32(c, sd(st, SD_BDPL), (uint32_t)bdl_physical);
    w32(c, sd(st, SD_BDPU), (uint32_t)(bdl_physical >> 32));
    return true;
}

/** The output stream from the DAC, and the input stream to the ADC when there is one: false without an output. */
static bool setup_streams(hda *c)
{
    uint16_t gcap   = r16(c, GCAP);
    unsigned inputs = (gcap >> 8) & 0xF, outputs = (gcap >> 12) & 0xF;

    if(!outputs || !setup_stream(c, &c->out, inputs, OUT_TAG)) return false;

    // The converters take the streams' samples, in the same format.
    command(c, c->dac, (uint32_t)SET_FORMAT << 16 | FORMAT_48K_16);
    verb12(c, c->dac, SET_STREAM_CHANNEL, OUT_TAG << 4);

    if(c->adc && (!inputs || !setup_stream(c, &c->in, 0, IN_TAG))) c->adc = 0;

    if(c->adc)
    {
        command(c, c->adc, (uint32_t)SET_FORMAT << 16 | FORMAT_48K_16);
        verb12(c, c->adc, SET_STREAM_CHANNEL, IN_TAG << 4);
    }

    return true;
}

static bool quiet(const char *arguments)
{
    for(const char *a = arguments; *a; a++)
        if(a[0] == '/' && (a[1] == 'Q' || a[1] == 'q')) return true;

    return false;
}

/**
 * Starts the controller PCI function @p index describes as @p c and registers its device: 0, or a negated DOS64_E_*
 * code, said on the screen unless @p silent.
 */
static int add_card(hda *c, uint32_t index, const dos64_pci_info *pci, bool silent)
{
    uint64_t    address, size;
    bool        io;
    const char *problem = NULL;
    int         mode    = 0;

    c->pci = index;

    if(!dos64k_pci_bar(index, 0, &address, &size, &io) || io ||
       !(c->mmio = dos64k_map_device(address, size < 0x4000 ? 0x4000 : size)))
        problem = "has registers that cannot be mapped";
    else
    {
        dos64k_pci_enable(index);

        if(!reset_controller(c))
            problem = "does not come out of reset";
        else
        {
            uint16_t codecs = r16(c, STATESTS);
            bool     usable = false;

            for(unsigned codec = 0; codec < 15 && !usable; codec++)
                if(codecs & (1u << codec))
                {
                    memset(c->widgets, 0, sizeof(c->widgets));
                    c->afg = c->dac = c->adc = 0;
                    c->pin_count             = 0;
                    usable                   = probe_codec(c, codec);
                }

            if(!usable || !setup_streams(c))
                problem = "has no codec with a way to play";
            else if((mode = dos64k_pci_interrupt(index, interrupt, c)) < 0)
                problem = "cannot have its interrupt";
        }
    }

    if(problem)
    {
        if(!silent)
            dos64k_print("HDA.SYS: the controller at PCI %02X:%02X.%u %s", pci->bus, pci->device, pci->function,
                         problem);

        return mode < 0 ? mode : -DOS64_E_GENERAL_FAILURE;
    }

    uint32_t vendor = parameter(c, 0, P_VENDOR);

    dos64k_format(c->name, sizeof(c->name), "Intel HD Audio, codec %04X:%04X", vendor >> 16, vendor & 0xFFFF);
    c->device.name        = c->name;
    c->device.rate        = RATE;
    c->device.volumes     = 1u << DOS64_AUDIO_VOLUME_MASTER | (c->adc ? 1u << c->input_control : 0);
    c->device.input       = c->adc != 0;
    c->device.context     = c;
    c->device.start_input = c->adc ? start_input : NULL;
    c->device.stop_input  = c->adc ? stop_input : NULL;
    c->device.start       = start;
    c->device.stop        = stop;
    c->device.set_volume  = set_volume;

    int device = dos64k_audio_register(&c->device);

    if(device < 0)
    {
        dos64k_pci_interrupt_free(index);

        if(!silent)
            dos64k_print("HDA.SYS: no more audio devices for the controller at PCI %02X:%02X.%u", pci->bus, pci->device,
                         pci->function);

        return device;
    }

    static const char *const modes[] = {"polled", "MSI", "MSI-X", "INTx"};

    // Each line of the announcement is a call of its own.
    if(!silent)
    {
        dos64k_print("HDA.SYS: audio device %d, %s, DAC %u, %u pin%s", device, c->name, c->dac, c->pin_count,
                     c->pin_count == 1 ? "" : "s");
        dos64k_print("    PCI %02X:%02X.%u, memory %llXh-%llXh, %s", pci->bus, pci->device, pci->function,
                     (unsigned long long)address, (unsigned long long)(address + size - 1), modes[mode]);

        // The input on a line of its own: the first line is nearly 80 columns already.
        if(c->adc)
            dos64k_print("    Records from %s",
                         c->input_control == DOS64_AUDIO_VOLUME_MIC ? "the microphone" : "the line in");
    }

    dos64k_log("hda: codec %u, AFG %u, DAC %u, %u output pins, ADC %u from pin %u", c->codec, c->afg, c->dac,
               c->pin_count, c->adc, c->input_pin);
    return 0;
}

/** Every High Definition Audio controller, up to CARDS: loaded when one at least plays. */
/** Every High Definition Audio controller, class 04h, subclass 03h. */
static const dos64_pci_match hda_ids[] = {
    {DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0x040300, 0xFFFF00}
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_PCI, hda_ids);

int DriverEntry(const dos64_driver_info *info)
{
    // ABI 10 brought audio devices.
    if(info->abi < 10)
    {
        dos64k_print("HDA.SYS: needs a DOS64 kernel of driver ABI 10 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    bool           silent = quiet(info->arguments);
    unsigned       count = 0, found = 0;
    int            error = -DOS64_E_FILE_NOT_FOUND;
    dos64_pci_info pci;

    for(uint32_t i = 0; count < CARDS && dos64k_pci_get(i, &pci) == 0; i++)
        if(pci.class_code == 0x04 && pci.subclass == 0x03 && !pci.claimed && dos64k_pci_claim(i))
        {
            int result = add_card(&cards[count], i, &pci, silent);

            found++;

            if(result == 0)
                count++;
            else
            {
                error = result;
                memset(&cards[count], 0, sizeof(cards[count]));
            }
        }

    if(!found && !silent) dos64k_print("HDA.SYS: no High Definition Audio controller was found");

    return count ? 0 : error;
}