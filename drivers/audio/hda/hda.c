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
 * used (codec.c): the pins that play (line out, speaker, headphones), connected as the default configuration says, are
 * searched back through mixers and selectors to a DAC, each widget on the way selecting the next and its amplifiers
 * unmuted; the other output pins are sent the same DAC's sound where they can reach it. The device plays 16-bit stereo
 * at 48 kHz from four periods of 1024 frames in a cyclic buffer; each period's interrupt has the kernel fill the period
 * that just played (D163). The master volume is the DAC's output amplifier, else the pins'. /Q leaves out the
 * announcement.
 */

#include "codec.h"

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>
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

#define GCTL_CRST    0x01
#define SD_CTL_SRST  0x01
#define SD_CTL_RUN   0x02
#define SD_CTL_IOCE  0x04
#define SD_STS_BCIS  0x04
#define SD_STS_FIFOE 0x08
#define SD_STS_DESE  0x10
#define INTCTL_GIE   0x80000000u

#define RIRB_UNSOLICITED (1ull << 36)

#define RATE          48000
#define FORMAT_48K_16 0x0011  ///< 48 kHz, 16 bits, 2 channels.
#define PERIODS       4
#define PERIOD_FRAMES 1024
#define PERIOD_BYTES  (PERIOD_FRAMES * 4)
#define OUT_TAG       1
#define IN_TAG        2
#define CARDS         4  ///< As many as the kernel has audio devices.

/**
 * The reads of a register a wait inside start and stop makes at most, which the kernel calls with interrupts off, so
 * that the ticks stand still there. A read of the controller's memory takes about a microsecond: some 10 ms in all.
 */
#define WAIT_READS 10000

/** A stream descriptor and its cyclic buffer. */
typedef struct
{
    unsigned  index;   ///< The descriptor's.
    uint8_t   tag;     ///< The stream's number on the link, which its converter listens for.
    uint8_t  *buffer;  ///< PERIODS periods.
    uint64_t *bdl;
    unsigned  next;  ///< The next period to fill, or to hand over: the one the engine is not on.
    bool      running;
    unsigned  interrupts;  ///< Since it started, for the log.
    unsigned  periods;     ///< Filled or handed over since it started.
    uint8_t   errors;      ///< The FIFO and descriptor errors of its status, since it started.
} stream;

