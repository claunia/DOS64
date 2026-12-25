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
 * @file viocon.c
 * @brief VIOCON.SYS: the virtio console device of QEMU and other virtual machines, virtio-serial, whose ports become
 * character devices (D401).
 *
 * Written from the OASIS virtio 1.x specification (4.1, the PCI transport; 5.3, the console device). The device is
 * PCI 1AF4:1043, or the transitional 1AF4:1003 with its virtio 1.x structures, which QEMU's virtio-serial-pci has
 * unless told disable-modern=on; legacy-only devices are not driven, as VIRTIO.SYS does not drive them. With
 * VIRTIO_CONSOLE_F_MULTIPORT, the host adds its ports through the control queues; each port, up to PORTS, becomes a
 * character device: QEMUGA$ for the guest agent's, org.qemu.guest_agent.0, and VCOMn for the others, n being the port's
 * number (port.c). A port is told open to the host the first time a program reads it or asks whether it has input, so
 * that the host sees the agent connected only once one listens.
 *
 * Received bytes wait in a ring of each port's, and are taken from the device only while they fit, which holds the
 * host back. A read returns what is there, waiting a second for a first byte, after which it returns 0; a write waits
 * as long for room in the transmit queue. The interrupt, MSI-X, MSI or INTx, only schedules the work, which runs
 * outside it, as each read, write and input check does too.
 */

#include <dos64/driver.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "port.h"

#define DRIVER "VIOCON.SYS"

#define PORTS       8     ///< Ports 0 to 7: the queues of more are not set up.
#define QUEUE_MAX   16    ///< Descriptors of each queue at most.
#define BUFFER      512   ///< Each receive and transmit buffer of a port.
#define CONTROL_BUF 128   ///< Each control receive buffer: a message and a port's name.
#define RING_SIZE   8192  ///< The bytes a port keeps for programs to read.
#define WAIT_MS     1000  ///< How long a read waits for a byte, and a write for room.
#define NAMES_MS    500   ///< How long loading waits for the host to name its ports.

/// The PCI transport (virtio 1.x, 4.1).
#define PCI_VENDOR_VIRTIO     0x1AF4
#define PCI_DEVICE_CONSOLE    0x1003
#define PCI_DEVICE_CONSOLE_V1 0x1043
#define PCI_CAP_VENDOR        0x09
#define VIRTIO_PCI_CAP_COMMON 1
#define VIRTIO_PCI_CAP_NOTIFY 2
#define VIRTIO_PCI_CAP_ISR    3
#define VIRTIO_PCI_CAP_DEVICE 4

#define COMMON_DFSELECT 0x00
#define COMMON_DF       0x04
#define COMMON_GFSELECT 0x08
#define COMMON_GF       0x0C
#define COMMON_MSIX     0x10
#define COMMON_NUMQ     0x12
#define COMMON_STATUS   0x14
#define COMMON_Q_SELECT 0x16
#define COMMON_Q_SIZE   0x18
#define COMMON_Q_MSIX   0x1A
#define COMMON_Q_ENABLE 0x1C
#define COMMON_Q_NOFF   0x1E
#define COMMON_Q_DESC   0x20
#define COMMON_Q_AVAIL  0x28
#define COMMON_Q_USED   0x30

#define STATUS_ACKNOWLEDGE 1
#define STATUS_DRIVER      2
#define STATUS_DRIVER_OK   4
#define STATUS_FEATURES_OK 8
#define STATUS_FAILED      128

#define NO_VECTOR 0xFFFF

#define F_MULTIPORT 1  ///< VIRTIO_CONSOLE_F_MULTIPORT.
#define F_VERSION_1 32

#define DEVICE_MAX_PORTS 4  ///< struct virtio_console_config: le16 cols, le16 rows, le32 max_nr_ports.

#define DESC_F_WRITE 2

/// The queues: port 0's receive and transmit, the control queues, then each further port's two (5.3.2).
#define CONTROL_RX 2
#define CONTROL_TX 3

typedef struct
{
    uint64_t address;
    uint32_t length;
    uint16_t flags;
    uint16_t next;
} desc;

typedef struct
{
    uint32_t id;
    uint32_t length;
} used_elem;

