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
 * @file eepro100.c
 * @brief EEPRO100.SYS: Intel's 8255x Fast Ethernet controllers, the EtherExpress PRO/100 family.
 *
 * Written from Intel's 8255x 10/100 Mbps Ethernet Controller Family Open Source Software Developer Manual, on DOS64's
 * Linux driver interface (D128): Linux's e100 is GPL-2.0-only, so it is not ported. The controller runs in its
 * simplified memory model with the CU's and RU's bases at 0, so every link is a physical address:
 * - frames are sent from a ring of 16 transmit command blocks that hold them; each one suspends the CU after itself,
 *   and the next one clears its predecessor's suspend bit and resumes the CU;
 * - frames are received into a ring of 32 receive frame descriptors that hold them, the one before the driver's next
 *   marked as the end of the list, a mark that moves as the driver gives descriptors back; when the RU runs out, it is
 *   started again at the driver's next one;
 * - the address is read from the serial EEPROM, whose address width is found as the manual says.
 * The 8255x have no MSI: the interrupt comes on the card's INTx line where ACPI routes it, else the kernel polls the
 * card (dos64k_pci_interrupt). The handler touches only the SCB's STAT/ACK byte, acknowledging every cause, and its
 * interrupt mask byte, which it sets until the poll is done; the command byte is the poll's and the transmit's.
 */

#define DRV_NAME        "eepro100"
#define DOS64_LINK_NAME "EEPRO100"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>

/// The SCB's registers.
#define SCB_STATUS  0x00
#define SCB_ACK     0x01
#define SCB_COMMAND 0x02
#define SCB_MASK    0x03
#define SCB_POINTER 0x04
#define SCB_PORT    0x08
#define SCB_EEPROM  0x0E

#define ACK_CX  0x80
#define ACK_FR  0x40
#define ACK_CNA 0x20
#define ACK_RNR 0x10
#define ACK_ALL 0xFC

#define RU_STATE_MASK  0x3C
#define RU_STATE_READY 0x10
#define CU_STATE_MASK  0xC0
#define CU_STATE_IDLE  0x00

#define CUC_START     0x10
#define CUC_RESUME    0x20
#define CUC_LOAD_BASE 0x60
#define RUC_START     0x01
#define RUC_LOAD_BASE 0x06

#define MASK_ALL 0x01

#define PORT_SOFTWARE_RESET 0x00000000

#define EE_SK 0x01
#define EE_CS 0x02
#define EE_DI 0x04
#define EE_DO 0x08

/// Command blocks.
#define CB_C         0x8000  ///< In the status: complete.
#define CB_OK        0x2000
#define CB_EL        0x8000  ///< In the command: the end of the list.
#define CB_S         0x4000  ///< Suspend after this one.
#define CB_I         0x2000
#define CB_IA_SETUP  1
#define CB_CONFIGURE 2
#define CB_TRANSMIT  4

#define RFD_C   0x8000
#define RFD_OK  0x2000
#define RFD_EL  0x8000
#define RFD_EOF 0x8000  ///< In the count: it is filled in.
#define RFD_F   0x4000

#define RX_SLOTS 32
#define TX_SLOTS 16
#define BUFFER   1536
#define NO_TBD   0xFFFFFFFF

struct tcb
{
    __le16 status;
    __le16 command;
    __le32 link;
    __le32 tbd_array;
    __le16 count;  ///< The frame's bytes, with EOF (bit 15).
    u8     threshold;
    u8     tbd_number;
    u8     data[BUFFER];
} __attribute__((packed, aligned(8)));

struct rfd
{
    __le16 status;
    __le16 command;
    __le32 link;
    __le32 rbd;
    __le16 count;  ///< The bytes received, with EOF and F.
    __le16 size;
    u8     data[BUFFER];
} __attribute__((packed, aligned(8)));

/** A command block for set-up commands: configure, individual address. */
struct setup_cb
{
    __le16 status;
    __le16 command;
    __le32 link;
    u8     parameters[24];
} __attribute__((packed, aligned(8)));

