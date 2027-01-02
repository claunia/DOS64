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
 * @file fdc.c
 * @brief The PC floppy disk controller (NEC 765, Intel 82077AA and compatibles) at 3F0h, with ISA DMA.
 *
 * The drives are those CMOS register 10h lists, of types 360K to 2.88M (lib/floppy). Data moves by DMA channel 2
 * through a 64 KiB buffer below 16 MiB that no transfer crosses, and the controller interrupts on IRQ 6, routed
 * through the I/O APIC. Each transfer covers at most a cylinder, both heads with the multitrack bit.
 *
 * What a disk holds is found when it is first used and whenever the drive's disk change line says it was removed:
 * each data rate the drive takes is tried on the first sector, then the largest sector count that reads on track 0
 * and the second head give the format. Write protection comes from the drive's status. The motor stops two seconds
 * after the last command.
 *
 * Waits halt between interrupts without running deferred work, which could come back to this driver in the middle of
 * a command.
 */

#include <base/format.h>
#include <base/string.h>

#include <floppy/floppy.h>
#include <floppy/xdf.h>

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "block/block.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "dev/timer.h"
#include "fdc.h"
#include "mm/kheap.h"
#include "mm/pmm.h"

#define FDC_BASE 0x3F0  ///< The only controller the driver looks for.
#define FDC_DOR  0x3F2  ///< Digital output: drive select, reset, DMA and interrupt enable, motors.
#define FDC_MSR  0x3F4  ///< Main status (read).
#define FDC_FIFO 0x3F5
#define FDC_DIR  0x3F7  ///< Digital input (read): the disk change line.
#define FDC_CCR  0x3F7  ///< Configuration control (write): the data rate.

#define DOR_RUN   0x04  ///< Not in reset.
#define DOR_DMA   0x08  ///< DMA and the interrupt line enabled.
#define DOR_MOTOR 0x10  ///< Drive 0's motor; drive 1's is the next bit.

#define MSR_RQM 0x80  ///< The data register is ready.
#define MSR_DIO 0x40  ///< Data goes from the controller to the processor.

#define DIR_CHANGE 0x80

#define CMD_SPECIFY       0x03
#define CMD_SENSE_DRIVE   0x04
#define CMD_WRITE         0x05
#define CMD_READ          0x06
#define CMD_RECALIBRATE   0x07
#define CMD_SENSE_INT     0x08
#define CMD_FORMAT        0x0D
#define CMD_SEEK          0x0F
#define CMD_VERSION       0x10
#define CMD_PERPENDICULAR 0x12
#define CMD_CONFIGURE     0x13
#define CMD_MT            0x80  ///< Multitrack: go on with the second head.
#define CMD_MFM           0x40  ///< Double density.

#define ST0_ABNORMAL     0xC0  ///< Interrupt code: anything but a normal end.
#define ST0_SEEK_END     0x20
#define ST0_EQUIPMENT    0x10
#define ST1_NOT_WRITABLE 0x02
#define ST3_PROTECTED    0x40
#define ST3_TRACK0       0x10

#define DMA_ADDRESS2    0x04
#define DMA_COUNT2      0x05
#define DMA_PAGE2       0x81
#define DMA_MASK        0x0A
#define DMA_MODE        0x0B
#define DMA_FLIPFLOP    0x0C
#define DMA_TO_MEMORY   0x46  ///< Single transfers, channel 2, device to memory.
#define DMA_FROM_MEMORY 0x4A  ///< Single transfers, channel 2, memory to device.

#define BUFFER_SIZE 0x10000
#define FILL_BYTE   0xF6  ///< What a formatted sector holds, as DOS left it.
#define TRIES       3
#define MOTOR_IDLE  2000  ///< Milliseconds the motor keeps turning after the last command.

typedef struct
{
    uint8_t           unit;
    floppy_drive      type;
    floppy_mode       mode;         ///< Its format is NULL while the media's is unknown.
    int               cylinder;     ///< Where the head is, or -1 when that is not known.
    bool              single_step;  ///< The drive reaches 40-track media's cylinders without double stepping.
    bool              look_again;   ///< A raw write or format changed what the disk holds: find its format again.
    const xdf_format *xdf;          ///< The disk's XDF format, when it is an XDF disk read through XDF's view (D228).
    block_device      device;
} fdc_drive;

static fdc_drive         drives[2];
static bool              xdf_on;           ///< XDF.COM is loaded: XDF disks are read through their view.
static uint8_t          *xdf_cache;        ///< A logical cylinder of an XDF disk.
static int               xdf_cached = -1;  ///< Whose: unit * 256 + cylinder, or -1.
static uint8_t           dor        = DOR_RUN | DOR_DMA;
static uint8_t           version;
static int               rate = -1;  ///< The data rate set, or -1.
static uint8_t          *buffer;
static uint64_t          buffer_physical;
static volatile bool     irq_seen;
static volatile bool     busy;
static volatile uint64_t motor_off_at[2];

static void interrupt(interrupt_frame *frame)
{
    (void)frame;
    irq_seen = true;
}

