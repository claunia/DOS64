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
 * @file nvme.c
 * @brief NVM Express controllers: each namespace is a disk.
 *
 * Each controller has its admin queue pair and one I/O queue pair, every queue one page, and runs one transfer at a
 * time, since the system does one thing at a time; a transfer's megabyte goes as several commands at once when the
 * controller takes less in one. Data moves through a physically contiguous bounce buffer of up to 1 MiB, each
 * command's part of it described by PRP entries and, past two pages, by a PRP list made once for it: any caller
 * buffer works, whatever its alignment and wherever it is. Completions are signalled by MSI-X, or MSI, on one vector
 * per controller; without either they are found by polling on each timer tick. Namespaces are named nvme<c>n<id>,
 * as nvme0n1, and their partitions get drive letters like those of any other disk.
 */

#include <base/format.h>
#include <base/string.h>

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
#include "nvme.h"

#define MAX_CONTROLLERS 4
#define VECTOR_BASE     0x60  ///< MSI-X or MSI vectors, one per controller, from NVMe's 0x60-0x6F (D067).

// Controller registers
#define REG_CAP     0x00
#define REG_VS      0x08
#define REG_CC      0x14
#define REG_CSTS    0x1C
#define REG_AQA     0x24
#define REG_ASQ     0x28
#define REG_ACQ     0x30
#define REG_SQ0TDBL 0x1000

#define CC_EN          (1U << 0)
#define CC_SHN_NORMAL  (1U << 14)
#define CC_IOSQES      (6U << 16)  ///< 64-byte submission entries.
#define CC_IOCQES      (4U << 20)  ///< 16-byte completion entries.
#define CSTS_RDY       (1U << 0)
#define CSTS_CFS       (1U << 1)
#define CSTS_SHST_MASK (3U << 2)
#define CSTS_SHST_DONE (2U << 2)

// Admin commands
#define ADMIN_CREATE_SQ    0x01
#define ADMIN_CREATE_CQ    0x05
#define ADMIN_IDENTIFY     0x06
#define ADMIN_GET_LOG_PAGE 0x02
#define ADMIN_SET_FEATURES 0x09

#define FEATURE_QUEUES 0x07

#define IDENTIFY_NAMESPACE  0x00
#define IDENTIFY_CONTROLLER 0x01
#define IDENTIFY_ACTIVE     0x02  ///< The active namespace list, from NVMe 1.1.

// NVM commands
#define NVM_FLUSH 0x00
#define NVM_WRITE 0x01
#define NVM_READ  0x02

// Status, as the status field of a completion without its phase bit: type in bits 8-10, code in bits 0-7.
#define STATUS_WRITE_PROTECTED 0x020

#define QUEUE_ENTRIES 64             ///< Of each queue: 64 submission entries fill a page.
#define BOUNCE_MAX    (1024 * 1024)  ///< Its 255 pages after the first fit a PRP list of one page.
#define BOUNCE_MIN    (64 * 1024)
#define MAX_PARTS     16     ///< Commands of one transfer given to the controller at once.
#define TIMEOUT_IO    5000   ///< Milliseconds for a command.
#define TIMEOUT_FLUSH 30000  ///< Milliseconds for a flush, which may write a large cache.
#define POLL_SPINS    20000  ///< Looks at a completion queue without interrupts before waiting for a tick.

/** Submission queue entry. */
typedef struct
{
    uint8_t  opcode;
    uint8_t  flags;
    uint16_t id;
    uint32_t nsid;
    uint64_t reserved;
    uint64_t metadata;
    uint64_t prp1;
    uint64_t prp2;
    uint32_t cdw10;
    uint32_t cdw11;
    uint32_t cdw12;
    uint32_t cdw13;
    uint32_t cdw14;
    uint32_t cdw15;
} submission;

/** Completion queue entry. */
typedef struct
{
    uint32_t          result;
    uint32_t          reserved;
    uint16_t          sq_head;
    uint16_t          sq_id;
    uint16_t          id;
    volatile uint16_t status;  ///< Bit 0 is the phase; the status field is above it.
} completion;

