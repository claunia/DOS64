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
 * @file ac97.c
 * @brief AC97.SYS: Intel ICH AC'97 controllers and their codecs, as a DOS64 audio device (D165).
 *
 *     DEVICE=C:\DOS64\AC97.SYS [/Q]
 *
 * Written from Intel's Audio Codec '97 Specification 2.3 and its I/O Controller Hub AC'97 programmer's reference. The
 * controller's two I/O spaces are the codec's mixer (NAM, BAR 0) and the bus masters (NABM, BAR 1). The link comes out
 * of cold reset, the primary codec is reset and its rate left at 48 kHz, without variable rate audio, so the kernel
 * resamples (D163). PCM out plays 16-bit stereo from four periods of 1024 frames, which the 32 entries of the buffer
 * descriptor list name in turn; each entry's interrupt has the kernel fill the period that just played, and the last
 * valid index is kept one entry behind the current one, so the engine never runs out of entries. PCM in records from
 * the line input the same way. The volumes are the codec's master, PCM out and record gain (LINE). /Q leaves out the
 * announcement.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <stdint.h>
#include <string.h>

/// Mixer registers (NAM), 16 bits each.
#define NAM_RESET         0x00
#define NAM_MASTER        0x02
#define NAM_PCM_OUT       0x18
#define NAM_RECORD_SELECT 0x1A
#define NAM_RECORD_GAIN   0x1C
#define NAM_POWERDOWN     0x26
#define NAM_EXT_CTRL      0x2A
#define NAM_VENDOR1       0x7C
#define NAM_VENDOR2       0x7E

#define VOLUME_MUTE     0x8000u
#define RECORD_LINE_IN  0x0404u  ///< Both sides record from line in.
#define POWERDOWN_READY 0x000Fu  ///< ADC, DAC, analog mixer and reference ready.
#define EXT_VRA         0x0001u

/// Bus master registers (NABM): a box each for PCM in and PCM out, then the global ones.
#define BOX_PCM_IN  0x00
#define BOX_PCM_OUT 0x10
#define BOX_BDBAR   0x00
#define BOX_CIV     0x04
#define BOX_LVI     0x05
#define BOX_SR      0x06
#define BOX_CR      0x0B
#define GLOB_CNT    0x2C
#define GLOB_STA    0x30

#define SR_DCH   0x01
#define SR_LVBCI 0x04
#define SR_BCIS  0x08
#define SR_FIFOE 0x10
#define SR_CLEAR (SR_LVBCI | SR_BCIS | SR_FIFOE)
#define CR_RPBM  0x01
#define CR_RR    0x02
#define CR_FEIE  0x08
#define CR_IOCE  0x10
#define GC_GIE   0x01
#define GC_COLD  0x02   ///< Cold reset, active low: set, the link runs.
#define GS_READY 0x100  ///< The primary codec is ready.

#define RATE          48000
#define PERIODS       4
#define PERIOD_FRAMES 1024
#define PERIOD_BYTES  (PERIOD_FRAMES * 4)
#define ENTRIES       32
#define BD_IOC        0x80000000u

/** A bus master box and its cyclic buffer. */
typedef struct
{
    uint16_t  base;    ///< The box's first register, in NABM.
    uint8_t  *buffer;  ///< PERIODS periods.
    uint32_t *list;    ///< ENTRIES descriptors: an address, then the samples and IOC.
    uint64_t  list_physical;
    unsigned  next;  ///< The next entry to fill or to hand over: the first the engine has not finished.
    bool      running;
} box;

typedef struct
{
    uint32_t           pci;
    uint16_t           nam, nabm;
    unsigned           master_steps;  ///< 31, or 63 when the codec's master takes six bits.
    box                out, in;
    char               name[64];
    dos64_audio_device device;
} ac97;

static ac97 card;