typedef struct
{
    uint16_t           index, size;
    bool               ready;
    desc              *desc;
    volatile uint16_t *avail;  ///< flags, idx, ring[size].
    volatile uint16_t *used;   ///< flags, idx, then the elements.
    volatile uint16_t *notify;
    uint16_t           avail_idx, last_used;
    uint8_t           *buffers;  ///< size buffers of buffer bytes, for the device to read or write.
    uint64_t           buffers_physical;
    uint32_t           buffer;
    bool               busy[QUEUE_MAX];  ///< Transmit: the device has the descriptor.
} queue;

typedef struct
{
    bool              present;    ///< The host added it.
    bool              ready;      ///< Told PORT_READY.
    bool              added;      ///< Its character device is there.
    bool              opened;     ///< Told open to the host.
    bool              host_open;  ///< The host's side is connected.
    uint64_t          ready_at;   ///< When it was told ready, to name it after NAMES_MS without a name.
    char              name[VIOCON_NAME_MAX + 1];
    char              device_name[9];
    queue             rx, tx;
    viocon_ring       ring;
    uint8_t           ring_data[RING_SIZE];
    dos64_char_device device;
    uint32_t          id;
} port;

static struct
{
    uint32_t          pci;
    volatile uint8_t *common, *isr, *config;
    volatile uint8_t *notify_base;
    uint32_t          notify_multiplier;
    bool              msix, multiport;
    uint32_t          max_ports;
    queue             control_rx, control_tx;
    port              ports[PORTS];
    bool              scheduled, serving, loading;
} vc;

static inline void barrier(void) { __asm__ volatile("mfence" ::: "memory"); }

static inline uint8_t r8(volatile uint8_t *base, unsigned at) { return base[at]; }

static inline uint16_t r16(volatile uint8_t *base, unsigned at) { return *(volatile uint16_t *)(base + at); }

static inline uint32_t r32(volatile uint8_t *base, unsigned at) { return *(volatile uint32_t *)(base + at); }

static inline void w8(volatile uint8_t *base, unsigned at, uint8_t v) { base[at] = v; }

static inline void w16(volatile uint8_t *base, unsigned at, uint16_t v) { *(volatile uint16_t *)(base + at) = v; }

static inline void w32(volatile uint8_t *base, unsigned at, uint32_t v) { *(volatile uint32_t *)(base + at) = v; }

static void w64(volatile uint8_t *base, unsigned at, uint64_t v)
{
    w32(base, at, (uint32_t)v);
    w32(base, at + 4, (uint32_t)(v >> 32));
}

/** Finds the virtio capability of @p type and maps its structure; NULL when there is none. */
static volatile uint8_t *map_capability(uint8_t type, uint32_t *multiplier)
{
    if(!(dos64k_pci_read(vc.pci, 0x06, 2) & 0x10)) return NULL;

    for(uint8_t cap = (uint8_t)(dos64k_pci_read(vc.pci, 0x34, 1) & 0xFC), n = 0; cap && n < 48;
        cap = (uint8_t)(dos64k_pci_read(vc.pci, cap + 1, 1) & 0xFC), n++)
    {
        if(dos64k_pci_read(vc.pci, cap, 1) != PCI_CAP_VENDOR || dos64k_pci_read(vc.pci, cap + 3, 1) != type) continue;

        uint32_t bar    = dos64k_pci_read(vc.pci, cap + 4, 1);
        uint32_t offset = dos64k_pci_read(vc.pci, cap + 8, 4);
        uint32_t length = dos64k_pci_read(vc.pci, cap + 12, 4);
        uint64_t address, size;
        bool     io;

        if(bar > 5 || !dos64k_pci_bar(vc.pci, bar, &address, &size, &io) || io || !length) continue;

        if(multiplier) *multiplier = dos64k_pci_read(vc.pci, cap + 16, 4);

        return dos64k_map_device(address + offset, length);
    }

    return NULL;
}

