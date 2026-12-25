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
 * @file ahci.c
 * @brief AHCI SATA controllers: hard disks and ATAPI CD/DVD drives.
 *
 * Each port uses one command slot, since the system does one thing at a time, and one page holding its command list,
 * received FIS area and command table. Data moves through a bounce buffer of 1 MiB below 4 GiB, or of 64 KiB when
 * memory is short, so any caller buffer works whatever its alignment and wherever it is, and a megabyte is one
 * command. Completion is signalled by MSI when the controller has it, and otherwise found by looking at the port for
 * a while, then on each timer tick. A port's command engine, which runs a command and handles its failure, is in
 * ahci_port.c.
 */

#include <base/format.h>
#include <base/string.h>

#include "ahci.h"
#include "ahci_port.h"
#include "arch/cpu.h"
#include "arch/idt.h"
#include "block/block.h"
#include "bus/pci.h"
#include "core/kernel.h"
#include "core/log.h"
#include "dev/hpet.h"
#include "dev/timer.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"

#define MAX_CONTROLLERS 4
#define VECTOR_BASE     0x50  ///< MSI vectors, one per controller.

// HBA registers
#define HBA_CAP  0x00
#define HBA_GHC  0x04
#define HBA_IS   0x08
#define HBA_PI   0x0C
#define HBA_VS   0x10
#define HBA_CAP2 0x24
#define HBA_BOHC 0x28

#define CAP_S64A (1U << 31)
#define GHC_HR   (1U << 0)
#define GHC_IE   (1U << 1)
#define GHC_AE   (1U << 31)
#define CAP2_BOH (1U << 0)
#define BOHC_BOS (1U << 0)
#define BOHC_OOS (1U << 1)
#define BOHC_BB  (1U << 4)

#define SIG_ATA   0x00000101U
#define SIG_ATAPI 0xEB140101U

// ATA commands
#define ATA_READ_DMA       0xC8
#define ATA_READ_DMA_EXT   0x25
#define ATA_WRITE_DMA      0xCA
#define ATA_WRITE_DMA_EXT  0x35
#define ATA_FLUSH          0xE7
#define ATA_FLUSH_EXT      0xEA
#define ATA_IDENTIFY       0xEC
#define ATA_SMART          0xB0
#define ATA_STANDBY_NOW    0xE0  ///< STANDBY IMMEDIATE.
#define ATA_IDENTIFY_ATAPI 0xA1
#define ATA_PACKET         0xA0

#define BOUNCE_SIZE      (1024 * 1024)  ///< One physical region of a command, which takes up to 4 MiB.
#define BOUNCE_SMALL     (64 * 1024)    ///< When there is no megabyte in a row below 4 GiB.
#define TIMEOUT_DISK     30000  ///< Milliseconds for a disk's reads, writes and flushes, as other systems give them.
#define TIMEOUT_IDENTIFY 10000  ///< Milliseconds for IDENTIFY and SMART, which a disk spinning up may hold.
#define TIMEOUT_CD       30000  ///< Milliseconds for a CD command, which may spin the disc up.

typedef struct controller controller;

typedef ahci_port port;

struct controller
{
    const pci_device *pci;
    volatile uint8_t *registers;
    uint32_t          index;
    bool              msi;
    uint32_t          ports_implemented;
    port             *ports[32];
};

static controller controllers[MAX_CONTROLLERS];
static uint32_t   controller_count;
static uint32_t   disk_count;
static uint32_t   cd_count;

static uint32_t hba_read(controller *c, uint32_t reg) { return *(volatile uint32_t *)(c->registers + reg); }

static void hba_write(controller *c, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(c->registers + reg) = value; }

static uint32_t port_read(port *p, uint32_t reg) { return ahci_read(p->registers, reg); }

static void port_write(port *p, uint32_t reg, uint32_t value) { ahci_write(p->registers, reg, value); }

uint32_t ahci_read(volatile uint8_t *registers, uint32_t reg) { return *(volatile uint32_t *)(registers + reg); }

void ahci_write(volatile uint8_t *registers, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(registers + reg) = value; }

/**
 * The HPET's count, which goes on in a virtual machine whose ticks come late or not at all while its host is busy; the
 * ticks only without one, which lose time but never gain it, so a timeout is then longer, never shorter.
 */
uint64_t ahci_milliseconds(void) { return hpet_available() ? hpet_microseconds() / 1000 : timer_ticks(); }

void ahci_pause(void) { cpu_pause(); }

void ahci_interrupts_off(void) { cpu_disable_interrupts(); }