struct shared
{
    struct setup_cb setup;
    struct tcb      tx[TX_SLOTS];
    struct rfd      rx[RX_SLOTS];
};

struct eepro100
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    void __iomem      *io;
    struct shared     *shared;
    dma_addr_t         shared_dma;
    unsigned           rx_next;
    unsigned           tx_next, tx_clean, tx_busy;
    bool               cu_started;
};

static u8 r8(struct eepro100 *e, unsigned reg) { return ioread8((u8 __iomem *)e->io + reg); }

static u16 r16(struct eepro100 *e, unsigned reg) { return ioread16((u8 __iomem *)e->io + reg); }

static void w8(struct eepro100 *e, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)e->io + reg); }

static void w16(struct eepro100 *e, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)e->io + reg); }

static void w32(struct eepro100 *e, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)e->io + reg); }

static u32 dma_of(struct eepro100 *e, const void *pointer)
{ return (u32)(e->shared_dma + (dma_addr_t)((const u8 *)pointer - (const u8 *)e->shared)); }

/** Waits until the SCB has taken the last command: its command byte goes back to 0. */
static bool scb_wait(struct eepro100 *e)
{
    for(int i = 0; i < 20000; i++)
    {
        if(!r8(e, SCB_COMMAND)) return true;

        udelay(1);
    }

    return false;
}

static void scb_command(struct eepro100 *e, u8 command, u32 pointer, bool set_pointer)
{
    scb_wait(e);

    if(set_pointer) w32(e, SCB_POINTER, pointer);

    w8(e, SCB_COMMAND, command);
}

/// The serial EEPROM, a 93C46 or larger, on the EEPROM control register.

static void ee_write(struct eepro100 *e, u16 value)
{
    w16(e, SCB_EEPROM, value);
    r16(e, SCB_EEPROM);
    udelay(4);
}

static u16 ee_read(struct eepro100 *e, unsigned word, unsigned *width)
{
    u16 value = 0;

    ee_write(e, EE_CS);

    // Start bit and the read opcode, 110.
    for(int i = 2; i >= 0; i--)
    {
        u16 bit = (0x6 >> i) & 1 ? EE_DI : 0;

        ee_write(e, EE_CS | bit);
        ee_write(e, EE_CS | bit | EE_SK);
    }

    ee_write(e, EE_CS);

    // The address, most significant bit first; the EEPROM pulls DO low after its last one, which gives its width.
    unsigned bits = *width ? *width : 8;

    for(int i = (int)bits - 1; i >= 0; i--)
    {
        u16 bit = (word >> i) & 1 ? EE_DI : 0;

        ee_write(e, EE_CS | bit);
        ee_write(e, EE_CS | bit | EE_SK);
        ee_write(e, EE_CS | bit);

        if(!*width && !(r16(e, SCB_EEPROM) & EE_DO))
        {
            *width = bits - (unsigned)i;
            break;
        }
    }

    for(int i = 0; i < 16; i++)
    {
        ee_write(e, EE_CS | EE_SK);
        value = (u16)(value << 1 | ((r16(e, SCB_EEPROM) & EE_DO) ? 1 : 0));
        ee_write(e, EE_CS);
    }

    ee_write(e, 0);
    return value;
}

/// Set-up.

/** Runs one set-up command block from the CU, idle, and waits for it. */
static bool run_setup(struct eepro100 *e)
{
    struct setup_cb *cb = &e->shared->setup;

    cb->status = 0;
    cb->link   = cpu_to_le32(dma_of(e, cb));
    wmb();
    scb_command(e, CUC_START, dma_of(e, cb), true);

    for(int i = 0; i < 10000; i++)
    {
        if(le16_to_cpu(READ_ONCE(cb->status)) & CB_C) return true;

        udelay(10);
    }

    return false;
}