/** A submission and completion queue pair, with their doorbells. */
typedef struct
{
    submission          *sq;
    volatile completion *cq;
    uint64_t             sq_physical;
    uint64_t             cq_physical;
    uint16_t             id;
    uint16_t             sq_tail;
    uint16_t             cq_head;
    uint16_t             phase;
} queue;

typedef struct controller controller;

typedef struct
{
    controller  *nvme;
    uint32_t     nsid;
    block_device device;
} namespace_;

struct controller
{
    const pci_device *pci;
    volatile uint8_t *registers;
    uint32_t          index;
    uint32_t          doorbell_stride;  ///< Bytes between doorbells.
    uint32_t          timeout;          ///< Milliseconds the controller may take to become ready.
    const char       *interrupts;       ///< "MSI-X", "MSI" or "polled", for the log.
    bool              signalled;        ///< Completions raise an interrupt.
    bool              volatile_cache;   ///< A write cache that a flush writes.
    bool              ready;
    uint16_t          next_id;
    queue             admin;
    queue             io;
    uint8_t          *bounce;
    uint64_t          bounce_physical;
    uint32_t          bounce_size;
    uint32_t          command_bytes;      ///< What a command moves at most: the controller's MDTS, or less.
    uint32_t          parts;              ///< Commands given at once, each with a part of the bounce buffer.
    uint64_t          prp_list_physical;  ///< A page for each part: the PRP entries of its pages after the first.
    uint8_t          *identify;           ///< A page for identify data.
    uint64_t          identify_physical;
};

static controller controllers[MAX_CONTROLLERS];
static uint32_t   controller_count;

static uint32_t read32(controller *c, uint32_t reg) { return *(volatile uint32_t *)(c->registers + reg); }

static uint64_t read64(controller *c, uint32_t reg)
{ return (uint64_t)read32(c, reg) | (uint64_t)read32(c, reg + 4) << 32; }

static void write32(controller *c, uint32_t reg, uint32_t value) { *(volatile uint32_t *)(c->registers + reg) = value; }

static void write64(controller *c, uint32_t reg, uint64_t value)
{
    write32(c, reg, (uint32_t)value);
    write32(c, reg + 4, (uint32_t)(value >> 32));
}

/** Waits until (CSTS & mask) == value, or @p milliseconds pass. */
static bool wait_status(controller *c, uint32_t mask, uint32_t value, uint32_t milliseconds)
{
    uint64_t until = timer_ticks() + milliseconds;

    while((read32(c, REG_CSTS) & mask) != value)
    {
        if(timer_ticks() >= until) return false;

        cpu_wait_for_interrupt();  // The next tick at the latest.
    }

    return true;
}

/** Completions need nothing done here: the waiting command reads its queue once the interrupt wakes the CPU. */
static void interrupt(interrupt_frame *frame) { (void)frame; }

/**
 * Submits @p count commands to @p q at once and waits for the completion of each: the controller works on them
 * together, which is what makes a drive that takes little in a command as fast as one that takes much.
 * @return BLOCK_OK, BLOCK_TIMEOUT, or BLOCK_ERROR with the status field of the first that failed in @p status.
 */