void ahci_interrupts_on(void) { cpu_enable_interrupts(); }

/**
 * Halts until the next interrupt, a completion's or the timer's, without running deferred work as kernel_wait() does:
 * that work may write the disk buffers, which would start another command on a port while this one runs.
 */
void ahci_halt(void) { cpu_wait_for_interrupt(); }

static void interrupt(interrupt_frame *frame)
{
    controller *c       = &controllers[frame->vector - VECTOR_BASE];
    uint32_t    pending = hba_read(c, HBA_IS);

    for(uint32_t i = 0; i < 32; i++)
        if(pending & (1U << i))
        {
            volatile uint8_t *pr     = c->registers + 0x100 + i * 0x80;
            uint32_t          status = *(volatile uint32_t *)(pr + PORT_IS);

            *(volatile uint32_t *)(pr + PORT_IS) = status;

            // Keep what was cleared, so the waiting command sees errors.
            if(c->ports[i]) c->ports[i]->pending |= status;
        }

    hba_write(c, HBA_IS, pending);
}

typedef ahci_command command;

static block_status disk_transfer(port *p, const block_request *request)
{
    uint32_t sector_size = p->device.sector_size;
    uint32_t per_command = p->bounce_size / sector_size;
    uint8_t *buffer      = request->buffer;
    bool     write       = request->operation == BLOCK_WRITE;

    // The sector count has 16 bits, and 8 without 48-bit addresses; zero would stand for the most.
    if(per_command > (p->lba48 ? 65535u : 255u)) per_command = p->lba48 ? 65535 : 255;

    for(uint32_t done = 0; done < request->count;)
    {
        uint32_t count = request->count - done;

        if(count > per_command) count = per_command;

        uint32_t bytes = count * sector_size;
        uint8_t  error;
        command  cmd = {.lba     = request->sector + done,
                        .count   = (uint16_t)count,
                        .bytes   = bytes,
                        .write   = write,
                        .timeout = TIMEOUT_DISK};

        if(p->lba48)
            cmd.command = write ? ATA_WRITE_DMA_EXT : ATA_READ_DMA_EXT;
        else
            cmd.command = write ? ATA_WRITE_DMA : ATA_READ_DMA;

        if(write) base_memcpy(p->bounce, buffer + (uint64_t)done * sector_size, bytes);

        block_status status = ahci_execute(p, &cmd, &error);

        if(status != BLOCK_OK)
        {
            klog("ahci", "%s: %s of %u sectors at %llu failed, error %02x", p->device.name, write ? "write" : "read",
                 count, (unsigned long long)cmd.lba, error);
            return status;
        }

        if(!write) base_memcpy(buffer + (uint64_t)done * sector_size, p->bounce, bytes);

        done += count;
    }

    return BLOCK_OK;
}

static block_status disk_submit(block_device *device, const block_request *request)
{
    port *p = device->driver;

    if(request->operation == BLOCK_FLUSH)
    {
        uint8_t error;
        command cmd = {.command = p->lba48 ? ATA_FLUSH_EXT : ATA_FLUSH, .timeout = TIMEOUT_DISK};

        return ahci_execute(p, &cmd, &error);
    }

    return disk_transfer(p, request);
}

/** DOS64_IOCTL_IDENTIFY (D203): IDENTIFY's data, from when the port started. */
static block_status port_identify(block_device *device, dos64_disk_identity *out)
{
    port *p = device->driver;

    base_memcpy(out->identify, p->identity, sizeof(p->identity));
    out->length = sizeof(p->identity);
    out->kind   = p->atapi ? DOS64_IDENTITY_ATAPI : DOS64_IDENTITY_ATA;
    return BLOCK_OK;
}

/** DOS64_IOCTL_SMART (D203): SMART READ DATA and its thresholds, read now, for a disk whose SMART is on. */
static block_status port_smart(block_device *device, dos64_disk_smart *out)
{
    port           *p  = device->driver;
    const uint16_t *id = (const uint16_t *)p->identity;

    if(p->atapi || !(id[82] & 1) || !(id[85] & 1)) return BLOCK_UNSUPPORTED;

    // SMART's commands take the signature 0xC24F in LBA bits 8 to 23.
    uint8_t error;
    command cmd = {
        .command = ATA_SMART, .features = 0xD0, .lba = 0xC24F00, .count = 1, .bytes = 512, .timeout = TIMEOUT_IDENTIFY};
    block_status status = ahci_execute(p, &cmd, &error);

    if(status != BLOCK_OK) return status;

    base_memcpy(out->data, p->bounce, sizeof(out->data));
    out->kind = DOS64_IDENTITY_ATA;

    // The thresholds, an obsolete command that drives still answer, or not.
    cmd.features = 0xD1;

    if(ahci_execute(p, &cmd, &error) == BLOCK_OK)
    {
        base_memcpy(out->thresholds, p->bounce, sizeof(out->thresholds));
        out->thresholds_valid = 1;
    }

    return BLOCK_OK;
}