/** Stops idle motors; on every tick. */
static void tick(uint64_t ticks)
{
    if(busy) return;

    for(int unit = 0; unit < 2; unit++)
        if(motor_off_at[unit] && ticks >= motor_off_at[unit])
        {
            dor &= (uint8_t)~(DOR_MOTOR << unit);
            outb(FDC_DOR, dor);
            motor_off_at[unit] = 0;
        }
}

/** Halts until @p done or the time is up, without running deferred work (see the file's description). */
static bool wait_until(volatile bool *done, uint64_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    for(;;)
    {
        cpu_disable_interrupts();

        if(done && *done)
        {
            cpu_enable_interrupts();
            return true;
        }

        if(timer_ticks() >= until)
        {
            cpu_enable_interrupts();
            return false;
        }

        cpu_wait_for_interrupt();
    }
}

static void delay(uint64_t milliseconds) { wait_until(NULL, milliseconds); }

/** Waits for the controller's interrupt, and takes it. */
static bool wait_irq(uint64_t milliseconds)
{
    bool seen = wait_until(&irq_seen, milliseconds);

    irq_seen = false;
    return seen;
}

/** Waits until the data register is ready to go the way @p mask says. */
static bool ready(uint8_t want)
{
    uint64_t until = timer_ticks() + 500;

    for(;;)
    {
        uint8_t msr = inb(FDC_MSR);

        if((msr & (MSR_RQM | MSR_DIO)) == want) return true;
        if(timer_ticks() >= until) return false;

        cpu_pause();
    }
}

static bool send(const uint8_t *bytes, size_t count)
{
    for(size_t i = 0; i < count; i++)
    {
        if(!ready(MSR_RQM)) return false;

        outb(FDC_FIFO, bytes[i]);
    }

    return true;
}

static bool receive(uint8_t *bytes, size_t count)
{
    for(size_t i = 0; i < count; i++)
    {
        if(!ready(MSR_RQM | MSR_DIO)) return false;

        bytes[i] = inb(FDC_FIFO);
    }

    return true;
}

static bool sense_interrupt(uint8_t *st0, uint8_t *cylinder)
{
    uint8_t command = CMD_SENSE_INT, result[2];

    if(!send(&command, 1) || !receive(result, 2)) return false;

    *st0      = result[0];
    *cylinder = result[1];
    return true;
}

/** Step rate 6 ms at 500 kbit/s, head unload 240 ms, head load 2 ms, DMA. */
static bool specify(void)
{
    uint8_t command[3] = {CMD_SPECIFY, 0xAF, 0x02};

    return send(command, sizeof(command));
}

static void set_rate(uint8_t wanted)
{
    if(rate == wanted) return;

    outb(FDC_CCR, wanted == FLOPPY_RATE_1M_SHORT ? FLOPPY_RATE_1M : wanted);
    rate = wanted;
    specify();

    // 2.88M disks are recorded perpendicularly; the 82077AA switches by command, at 1 Mbit/s only: the write gate
    // early for the head's erase gap, and a GAP2 of 41 bytes, or of 22 for XDF's 3.68M disks, whose tracks only fit
    // with the short one (D596).
    if(version == 0x90)
    {
        uint8_t command[2] = {CMD_PERPENDICULAR, wanted == FLOPPY_RATE_1M         ? 0x03
                                                 : wanted == FLOPPY_RATE_1M_SHORT ? 0x01
                                                                                  : 0x00};

        send(command, sizeof(command));
    }
}

/** Resets the controller; every head must then be recalibrated. */
static bool reset(void)
{
    irq_seen = false;
    outb(FDC_DOR, 0);
    delay(1);
    outb(FDC_DOR, dor);

    bool answered = wait_irq(500);

    // One status for each drive, while the controller polls them.
    for(int i = 0; i < 4; i++)
    {
        uint8_t st0, cylinder;

        sense_interrupt(&st0, &cylinder);
    }

    int wanted = rate < 0 ? FLOPPY_RATE_500K : rate;

    rate = -1;
    set_rate((uint8_t)wanted);

    // The FIFO on, with a threshold of 10, and drive polling off; enhanced controllers only.
    if(version == 0x90)
    {
        uint8_t command[4] = {CMD_CONFIGURE, 0, 0x1A, 0};

        send(command, sizeof(command));
    }

    drives[0].cylinder = drives[1].cylinder = -1;

    return answered;
}

/** Selects the drive and turns its motor on, waiting for the disk to spin up when it was off. */
static void motor_on(fdc_drive *d)
{
    bool spinning = dor & (DOR_MOTOR << d->unit);

    motor_off_at[d->unit] = 0;
    dor                   = (uint8_t)((dor & ~0x03) | DOR_MOTOR << d->unit | d->unit);
    outb(FDC_DOR, dor);

    if(!spinning) delay(d->type == FLOPPY_DRIVE_360K || d->type == FLOPPY_DRIVE_1200K ? 500 : 300);
}

static void begin(fdc_drive *d)
{
    busy = true;
    motor_on(d);
}

static void end(fdc_drive *d)
{
    motor_off_at[d->unit] = timer_ticks() + MOTOR_IDLE;
    busy                  = false;
}