static block_status execute_many(controller *c, queue *q, submission *commands, uint32_t count, uint32_t timeout,
                                 uint16_t *status)
{
    uint16_t first = c->next_id;

    *status = 0;

    for(uint32_t i = 0; i < count; i++)
    {
        commands[i].id = c->next_id++;
        base_memcpy(&q->sq[q->sq_tail], &commands[i], sizeof(commands[i]));
        q->sq_tail = (uint16_t)((q->sq_tail + 1) % QUEUE_ENTRIES);
    }

    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    write32(c, REG_SQ0TDBL + (2 * q->id) * c->doorbell_stride, q->sq_tail);

    uint64_t     until = timer_ticks() + timeout;
    uint32_t     spins = 0, ended = 0;
    block_status result = BLOCK_OK;

    while(ended < count)
    {
        volatile completion *entry = &q->cq[q->cq_head];

        if((entry->status & 1) == q->phase)
        {
            __atomic_thread_fence(__ATOMIC_SEQ_CST);

            uint16_t done  = entry->id;
            uint16_t field = entry->status >> 1;

            q->cq_head = (uint16_t)(q->cq_head + 1);

            if(q->cq_head == QUEUE_ENTRIES)
            {
                q->cq_head = 0;
                q->phase ^= 1;
            }

            write32(c, REG_SQ0TDBL + (2 * q->id + 1) * c->doorbell_stride, q->cq_head);

            // A completion of a command that timed out earlier is passed over.
            if((uint16_t)(done - first) >= count) continue;

            ended++;

            if((field & 0x7FF) && result == BLOCK_OK)
            {
                *status = field & 0x7FF;
                result  = BLOCK_ERROR;
            }

            continue;
        }

        if(timer_ticks() >= until)
        {
            klog("nvme", "nvme%u: command %02x on queue %u timed out", c->index, commands[0].opcode, q->id);
            return BLOCK_TIMEOUT;
        }

        // Without an interrupt, a command that ends within microseconds would wait for the next tick: look again for
        // a while first.
        if(!c->signalled && spins < POLL_SPINS)
        {
            spins++;
            cpu_pause();
            continue;
        }

        // Halts until the completion's interrupt, or the next tick, without running deferred work as kernel_wait()
        // does: that work may write the disk buffers, which would reuse the queue and the bounce buffer while this
        // command still runs. Checking with interrupts off and then "sti; hlt" cannot miss the interrupt.
        cpu_disable_interrupts();

        if((q->cq[q->cq_head].status & 1) == q->phase)
            cpu_enable_interrupts();
        else
            cpu_wait_for_interrupt();
    }

    return result;
}

/** Submits one command to @p q and waits for its completion. */
static block_status execute(controller *c, queue *q, submission *command, uint32_t timeout, uint16_t *status)
{ return execute_many(c, q, command, 1, timeout, status); }

static block_status admin(controller *c, submission *command, uint16_t *status)
{ return execute(c, &c->admin, command, TIMEOUT_IO, status); }

/** Points the command's PRP entries at @p bytes of the bounce buffer's @p part th part of command_bytes. */
static void set_prps(controller *c, submission *command, uint32_t part, uint32_t bytes)
{
    uint64_t at = c->bounce_physical + (uint64_t)part * c->command_bytes;

    command->prp1 = at;

    if(bytes > PAGE_SIZE * 2)
        command->prp2 = c->prp_list_physical + (uint64_t)part * PAGE_SIZE;
    else if(bytes > PAGE_SIZE)
        command->prp2 = at + PAGE_SIZE;
}

