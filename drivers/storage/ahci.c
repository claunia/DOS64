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
 * a while, then on each timer tick.
 */

#include <base/format.h>
#include <base/string.h>

#include "ahci.h"
#include "arch/cpu.h"
#include "arch/idt.h"
#include "block/block.h"
#include "bus/pci.h"
#include "core/kernel.h"
#include "core/log.h"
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

// Port registers, from 0x100 + port * 0x80
#define PORT_CLB  0x00
#define PORT_CLBU 0x04
#define PORT_FB   0x08
#define PORT_FBU  0x0C
#define PORT_IS   0x10
#define PORT_IE   0x14
#define PORT_CMD  0x18
#define PORT_TFD  0x20
#define PORT_SIG  0x24
#define PORT_SSTS 0x28
#define PORT_SERR 0x30
#define PORT_CI   0x38

#define CMD_ST  (1U << 0)
#define CMD_SUD (1U << 1)
#define CMD_POD (1U << 2)
#define CMD_FRE (1U << 4)
#define CMD_FR  (1U << 14)
#define CMD_CR  (1U << 15)

#define IS_TFES    (1U << 30)
#define IS_ERRORS  0x7DC00000U  ///< Task file, host bus, interface and overflow errors.
#define IE_DEFAULT (IS_ERRORS | 0x0000002FU)

#define TFD_ERR 0x01
#define TFD_DRQ 0x08
#define TFD_BSY 0x80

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
#define ATA_IDENTIFY_ATAPI 0xA1
#define ATA_PACKET         0xA0

#define BOUNCE_SIZE  (1024 * 1024)  ///< One physical region of a command, which takes up to 4 MiB.
#define BOUNCE_SMALL (64 * 1024)    ///< When there is no megabyte in a row below 4 GiB.
#define POLL_SPINS   20000          ///< Looks at a port without interrupts before waiting for a tick.
#define TIMEOUT_DISK 5000           ///< Milliseconds for a disk command.
#define TIMEOUT_CD   15000          ///< Milliseconds for a CD command, which may spin the disc up.

/** Command header in the command list. */
typedef struct
{
    uint16_t          flags;  ///< Bits 0-4 FIS length in dwords, 5 ATAPI, 6 write, 10 clear busy on R_OK.
    uint16_t          prdt_length;
    volatile uint32_t transferred;
    uint64_t          table;
    uint32_t          reserved[4];
} command_header;

/** Physical region descriptor. */
typedef struct
{
    uint64_t address;
    uint32_t reserved;
    uint32_t count;  ///< Bytes - 1 in bits 0-21; bit 31 interrupts on completion.
} prd;

typedef struct controller controller;

typedef struct port_state
{
    controller       *hba;
    uint32_t          number;
    volatile uint8_t *registers;
    uint8_t          *memory;  ///< The port's page: command list, received FIS, command table.
    uint64_t          memory_physical;
    uint8_t          *bounce;
    uint64_t          bounce_physical;
    uint32_t          bounce_size;
    bool              atapi;
    bool              lba48;
    uint8_t           identity[512];  ///< What IDENTIFY said, for DOS64_IOCTL_IDENTIFY.
    volatile uint32_t pending;        ///< Interrupt status bits the interrupt handler took from PORT_IS.
    block_device      device;
} port;

struct controller
{
    const pci_device  *pci;
    volatile uint8_t  *registers;
    uint32_t           index;
    bool               msi;
    uint32_t           ports_implemented;
    struct port_state *ports[32];
};

static controller controllers[MAX_CONTROLLERS];
static uint32_t   controller_count;
static uint32_t   disk_count;
static uint32_t   cd_count;

static uint32_t hba_read(controller *c, uint32_t reg) { return *(volatile uint32_t *)(c->registers + reg); }

static void hba_write(controller *c, uint32_t reg, uint32_t value)
{ *(volatile uint32_t *)(c->registers + reg) = value; }

static uint32_t port_read(port *p, uint32_t reg) { return *(volatile uint32_t *)(p->registers + reg); }

static void port_write(port *p, uint32_t reg, uint32_t value) { *(volatile uint32_t *)(p->registers + reg) = value; }