static bool recalibrate(fdc_drive *d)
{
    // A recalibration steps at most 77 or 79 times, depending on the controller: twice covers 80 cylinders.
    for(int attempt = 0; attempt < 2; attempt++)
    {
        uint8_t command[2] = {CMD_RECALIBRATE, d->unit}, st0, cylinder;

        irq_seen = false;

        if(!send(command, sizeof(command)) || !wait_irq(3000) || !sense_interrupt(&st0, &cylinder)) continue;

        if((st0 & ST0_SEEK_END) && !(st0 & ST0_EQUIPMENT) && !cylinder)
        {
            d->cylinder = 0;
            return true;
        }
    }

    d->cylinder = -1;
    return false;
}

static bool seek(fdc_drive *d, uint8_t cylinder, uint8_t head)
{
    if(d->cylinder < 0 && !recalibrate(d)) return false;
    if(d->cylinder == cylinder) return true;

    uint8_t command[3] = {CMD_SEEK, (uint8_t)(head << 2 | d->unit), cylinder}, st0, at;

    irq_seen = false;

    if(!send(command, sizeof(command)) || !wait_irq(3000) || !sense_interrupt(&st0, &at) || !(st0 & ST0_SEEK_END) ||
       at != cylinder)
    {
        d->cylinder = -1;
        return false;
    }

    d->cylinder = cylinder;

    // The head settles.
    delay(15);
    return true;
}

/**
 * Seeks to a cylinder of the media, two steps a cylinder for 40-track media in an 80-track drive. A drive that cannot
 * step that far has no double stepping, as QEMU's: its cylinders are the media's.
 */
static bool seek_to(fdc_drive *d, const floppy_mode *m, uint8_t cylinder, uint8_t head)
{
    if(!m->double_step || d->single_step) return seek(d, cylinder, head);

    if(seek(d, (uint8_t)(cylinder * 2), head)) return true;

    if(!recalibrate(d) || !seek(d, cylinder, head)) return false;

    klog("fdc", "%s: the drive does not double-step 40-track disks", d->device.name);
    d->single_step = true;
    return true;
}

static uint8_t drive_status(fdc_drive *d)
{
    uint8_t command[2] = {CMD_SENSE_DRIVE, d->unit}, st3 = 0;

    if(!send(command, sizeof(command)) || !receive(&st3, 1)) return 0;

    return st3;
}

static void dma(bool to_device, uint32_t bytes)
{
    uint32_t count = bytes - 1;

    outb(DMA_MASK, 0x06);
    outb(DMA_FLIPFLOP, 0xFF);
    outb(DMA_ADDRESS2, (uint8_t)buffer_physical);
    outb(DMA_ADDRESS2, (uint8_t)(buffer_physical >> 8));
    outb(DMA_PAGE2, (uint8_t)(buffer_physical >> 16));
    outb(DMA_FLIPFLOP, 0xFF);
    outb(DMA_COUNT2, (uint8_t)count);
    outb(DMA_COUNT2, (uint8_t)(count >> 8));
    outb(DMA_MODE, to_device ? DMA_FROM_MEMORY : DMA_TO_MEMORY);
    outb(DMA_MASK, 0x02);
}

/**
 * Runs a command that moves data by DMA and ends with seven result bytes.
 * @return BLOCK_OK, BLOCK_WRITE_PROTECTED, BLOCK_TIMEOUT (after which the controller was reset) or BLOCK_ERROR.
 */
static block_status data_command(const uint8_t *command, size_t length, bool to_device, uint32_t bytes)
{
    uint8_t result[7];

    dma(to_device, bytes);
    irq_seen = false;

    if(!send(command, length) || !wait_irq(3000) || !receive(result, sizeof(result)))
    {
        reset();
        return BLOCK_TIMEOUT;
    }

    if(!(result[0] & ST0_ABNORMAL)) return BLOCK_OK;

    return result[1] & ST1_NOT_WRITABLE ? BLOCK_WRITE_PROTECTED : BLOCK_ERROR;
}

/** Where a transfer goes: in mode @p m, up to sector @p last of the track, and on to the second head or not. */
typedef struct
{
    const floppy_mode *mode;
    uint8_t            last;
    bool               multitrack;
} track_end;

/** Reads or writes @p count sectors from @p sector of cylinder @p cylinder, head @p head, within the cylinder. */
static block_status transfer(fdc_drive *d, track_end e, bool write, uint8_t cylinder, uint8_t head, uint8_t sector,
                             uint32_t count)
{
    const floppy_mode *m = e.mode;

    set_rate(m->rate);

    if(!seek_to(d, m, cylinder, head)) return BLOCK_ERROR;

    uint8_t command[9] = {(uint8_t)((write ? CMD_WRITE : CMD_READ) | CMD_MFM | (e.multitrack ? CMD_MT : 0)),
                          (uint8_t)(head << 2 | d->unit),
                          cylinder,
                          head,
                          sector,
                          2,  // 512-byte sectors
                          e.last,
                          m->gap_rw,
                          0xFF};

    return data_command(command, sizeof(command), write, count * 512);
}

/**
 * Reads or writes one sector by its ID field, of 128 << @p size_code bytes, through the DMA buffer, at @p rate; the
 * caller has begun. @p tries attempts.
 */