static uint8_t inb(uint16_t port)
{
    uint8_t v;

    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static uint16_t inw(uint16_t port)
{
    uint16_t v;

    __asm__ volatile("inw %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static uint32_t inl(uint16_t port)
{
    uint32_t v;

    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(port));
    return v;
}

static void outb(uint16_t port, uint8_t v) { __asm__ volatile("outb %0, %1" : : "a"(v), "Nd"(port)); }

static void outw(uint16_t port, uint16_t v) { __asm__ volatile("outw %0, %1" : : "a"(v), "Nd"(port)); }

static void outl(uint16_t port, uint32_t v) { __asm__ volatile("outl %0, %1" : : "a"(v), "Nd"(port)); }

static uint16_t mixer_read(unsigned reg) { return inw((uint16_t)(card.nam + reg)); }

static void mixer_write(unsigned reg, uint16_t v) { outw((uint16_t)(card.nam + reg), v); }

static uint16_t reg(const box *b, unsigned r) { return (uint16_t)(card.nabm + b->base + r); }

/// The boxes.

/** Fills the period entry @p entry names to play, or hands over the one recorded. */
static void entry_done(box *b, unsigned entry)
{
    int16_t *samples = (int16_t *)(b->buffer + entry % PERIODS * PERIOD_BYTES);

    if(b == &card.out)
        dos64k_audio_fill(&card.device, samples, PERIOD_FRAMES);
    else
        dos64k_audio_captured(&card.device, samples, PERIOD_FRAMES);
}

/** A box's interrupt: every entry the engine has finished since the last, filled or handed over. */
static bool serve(box *b)
{
    uint8_t status = inb(reg(b, BOX_SR));

    if(!(status & SR_CLEAR)) return false;

    outb(reg(b, BOX_SR), status & SR_CLEAR);

    if(!b->running) return true;

    uint8_t current = inb(reg(b, BOX_CIV)) % ENTRIES;

    while(b->next != current)
    {
        entry_done(b, b->next);
        b->next = (b->next + 1) % ENTRIES;
    }

    // Every other entry stays valid: the engine never reaches the last.
    outb(reg(b, BOX_LVI), (uint8_t)((current + ENTRIES - 1) % ENTRIES));
    return true;
}

static void interrupt(void *context)
{
    (void)context;
    serve(&card.out);
    serve(&card.in);
}

/** Resets box @p b: stopped, its registers cleared. */
static void reset_box(box *b)
{
    outb(reg(b, BOX_CR), 0);

    for(uint64_t until = dos64k_ticks() + 10; !(inb(reg(b, BOX_SR)) & SR_DCH) && dos64k_ticks() <= until;) {}

    outb(reg(b, BOX_CR), CR_RR);

    for(uint64_t until = dos64k_ticks() + 10; (inb(reg(b, BOX_CR)) & CR_RR) && dos64k_ticks() <= until;) {}

    outb(reg(b, BOX_SR), SR_CLEAR);
}

static void run(box *b)
{
    reset_box(b);
    b->next    = 0;
    b->running = true;
    outl(reg(b, BOX_BDBAR), (uint32_t)b->list_physical);
    outb(reg(b, BOX_LVI), ENTRIES - 1);
    outb(reg(b, BOX_CR), CR_RPBM | CR_IOCE | CR_FEIE);
}

static void halt(box *b)
{
    b->running = false;
    reset_box(b);
}

static bool start(dos64_audio_device *device)
{
    (void)device;

    // The whole buffer is filled first: the engine starts on entry 0, period 0.
    for(unsigned p = 0; p < PERIODS; p++) entry_done(&card.out, p);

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

/// The mixer.

/** A volume register's value: each side from 0 to 100 as attenuation from @p loud to @p quiet, muted when both are 0.
 */
static uint16_t attenuation(unsigned left, unsigned right, unsigned loud, unsigned quiet)
{
    unsigned l = quiet - left * (quiet - loud) / 100, r = quiet - right * (quiet - loud) / 100;

    return (uint16_t)((left || right ? 0 : VOLUME_MUTE) | l << 8 | r);
}

/**
 * The master volume attenuates from 0 dB; PCM out from 0 dB (8), leaving out the codec's gain above it; the record
 * gain, LINE, which records from line in, adds from 0 dB (0) to 22.5 dB (15). Left and right from 0 to 100.
 */
static void set_volume(dos64_audio_device *device, unsigned control, unsigned left, unsigned right)
{
    (void)device;

    if(control == DOS64_AUDIO_VOLUME_MASTER)
        mixer_write(NAM_MASTER, attenuation(left, right, 0, card.master_steps));
    else if(control == DOS64_AUDIO_VOLUME_PCM)
        mixer_write(NAM_PCM_OUT, attenuation(left, right, 8, 31));
    else if(control == DOS64_AUDIO_VOLUME_LINE)
        mixer_write(NAM_RECORD_GAIN,
                    (uint16_t)((left || right ? 0 : VOLUME_MUTE) | (left * 15 / 100) << 8 | right * 15 / 100));
}

/// The controller.

/** Takes the link out of cold reset and resets the codec: false when the codec is not ready. */
static bool reset_codec(void)
{
    uint32_t control = inl((uint16_t)(card.nabm + GLOB_CNT));

    // Interrupts on, and the link out of reset if it was in it, which takes the codec a while.
    outl((uint16_t)(card.nabm + GLOB_CNT), (control & ~(uint32_t)0x30) | GC_COLD | GC_GIE);

    for(uint64_t until = dos64k_ticks() + 1000; !(inl((uint16_t)(card.nabm + GLOB_STA)) & GS_READY);)
        if(dos64k_ticks() > until) return false;

    mixer_write(NAM_RESET, 0);

    for(uint64_t until = dos64k_ticks() + 1000;
        (mixer_read(NAM_POWERDOWN) & POWERDOWN_READY) != POWERDOWN_READY && dos64k_ticks() <= until;)
    {
    }

    // A fixed 48 kHz: without variable rate audio, the codec's rates cannot change.
    mixer_write(NAM_EXT_CTRL, mixer_read(NAM_EXT_CTRL) & ~EXT_VRA);

    // A master that keeps bit 5 takes six bits of attenuation; one that does not reads 31 back.
    mixer_write(NAM_MASTER, 0x2020);
    card.master_steps = (mixer_read(NAM_MASTER) & 0x3F) == 0x20 ? 63 : 31;

    mixer_write(NAM_PCM_OUT, 0x0808);
    mixer_write(NAM_RECORD_SELECT, RECORD_LINE_IN);
    return true;
}

/** Sets box @p b up at @p base: its buffer, and its list naming the periods in turn. False when memory is short. */
static bool setup_box(box *b, uint16_t base)
{
    uint64_t buffer_physical;

    b->base   = base;
    b->buffer = dos64k_dma_alloc(PERIODS * PERIOD_BYTES, &buffer_physical);
    b->list   = dos64k_dma_alloc(ENTRIES * 8, &b->list_physical);

    if(!b->buffer || !b->list) return false;

    memset(b->buffer, 0, PERIODS * PERIOD_BYTES);

    // The length counts samples, two a frame; each entry interrupts at its end.
    for(unsigned e = 0; e < ENTRIES; e++)
    {
        b->list[2 * e]     = (uint32_t)(buffer_physical + e % PERIODS * PERIOD_BYTES);
        b->list[2 * e + 1] = BD_IOC | PERIOD_FRAMES * 2;
    }

    reset_box(b);
    return true;
}

/** Whether PCI function @p pci is an AC'97 controller this driver knows: Intel's ICH, or one made like it. */
static bool known(const dos64_pci_info *pci)
{
    return pci->class_code == 0x04 && pci->subclass == 0x01 &&
           (pci->vendor_id == 0x8086 || pci->vendor_id == 0x1022 || pci->vendor_id == 0x10DE);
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
        if(known(&pci) && !pci.claimed && dos64k_pci_claim(i))
        {
            card.pci = i;
            found    = true;
        }

    if(!found)
    {
        dos64k_print("AC97.SYS: no AC'97 controller was found");
        return -DOS64_E_FILE_NOT_FOUND;
    }

    uint64_t nam, nabm, size;
    bool     io_nam, io_nabm;

    if(!dos64k_pci_bar(card.pci, 0, &nam, &size, &io_nam) || !io_nam || nam > 0xFF00 ||
       !dos64k_pci_bar(card.pci, 1, &nabm, &size, &io_nabm) || !io_nabm || nabm > 0xFFC0)
    {
        dos64k_print("AC97.SYS: the controller has no I/O ports");
        return -DOS64_E_GENERAL_FAILURE;
    }

    card.nam  = (uint16_t)nam;
    card.nabm = (uint16_t)nabm;
    dos64k_pci_enable(card.pci);

    if(!reset_codec())
    {
        dos64k_print("AC97.SYS: the codec is not ready");
        return -DOS64_E_GENERAL_FAILURE;
    }

    if(!setup_box(&card.out, BOX_PCM_OUT) || !setup_box(&card.in, BOX_PCM_IN))
    {
        dos64k_print("AC97.SYS: not enough memory for the buffers");
        return -DOS64_E_NO_MEMORY;
    }

    int mode = dos64k_pci_interrupt(card.pci, interrupt, NULL);

    if(mode < 0)
    {
        dos64k_print("AC97.SYS: the controller's interrupt cannot be had");
        return mode;
    }

    uint16_t vendor1 = mixer_read(NAM_VENDOR1), vendor2 = mixer_read(NAM_VENDOR2);

    dos64k_format(card.name, sizeof(card.name), "AC'97, codec %04X:%04X", vendor1, vendor2);
    card.device.name = card.name;
    card.device.rate = RATE;
    card.device.volumes =
        1u << DOS64_AUDIO_VOLUME_MASTER | 1u << DOS64_AUDIO_VOLUME_PCM | 1u << DOS64_AUDIO_VOLUME_LINE;
    card.device.input       = true;
    card.device.start       = start;
    card.device.stop        = stop;
    card.device.start_input = start_input;
    card.device.stop_input  = stop_input;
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
        dos64k_print("AC97.SYS: audio device %d, %s, line in", index, card.name);
        dos64k_print("    PCI %02X:%02X.%u, ports %04Xh and %04Xh, %s", pci.bus, pci.device, pci.function, card.nam,
                     card.nabm, modes[mode]);
    }

    dos64k_log("ac97: %04X:%04X, master %u steps", pci.vendor_id, pci.device_id, card.master_steps);
    return 0;
}