static block_status transfer(namespace_ *ns, const block_request *request)
{
    controller *c           = ns->nvme;
    uint32_t    sector_size = ns->device.sector_size;
    uint32_t    per_command = c->command_bytes / sector_size;
    uint8_t    *buffer      = request->buffer;
    bool        write       = request->operation == BLOCK_WRITE;

    if(per_command > 65536) per_command = 65536;

    // The bounce buffer's worth at a time, as commands of what the controller takes in one, all given at once.
    for(uint32_t done = 0; done < request->count;)
    {
        submission commands[MAX_PARTS];
        uint32_t   parts = 0, sectors = 0;

        base_memset(commands, 0, sizeof(commands));

        while(parts < c->parts && done + sectors < request->count)
        {
            uint32_t count = request->count - done - sectors;

            if(count > per_command) count = per_command;

            uint64_t lba = request->sector + done + sectors;

            commands[parts] = (submission){.opcode = write ? NVM_WRITE : NVM_READ,
                                           .nsid   = ns->nsid,
                                           .cdw10  = (uint32_t)lba,
                                           .cdw11  = (uint32_t)(lba >> 32),
                                           .cdw12  = count - 1};
            set_prps(c, &commands[parts], parts, count * sector_size);

            if(write)
                base_memcpy(c->bounce + (size_t)parts * c->command_bytes,
                            buffer + (uint64_t)(done + sectors) * sector_size, (size_t)count * sector_size);

            sectors += count;
            parts++;
        }

        uint16_t     status;
        block_status result = execute_many(c, &c->io, commands, parts, TIMEOUT_IO, &status);

        if(result != BLOCK_OK)
        {
            klog("nvme", "%s: %s of %u sectors at %llu failed, status %03x", ns->device.name, write ? "write" : "read",
                 sectors, (unsigned long long)(request->sector + done), status);

            return status == STATUS_WRITE_PROTECTED ? BLOCK_WRITE_PROTECTED : result;
        }

        // Every part but the last is full, so the parts follow each other in the bounce buffer as on the disk.
        if(!write) base_memcpy(buffer + (uint64_t)done * sector_size, c->bounce, (size_t)sectors * sector_size);

        done += sectors;
    }

    return BLOCK_OK;
}

static block_status submit(block_device *device, const block_request *request)
{
    namespace_ *ns = device->driver;

    if(!ns->nvme->ready) return BLOCK_ERROR;

    if(request->operation == BLOCK_FLUSH)
    {
        if(!ns->nvme->volatile_cache) return BLOCK_OK;

        submission cmd = {.opcode = NVM_FLUSH, .nsid = ns->nsid};
        uint16_t   status;

        return execute(ns->nvme, &ns->nvme->io, &cmd, TIMEOUT_FLUSH, &status);
    }

    return transfer(ns, request);
}

static bool identify(controller *c, uint32_t cns, uint32_t nsid);

/** DOS64_IOCTL_IDENTIFY (D203): the controller's identify data. */
static block_status identify_device(block_device *device, dos64_disk_identity *out)
{
    namespace_ *ns = device->driver;
    controller *c  = ns->nvme;

    if(!identify(c, IDENTIFY_CONTROLLER, 0)) return BLOCK_ERROR;

    base_memcpy(out->identify, c->identify, sizeof(out->identify));
    out->length = sizeof(out->identify);
    out->kind   = DOS64_IDENTITY_NVME;
    return BLOCK_OK;
}

/** DOS64_IOCTL_SMART (D203): the controller's SMART / health log, read now. */
static block_status smart_device(block_device *device, dos64_disk_smart *out)
{
    namespace_ *ns = device->driver;
    controller *c  = ns->nvme;

    // Log page 2, the whole controller's: 512 bytes, 128 double words.
    submission log = {
        .opcode = ADMIN_GET_LOG_PAGE, .nsid = 0xFFFFFFFF, .prp1 = c->identify_physical, .cdw10 = 0x02 | 127u << 16};
    uint16_t     code;
    block_status status;

    base_memset(c->identify, 0, PAGE_SIZE);

    if((status = admin(c, &log, &code)) != BLOCK_OK) return status;

    base_memcpy(out->data, c->identify, sizeof(out->data));
    out->kind = DOS64_IDENTITY_NVME;
    return BLOCK_OK;
}

static const block_operations operations = {.submit = submit, .identify = identify_device, .smart = smart_device};

/** Reads identify data of kind @p cns into the controller's identify page. */
static bool identify(controller *c, uint32_t cns, uint32_t nsid)
{
    submission cmd = {.opcode = ADMIN_IDENTIFY, .nsid = nsid, .prp1 = c->identify_physical, .cdw10 = cns};
    uint16_t   status;

    base_memset(c->identify, 0, PAGE_SIZE);

    if(admin(c, &cmd, &status) == BLOCK_OK) return true;

    klog("nvme", "nvme%u: identify %u of namespace %u failed, status %03x", c->index, cns, nsid, status);
    return false;
}