static block_status raw_command(fdc_drive *d, bool write, uint8_t cylinder, uint8_t head, uint8_t id, uint8_t size_code,
                                uint8_t rate, int tries)
{
    // The data length only counts for 128-byte sectors.
    uint8_t      command[9] = {(uint8_t)((write ? CMD_WRITE : CMD_READ) | CMD_MFM),
                               (uint8_t)(head << 2 | d->unit),
                               cylinder,
                               head,
                               id,
                               size_code,
                               id,
                               0x1B,
                               size_code ? 0xFF : 0x80};
    block_status status     = BLOCK_ERROR;

    set_rate(rate);

    for(int attempt = 0; attempt < tries; attempt++)
    {
        status =
            seek(d, cylinder, head) ? data_command(command, sizeof(command), write, 128u << size_code) : BLOCK_ERROR;

        if(status == BLOCK_OK || status == BLOCK_WRITE_PROTECTED) break;

        recalibrate(d);
    }

    return status;
}

/** Reads one sector of cylinder 0 to try a mode out. */
static bool probe(fdc_drive *d, const floppy_mode *m, uint8_t head, uint8_t sector)
{
    for(int attempt = 0; attempt < 2; attempt++)
        if(transfer(d, (track_end){m, sector, false}, false, 0, head, sector, 1) == BLOCK_OK) return true;

    return false;
}

/** How the drive reads @p f at @p rate: at its own rate only, or at any when @p any_rate. */
static bool mode_at(const fdc_drive *d, const floppy_format *f, uint8_t rate, bool any_rate, floppy_mode *m)
{
    if(!floppy_mode_for(d->type, f, m)) return false;
    if(m->rate == rate) return true;
    if(!any_rate) return false;

    m->rate = rate;
    return true;
}

/** Tries the formats of @p list at @p rate; true when one is found, which the drive then has. */
static bool detect_at(fdc_drive *d, const floppy_format **list, size_t count, uint8_t rate, bool any_rate)
{
    floppy_mode m = {0}, other;

    for(size_t j = 0; j < count && !m.format; j++)
        if(!mode_at(d, list[j], rate, any_rate, &m)) m.format = NULL;

    if(!m.format || !probe(d, &m, 0, 1)) return false;

    // The rate reads: the largest number of sectors of the formats at that rate that track 0 has, then the heads.
    uint8_t sectors = 0, below = 0xFF;

    while(!sectors)
    {
        floppy_mode next = {0};

        for(size_t j = 0; j < count; j++)
            if(list[j]->sectors < below && (!next.format || list[j]->sectors > next.format->sectors) &&
               mode_at(d, list[j], rate, any_rate, &other))
                next = other;

        if(!next.format) return false;

        below = next.format->sectors;

        if(probe(d, &next, 0, below)) sectors = below;
    }

    uint8_t heads = probe(d, &m, 1, 1) ? 2 : 1;

    for(uint8_t h = heads; h >= 1; h--)
        for(size_t j = 0; j < count; j++)
            if(list[j]->sectors == sectors && list[j]->heads == h && mode_at(d, list[j], rate, any_rate, &other))
            {
                d->mode = other;
                return true;
            }

    return false;
}

/** The XDF format of the disk, when XDF's view is on and its boot sector, 81h on cylinder 0, says it is one. */
static const xdf_format *detect_xdf(fdc_drive *d)
{
    if(!xdf_on || (d->type != FLOPPY_DRIVE_1200K && d->type != FLOPPY_DRIVE_1440K && d->type != FLOPPY_DRIVE_2880K))
        return NULL;

    // High density first, then extra-high density in the drives that take it.
    for(int pass = 0; pass < (d->type == FLOPPY_DRIVE_2880K ? 2 : 1); pass++)
    {
        uint8_t at = pass ? FLOPPY_RATE_1M_SHORT : FLOPPY_RATE_500K;

        if(raw_command(d, false, 0, 0, 0x81, 2, at, 1) != BLOCK_OK) continue;

        const xdf_format *f = xdf_format_of(buffer);

        // 5.25" XDF in 5.25" drives, 3.5" XDF in 3.5" ones, each at its own rate.
        if(f && f->rate == at && (f->sectors == 19) == (d->type == FLOPPY_DRIVE_1200K)) return f;
    }

    return NULL;
}

/** Finds the media's format, or leaves it unknown. */
static void detect(fdc_drive *d)
{
    const floppy_format *list[16];
    size_t               count    = floppy_drive_formats(d->type, list, 16);
    bool                 tried[4] = {false};
    floppy_mode          m;

    d->mode.format = NULL;
    xdf_cached     = -1;

    // An XDF disk is read through XDF's view, at its format's rate.
    if((d->xdf = detect_xdf(d)) != NULL)
    {
        floppy_mode_for(d->type, list[0], &d->mode);
        return;
    }

    for(size_t i = 0; i < count; i++)
    {
        if(!floppy_mode_for(d->type, list[i], &m) || tried[m.rate]) continue;

        tried[m.rate] = true;

        if(detect_at(d, list, count, m.rate, false)) return;
    }

    // Some drives and emulators record double-density disks at another rate than DOS's drives did, such as QEMU's
    // 1.2M drive its 320K and 160K disks at 250 kbit/s: the drive's formats at the other rates.
    for(uint8_t r = 0; r < 4; r++)
        if(!tried[r] && detect_at(d, list, count, r, true)) return;

    d->mode.format = NULL;
}