/** Sets queue @p index up with buffers of @p buffer bytes: false when the device has none or memory is short. */
static bool setup_queue(queue *q, uint16_t index, uint32_t buffer)
{
    w16(vc.common, COMMON_Q_SELECT, index);

    uint16_t size = r16(vc.common, COMMON_Q_SIZE);

    if(!size) return false;

    if(size > QUEUE_MAX) size = QUEUE_MAX;

    uint64_t desc_physical, avail_physical, used_physical;

    q->index   = index;
    q->size    = size;
    q->buffer  = buffer;
    q->desc    = dos64k_dma_alloc(sizeof(desc) * size, &desc_physical);
    q->avail   = dos64k_dma_alloc(6 + 2 * size, &avail_physical);
    q->used    = dos64k_dma_alloc(6 + sizeof(used_elem) * size, &used_physical);
    q->buffers = dos64k_dma_alloc((size_t)size * buffer, &q->buffers_physical);

    if(!q->desc || !q->avail || !q->used || !q->buffers) return false;

    // Each descriptor has its own buffer, for good.
    for(uint16_t i = 0; i < size; i++) q->desc[i].address = q->buffers_physical + (uint64_t)i * buffer;

    w16(vc.common, COMMON_Q_SIZE, size);
    w16(vc.common, COMMON_Q_MSIX, vc.msix ? 0 : NO_VECTOR);
    w64(vc.common, COMMON_Q_DESC, desc_physical);
    w64(vc.common, COMMON_Q_AVAIL, avail_physical);
    w64(vc.common, COMMON_Q_USED, used_physical);
    q->notify = (volatile uint16_t *)(vc.notify_base + (uint32_t)r16(vc.common, COMMON_Q_NOFF) * vc.notify_multiplier);
    w16(vc.common, COMMON_Q_ENABLE, 1);
    q->ready = true;
    return true;
}

static uint16_t used_idx(const queue *q) { return q->used[1]; }

static used_elem *used_ring(const queue *q) { return (used_elem *)((uint8_t *)q->used + 4); }

/** Puts descriptor @p id in the available ring, @p length bytes, written by the device when @p device_writes. */
static void offer(queue *q, uint16_t id, uint32_t length, bool device_writes)
{
    q->desc[id].length                   = length;
    q->desc[id].flags                    = device_writes ? DESC_F_WRITE : 0;
    q->avail[2 + q->avail_idx % q->size] = id;
    q->avail_idx++;
}

static void kick(queue *q)
{
    barrier();
    q->avail[1] = q->avail_idx;
    barrier();
    *q->notify = q->index;
}

/** Gives the device every buffer of receive queue @p q. */
static void fill_receive(queue *q)
{
    for(uint16_t i = 0; i < q->size; i++) offer(q, i, q->buffer, true);

    kick(q);
}

/** Frees the transmit descriptors the device is done with. */
static void reclaim(queue *q)
{
    while(q->last_used != used_idx(q))
    {
        barrier();

        uint32_t id = used_ring(q)[q->last_used % q->size].id;

        if(id < q->size) q->busy[id] = false;

        q->last_used++;
    }
}

/** A free transmit descriptor, or -1. */
static int free_descriptor(queue *q)
{
    reclaim(q);

    for(int i = 0; i < q->size; i++)
        if(!q->busy[i]) return i;

    return -1;
}

/** Sends a control message: false when the control queue has no room. */
static bool send_control(uint32_t id, uint16_t event, uint16_t value)
{
    queue *q = &vc.control_tx;
    int    d = free_descriptor(q);

    if(d < 0) return false;

    viocon_control_make(q->buffers + (size_t)d * q->buffer, id, event, value);
    q->busy[d] = true;
    offer(q, (uint16_t)d, VIOCON_CONTROL_SIZE, false);
    kick(q);
    return true;
}

static void serve(void);

/** Tells the host the port is open, the first time a program uses it. */
static void open_port(port *p)
{
    if(!p->opened && p->present && send_control(p->id, VIOCON_PORT_OPEN, 1)) p->opened = true;
}

static int64_t port_read(void *context, void *buffer, size_t length)
{
    port    *p     = context;
    uint64_t start = dos64k_ticks();

    open_port(p);

    for(;;)
    {
        serve();

        size_t n = viocon_ring_get(&p->ring, buffer, length);

        if(n || !length) return (int64_t)n;

        if(!p->present) return -DOS64_E_NOT_READY;

        if(dos64k_ticks() - start >= WAIT_MS) return 0;

        dos64k_sleep(1);
    }
}