/** The configure command's 22 bytes, Intel's defaults with padding on, broadcasts taken and every multicast. */
static bool configure(struct eepro100 *e)
{
    static const u8  defaults[22] = {0x16, 0x08, 0x00, 0x00, 0x00, 0x80, 0x32, 0x03, 0x01, 0x00, 0x2E,
                                     0x00, 0x60, 0x00, 0xF2, 0xC8, 0x00, 0x40, 0xF2, 0x80, 0x3F, 0x0D};
    struct setup_cb *cb           = &e->shared->setup;

    cb->command = cpu_to_le16(CB_EL | CB_CONFIGURE);
    memcpy(cb->parameters, defaults, sizeof(defaults));

    if(e->netdev->flags & IFF_PROMISC) cb->parameters[15] |= 0x01;

    return run_setup(e);
}

static bool set_address(struct eepro100 *e)
{
    struct setup_cb *cb = &e->shared->setup;

    cb->command = cpu_to_le16(CB_EL | CB_IA_SETUP);
    memcpy(cb->parameters, e->netdev->dev_addr, ETH_ALEN);
    return run_setup(e);
}

static void reset(struct eepro100 *e)
{
    w32(e, SCB_PORT, PORT_SOFTWARE_RESET);
    udelay(20);
    w8(e, SCB_MASK, MASK_ALL);
}

/** Gives receive descriptor @p slot back, as the end of the list, and takes the mark off the one before it. */
static void rx_give(struct eepro100 *e, unsigned slot)
{
    struct rfd *d    = &e->shared->rx[slot];
    struct rfd *prev = &e->shared->rx[(slot + RX_SLOTS - 1) % RX_SLOTS];

    d->status  = 0;
    d->count   = 0;
    d->command = cpu_to_le16(RFD_EL);
    wmb();
    prev->command = 0;
}

static void start_ru(struct eepro100 *e) { scb_command(e, RUC_START, dma_of(e, &e->shared->rx[e->rx_next]), true); }

static int start_chip(struct eepro100 *e)
{
    struct shared *s = e->shared;

    reset(e);

    for(unsigned i = 0; i < RX_SLOTS; i++)
    {
        s->rx[i].status  = 0;
        s->rx[i].command = cpu_to_le16(i == RX_SLOTS - 1 ? RFD_EL : 0);
        s->rx[i].link    = cpu_to_le32(dma_of(e, &s->rx[(i + 1) % RX_SLOTS]));
        s->rx[i].rbd     = cpu_to_le32(NO_TBD);
        s->rx[i].count   = 0;
        s->rx[i].size    = cpu_to_le16(BUFFER);
    }

    for(unsigned i = 0; i < TX_SLOTS; i++)
    {
        s->tx[i].status = cpu_to_le16(CB_C);
        s->tx[i].link   = cpu_to_le32(dma_of(e, &s->tx[(i + 1) % TX_SLOTS]));
    }

    e->rx_next = e->tx_next = e->tx_clean = e->tx_busy = 0;
    e->cu_started                                      = false;

    // Both bases at 0: every pointer is physical.
    scb_command(e, CUC_LOAD_BASE, 0, true);
    scb_command(e, RUC_LOAD_BASE, 0, true);

    if(!configure(e) || !set_address(e))
    {
        dev_err(&e->pdev->dev, "the controller does not run its set-up commands");
        return -EIO;
    }

    start_ru(e);
    scb_wait(e);
    w8(e, SCB_ACK, ACK_ALL);
    w8(e, SCB_MASK, 0);
    return 0;
}

static void reclaim_tx(struct eepro100 *e)
{
    while(e->tx_busy)
    {
        struct tcb *t      = &e->shared->tx[e->tx_clean];
        u16         status = le16_to_cpu(READ_ONCE(t->status));

        if(!(status & CB_C)) break;

        if(status & CB_OK)
        {
            e->netdev->stats.tx_packets++;
            e->netdev->stats.tx_bytes += le16_to_cpu(t->count) & 0x3FFF;
        }
        else
            e->netdev->stats.tx_errors++;

        e->tx_clean = (e->tx_clean + 1) % TX_SLOTS;
        e->tx_busy--;
    }

    if(netif_queue_stopped(e->netdev) && e->tx_busy < TX_SLOTS - 1) netif_wake_queue(e->netdev);
}