/** True when the disk change line is set even after stepping, which clears it when a disk is in. */
static bool no_disk(fdc_drive *d)
{
    if(!(inb(FDC_DIR) & DIR_CHANGE)) return false;

    // From track 0, so that the step to 1 is a real one; QEMU also ignores a seek while it holds a sector number past
    // the new disk's track, which a recalibration resets.
    recalibrate(d);
    seek(d, 1, 0);
    recalibrate(d);

    return inb(FDC_DIR) & DIR_CHANGE;
}

/** Looks at the drive again; the caller has begun. */
static block_status look(fdc_drive *d)
{
    block_device *device  = &d->device;
    bool          changed = (inb(FDC_DIR) & DIR_CHANGE) || d->look_again;

    if(!changed && device->media_present) return BLOCK_OK;

    d->look_again = false;

    if(no_disk(d))
    {
        if(device->media_present) device->generation++;

        device->media_present = false;
        device->sectors       = 0;
        d->mode.format        = NULL;
        d->xdf                = NULL;

        return BLOCK_NO_MEDIA;
    }

    device->generation++;
    device->media_present = true;
    detect(d);
    device->read_only = drive_status(d) & ST3_PROTECTED;
    device->sectors   = d->xdf ? xdf_total(d->xdf) : d->mode.format ? floppy_format_sectors(d->mode.format) : 0;

    if(d->xdf)
        klog("fdc", "%s: XDF %s disk%s", device->name, d->xdf->name, device->read_only ? ", write-protected" : "");
    else if(d->mode.format)
        klog("fdc", "%s: %uK disk%s", device->name, d->mode.format->kib, device->read_only ? ", write-protected" : "");
    else
        klog("fdc", "%s: a disk in a format not known", device->name);

    return changed ? BLOCK_MEDIA_CHANGED : BLOCK_OK;
}

static block_status check_media(block_device *device)
{
    fdc_drive *d = device->driver;

    if(busy) return BLOCK_OK;

    begin(d);

    block_status status = look(d);

    end(d);

    return status == BLOCK_MEDIA_CHANGED ? BLOCK_OK : status;
}

/** Loads logical cylinder @p cylinder of an XDF disk into the cache, from its sectors from 81h on. */
static block_status xdf_load(fdc_drive *d, uint8_t cylinder)
{
    const xdf_format *f   = d->xdf;
    uint32_t          per = 2u * f->sectors;

    if(xdf_cached == d->unit * 256 + cylinder) return BLOCK_OK;

    xdf_cached = -1;
    base_memset(xdf_cache, 0, per * 512);

    for(uint8_t head = 0; head < XDF_HEADS; head++)
    {
        xdf_sector sectors[XDF_MAX_TRACK];
        size_t     count = xdf_track_sectors(f, cylinder, head, sectors, XDF_MAX_TRACK);

        for(size_t i = 0; i < count; i++)
        {
            // The standard sectors are not in XDF's view.
            if(sectors[i].id < 0x81) continue;

            block_status status =
                raw_command(d, false, cylinder, head, sectors[i].id, sectors[i].size_code, f->rate, TRIES);

            if(status != BLOCK_OK) return status;

            // Its logical sectors, and the copies of them.
            for(uint32_t position = 0; position < per; position++)
            {
                xdf_place p;

                if(xdf_locate(f, cylinder * per + position, false, &p) && p.kind != XDF_NONE && p.head == head &&
                   p.id == sectors[i].id)
                    base_memcpy(xdf_cache + position * 512, buffer + p.offset, 512);
            }
        }
    }

    xdf_cached = d->unit * 256 + cylinder;
    return BLOCK_OK;
}

/** Writes the sector @p head, @p id of the cached cylinder from its logical sectors in the cache. */
static block_status xdf_store(fdc_drive *d, uint8_t cylinder, uint8_t head, uint8_t id, uint8_t size_code)
{
    const xdf_format *f   = d->xdf;
    uint32_t          per = 2u * f->sectors;

    for(uint32_t position = 0; position < per; position++)
    {
        xdf_place p;

        if(xdf_locate(f, cylinder * per + position, false, &p) && p.kind == XDF_SECTOR && p.head == head && p.id == id)
            base_memcpy(buffer + p.offset, xdf_cache + position * 512, 512);
    }

    return raw_command(d, true, cylinder, head, id, size_code, f->rate, TRIES);
}

/**
 * Reads or writes sectors of an XDF disk through XDF's view (D228), a logical cylinder at a time. Writes change the
 * sectors that hold the logical ones, whole, and never the second FAT's, read from the first, nor where there is none.
 */