static command_header *header_of(port *p) { return (command_header *)p->memory; }

static uint8_t *table_of(port *p) { return p->memory + 2048; }

static uint64_t table_physical(port *p) { return p->memory_physical + 2048; }

/**
 * Halts until the next interrupt, a completion's or the timer's, without running deferred work as kernel_wait() does:
 * that work may write the disk buffers, which would start another command on a port while this one runs.
 */
static void halt_until_interrupt(void) { cpu_wait_for_interrupt(); }

/** Waits until (register & mask) == value, or @p milliseconds pass. */
static bool wait_for(volatile uint8_t *registers, uint32_t reg, uint32_t mask, uint32_t value, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while((*(volatile uint32_t *)(registers + reg) & mask) != value)
    {
        if(timer_ticks() >= until) return false;

        halt_until_interrupt();
    }

    return true;
}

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

/** A command for the port's single slot. */
typedef struct
{
    uint8_t        command;
    uint64_t       lba;
    uint16_t       count;
    uint8_t        features;
    const uint8_t *packet;  ///< 12-byte ATAPI command, or NULL.
    uint32_t       bytes;   ///< Data to move through the bounce buffer.
    bool           write;
    uint32_t       timeout;
} command;

/**
 * Runs a command in slot 0 and waits for it.
 * @return BLOCK_OK, BLOCK_TIMEOUT, or BLOCK_ERROR with the task file error register in @p error.
 */
static block_status execute(port *p, const command *cmd, uint8_t *error)
{
    command_header *h     = header_of(p);
    uint8_t        *table = table_of(p);
    uint8_t        *fis   = table;
    prd            *entry = (prd *)(table + 0x80);

    *error = 0;

    if(!wait_for(p->registers, PORT_TFD, TFD_BSY | TFD_DRQ, 0, cmd->timeout)) return BLOCK_TIMEOUT;

    base_memset(table, 0, 0x80 + sizeof(prd));

    fis[0]  = 0x27;  // Host to device register FIS
    fis[1]  = 0x80;  // Command
    fis[2]  = cmd->command;
    fis[3]  = cmd->features;
    fis[4]  = (uint8_t)cmd->lba;
    fis[5]  = (uint8_t)(cmd->lba >> 8);
    fis[6]  = (uint8_t)(cmd->lba >> 16);
    fis[7]  = 0x40;  // LBA mode
    fis[8]  = (uint8_t)(cmd->lba >> 24);
    fis[9]  = (uint8_t)(cmd->lba >> 32);
    fis[10] = (uint8_t)(cmd->lba >> 40);
    fis[12] = (uint8_t)cmd->count;
    fis[13] = (uint8_t)(cmd->count >> 8);

    if(cmd->packet) base_memcpy(table + 0x40, cmd->packet, 12);

    h->flags       = (uint16_t)(5 | (cmd->packet ? 1 << 5 : 0) | (cmd->write ? 1 << 6 : 0));
    h->prdt_length = cmd->bytes ? 1 : 0;
    h->transferred = 0;
    h->table       = table_physical(p);

    if(cmd->bytes)
    {
        entry->address = p->bounce_physical;
        entry->count   = (cmd->bytes - 1) | 1U << 31;
    }

    port_write(p, PORT_IS, 0xFFFFFFFF);
    p->pending = 0;
    port_write(p, PORT_CI, 1);

    uint64_t until = timer_ticks() + cmd->timeout;
    uint32_t spins = 0;

    for(;;)
    {
        // An error sets the task file error status, and the slot stays busy until a restart. The task file's own
        // error bit is no sign of one until the command ends: it still holds the last command's status before that.
        if((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) break;
        if(!(port_read(p, PORT_CI) & 1)) break;

        if(timer_ticks() >= until)
        {
            klog("ahci", "port %u: command %02x timed out", p->number, cmd->command);
            return BLOCK_TIMEOUT;
        }

        // Without an interrupt, a command that ends within microseconds would wait for the next tick, a millisecond
        // for each 64 KiB: look again for a while first.
        if(!p->hba->msi && spins < POLL_SPINS)
        {
            spins++;
            cpu_pause();
            continue;
        }

        // Checked again with interrupts off, so that the halt cannot miss the completion's interrupt.
        cpu_disable_interrupts();

        if(((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) || !(port_read(p, PORT_CI) & 1))
            cpu_enable_interrupts();
        else
            cpu_wait_for_interrupt();
    }

    uint32_t tfd = port_read(p, PORT_TFD);

    if(((port_read(p, PORT_IS) | p->pending) & IS_ERRORS) || (tfd & TFD_ERR))
    {
        *error = (uint8_t)(tfd >> 8);

        // Restart the port's command engine so the next command can run.
        port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_ST);
        wait_for(p->registers, PORT_CMD, CMD_CR, 0, 500);
        port_write(p, PORT_SERR, 0xFFFFFFFF);
        port_write(p, PORT_IS, 0xFFFFFFFF);
        port_write(p, PORT_CMD, port_read(p, PORT_CMD) | CMD_ST);

        return BLOCK_ERROR;
    }

    return BLOCK_OK;
}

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

        block_status status = execute(p, &cmd, &error);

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
        command cmd = {.command = p->lba48 ? ATA_FLUSH_EXT : ATA_FLUSH, .timeout = TIMEOUT_DISK * 6};

        return execute(p, &cmd, &error);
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
        .command = ATA_SMART, .features = 0xD0, .lba = 0xC24F00, .count = 1, .bytes = 512, .timeout = TIMEOUT_DISK};
    block_status status = execute(p, &cmd, &error);

    if(status != BLOCK_OK) return status;

    base_memcpy(out->data, p->bounce, sizeof(out->data));
    out->kind = DOS64_IDENTITY_ATA;

    // The thresholds, an obsolete command that drives still answer, or not.
    cmd.features = 0xD1;

    if(execute(p, &cmd, &error) == BLOCK_OK)
    {
        base_memcpy(out->thresholds, p->bounce, sizeof(out->thresholds));
        out->thresholds_valid = 1;
    }

    return BLOCK_OK;
}