static int64_t port_write(void *context, const void *buffer, size_t length)
{
    port          *p     = context;
    const uint8_t *in    = buffer;
    size_t         done  = 0;
    uint64_t       start = dos64k_ticks();

    open_port(p);

    if(!p->present) return -DOS64_E_NOT_READY;

    bool kicked = true;

    while(done < length)
    {
        int d = free_descriptor(&p->tx);

        if(d < 0)
        {
            if(!kicked) kick(&p->tx);

            kicked = true;

            if(dos64k_ticks() - start >= WAIT_MS) break;

            dos64k_sleep(1);
            continue;
        }

        size_t n = length - done < p->tx.buffer ? length - done : p->tx.buffer;

        memcpy(p->tx.buffers + (size_t)d * p->tx.buffer, in + done, n);
        p->tx.busy[d] = true;
        offer(&p->tx, (uint16_t)d, (uint32_t)n, false);
        done += n;
        kicked = false;
        start  = dos64k_ticks();
    }

    if(!kicked) kick(&p->tx);

    return done ? (int64_t)done : -DOS64_E_NOT_READY;
}

static int port_input_ready(void *context)
{
    port *p = context;

    open_port(p);
    serve();
    return viocon_ring_count(&p->ring) > 0;
}

/** Gives port @p p its character device, by its name or its number. */
static void add_device(port *p)
{
    if(p->added) return;

    size_t length = 0;

    while(p->name[length]) length++;

    if(!viocon_device_name(p->id, length ? p->name : NULL, length, p->device_name)) return;

    p->device.name        = p->device_name;
    p->device.context     = p;
    p->device.read        = port_read;
    p->device.write       = port_write;
    p->device.input_ready = port_input_ready;

    int result = dos64k_add_char_device(&p->device);

    if(result < 0)
    {
        dos64k_log("viocon: port %u cannot be %s: error %d", (unsigned)p->id, p->device_name, -result);
        return;
    }

    p->added = true;

    if(vc.loading)
        dos64k_print("    port %u%s%s as %s", (unsigned)p->id, p->name[0] ? ", " : "", p->name, p->device_name);
    else
        dos64k_log("viocon: port %u %s as %s", (unsigned)p->id, p->name, p->device_name);
}

/** Acts on a control message of the host's. */
static void control(const viocon_control *m)
{
    if(m->id >= PORTS || !vc.ports[m->id].rx.ready)
    {
        // A port beyond those set up is refused.
        if(m->event == VIOCON_PORT_ADD) send_control(m->id, VIOCON_PORT_READY, 0);

        return;
    }

    port *p = &vc.ports[m->id];

    switch(m->event)
    {
        case VIOCON_PORT_ADD:
            p->present   = true;
            p->opened    = false;
            p->host_open = false;
            p->name[0]   = '\0';
            p->ready     = send_control(p->id, VIOCON_PORT_READY, 1);
            p->ready_at  = dos64k_ticks();
            break;
        case VIOCON_PORT_REMOVE:
            p->present = false;
            p->opened  = false;
            break;
        case VIOCON_PORT_NAME:
        {
            size_t n = m->name_length < VIOCON_NAME_MAX ? m->name_length : VIOCON_NAME_MAX;

            memcpy(p->name, m->name, n);
            p->name[n] = '\0';
            add_device(p);
            break;
        }
        case VIOCON_PORT_OPEN:
            p->host_open = m->value != 0;
            break;
        default:
            break;
    }
}