static block_status xdf_submit(fdc_drive *d, const block_request *request)
{
    const xdf_format *f     = d->xdf;
    uint32_t          per   = 2u * f->sectors;
    bool              write = request->operation == BLOCK_WRITE;
    uint8_t          *data  = request->buffer;

    if(!xdf_cache && !(xdf_cache = kmalloc(2 * XDF_MAX_SECTORS * 512))) return BLOCK_ERROR;

    for(uint32_t done = 0; done < request->count;)
    {
        uint32_t lba      = (uint32_t)(request->sector + done);
        uint8_t  cylinder = (uint8_t)(lba / per);
        uint32_t first    = lba % per;
        uint32_t count    = request->count - done < per - first ? request->count - done : per - first;

        block_status status = xdf_load(d, cylinder);

        if(status != BLOCK_OK) return status;

        if(!write)
        {
            base_memcpy(data + (uint64_t)done * 512, xdf_cache + first * 512, count * 512);
            done += count;
            continue;
        }

        // The logical sectors written, then each sector that holds one of them, once.
        xdf_place touched[2 * XDF_MAX_SECTORS];
        size_t    sectors = 0;

        for(uint32_t i = 0; i < count; i++)
        {
            xdf_place p;

            if(!xdf_locate(f, lba + i, false, &p) || p.kind != XDF_SECTOR) continue;

            base_memcpy(xdf_cache + (first + i) * 512, data + (uint64_t)(done + i) * 512, 512);

            bool seen = false;

            for(size_t k = 0; k < sectors && !seen; k++) seen = touched[k].head == p.head && touched[k].id == p.id;

            if(!seen) touched[sectors++] = p;
        }

        for(size_t k = 0; k < sectors; k++)
        {
            status = xdf_store(d, cylinder, touched[k].head, touched[k].id, touched[k].size_code);

            if(status != BLOCK_OK)
            {
                xdf_cached = -1;
                return status;
            }
        }

        // The copies of what was written: the second FAT reads the first.
        xdf_cached = -1;
        done += count;
    }

    return BLOCK_OK;
}

static block_status submit(block_device *device, const block_request *request)
{
    fdc_drive *d = device->driver;

    if(request->operation == BLOCK_FLUSH) return BLOCK_OK;
    if(busy) return BLOCK_TIMEOUT;

    begin(d);

    // A disk changed since it was last looked at: nothing of the old one may reach it.
    block_status status = (inb(FDC_DIR) & DIR_CHANGE) || d->look_again ? look(d) : BLOCK_OK;

    if(status == BLOCK_OK && !d->mode.format) status = BLOCK_ERROR;

    if(status == BLOCK_OK && d->xdf)
    {
        status = xdf_submit(d, request);

        if(status != BLOCK_OK && (inb(FDC_DIR) & DIR_CHANGE) && look(d) == BLOCK_OK) status = BLOCK_MEDIA_CHANGED;

        if(status != BLOCK_OK)
            klog("fdc", "%s: XDF %s at %u failed: %s", device->name,
                 request->operation == BLOCK_WRITE ? "write" : "read", (uint32_t)request->sector,
                 block_status_text(status));

        end(d);
        return status;
    }

    const floppy_format *f     = d->mode.format;
    bool                 write = request->operation == BLOCK_WRITE;
    uint8_t             *data  = request->buffer;

    for(uint32_t done = 0; status == BLOCK_OK && done < request->count;)
    {
        uint8_t  cylinder, head, sector;
        uint32_t lba = (uint32_t)(request->sector + done);

        floppy_chs(f, lba, &cylinder, &head, &sector);

        // Up to the end of the cylinder, which the multitrack bit reaches.
        uint32_t left  = (uint32_t)(f->heads - head) * f->sectors - (sector - 1u);
        uint32_t count = request->count - done < left ? request->count - done : left;

        if(write) base_memcpy(buffer, data + (uint64_t)done * 512, count * 512);

        for(int attempt = 0; attempt < TRIES; attempt++)
        {
            status = transfer(d, (track_end){&d->mode, f->sectors, f->heads > 1}, write, cylinder, head, sector, count);

            if(status == BLOCK_OK || status == BLOCK_WRITE_PROTECTED) break;

            // A disk taken out in the middle is no error of the disk.
            if(inb(FDC_DIR) & DIR_CHANGE)
            {
                status = look(d);

                if(status == BLOCK_OK) status = BLOCK_MEDIA_CHANGED;

                break;
            }

            recalibrate(d);
        }

        if(status != BLOCK_OK)
        {
            klog("fdc", "%s: %s of %u sectors at %u failed: %s", device->name, write ? "write" : "read", count, lba,
                 block_status_text(status));
            break;
        }

        if(!write) base_memcpy(data + (uint64_t)done * 512, buffer, count * 512);

        done += count;
    }

    end(d);

    return status;
}

static block_status floppy_info(block_device *device, block_floppy_info *info)
{
    fdc_drive           *d = device->driver;
    const floppy_format *list[16];
    size_t               count = floppy_drive_formats(d->type, list, 16);

    base_memset(info, 0, sizeof(*info));
    info->drive_type = (uint8_t)d->type;
    info->drive_kib  = floppy_drive_kib(d->type);
    info->count      = (uint8_t)count;

    for(size_t i = 0; i < count; i++)
        info->formats[i] = (block_geometry){list[i]->cylinders, list[i]->heads, list[i]->sectors, 512};

    if(device->media_present && d->xdf)
        info->media = (block_geometry){XDF_CYLINDERS, XDF_HEADS, d->xdf->sectors, 512};
    else if(device->media_present && d->mode.format)
        info->media = (block_geometry){d->mode.format->cylinders, d->mode.format->heads, d->mode.format->sectors, 512};

    return BLOCK_OK;
}