typedef struct
{
    uint32_t           pci;
    volatile uint8_t  *mmio;
    uint32_t          *corb;
    uint64_t          *rirb;
    uint16_t           rirb_read;
    unsigned           address;  ///< The codec's on the link.
    hda_codec          codec;
    stream             out, in;
    dos64_pci_info     info;
    uint64_t           base, size;  ///< The registers' BAR.
    int                mode;        ///< The interrupt's: 0 polled, 1 MSI, 2 MSI-X, 3 INTx.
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

/** Sends @p verb (already with its payload) to @p nid of the codec: its answer, or 0xFFFFFFFF when none came. */
static uint32_t command(void *context, uint8_t nid, uint32_t verb)
{
    hda     *c     = context;
    uint16_t wp    = (uint16_t)((r16(c, CORBWP) + 1) & 0xFF);
    uint32_t value = (uint32_t)c->address << 28 | (uint32_t)nid << 20 | (verb & 0xFFFFF);

    c->corb[wp] = value;
    w16(c, CORBWP, wp);

    // An unsolicited response, which a codec sends when a jack is plugged in or out, is in the RIRB among the answers,
    // marked in bit 4 of the entry's upper half: it is passed over.
    for(uint64_t until = dos64k_ticks() + 100; dos64k_ticks() <= until;)
        while((r16(c, RIRBWP) & 0xFF) != c->rirb_read)
        {
            c->rirb_read = (uint16_t)((c->rirb_read + 1) & 0xFF);
            w8(c, RIRBSTS, 0x05);

            uint64_t entry = ((volatile uint64_t *)c->rirb)[c->rirb_read];

            if(!(entry & RIRB_UNSOLICITED)) return (uint32_t)entry;
        }

    dos64k_log("hda: no answer to verb %08X", value);
    return 0xFFFFFFFFu;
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

    uint8_t sts = r8(c, sd(st, SD_STS));

    w8(c, sd(st, SD_STS), sts);

    if(!st->running) return;

    st->interrupts++;
    st->errors |= sts & (SD_STS_FIFOE | SD_STS_DESE);

    uint32_t current = r32(c, sd(st, SD_LPIB)) / PERIOD_BYTES;

    while(st->next != current)
    {
        period_done(c, st, st->next);
        st->next = (st->next + 1) % PERIODS;
        st->periods++;
    }
}

/** A controller's interrupt, which may share its line with another's: its own streams' status says what is its. */
static void interrupt(void *context)
{
    hda *c = context;

    uint32_t status = r32(c, INTSTS);

    serve(c, &c->out, status);

    if(c->codec.adc) serve(c, &c->in, status);
}

static void run(hda *c, stream *st)
{
    st->next       = 0;
    st->running    = true;
    st->interrupts = st->periods = st->errors = 0;
    w32(c, INTCTL, r32(c, INTCTL) | INTCTL_GIE | 1u << st->index);
    w32(c, sd(st, SD_CTL), r32(c, sd(st, SD_CTL)) | SD_CTL_RUN | SD_CTL_IOCE);
}

static void halt(hda *c, stream *st)
{
    st->running = false;
    w32(c, sd(st, SD_CTL), r32(c, sd(st, SD_CTL)) & ~(uint32_t)(SD_CTL_RUN | SD_CTL_IOCE));

    for(unsigned n = 0; n < WAIT_READS && (r32(c, sd(st, SD_CTL)) & SD_CTL_RUN); n++) {}
    w32(c, INTCTL, r32(c, INTCTL) & ~(1u << st->index));

    // What tells, on a controller never tried, whether it ran: the interrupts, the periods, and its errors.
    dos64k_log("hda: stream %u stopped after %u interrupts, %u periods, at byte %u%s%s", st->index, st->interrupts,
               st->periods, r32(c, sd(st, SD_LPIB)), st->errors & SD_STS_FIFOE ? ", FIFO error" : "",
               st->errors & SD_STS_DESE ? ", descriptor error" : "");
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

/** The volume control of the codec's input. */
static unsigned input_control(const hda *c)
{ return c->codec.input == HDA_INPUT_MIC ? DOS64_AUDIO_VOLUME_MIC : DOS64_AUDIO_VOLUME_LINE; }

/** The master volume, and the input's, MIC or LINE by its pin. Left and right from 0 to 100. */
static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    hda *c = device->context;

    if(control == DOS64_AUDIO_VOLUME_MASTER)
        hda_codec_set_output_volume(&c->codec, left, right);
    else if(c->codec.adc && control == input_control(c))
        hda_codec_set_input_volume(&c->codec, left, right);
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
    if(c->codec.adc && (!inputs || !setup_stream(c, &c->in, 0, IN_TAG))) c->codec.adc = 0;

    hda_codec_set_streams(&c->codec, OUT_TAG, IN_TAG, FORMAT_48K_16);
    return true;
}

/** Reads the command line, whose only switch is /Q, into @p quiet: false for anything else (D279). */
static bool read_switches(const char *arguments, bool *quiet)
{
    const drvargs_switch switches[] = {
        { "Q", quiet},
        {NULL,  NULL}
    };

    return drvargs_switches(arguments, switches);
}

/**
 * Has the controller snoop the processor's caches when it reads and writes memory, for the buffers, which are cached,
 * as Linux's driver, read as a reference, does: AMD's and ATI's southbridges by bit 1 of register 42h, NVIDIA's by the
 * coherence bits of registers 4Ch, 4Dh and 4Eh. The firmware may leave it off, and the controller then reads what the
 * caches have not written back yet. The controllers of graphics cards' HDMI, AMD's included, snoop as they are.
 */
static void enable_snoop(uint32_t index, const dos64_pci_info *pci)
{
    if(pci->vendor_id == 0x1022 || (pci->vendor_id == 0x1002 && (pci->device_id == 0x437B || pci->device_id == 0x4383)))
    {
        uint32_t before = dos64k_pci_read(index, 0x42, 1);

        dos64k_pci_write(index, 0x42, 1, (before & ~0x07u) | 0x02);
        dos64k_log("hda: snooping on, register 42h %02X, was %02X", dos64k_pci_read(index, 0x42, 1), before);
    }
    else if(pci->vendor_id == 0x10DE)
    {
        uint32_t before = dos64k_pci_read(index, 0x4E, 1);

        dos64k_pci_write(index, 0x4E, 1, before | 0x0F);
        dos64k_pci_write(index, 0x4D, 1, dos64k_pci_read(index, 0x4D, 1) | 0x01);
        dos64k_pci_write(index, 0x4C, 1, dos64k_pci_read(index, 0x4C, 1) | 0x01);
        dos64k_log("hda: snooping on, register 4Eh %02X, was %02X", dos64k_pci_read(index, 0x4E, 1), before);
    }
}

/**
 * Starts the controller PCI function @p index describes as @p c: 0, or a negated DOS64_E_* code, said on the screen
 * unless @p silent.
 */
static int start_card(hda *c, uint32_t index, const dos64_pci_info *pci, bool silent)
{
    bool        io;
    const char *problem = NULL;

    c->pci  = index;
    c->info = *pci;

    if(!dos64k_pci_bar(index, 0, &c->base, &c->size, &io) || io ||
       !(c->mmio = dos64k_map_device(c->base, c->size < 0x4000 ? 0x4000 : c->size)))
        problem = "has registers that cannot be mapped";
    else
    {
        dos64k_pci_enable(index);
        enable_snoop(index, pci);

        if(!reset_controller(c))
            problem = "does not come out of reset";
        else
        {
            uint16_t codecs = r16(c, STATESTS);
            bool     usable = false, displays = false;

            for(unsigned codec = 0; codec < 15 && !usable; codec++)
                if(codecs & (1u << codec))
                {
                    c->address       = codec;
                    c->codec.verb    = command;
                    c->codec.context = c;
                    usable           = hda_codec_probe(&c->codec);
                    displays |= c->codec.displays;

                    if(!usable) dos64k_log("hda: codec %u, %08X, has no way to play", codec, c->codec.vendor);
                }

            if(!usable && displays)
                problem = "has no display connected to its HDMI or DisplayPort outputs";
            else if(!usable || !setup_streams(c))
                problem = "has no codec with a way to play";
            else if((c->mode = dos64k_pci_interrupt(index, interrupt, c)) < 0)
                problem = "cannot have its interrupt";
        }
    }

    if(!problem) return 0;

    if(!silent)
        dos64k_print("HDA.SYS: the controller at PCI %02X:%02X.%u %s", pci->bus, pci->device, pci->function, problem);

    return c->mode < 0 ? c->mode : -DOS64_E_GENERAL_FAILURE;
}

/** Registers started controller @p c's device: 0, or a negated DOS64_E_* code, said on the screen unless @p silent. */
static int register_card(hda *c, bool silent)
{
    const dos64_pci_info *pci    = &c->info;
    uint32_t              vendor = c->codec.vendor;

    dos64k_format(c->name, sizeof(c->name), "Intel HD Audio, codec %04X:%04X", vendor >> 16, vendor & 0xFFFF);
    c->device.name        = c->name;
    c->device.rate        = RATE;
    // A display's converter has no amplifier: the system's volume, which the kernel's mixer applies, is its only one.
    c->device.volumes     = (hda_codec_output_volume(&c->codec) ? 1u << DOS64_AUDIO_VOLUME_MASTER : 0) |
                            (c->codec.adc ? 1u << input_control(c) : 0);
    c->device.input       = c->codec.adc != 0;
    c->device.context     = c;
    c->device.start_input = c->codec.adc ? start_input : NULL;
    c->device.stop_input  = c->codec.adc ? stop_input : NULL;
    c->device.start       = start;
    c->device.stop        = stop;
    c->device.set_volume  = set_volume;

    int device = dos64k_audio_register(&c->device);

    if(device < 0)
    {
        dos64k_pci_interrupt_free(c->pci);

        if(!silent)
            dos64k_print("HDA.SYS: no more audio devices for the controller at PCI %02X:%02X.%u", pci->bus, pci->device,
                         pci->function);

        return device;
    }

    static const char *const modes[] = {"polled", "MSI", "MSI-X", "INTx"};

    // Each line of the announcement is a call of its own.
    if(!silent)
    {
        dos64k_print("HDA.SYS: audio device %d, %s, DAC %u, %u pin%s", device, c->name, c->codec.dac,
                     c->codec.pin_count, c->codec.pin_count == 1 ? "" : "s");
        dos64k_print("    PCI %02X:%02X.%u, memory %llXh-%llXh, %s", pci->bus, pci->device, pci->function,
                     (unsigned long long)c->base, (unsigned long long)(c->base + c->size - 1), modes[c->mode]);

        // The input on a line of its own: the first line is nearly 80 columns already.
        if(c->codec.adc)
            dos64k_print("    Records from %s", c->codec.input == HDA_INPUT_MIC ? "the microphone" : "the line in");

        if(c->codec.display)
            dos64k_print("    Plays on %s%s%s", c->codec.display == HDA_DISPLAY_DP ? "DisplayPort" : "HDMI",
                         c->codec.monitor[0] ? ", to " : "", c->codec.monitor);
    }

    dos64k_log("hda: codec %u, AFG %u, DAC %u, %u output pins, ADC %u from pin %u", c->address, c->codec.afg,
               c->codec.dac, c->codec.pin_count, c->codec.adc, c->codec.input_pin);

    if(c->codec.display)
        dos64k_log("hda: display on pin %u, device %u, %s, \"%s\"", c->codec.pins[0], c->codec.device,
                   c->codec.display == HDA_DISPLAY_DP ? "DisplayPort" : "HDMI", c->codec.monitor);
    return 0;
}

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

    bool           silent = false;
    unsigned       count = 0, found = 0, registered = 0;
    int            error = -DOS64_E_FILE_NOT_FOUND;
    dos64_pci_info pci;

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    if(!read_switches(info->arguments, &silent)) return -DOS64_E_INVALID_PARAMETER;

    for(uint32_t i = 0; count < CARDS && dos64k_pci_get(i, &pci) == 0; i++)
        if(pci.class_code == 0x04 && pci.subclass == 0x03 && !pci.claimed && dos64k_pci_claim(i))
        {
            int result = start_card(&cards[count], i, &pci, silent);

            found++;

            if(result == 0)
                count++;
            else
            {
                error = result;
                memset(&cards[count], 0, sizeof(cards[count]));
            }
        }

    // The sound cards' devices first, in PCI order, then the displays': a graphics card's HDMI, often first on the
    // bus, is not the first device, which plays when nothing chose another.
    for(unsigned pass = 0; pass < 2; pass++)
        for(unsigned i = 0; i < count; i++)
            if((cards[i].codec.display != HDA_DISPLAY_NONE) == (pass == 1))
            {
                int result = register_card(&cards[i], silent);

                if(result == 0)
                    registered++;
                else
                    error = result;
            }

    if(!found && !silent) dos64k_print("HDA.SYS: no High Definition Audio controller was found");

    return registered ? 0 : error;
}