/** Copies an identify string (ASCII, padded with spaces), trimming the padding. */
static void identify_string(const uint8_t *from, uint32_t length, char *out)
{
    uint32_t n = length;

    base_memcpy(out, from, length);

    while(n && (out[n - 1] == ' ' || out[n - 1] == '\0')) n--;

    out[n] = '\0';
}

static uint32_t get32(const uint8_t *p)
{
    uint32_t v;

    base_memcpy(&v, p, 4);

    return v;
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t v;

    base_memcpy(&v, p, 8);

    return v;
}

/** Identifies a namespace and registers it as a disk. */
static void add_namespace(controller *c, uint32_t nsid)
{
    if(!identify(c, IDENTIFY_NAMESPACE, nsid)) return;

    const uint8_t *id      = c->identify;
    uint64_t       sectors = get64(id);  // NSZE
    uint8_t        format  = id[26] & 0x0F;
    uint32_t       lbaf    = get32(id + 128 + format * 4);
    uint32_t       shift   = (lbaf >> 16) & 0xFF;
    uint32_t       meta    = lbaf & 0xFFFF;

    // An inactive namespace reads as zeros.
    if(!sectors) return;

    if(meta || shift < 9 || shift > 16)
    {
        klog("nvme", "nvme%un%u: format %u, with %u-byte blocks and %u bytes of metadata, is not supported", c->index,
             nsid, format, shift < 32 ? 1U << shift : 0, meta);
        return;
    }

    namespace_ *ns = kzalloc(sizeof(*ns));

    if(!ns) return;

    block_device *d = &ns->device;

    ns->nvme  = c;
    ns->nsid  = nsid;
    d->driver = ns;
    base_snprintf(d->name, sizeof(d->name), "nvme%un%u", c->index, nsid);
    d->kind          = BLOCK_DISK;
    d->sector_size   = 1U << shift;
    d->sectors       = sectors;
    d->media_present = true;
    d->operations    = &operations;

    klog("nvme", "%s: %llu sectors of %u bytes (%llu MiB)", d->name, (unsigned long long)d->sectors, d->sector_size,
         (unsigned long long)(d->sectors * d->sector_size >> 20));

    if(!block_register(d))
    {
        klog("nvme", "%s: too many block devices", d->name);
        kfree(ns);
    }
}

/** Registers the active namespaces: from the active namespace list, or every number up to the controller's count. */
static void add_namespaces(controller *c, uint32_t count, bool list)
{
    if(list && identify(c, IDENTIFY_ACTIVE, 0))
    {
        // The list is copied, as identifying each namespace reuses the page.
        uint32_t *ids = kmalloc(PAGE_SIZE);

        if(ids)
        {
            base_memcpy(ids, c->identify, PAGE_SIZE);

            for(uint32_t i = 0; i < PAGE_SIZE / 4 && ids[i]; i++) add_namespace(c, ids[i]);

            kfree(ids);
            return;
        }
    }

    for(uint32_t nsid = 1; nsid <= count && nsid <= 1024; nsid++) add_namespace(c, nsid);
}

/** Allocates a queue pair's two pages, zeroed. */
static bool alloc_queue(queue *q, uint16_t id)
{
    uint64_t sq = pmm_alloc(1);
    uint64_t cq = pmm_alloc(1);

    if(!sq || !cq) return false;

    q->id          = id;
    q->sq          = phys_to_virt(sq);
    q->cq          = phys_to_virt(cq);
    q->sq_physical = sq;
    q->cq_physical = cq;
    q->phase       = 1;
    base_memset(q->sq, 0, PAGE_SIZE);
    base_memset((void *)q->cq, 0, PAGE_SIZE);

    return true;
}

/** Disables the controller, which also resets its queues. */
static bool disable(controller *c)
{
    write32(c, REG_CC, read32(c, REG_CC) & ~CC_EN);

    return wait_status(c, CSTS_RDY, 0, c->timeout);
}