static int eepro100_poll(struct napi_struct *napi, int budget)
{
    struct eepro100 *e    = container_of(napi, struct eepro100, napi);
    int              done = 0;

    reclaim_tx(e);

    while(done < budget)
    {
        struct rfd *d      = &e->shared->rx[e->rx_next];
        u16         status = le16_to_cpu(READ_ONCE(d->status));

        if(!(status & RFD_C)) break;

        rmb();

        unsigned length = le16_to_cpu(d->count) & 0x3FFF;

        if(!(status & RFD_OK) || length < ETH_HLEN || length > BUFFER)
            e->netdev->stats.rx_errors++;
        else
        {
            struct sk_buff *skb = netdev_alloc_skb_ip_align(e->netdev, length);

            if(skb)
            {
                skb_put_data(skb, d->data, length);
                skb->protocol = eth_type_trans(skb, e->netdev);
                e->netdev->stats.rx_packets++;
                e->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                e->netdev->stats.rx_dropped++;
        }

        rx_give(e, e->rx_next);
        e->rx_next = (e->rx_next + 1) % RX_SLOTS;
        done++;
    }

    // Out of descriptors, or stopped: start again at the next one the driver will look at.
    if((r8(e, SCB_STATUS) & RU_STATE_MASK) != RU_STATE_READY)
    {
        e->netdev->stats.rx_over_errors++;
        start_ru(e);
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        scb_wait(e);
        w8(e, SCB_MASK, 0);
    }

    return done;
}

static irqreturn_t eepro100_interrupt(int irq, void *context)
{
    struct eepro100 *e = context;
    (void)irq;

    u8 ack = r8(e, SCB_ACK);

    if(!ack || ack == 0xFF) return IRQ_NONE;

    w8(e, SCB_ACK, ack);
    w8(e, SCB_MASK, MASK_ALL);
    napi_schedule(&e->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t eepro100_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct eepro100 *e = netdev_priv(netdev);

    reclaim_tx(e);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    // One slot stays free, so that the CU never reaches a block the driver is filling.
    if(e->tx_busy >= TX_SLOTS - 1)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned    slot = e->tx_next;
    struct tcb *t    = &e->shared->tx[slot];
    struct tcb *prev = &e->shared->tx[(slot + TX_SLOTS - 1) % TX_SLOTS];

    memcpy(t->data, skb->data, skb->len);
    t->status     = 0;
    t->command    = cpu_to_le16(CB_S | CB_TRANSMIT);
    t->tbd_array  = cpu_to_le32(NO_TBD);
    t->count      = cpu_to_le16(0x8000 | skb->len);
    t->threshold  = 0xE0;
    t->tbd_number = 0;
    dev_consume_skb_any(skb);
    wmb();

    e->tx_next = (slot + 1) % TX_SLOTS;
    e->tx_busy++;

    if(!e->cu_started)
    {
        scb_command(e, CUC_START, dma_of(e, t), true);
        e->cu_started = true;
    }
    else
    {
        // The block before goes on to this one, and the CU resumes if it had stopped there.
        prev->command = cpu_to_le16(CB_TRANSMIT);
        wmb();
        scb_command(e, CUC_RESUME, 0, false);
    }

    if(e->tx_busy >= TX_SLOTS - 1) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

/** Promiscuous mode is a configure command, which needs the CU idle: the controller is started again. */
static void eepro100_set_rx_mode(struct net_device *netdev)
{
    struct eepro100 *e = netdev_priv(netdev);

    if(netif_running(netdev) && start_chip(e) == 0) netif_wake_queue(netdev);
}

static int eepro100_open(struct net_device *netdev)
{
    struct eepro100 *e = netdev_priv(netdev);
    int              r = start_chip(e);

    if(r) return r;

    napi_enable(&e->napi);
    netif_start_queue(netdev);
    netif_carrier_on(netdev);
    return 0;
}

static int eepro100_stop(struct net_device *netdev)
{
    struct eepro100 *e = netdev_priv(netdev);

    reset(e);
    netif_stop_queue(netdev);
    napi_disable(&e->napi);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops eepro100_ops = {
    .ndo_open        = eepro100_open,
    .ndo_stop        = eepro100_stop,
    .ndo_start_xmit  = eepro100_xmit,
    .ndo_set_rx_mode = eepro100_set_rx_mode,
};

/**
 * The controller's name: the ICH chipsets' integrated ones by their device ID, the others by their PCI revision, as
 * Intel's manual lists them.
 */
static const char *chip_name(struct pci_dev *pdev)
{
    u16 d = pdev->device;

    if(d == 0x1029) return "Intel 82559 (ICH)";
    if(d == 0x1030) return "Intel 82559 InBusiness";
    if(d == 0x1059) return "Intel 82551QM";
    if(d == 0x2449 || d == 0x2459 || d == 0x245D) return "Intel 82562 (ICH2)";
    if(d >= 0x1031 && d <= 0x1038) return "Intel 82562 (ICH3)";
    if(d >= 0x1039 && d <= 0x103E) return "Intel 82562 (ICH4)";
    if(d >= 0x1050 && d <= 0x1057) return "Intel 82562 (ICH5)";
    if(d >= 0x1064 && d <= 0x106B) return "Intel 82562 (ICH6)";
    if((d >= 0x1091 && d <= 0x1095) || d == 0x10FE || d == 0x27DC) return "Intel 82562 (ICH7)";

    switch(pdev->revision)
    {
        case 0x01:
            return "Intel 82557A";
        case 0x02:
            return "Intel 82557B";
        case 0x03:
            return "Intel 82557C";
        case 0x04:
            return "Intel 82558A";
        case 0x05:
            return "Intel 82558B";
        case 0x06:
            return "Intel 82559A";
        case 0x07:
            return "Intel 82559B";
        case 0x08:
            return "Intel 82559C";
        case 0x09:
            return "Intel 82559ER";
        case 0x0C:
        case 0x0D:
        case 0x0E:
            return "Intel 82550";
        case 0x0F:
        case 0x10:
            return "Intel 82551";
        default:
            return "Intel 8255x";
    }
}

static int eepro100_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    if(pci_enable_device(pdev)) return -ENODEV;

    pci_set_master(pdev);

    struct net_device *netdev = alloc_etherdev(sizeof(struct eepro100));

    if(!netdev) return -ENOMEM;

    struct eepro100 *e = netdev_priv(netdev);
    int              r = -ENODEV;
    u8               mac[ETH_ALEN];

    e->pdev   = pdev;
    e->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, e);

    // The CSRs in memory in BAR 0, else the same ones as ports in BAR 1.
    e->io = pci_resource_flags(pdev, 0) & IORESOURCE_MEM ? pci_iomap(pdev, 0, 0x40) : pci_iomap(pdev, 1, 0x40);

    if(!e->io) goto fail;

    reset(e);

    unsigned width = 0;

    for(unsigned i = 0; i < 3; i++)
    {
        u16 word = ee_read(e, i, &width);

        mac[2 * i]     = (u8)word;
        mac[2 * i + 1] = (u8)(word >> 8);
    }

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    r         = -ENOMEM;
    e->shared = dma_alloc_coherent(&pdev->dev, sizeof(struct shared), &e->shared_dma, GFP_KERNEL);

    if(!e->shared) goto fail;

    if((r = request_irq(pdev->irq, eepro100_interrupt, IRQF_SHARED, DRV_NAME, e)) < 0) goto fail;

    netdev->netdev_ops = &eepro100_ops;
    netdev->dos64_card = chip_name(pdev);
    netif_napi_add(netdev, &e->napi, eepro100_poll);
    netif_carrier_off(netdev);

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, e);
        goto fail;
    }

    return 0;

fail:
    if(e->shared) dma_free_coherent(&pdev->dev, sizeof(struct shared), e->shared, e->shared_dma);

    free_netdev(netdev);
    return r;
}