/** The device's work: control messages, received bytes while they fit, ports without a name named by number. */
static void serve(void)
{
    if(vc.serving) return;

    vc.serving   = true;
    vc.scheduled = false;

    queue *c = &vc.control_rx;

    while(c->ready && c->last_used != used_idx(c))
    {
        barrier();

        used_elem     *e = &used_ring(c)[c->last_used % c->size];
        viocon_control m;
        uint32_t       id = e->id;

        if(id < c->size)
        {
            if(viocon_control_parse(c->buffers + (size_t)id * c->buffer, e->length < c->buffer ? e->length : c->buffer,
                                    &m))
                control(&m);

            offer(c, (uint16_t)id, c->buffer, true);
        }

        c->last_used++;
        kick(c);
    }

    uint64_t now = dos64k_ticks();

    for(unsigned i = 0; i < PORTS; i++)
    {
        port  *p = &vc.ports[i];
        queue *q = &p->rx;

        if(p->present && p->ready && !p->added && now - p->ready_at >= NAMES_MS) add_device(p);

        bool given = false;

        while(q->ready && q->last_used != used_idx(q))
        {
            barrier();

            used_elem *e      = &used_ring(q)[q->last_used % q->size];
            uint32_t   id     = e->id;
            uint32_t   length = e->length < q->buffer ? e->length : q->buffer;

            // What does not fit waits in the device's buffer, which holds the host back.
            if(id < q->size && !viocon_ring_put(&p->ring, q->buffers + (size_t)id * q->buffer, length)) break;

            if(id < q->size) offer(q, (uint16_t)id, q->buffer, true);

            q->last_used++;
            given = true;
        }

        if(given) kick(q);

        if(p->tx.ready) reclaim(&p->tx);
    }

    vc.serving = false;
}

static void deferred(void *context)
{
    (void)context;
    serve();
}