/** The power timers' standby (D406): STANDBY IMMEDIATE stops the motor; the next read or write starts it again. */
static block_status port_standby(block_device *device)
{
    port   *p = device->driver;
    uint8_t error;
    command cmd = {.command = ATA_STANDBY_NOW, .timeout = TIMEOUT_DISK};

    return ahci_execute(p, &cmd, &error);
}

static const block_operations disk_operations = {
    .submit = disk_submit, .identify = port_identify, .smart = port_smart, .standby = port_standby};

// ATAPI (SCSI) commands
#define SCSI_TEST_UNIT_READY 0x00
#define SCSI_REQUEST_SENSE   0x03
#define SCSI_READ_CAPACITY   0x25
#define SCSI_READ_10         0x28
#define SCSI_READ_TOC        0x43

#define SENSE_NOT_READY        0x02
#define SENSE_UNIT_ATTENTION   0x06
#define ASC_MEDIUM_NOT_PRESENT 0x3A

static uint32_t big_endian32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/** Sends an ATAPI command that reads @p bytes into the bounce buffer. */
static block_status packet(port *p, const uint8_t cdb[12], uint32_t bytes, uint8_t *sense_key)
{
    uint8_t error;
    command cmd = {.command  = ATA_PACKET,
                   .features = bytes ? 1 : 0,                    // DMA
                   .lba      = (uint64_t)(bytes & 0xFFFF) << 8,  // Byte count limit, for PIO devices
                   .packet   = cdb,
                   .bytes    = bytes,
                   .timeout  = TIMEOUT_CD};

    block_status status = ahci_execute(p, &cmd, &error);

    *sense_key = error >> 4;

    return status;
}

/** Asks the drive why the last command failed. */
static void request_sense(port *p, uint8_t *key, uint8_t *asc)
{
    uint8_t cdb[12] = {SCSI_REQUEST_SENSE, 0, 0, 0, 18};
    uint8_t ignored;

    *key = 0;
    *asc = 0;

    if(packet(p, cdb, 18, &ignored) == BLOCK_OK)
    {
        *key = p->bounce[2] & 0x0F;
        *asc = p->bounce[12];
    }
}

/** Turns a failed ATAPI command into a block status, noticing changed and missing discs. */
static block_status atapi_failure(port *p)
{
    uint8_t key, asc;

    request_sense(p, &key, &asc);

    if(key == SENSE_UNIT_ATTENTION)
    {
        p->device.generation++;
        return BLOCK_MEDIA_CHANGED;
    }

    if(key == SENSE_NOT_READY && asc == ASC_MEDIUM_NOT_PRESENT)
    {
        p->device.media_present = false;
        p->device.sectors       = 0;
        return BLOCK_NO_MEDIA;
    }

    return BLOCK_ERROR;
}

/** Checks the disc and reads its capacity. */
static block_status cd_check_media(block_device *device)
{
    port   *p = device->driver;
    uint8_t key;

    for(int attempt = 0; attempt < 3; attempt++)
    {
        uint8_t      ready[12] = {SCSI_TEST_UNIT_READY};
        block_status status    = packet(p, ready, 0, &key);

        if(status == BLOCK_OK) break;

        status = atapi_failure(p);

        // A drive tells of the eject once, as no disc, before it tells of the new one: it is asked again.
        if(status == BLOCK_NO_MEDIA && attempt == 0) continue;

        if(status != BLOCK_MEDIA_CHANGED) return status;
    }

    uint8_t capacity[12] = {SCSI_READ_CAPACITY};

    if(packet(p, capacity, 8, &key) != BLOCK_OK) return atapi_failure(p);

    uint32_t block_size = big_endian32(p->bounce + 4);

    if(!device->media_present) device->generation++;

    // Data is read in 2048-byte sectors whatever block size the drive reports for the disc.
    if(block_size != 2048) klog("ahci", "%s: disc reports %u-byte blocks", device->name, block_size);

    device->media_present = true;
    device->sectors       = (uint64_t)big_endian32(p->bounce) + 1;
    device->sector_size   = 2048;

    return BLOCK_OK;
}