static block_status format_track(block_device *device, const block_format_request *request)
{
    fdc_drive            *d = device->driver;
    const block_geometry *g = &request->geometry;
    const floppy_format  *f = g->sector_size == 512 && g->cylinders <= 0xFF
                                  ? floppy_format_shaped((uint8_t)g->cylinders, g->heads, g->sectors)
                                  : NULL;
    floppy_mode           m;

    if(!f || !floppy_mode_for(d->type, f, &m) || request->cylinder >= f->cylinders || request->head >= f->heads)
        return BLOCK_UNSUPPORTED;

    if(busy) return BLOCK_TIMEOUT;

    begin(d);

    bool         changed = inb(FDC_DIR) & DIR_CHANGE;
    block_status status  = changed && no_disk(d) ? BLOCK_NO_MEDIA : BLOCK_OK;

    if(status == BLOCK_OK && (drive_status(d) & ST3_PROTECTED)) status = BLOCK_WRITE_PROTECTED;

    // The disk takes the new format from its first track on.
    if(status == BLOCK_OK && (changed || d->mode.format != f || d->xdf || !device->media_present))
    {
        d->mode               = m;
        d->xdf                = NULL;
        xdf_cached            = -1;
        device->media_present = true;
        device->read_only     = false;
        device->sectors       = floppy_format_sectors(f);
        device->generation++;
    }

    uint8_t cylinder = (uint8_t)request->cylinder, head = request->head;

    for(int attempt = 0; status == BLOCK_OK && attempt < TRIES; attempt++)
    {
        set_rate(m.rate);

        if(!seek_to(d, &m, cylinder, head))
        {
            status = BLOCK_ERROR;
            recalibrate(d);
            continue;
        }

        size_t  sectors    = floppy_track_ids(f, cylinder, head, buffer);
        uint8_t command[6] = {
            CMD_FORMAT | CMD_MFM, (uint8_t)(head << 2 | d->unit), 2, (uint8_t)sectors, m.gap_format, FILL_BYTE};

        status = data_command(command, sizeof(command), true, (uint32_t)sectors * 4);

        if(status == BLOCK_OK || status == BLOCK_WRITE_PROTECTED) break;

        recalibrate(d);
    }

    // Verification reads the whole track back.
    if(status == BLOCK_OK && request->verify)
    {
        for(int attempt = 0; attempt < TRIES; attempt++)
            if((status = transfer(d, (track_end){&m, f->sectors, false}, false, cylinder, head, 1, f->sectors)) ==
               BLOCK_OK)
                break;
    }

    end(d);

    return status;
}

/** Begins a raw command, when no other runs: the disk is there, and for writing not protected. The caller ends. */
static block_status raw_begin(fdc_drive *d, bool write, uint8_t rate_wanted)
{
    begin(d);

    if((inb(FDC_DIR) & DIR_CHANGE) && no_disk(d)) return BLOCK_NO_MEDIA;

    if(write && (drive_status(d) & ST3_PROTECTED)) return BLOCK_WRITE_PROTECTED;

    set_rate(rate_wanted);
    return BLOCK_OK;
}

static block_status raw_sector(block_device *device, const block_raw_sector *request, bool write)
{
    fdc_drive *d     = device->driver;
    uint32_t   bytes = 128u << request->size_code;

    if(request->size_code > 7 || request->rate > FLOPPY_RATE_1M_SHORT) return BLOCK_UNSUPPORTED;
    if(busy) return BLOCK_TIMEOUT;

    block_status status = raw_begin(d, write, request->rate);

    if(status == BLOCK_OK)
    {
        if(write) base_memcpy(buffer, request->buffer, bytes);

        status = raw_command(d, write, request->cylinder, request->head, request->id, request->size_code, request->rate,
                             TRIES);
    }

    if(status == BLOCK_OK && !write) base_memcpy(request->buffer, buffer, bytes);

    if(write)
    {
        d->look_again = true;
        xdf_cached    = -1;
    }

    end(d);
    return status;
}

static block_status raw_format(block_device *device, const block_raw_format *request)
{
    fdc_drive *d = device->driver;

    if(!request->sectors || request->sectors > BLOCK_RAW_IDS || request->size_code > 7 ||
       request->rate > FLOPPY_RATE_1M_SHORT)
        return BLOCK_UNSUPPORTED;
    if(busy) return BLOCK_TIMEOUT;

    block_status status = raw_begin(d, true, request->rate);

    if(status == BLOCK_OK) base_memcpy(buffer, request->ids, request->sectors * 4u);

    uint8_t command[6] = {CMD_FORMAT | CMD_MFM, (uint8_t)(request->head << 2 | d->unit),
                          request->size_code,   request->sectors,
                          request->gap,         request->fill};

    for(int attempt = 0; status == BLOCK_OK && attempt < TRIES; attempt++)
    {
        if(!seek(d, request->cylinder, request->head))
            status = BLOCK_ERROR;
        else
            status = data_command(command, sizeof(command), true, request->sectors * 4u);

        if(status == BLOCK_OK || status == BLOCK_WRITE_PROTECTED) break;

        recalibrate(d);

        if(attempt + 1 < TRIES) status = BLOCK_OK;
    }

    // The disk's format may be another now.
    d->look_again = true;
    xdf_cached    = -1;

    end(d);
    return status;
}