/** Creates the I/O queue pair: its completion queue on the controller's interrupt vector, then its submission queue. */
static bool create_io_queues(controller *c, bool interrupts)
{
    uint16_t   status;
    submission features = {.opcode = ADMIN_SET_FEATURES, .cdw10 = FEATURE_QUEUES, .cdw11 = 0};  // One pair
    submission cq       = {.opcode = ADMIN_CREATE_CQ,
                           .prp1   = c->io.cq_physical,
                           .cdw10  = (QUEUE_ENTRIES - 1) << 16 | c->io.id,
                           .cdw11  = interrupts ? 3 : 1};  // Physically contiguous, interrupts on vector 0
    submission sq       = {.opcode = ADMIN_CREATE_SQ,
                           .prp1   = c->io.sq_physical,
                           .cdw10  = (QUEUE_ENTRIES - 1) << 16 | c->io.id,
                           .cdw11  = (uint32_t)c->io.id << 16 | 1};  // Its completion queue, physically contiguous

    if(admin(c, &features, &status) != BLOCK_OK)
        klog("nvme", "nvme%u: setting the number of queues failed, status %03x", c->index, status);

    if(admin(c, &cq, &status) != BLOCK_OK)
    {
        klog("nvme", "nvme%u: creating the I/O completion queue failed, status %03x", c->index, status);
        return false;
    }

    if(admin(c, &sq, &status) != BLOCK_OK)
    {
        klog("nvme", "nvme%u: creating the I/O submission queue failed, status %03x", c->index, status);
        return false;
    }

    return true;
}

/**
 * Makes the bounce buffer, of BOUNCE_MAX, as parts of what the controller takes in one command, MAX_PARTS at most,
 * and a PRP list for each part.
 */
static bool alloc_bounce(controller *c, uint8_t mdts)
{
    uint32_t size = BOUNCE_MAX, command = BOUNCE_MAX;

    // MDTS gives the largest transfer as a power of two of the smallest page size, which is 4 KiB (CAP.MPSMIN 0).
    if(mdts && mdts < 32 && (PAGE_SIZE << mdts) < command) command = (uint32_t)(PAGE_SIZE << mdts);

    uint64_t bounce = pmm_alloc(size / PAGE_SIZE);

    // Less when memory has no megabyte in a row.
    while(!bounce && size > BOUNCE_MIN)
    {
        size /= 2;
        bounce = pmm_alloc(size / PAGE_SIZE);
    }

    if(command > size) command = size;

    uint32_t parts = size / command < MAX_PARTS ? size / command : MAX_PARTS;
    uint64_t lists = pmm_alloc(parts);

    if(!bounce || !lists) return false;

    c->bounce            = phys_to_virt(bounce);
    c->bounce_physical   = bounce;
    c->bounce_size       = parts * command;
    c->command_bytes     = command;
    c->parts             = parts;
    c->prp_list_physical = lists;

    // Each part's list names its pages after the first.
    for(uint32_t part = 0; part < parts; part++)
    {
        uint64_t *entries = phys_to_virt(lists + (uint64_t)part * PAGE_SIZE);

        base_memset(entries, 0, PAGE_SIZE);

        for(uint32_t i = 1; i < command / PAGE_SIZE; i++)
            entries[i - 1] = bounce + (uint64_t)part * command + (uint64_t)i * PAGE_SIZE;
    }

    return true;
}