/** Lists the disc's tracks in the log. */
static void cd_log_toc(port *p)
{
    uint8_t cdb[12] = {SCSI_READ_TOC, 0, 0, 0, 0, 0, 0, 0x03, 0x24};  // Format 0, LBA addresses, 804 bytes
    uint8_t key;

    if(packet(p, cdb, 804, &key) != BLOCK_OK) return;

    uint8_t first = p->bounce[2], last = p->bounce[3];

    for(uint32_t i = 0; i <= (uint32_t)(last - first) && i < 99; i++)
    {
        const uint8_t *track = p->bounce + 4 + i * 8;

        klog("ahci", "%s: track %u, %s, starts at %u", p->device.name, track[2], track[1] & 4 ? "data" : "audio",
             big_endian32(track + 4));
    }
}

static block_status cd_submit(block_device *device, const block_request *request)
{
    port *p = device->driver;

    if(request->operation == BLOCK_FLUSH) return BLOCK_OK;
    if(request->operation == BLOCK_WRITE) return BLOCK_WRITE_PROTECTED;

    uint32_t per_command = BOUNCE_SMALL / 2048;  // What CD drives are known to take.
    uint8_t *buffer      = request->buffer;

    for(uint32_t done = 0; done < request->count;)
    {
        uint32_t count = request->count - done;

        if(count > per_command) count = per_command;

        uint32_t lba     = (uint32_t)(request->sector + done);
        uint8_t  cdb[12] = {SCSI_READ_10, 0, (uint8_t)(lba >> 24),  (uint8_t)(lba >> 16), (uint8_t)(lba >> 8),
                            (uint8_t)lba, 0, (uint8_t)(count >> 8), (uint8_t)count};
        uint8_t  key;

        if(packet(p, cdb, count * 2048, &key) != BLOCK_OK)
        {
            block_status status = atapi_failure(p);

            // A changed disc, or one the drive has just told was ejected: take the new one's size and report the
            // change, as the caller reads it again; a drive that has no disc says so.
            if(status == BLOCK_MEDIA_CHANGED || status == BLOCK_NO_MEDIA)
                return cd_check_media(device) == BLOCK_OK ? BLOCK_MEDIA_CHANGED : status;

            return status;
        }

        base_memcpy(buffer + (uint64_t)done * 2048, p->bounce, count * 2048);
        done += count;
    }

    return BLOCK_OK;
}

/** Passes a SCSI command through to the drive: ATAPI takes 12-byte commands, and data through the bounce buffer. */
static block_status cd_scsi(block_device *device, block_scsi_request *request)
{
    port   *p       = device->driver;
    uint8_t cdb[12] = {0};
    bool    moves   = request->direction != BLOCK_SCSI_NONE && request->length;
    uint8_t ignored;

    if(request->cdb_length > sizeof(cdb) || request->length > p->bounce_size) return BLOCK_UNSUPPORTED;

    base_memcpy(cdb, request->cdb, request->cdb_length);

    if(moves && request->direction == BLOCK_SCSI_OUT) base_memcpy(p->bounce, request->buffer, request->length);

    uint32_t bytes = moves ? request->length : 0;
    command  cmd   = {.command  = ATA_PACKET,
                      .features = bytes ? 1 : 0,  // DMA
                      .lba      = (uint64_t)(bytes & 0xFFFF) << 8,
                      .packet   = cdb,
                      .bytes    = bytes,
                      .write    = request->direction == BLOCK_SCSI_OUT,
                      .timeout  = request->timeout ? request->timeout : TIMEOUT_CD,
                      .once     = true};

    request->transferred = 0;
    request->status      = 0;
    base_memset(request->sense, 0, sizeof(request->sense));

    block_status status = ahci_execute(p, &cmd, &ignored);

    if(status == BLOCK_TIMEOUT) return status;

    if(status != BLOCK_OK)
    {
        uint8_t sense[12] = {SCSI_REQUEST_SENSE, 0, 0, 0, sizeof(request->sense)};

        request->status = 2;  // Check condition

        if(packet(p, sense, sizeof(request->sense), &ignored) == BLOCK_OK)
            base_memcpy(request->sense, p->bounce, sizeof(request->sense));

        return BLOCK_ERROR;
    }

    request->transferred = ahci_transferred(p);

    if(request->transferred > bytes) request->transferred = bytes;

    if(moves && request->direction == BLOCK_SCSI_IN) base_memcpy(request->buffer, p->bounce, request->transferred);

    return BLOCK_OK;
}