static const block_operations operations = {.submit       = submit,
                                            .check_media  = check_media,
                                            .floppy_info  = floppy_info,
                                            .format_track = format_track,
                                            .raw_sector   = raw_sector,
                                            .raw_format   = raw_format};

static uint8_t cmos_read(uint8_t reg)
{
    outb(0x70, reg);
    return inb(0x71);
}

/** True when a drive answers on @p unit: it recalibrates to track 0. For controllers that CMOS does not describe. */
static bool drive_answers(uint8_t unit)
{
    fdc_drive probe_drive = {.unit = unit, .type = FLOPPY_DRIVE_1440K, .cylinder = -1};

    begin(&probe_drive);

    bool found = recalibrate(&probe_drive) && (drive_status(&probe_drive) & ST3_TRACK0);

    end(&probe_drive);

    return found;
}

/** DOS64_SYS_XDF (D228): XDF's view on (1) or off (0), or -1 to ask; returns the old setting. */
static int64_t sys_xdf(syscall_frame *frame)
{
    int64_t wanted = (int64_t)SYSCALL_ARG0(frame);
    bool    was    = xdf_on;

    if(wanted >= 0 && (wanted != 0) != xdf_on)
    {
        xdf_on     = wanted != 0;
        xdf_cached = -1;

        // The disks in the drives are looked at again, through the view or not.
        for(int unit = 0; unit < 2; unit++) drives[unit].look_again = true;

        klog("fdc", "XDF %s", xdf_on ? "on" : "off");
    }

    return was;
}

void fdc_init(void)
{
    // XDF.COM loads and unloads whether there is a controller or not, as on PC-DOS.
    syscall_register(DOS64_SYS_XDF, sys_xdf);

    acpi_floppy acpi;

    // ACPI lists the floppy controller as a PNP0700 device. Some firmware leaves floppy drives in CMOS register 10h on
    // machines without one: when the DSDT is there and lists none, there is no controller to probe.
    if(acpi_namespace() && !acpi_floppy_info(&acpi)) return;

    uint8_t types = cmos_read(0x10);

    if(inb(FDC_MSR) == 0xFF)
    {
        if(types) klog("fdc", "CMOS lists floppy drives, but no controller answers at 3F0h");

        return;
    }

    buffer_physical = pmm_alloc_constrained(BUFFER_SIZE / PAGE_SIZE, BUFFER_SIZE, 0x1000000);

    if(!buffer_physical)
    {
        klog("fdc", "no memory below 16 MiB for the DMA buffer");
        return;
    }

    buffer = phys_to_virt(buffer_physical);

    if(!irq_install_isa(6, interrupt))
    {
        klog("fdc", "IRQ 6 cannot be routed");
        return;
    }

    timer_on_tick(tick);

    if(!reset())
    {
        klog("fdc", "the controller at 3F0h does not answer");
        irq_remove_isa(6);
        return;
    }

    uint8_t command = CMD_VERSION;

    if(send(&command, 1)) receive(&version, 1);

    // Its configuration, now that the version says whether it takes CONFIGURE and PERPENDICULAR MODE.
    reset();

    klog("fdc", "controller at 3F0h, %s, drive types %02x in CMOS", version == 0x90 ? "82077AA" : "NEC 765", types);

    floppy_drive type[2] = {(floppy_drive)(types >> 4), (floppy_drive)(types & 0x0F)};

    // A controller that CMOS knows nothing of: the drives ACPI describes (_FDE, _FDI), else those that answer, as
    // 1.44M drives, the likeliest.
    if(!types && acpi_floppy_info(&acpi) && acpi.base == FDC_BASE)
        for(uint8_t unit = 0; unit < 2; unit++)
        {
            const aml_floppy_drive *a = &acpi.drives[unit];

            type[unit] = !a->present                       ? FLOPPY_DRIVE_NONE
                         : a->has_geometry && a->type <= 5 ? (floppy_drive)a->type
                                                           : FLOPPY_DRIVE_1440K;

            if(type[unit]) klog("fdc", "drive %u from ACPI: %s", unit, floppy_drive_name(type[unit]));
        }
    else if(!types)
        for(uint8_t unit = 0; unit < 2; unit++)
            type[unit] = drive_answers(unit) ? FLOPPY_DRIVE_1440K : FLOPPY_DRIVE_NONE;

    uint32_t count = 0;

    for(uint8_t unit = 0; unit < 2; unit++)
    {
        if(!floppy_drive_kib(type[unit])) continue;

        fdc_drive    *d = &drives[unit];
        block_device *b = &d->device;

        d->unit     = unit;
        d->type     = type[unit];
        d->cylinder = -1;

        base_snprintf(b->name, sizeof(b->name), "fd%u", count++);
        b->kind        = BLOCK_FLOPPY;
        b->sector_size = 512;
        b->removable   = true;
        b->operations  = &operations;
        b->driver      = d;

        klog("fdc", "%s: drive %u, %s", b->name, unit, floppy_drive_name(d->type));

        if(!block_register(b)) klog("fdc", "%s: too many block devices", b->name);
    }
}