/** The interrupt, which may be a shared INTx line: reading the ISR status acknowledges it. */
static void interrupt(void *context)
{
    (void)context;

    if(!vc.msix && vc.isr) (void)r8(vc.isr, 0);

    if(!vc.scheduled) vc.scheduled = dos64k_defer(deferred, NULL);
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

static bool known(const dos64_pci_info *pci)
{
    return pci->vendor_id == PCI_VENDOR_VIRTIO &&
           (pci->device_id == PCI_DEVICE_CONSOLE || pci->device_id == PCI_DEVICE_CONSOLE_V1);
}

/** The devices known() takes, for INSTALLHW (D175). */
static const dos64_pci_match viocon_ids[] = {
    {PCI_VENDOR_VIRTIO,    PCI_DEVICE_CONSOLE, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0},
    {PCI_VENDOR_VIRTIO, PCI_DEVICE_CONSOLE_V1, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0},
};

DOS64_DRIVER_HWIDS(DOS64_HWIDS_PCI, viocon_ids);

/** Starts the device: NULL, or what is wrong with it. */
static const char *start(int *mode)
{
    dos64k_pci_enable(vc.pci);

    vc.common      = map_capability(VIRTIO_PCI_CAP_COMMON, NULL);
    vc.isr         = map_capability(VIRTIO_PCI_CAP_ISR, NULL);
    vc.config      = map_capability(VIRTIO_PCI_CAP_DEVICE, NULL);
    vc.notify_base = map_capability(VIRTIO_PCI_CAP_NOTIFY, &vc.notify_multiplier);

    if(!vc.common || !vc.notify_base) return "is a legacy device, without virtio 1.x's structures";

    w8(vc.common, COMMON_STATUS, 0);

    for(int i = 0; i < 100 && r8(vc.common, COMMON_STATUS); i++) dos64k_sleep(1);

    w8(vc.common, COMMON_STATUS, STATUS_ACKNOWLEDGE);
    w8(vc.common, COMMON_STATUS, STATUS_ACKNOWLEDGE | STATUS_DRIVER);

    uint64_t features;

    w32(vc.common, COMMON_DFSELECT, 0);
    features = r32(vc.common, COMMON_DF);
    w32(vc.common, COMMON_DFSELECT, 1);
    features |= (uint64_t)r32(vc.common, COMMON_DF) << 32;

    if(!(features & 1ull << F_VERSION_1)) return "does not offer virtio 1.x";

    uint64_t wanted = 1ull << F_VERSION_1 | (features & 1ull << F_MULTIPORT);

    w32(vc.common, COMMON_GFSELECT, 0);
    w32(vc.common, COMMON_GF, (uint32_t)wanted);
    w32(vc.common, COMMON_GFSELECT, 1);
    w32(vc.common, COMMON_GF, (uint32_t)(wanted >> 32));
    w8(vc.common, COMMON_STATUS, STATUS_ACKNOWLEDGE | STATUS_DRIVER | STATUS_FEATURES_OK);

    if(!(r8(vc.common, COMMON_STATUS) & STATUS_FEATURES_OK)) return "refuses its features";

    vc.multiport = (wanted & 1ull << F_MULTIPORT) != 0;
    vc.max_ports = vc.multiport && vc.config ? r32(vc.config, DEVICE_MAX_PORTS) : 1;

    *mode   = dos64k_pci_interrupt(vc.pci, interrupt, NULL);
    vc.msix = *mode == 2;

    if(*mode < 0) return "cannot have its interrupt";

    w16(vc.common, COMMON_MSIX, vc.msix ? 0 : NO_VECTOR);

    unsigned ports  = vc.max_ports < PORTS ? vc.max_ports : PORTS;
    uint16_t queues = r16(vc.common, COMMON_NUMQ);

    for(unsigned i = 0; i < ports; i++)
    {
        uint16_t rx = (uint16_t)(i ? 2 * (i + 1) : 0);
        port    *p  = &vc.ports[i];

        if(rx + 1 >= queues) break;

        p->id = i;
        viocon_ring_init(&p->ring, p->ring_data, RING_SIZE);

        if(!setup_queue(&p->rx, rx, BUFFER) || !setup_queue(&p->tx, (uint16_t)(rx + 1), BUFFER))
            return "has not enough memory for its queues";
    }

    if(vc.multiport && (!setup_queue(&vc.control_rx, CONTROL_RX, CONTROL_BUF) ||
                        !setup_queue(&vc.control_tx, CONTROL_TX, VIOCON_CONTROL_SIZE)))
        return "has not enough memory for its control queues";

    w8(vc.common, COMMON_STATUS, STATUS_ACKNOWLEDGE | STATUS_DRIVER | STATUS_FEATURES_OK | STATUS_DRIVER_OK);

    for(unsigned i = 0; i < ports; i++)
        if(vc.ports[i].rx.ready) fill_receive(&vc.ports[i].rx);

    if(vc.multiport)
    {
        fill_receive(&vc.control_rx);
        send_control(0, VIOCON_DEVICE_READY, 1);
    }
    else
    {
        // Without ports to add, port 0 is there, without a name.
        vc.ports[0].present = true;
        vc.ports[0].ready   = true;
        add_device(&vc.ports[0]);
    }

    return NULL;
}

/** The first virtio console device: loaded when it starts. */
int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi < 8)
    {
        dos64k_print(DRIVER ": needs a DOS64 kernel of driver ABI 8 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    bool           silent = false;
    dos64_pci_info pci;
    bool           found = false;

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    if(!read_switches(info->arguments, &silent)) return -DOS64_E_INVALID_PARAMETER;

    for(uint32_t i = 0; dos64k_pci_get(i, &pci) == 0; i++)
        if(known(&pci) && !pci.claimed && dos64k_pci_claim(i))
        {
            vc.pci = i;
            found  = true;
            break;
        }

    if(!found)
    {
        if(!silent) dos64k_print(DRIVER ": no virtio console device was found");

        return -DOS64_E_FILE_NOT_FOUND;
    }

    static const char *const modes[] = {"polled", "MSI", "MSI-X", "INTx"};
    int                      mode    = 0;

    if(!silent) dos64k_print(DRIVER ": virtio console, PCI %02X:%02X.%u", pci.bus, pci.device, pci.function);

    vc.loading       = !silent;
    const char *fail = start(&mode);

    if(fail)
    {
        if(vc.common) w8(vc.common, COMMON_STATUS, STATUS_FAILED);

        if(mode > 0) dos64k_pci_interrupt_free(vc.pci);

        dos64k_print(DRIVER ": the virtio console device %s", fail);
        vc.loading = false;
        return -DOS64_E_GENERAL_FAILURE;
    }

    // The host adds and names its ports at once: those it names now are announced with the driver.
    uint64_t until = dos64k_ticks() + NAMES_MS + 50;

    while(dos64k_ticks() < until)
    {
        serve();
        dos64k_sleep(5);
    }

    vc.loading = false;
    dos64k_log("viocon: %u ports at most, %s, %s", (unsigned)vc.max_ports, vc.multiport ? "multiport" : "one port",
               mode >= 0 && mode < 4 ? modes[mode] : "?");
    return 0;
}