static const block_operations disk_operations = {.submit = disk_submit, .identify = port_identify, .smart = port_smart};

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

    block_status status = execute(p, &cmd, &error);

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
                      .timeout  = request->timeout ? request->timeout : TIMEOUT_CD};

    request->transferred = 0;
    request->status      = 0;
    base_memset(request->sense, 0, sizeof(request->sense));

    block_status status = execute(p, &cmd, &ignored);

    if(status == BLOCK_TIMEOUT) return status;

    if(status != BLOCK_OK)
    {
        uint8_t sense[12] = {SCSI_REQUEST_SENSE, 0, 0, 0, sizeof(request->sense)};

        request->status = 2;  // Check condition

        if(packet(p, sense, sizeof(request->sense), &ignored) == BLOCK_OK)
            base_memcpy(request->sense, p->bounce, sizeof(request->sense));

        return BLOCK_ERROR;
    }

    request->transferred = header_of(p)->transferred;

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

    if(!wait_for(p->registers, PORT_CMD, CMD_CR, 0, 500)) return false;

    port_write(p, PORT_CMD, port_read(p, PORT_CMD) & ~CMD_FRE);

    return wait_for(p->registers, PORT_CMD, CMD_FR, 0, 500);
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
    wait_for(p->registers, PORT_TFD, TFD_BSY, 0, 1000);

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
    command identify = {.command = p->atapi ? ATA_IDENTIFY_ATAPI : ATA_IDENTIFY, .bytes = 512, .timeout = TIMEOUT_DISK};

    if(execute(p, &identify, &error) != BLOCK_OK)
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
        wait_for(c->registers, HBA_BOHC, BOHC_BOS, 0, 25);

        if(hba_read(c, HBA_BOHC) & BOHC_BB) wait_for(c->registers, HBA_BOHC, BOHC_BOS, 0, 2000);
    }

    hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_AE);
    hba_write(c, HBA_GHC, hba_read(c, HBA_GHC) | GHC_HR);
    wait_for(c->registers, HBA_GHC, GHC_HR, 0, 1000);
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