static const block_operations cd_operations = {
    .submit = cd_submit, .check_media = cd_check_media, .scsi = cd_scsi, .identify = port_identify};

/** Copies an ATA string (byte-swapped words), trimming trailing spaces. */
static void ata_string(const uint16_t *words, uint32_t count, char *out)
{
    uint32_t n = 0;

    for(uint32_t i = 0; i < count; i++)
    {
        out[n++] = (char)(words[i] >> 8);
        out[n++] = (char)words[i];
    }

    while(n && out[n - 1] == ' ') n--;

    out[n] = '\0';
}

/** Stops the port's command engine and receive FIS so its memory can be changed. */
static bool stop_port(port *p)
{
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_ST);

    if(!ahci_wait(p->registers, PORT_CMD, CMD_CR, 0, 500)) return false;

    port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_FRE);

    return ahci_wait(p->registers, PORT_CMD, CMD_FR, 0, 500);
}

static bool start_port(port *p)
{
    uint64_t page = pmm_alloc_constrained(
        1, PAGE_SIZE, p->hba->registers && !(hba_read(p->hba, HBA_CAP) & CAP_S64A) ? 0x100000000ULL : 0);
    uint64_t bounce = pmm_alloc_constrained(BOUNCE_SIZE / PAGE_SIZE, PAGE_SIZE, 0x100000000ULL);

    p->bounce_size = BOUNCE_SIZE;

    if(!bounce)
    {
        bounce         = pmm_alloc_constrained(BOUNCE_SMALL / PAGE_SIZE, PAGE_SIZE, 0x100000000ULL);
        p->bounce_size = BOUNCE_SMALL;
    }

    if(!page || !bounce || !stop_port(p)) return false;

    p->memory          = phys_to_virt(page);
    p->memory_physical = page;
    p->bounce          = phys_to_virt(bounce);
    p->bounce_physical = bounce;
    base_memset(p->memory, 0, PAGE_SIZE);

    port_write(p, PORT_CLB, (uint32_t)page);
    port_write(p, PORT_CLBU, (uint32_t)(page >> 32));
    port_write(p, PORT_FB, (uint32_t)(page + 1024));
    port_write(p, PORT_FBU, (uint32_t)((page + 1024) >> 32));
    port_write(p, PORT_SERR, 0xFFFFFFFF);
    port_write(p, PORT_IS, 0xFFFFFFFF);
    port_write(p, PORT_IE, p->hba->msi ? IE_DEFAULT : 0);
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_FRE | CMD_SUD | CMD_POD);
    port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_ST);

    return true;
}