static void init_controller(const pci_device *pci)
{
    pci_bar bar;

    if(controller_count == MAX_CONTROLLERS || !pci_read_bar(pci, 0, &bar) || bar.io) return;

    controller *c = &controllers[controller_count];

    c->pci       = pci;
    c->index     = controller_count;
    c->registers = vmm_map_device(bar.address, bar.size < 0x2000 ? 0x2000 : bar.size, VMM_WRITE | VMM_UNCACHED);

    if(!c->registers) return;

    controller_count++;
    pci_enable(pci);

    uint64_t cap = read64(c, REG_CAP);

    c->doorbell_stride = 4U << ((cap >> 32) & 0x0F);
    c->timeout         = (uint32_t)((cap >> 24) & 0xFF) * 500 + 500;

    if(!(cap & (1ULL << 37)) || ((cap >> 48) & 0x0F) != 0)
    {
        klog("nvme", "controller %02x:%02x.%u: no NVM command set with 4 KiB pages", pci->bus, pci->device,
             pci->function);
        return;
    }

    if(!disable(c))
    {
        klog("nvme", "nvme%u: the controller does not stop", c->index);
        return;
    }

    c->identify_physical = pmm_alloc(1);

    if(!c->identify_physical || !alloc_queue(&c->admin, 0) || !alloc_queue(&c->io, 1)) return;

    c->identify = phys_to_virt(c->identify_physical);

    write32(c, REG_AQA, (QUEUE_ENTRIES - 1) << 16 | (QUEUE_ENTRIES - 1));
    write64(c, REG_ASQ, c->admin.sq_physical);
    write64(c, REG_ACQ, c->admin.cq_physical);

    // Interrupt vector 0 serves both queues: the admin completion queue always uses it.
    uint8_t vector = (uint8_t)(VECTOR_BASE + c->index);

    idt_set_handler(vector, interrupt);

    if(pci_enable_msix(pci, 0, vector))
        c->interrupts = "MSI-X";
    else if(pci_enable_msi(pci, vector))
        c->interrupts = "MSI";
    else
        c->interrupts = "polled";

    c->signalled = c->interrupts[0] == 'M';

    write32(c, REG_CC, CC_IOSQES | CC_IOCQES | CC_EN);

    if(!wait_status(c, CSTS_RDY | CSTS_CFS, CSTS_RDY, c->timeout))
    {
        klog("nvme", "nvme%u: the controller does not start, status %08x", c->index, read32(c, REG_CSTS));
        return;
    }

    if(!identify(c, IDENTIFY_CONTROLLER, 0)) return;

    char     model[41], serial[21];
    uint8_t  mdts    = c->identify[77];
    uint32_t count   = get32(c->identify + 516);  // NN
    uint32_t version = read32(c, REG_VS);

    identify_string(c->identify + 24, 40, model);
    identify_string(c->identify + 4, 20, serial);
    c->volatile_cache = c->identify[525] & 1;

    if(!alloc_bounce(c, mdts)) return;

    klog("nvme",
         "nvme%u: controller %02x:%02x.%u, NVMe %u.%u, \"%s\", serial \"%s\", %u namespaces, %s, %u commands of %u KiB "
         "at once",
         c->index, pci->bus, pci->device, pci->function, version >> 16, (version >> 8) & 0xFF, model, serial, count,
         c->interrupts, c->parts, c->command_bytes >> 10);

    if(!create_io_queues(c, c->signalled)) return;

    c->ready = true;

    // The active namespace list came with NVMe 1.1.
    add_namespaces(c, count, version >= 0x00010100);
}

void nvme_init(void)
{
    const pci_device *pci;

    for(uint32_t i = 0; (pci = pci_find_class(0x01, 0x08, 0x02, i)); i++) init_controller(pci);
}

void nvme_shutdown(void)
{
    for(uint32_t i = 0; i < controller_count; i++)
    {
        controller *c = &controllers[i];

        if(!c->ready) continue;

        write32(c, REG_CC, (read32(c, REG_CC) & ~(3U << 14)) | CC_SHN_NORMAL);
        c->ready = false;
    }

    for(uint32_t i = 0; i < controller_count; i++)
        if(controllers[i].registers && (read32(&controllers[i], REG_CC) & CC_SHN_NORMAL) &&
           !wait_status(&controllers[i], CSTS_SHST_MASK, CSTS_SHST_DONE, controllers[i].timeout))
            klog("nvme", "nvme%u: the controller did not finish shutting down", i);
}