static void eepro100_remove(struct pci_dev *pdev)
{
    struct eepro100 *e = pci_get_drvdata(pdev);

    unregister_netdev(e->netdev);
    free_irq(pdev->irq, e);
    reset(e);
    dma_free_coherent(&pdev->dev, sizeof(struct shared), e->shared, e->shared_dma);
    free_netdev(e->netdev);
}

static const struct pci_device_id eepro100_ids[] = {
    {PCI_VDEVICE(INTEL, 0x1229)},  // 82557, 82558, 82559, 82550, 82551; QEMU's i82550 to i82559c
    {PCI_VDEVICE(INTEL, 0x1209)},  // 82559ER, QEMU's i82559er
    {PCI_VDEVICE(INTEL, 0x1029)},  // 82559 ICH
    {PCI_VDEVICE(INTEL, 0x1030)},  // 82559 InBusiness 10/100
    {PCI_VDEVICE(INTEL, 0x1031)},  // ICH3 82562
    {PCI_VDEVICE(INTEL, 0x1032)},
    {PCI_VDEVICE(INTEL, 0x1033)},
    {PCI_VDEVICE(INTEL, 0x1034)},
    {PCI_VDEVICE(INTEL, 0x1038)},
    {PCI_VDEVICE(INTEL, 0x1039)},  // ICH4 82562
    {PCI_VDEVICE(INTEL, 0x103A)},
    {PCI_VDEVICE(INTEL, 0x103B)},
    {PCI_VDEVICE(INTEL, 0x103C)},
    {PCI_VDEVICE(INTEL, 0x103D)},
    {PCI_VDEVICE(INTEL, 0x103E)},
    {PCI_VDEVICE(INTEL, 0x1050)},  // ICH5 82562
    {PCI_VDEVICE(INTEL, 0x1051)},  // QEMU's i82562
    {PCI_VDEVICE(INTEL, 0x1052)},
    {PCI_VDEVICE(INTEL, 0x1053)},
    {PCI_VDEVICE(INTEL, 0x1054)},
    {PCI_VDEVICE(INTEL, 0x1055)},
    {PCI_VDEVICE(INTEL, 0x1056)},
    {PCI_VDEVICE(INTEL, 0x1057)},
    {PCI_VDEVICE(INTEL, 0x1059)},  // 82551QM
    {PCI_VDEVICE(INTEL, 0x1064)},  // ICH6 82562
    {PCI_VDEVICE(INTEL, 0x1065)},
    {PCI_VDEVICE(INTEL, 0x1066)},
    {PCI_VDEVICE(INTEL, 0x1067)},
    {PCI_VDEVICE(INTEL, 0x1068)},
    {PCI_VDEVICE(INTEL, 0x1069)},
    {PCI_VDEVICE(INTEL, 0x106A)},
    {PCI_VDEVICE(INTEL, 0x106B)},
    {PCI_VDEVICE(INTEL, 0x1091)},  // ICH7 82562
    {PCI_VDEVICE(INTEL, 0x1092)},
    {PCI_VDEVICE(INTEL, 0x1093)},
    {PCI_VDEVICE(INTEL, 0x1094)},
    {PCI_VDEVICE(INTEL, 0x1095)},
    {PCI_VDEVICE(INTEL, 0x10FE)},
    {PCI_VDEVICE(INTEL, 0x2449)},  // ICH2 82562, QEMU's i82801
    {PCI_VDEVICE(INTEL, 0x2459)},
    {PCI_VDEVICE(INTEL, 0x245D)},
    {PCI_VDEVICE(INTEL, 0x27DC)},  // ICH7 82562
    {0},
};

MODULE_DEVICE_TABLE(pci, eepro100_ids);

static struct pci_driver eepro100_driver = {
    .name     = DRV_NAME,
    .id_table = eepro100_ids,
    .probe    = eepro100_probe,
    .remove   = eepro100_remove,
};

module_pci_driver(eepro100_driver);