/** Identifies the device on a port and registers it. */
static void probe_port(controller *c, uint32_t number)
{
    port *p = kzalloc(sizeof(*p));

    if(!p) return;

    p->hba           = c;
    p->number        = number;
    p->interrupts    = c->msi;
    p->registers     = c->registers + 0x100 + number * 0x80;
    c->ports[number] = p;

    uint32_t ssts = port_read(p, PORT_SSTS);

    // A device present (DET 3) and the interface active (IPM 1).
    if((ssts & 0x0F) != 3 || ((ssts >> 8) & 0x0F) != 1)
    {
        c->ports[number] = NULL;
        kfree(p);
        return;
    }

    if(!start_port(p))
    {
        klog("ahci", "port %u: cannot start", number);
        c->ports[number] = NULL;
        kfree(p);
        return;
    }

    // The signature arrives with the device's first register FIS, once receiving FISes is enabled.
    ahci_wait(p->registers, PORT_TFD, TFD_BSY, 0, 1000);

    uint32_t signature = port_read(p, PORT_SIG);

    p->atapi = signature == SIG_ATAPI;

    if(signature != SIG_ATA && !p->atapi)
    {
        klog("ahci", "port %u: unknown device signature %08x", number, signature);
        stop_port(p);
        c->ports[number] = NULL;
        kfree(p);
        return;
    }

    uint8_t error;
    command identify = {
        .command = p->atapi ? ATA_IDENTIFY_ATAPI : ATA_IDENTIFY, .bytes = 512, .timeout = TIMEOUT_IDENTIFY};

    if(ahci_execute(p, &identify, &error) != BLOCK_OK)
    {
        klog("ahci", "port %u: IDENTIFY failed, error %02x", number, error);
        c->ports[number] = NULL;
        kfree(p);
        return;
    }

    base_memcpy(p->identity, p->bounce, sizeof(p->identity));

    const uint16_t *id = (const uint16_t *)p->bounce;
    char            model[41];

    ata_string(id + 27, 20, model);

    block_device *d = &p->device;

    d->driver        = p;
    d->media_present = true;

    if(p->atapi)
    {
        base_snprintf(d->name, sizeof(d->name), "cd%u", cd_count++);
        d->kind        = BLOCK_CDROM;
        d->removable   = true;
        d->read_only   = true;
        d->sector_size = 2048;
        klog("ahci", "port %u: %s, ATAPI \"%s\"", number, d->name, model);
    }
    else
    {
        base_snprintf(d->name, sizeof(d->name), "hd%u", disk_count++);
        d->kind      = BLOCK_DISK;
        d->removable = id[0] & 0x80;
        p->lba48     = id[83] & (1 << 10);

        if(p->lba48)
            d->sectors =
                (uint64_t)id[100] | (uint64_t)id[101] << 16 | (uint64_t)id[102] << 32 | (uint64_t)id[103] << 48;
        else
            d->sectors = (uint64_t)id[60] | (uint64_t)id[61] << 16;

        d->sector_size = 512;

        if((id[106] & 0xC000) == 0x4000 && (id[106] & (1 << 12)))
            d->sector_size = ((uint32_t)id[117] | (uint32_t)id[118] << 16) * 2;

        klog("ahci", "port %u: %s, \"%s\", %llu sectors of %u bytes (%llu MiB)", number, d->name, model,
             (unsigned long long)d->sectors, d->sector_size, (unsigned long long)(d->sectors * d->sector_size >> 20));
    }

    d->operations = p->atapi ? &cd_operations : &disk_operations;

    if(p->atapi)
    {
        block_status media = cd_check_media(d);

        if(media == BLOCK_OK)
        {
            klog("ahci", "%s: disc of %llu sectors (%llu MiB)", d->name, (unsigned long long)d->sectors,
                 (unsigned long long)(d->sectors * 2048 >> 20));
            cd_log_toc(p);
        }
        else
            klog("ahci", "%s: %s", d->name, block_status_text(media));
    }

    if(!block_register(d)) klog("ahci", "%s: too many block devices", d->name);
}

static void init_controller(const pci_device *pci)
{
    pci_bar bar;

    if(controller_count == MAX_CONTROLLERS || !pci_read_bar(pci, 5, &bar) || bar.io) return;

    controller *c = &controllers[controller_count];

    c->pci       = pci;
    c->index     = controller_count;
    c->registers = vmm_map_device(bar.address, bar.size, VMM_WRITE | VMM_UNCACHED);

    if(!c->registers) return;

    controller_count++;
    pci_enable(pci);

    // Take the controller from the firmware if it offers the BIOS/OS handoff.
    if(hba_read(c, HBA_CAP2) & CAP2_BOH)
    {
        hba_write(c, HBA_BOHC, hba_read(c, HBA_BOHC) | BOHC_OOS);
        ahci_wait(c->registers, HBA_BOHC, BOHC_BOS, 0, 25);

        if(hba_read(c, HBA_BOHC) & BOHC_BB) ahci_wait(c->registers, HBA_BOHC, BOHC_BOS, 0, 2000);
    }

    hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_AE);
    hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_HR);
    ahci_wait(c->registers, HBA_GHC, GHC_HR, 0, 1000);
    hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_AE);

    c->ports_implemented = hba_read(c, HBA_PI);
    c->msi               = pci_enable_msi(pci, (uint8_t)(VECTOR_BASE + c->index));

    if(c->msi)
    {
        idt_set_handler((uint8_t)(VECTOR_BASE + c->index), interrupt);
        hba_write(c, HBA_IS, 0xFFFFFFFF);
        hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_IE);
    }

    uint32_t version = hba_read(c, HBA_VS);

    klog("ahci", "controller %02x:%02x.%u, AHCI %u.%u, %u ports, %s", pci->bus, pci->device, pci->function,
         version >> 16, (version >> 8) & 0xFF, (hba_read(c, HBA_CAP) & 0x1F) + 1, c->msi ? "MSI" : "polled");

    // Ports take a moment to bring their links up after the reset.
    timer_sleep(20);

    for(uint32_t i = 0; i < 32; i++)
        if(c->ports_implemented & (1U << i)) probe_port(c, i);
}

void ahci_init(void)
{
    const pci_device *pci;

    for(uint32_t i = 0; (pci = pci_find_class(0x01, 0x06, 0x01, i)); i++) init_controller(pci);
}