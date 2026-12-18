// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2019, 2020, 2023-2026 Kevin Lo <kevlo@openbsd.org>
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/**
 * @file rtl8125.c
 * @brief RTL8125.SYS: Realtek's RTL8125 2.5 Gbit/s Ethernet cards (the 8125A, 8125B, 8125BP and 8125D).
 *
 * Ported from OpenBSD's rge(4) driver (if_rge.c 1.53 and if_rgereg.h 1.24, ISC license, by Kevin Lo) to DOS64's
 * Linux driver interface (D128): its chip set-up, PHY parameters, reset and descriptor handling are rge's, its
 * interface to the system DOS64's. Linux's r8169 is GPL-2.0-only, so it is not ported.
 *
 * One receive ring of 256 and one transmit ring of 64 legacy descriptors (the 8125BP and 8125D receive into the
 * second format), 2 KiB buffers the frames are copied in and out of, no offloads, and one interrupt vector. A frame
 * the card splits over several buffers is dropped: the stack's MTU is 1500.
 *
 * Realtek's microcode for the MAC and the PHY is loaded from linux-firmware's file for the chip, in
 * \\DOS64\\FIRMWARE\\rtl_nic, a program run before the PHY's parameters are set, as Linux runs it; rge's own
 * microcode files, in another format, are not used. Without the file the chip is driven as the system's firmware left
 * its microcode.
 */

#define DRV_NAME        "rtl8125"
#define DOS64_LINK_NAME "RTL8125"

#include <linux/etherdevice.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/pci.h>
#include <linux/timer.h>

#include "../realtek/firmware.h"

/// Registers.

#define REG_MAC0             0x0000
#define REG_MAC4             0x0004
#define REG_MAR0             0x0008
#define REG_MAR4             0x000C
#define REG_TXDESC_ADDR_LO   0x0020
#define REG_TXDESC_ADDR_HI   0x0024
#define REG_INT_CFG0         0x0034
#define REG_CMD              0x0037
#define REG_IMR              0x0038
#define REG_ISR              0x003C
#define REG_TXCFG            0x0040
#define REG_RXCFG            0x0044
#define REG_TIMERCNT         0x0048
#define REG_EECMD            0x0050
#define REG_CFG1             0x0052
#define REG_CFG2             0x0053
#define REG_CFG5             0x0056
#define REG_TDFNR            0x0057
#define REG_TIMERINT0        0x0058
#define REG_TIMERINT1        0x005C
#define REG_CSIDR            0x0064
#define REG_CSIAR            0x0068
#define REG_PHYSTAT          0x006C
#define REG_PMCH             0x006F
#define REG_INT_CFG1         0x007A
#define REG_EPHYAR           0x0080
#define REG_TIMERINT2        0x008C
#define REG_TXSTART          0x0090
#define REG_MACOCP           0x00B0
#define REG_PHYOCP           0x00B8
#define REG_DLLPR            0x00D0
#define REG_TWICMD           0x00D2
#define REG_MCUCMD           0x00D3
#define REG_RXDESC_TYPE_CTRL 0x00D8
#define REG_RXMAXSIZE        0x00DA
#define REG_CPLUSCMD         0x00E0
#define REG_IM               0x00E2
#define REG_RXDESC_ADDR_LO   0x00E4
#define REG_RXDESC_ADDR_HI   0x00E8
#define REG_PPSW             0x00F2
#define REG_TIMERINT3        0x00F4
#define REG_INTMITI(i)       (0x0A00 + (i) * 4)
#define REG_PHYBASE          0x0A40
#define REG_ADDR0            0x19E0
#define REG_ADDR1            0x19E4
#define REG_RSS_CTRL         0x4500
#define REG_RXQUEUE_CTRL     0x4800
#define REG_EEE_TXIDLE_TIMER 0x6048

#define INT_CFG0_EN                0x01
#define INT_CFG0_TIMEOUT_BYPASS    0x02
#define INT_CFG0_MITIGATION_BYPASS 0x04
#define INT_CFG0_AUTO_CLEAR_IMR    0x20

#define CMD_TXENB   0x04
#define CMD_RXENB   0x08
#define CMD_RESET   0x10
#define CMD_STOPREQ 0x80

#define ISR_RX_OK           0x00000001
#define ISR_RX_ERR          0x00000002
#define ISR_TX_OK           0x00000004
#define ISR_TX_ERR          0x00000008
#define ISR_RX_DESC_UNAVAIL 0x00000010
#define ISR_LINKCHG         0x00000020
#define ISR_RX_FIFO_OFLOW   0x00000040
#define ISR_TX_DESC_UNAVAIL 0x00000080
#define ISR_PCS_TIMEOUT     0x00004000
#define ISR_SYSTEM_ERR      0x00008000
#define INTERRUPTS                                                                                             \
    (ISR_RX_OK | ISR_RX_ERR | ISR_TX_OK | ISR_TX_ERR | ISR_RX_DESC_UNAVAIL | ISR_LINKCHG | ISR_RX_FIFO_OFLOW | \
     ISR_TX_DESC_UNAVAIL | ISR_SYSTEM_ERR)

#define TXCFG_HWREV  0x7CF00000
#define TXCFG_CONFIG 0x03000700

#define RXCFG_ALLPHYS      0x00000001
#define RXCFG_INDIV        0x00000002
#define RXCFG_MULTI        0x00000004
#define RXCFG_BROAD        0x00000008
#define RXCFG_RUNT         0x00000010
#define RXCFG_ERRPKT       0x00000020
#define RXCFG_VLANPHYS     0x00008000
#define RXCFG_ENBDESCV1    0x01000000
#define RXCFG_CONFIG       0x41000400
#define RXCFG_CONFIG_8125B 0x41000C00
#define RXCFG_CONFIG_8125D 0x41200C00
#define RXCFG_FILTER       (RXCFG_ALLPHYS | RXCFG_INDIV | RXCFG_MULTI | RXCFG_BROAD | RXCFG_RUNT | RXCFG_ERRPKT)

#define EECMD_WRITECFG   0xC0
#define CFG1_SPEED_DOWN  0x10
#define CFG2_CLKREQ_EN   0x80
#define CFG5_PME_STS     0x01
#define PHYSTAT_FDX      0x0001
#define PHYSTAT_LINK     0x0002
#define PHYSTAT_10MBPS   0x0004
#define PHYSTAT_100MBPS  0x0008
#define PHYSTAT_1000MBPS 0x0010
#define PHYSTAT_2500MBPS 0x0400

#define CSIAR_BYTE_EN       0x0000000F
#define CSIAR_BYTE_EN_SHIFT 12
#define CSIAR_ADDR_MASK     0x00000FFF
#define CSIAR_BUSY          0x80000000
#define EPHYAR_DATA_MASK    0x0000FFFF
#define EPHYAR_BUSY         0x80000000
#define EPHYAR_ADDR_MASK    0x0000007F
#define EPHYAR_ADDR_SHIFT   16
#define OCP_DATA_MASK       0x0000FFFF
#define OCP_BUSY            0x80000000
#define OCP_ADDR_SHIFT      16

#define TXSTART_START        0x0001
#define DLLPR_PFM_EN         0x40
#define DLLPR_TX_10M_PS_EN   0x80
#define MCUCMD_RXFIFO_EMPTY  0x10
#define MCUCMD_TXFIFO_EMPTY  0x20
#define MCUCMD_IS_OOB        0x80
#define RXDESC_TYPE_DROP_CRC 0x01
#define CPLUSCMD_RXCSUM      0x0020

/// The PHY's standard registers, reached through its OCP window.
#define MII_BMCR          0x00
#define MII_ANAR          0x04
#define MII_100T2CR       0x09
#define BMCR_RESET        0x8000
#define BMCR_AUTOEN       0x1000
#define BMCR_PDOWN        0x0800
#define BMCR_STARTNEG     0x0200
#define ANAR_10           0x0020
#define ANAR_10_FD        0x0040
#define ANAR_TX           0x0080
#define ANAR_TX_FD        0x0100
#define ANAR_FC           0x0400
#define ANAR_PAUSE_ASYM   0x0800
#define GTCR_ADV_1000THDX 0x0100
#define GTCR_ADV_1000TFDX 0x0200
#define ADV_2500TFDX      0x0080

/// Descriptors. Transmit ones and the first receive format are 32 bytes, the second receive format 16.

#define TD_EOF  0x10000000
#define TD_SOF  0x20000000
#define TD_EOR  0x40000000
#define TD_OWN  0x80000000
#define TD_COLL 0x001F0000
#define TD_ERR  0x00800000

#define RD_FRAGLEN    0x00003FFF
#define RD_RXERRSUM   0x00100000
#define RD_EOF        0x01000000
#define RD_SOF        0x02000000
#define RD_RXERRSUM_2 0x00400000
#define RD_EOF_2      0x10000000
#define RD_SOF_2      0x20000000
#define RD_EOR        0x40000000
#define RD_OWN        0x80000000

struct tx_desc
{
    __le32 cmdsts;
    __le32 extsts;
    __le64 address;
    __le32 reserved[4];
};

struct rx_desc
{
    __le32 reserved[4];
    __le64 address;
    __le32 extsts;
    __le32 cmdsts;
};

struct rx_desc_2
{
    __le64 address;
    __le32 extsts;
    __le32 cmdsts;
};

#define RX_SLOTS 256
#define TX_SLOTS 64
#define BUFFER   2048

#define OCP_STD_PHY_BASE 0xA400  ///< Where the PHY's standard registers are in its OCP window.

#define JUMBO_FRAMELEN 16384
#define TIMEOUT        100

enum mac_type
{
    MAC_R25,
    MAC_R25B,
    MAC_R25BP,
    MAC_R25D_1,
    MAC_R25D_2,
};

#define TYPE_R25D(t) ((t)->type == MAC_R25D_1 || (t)->type == MAC_R25D_2)

struct rtl8125
{
    struct pci_dev    *pdev;
    struct net_device *netdev;
    struct napi_struct napi;
    struct timer_list  timer;
    void __iomem      *io;
    enum mac_type      type;
    bool               rx_desc_2;  ///< The 8125BP and 8125D receive into the second, 16-byte, format.
    rtl_fw             fw;         ///< Realtek's microcode, when its file is there.
    u16                ocp_base;   ///< The page the firmware's program has selected.

    void      *rx_ring;
    dma_addr_t rx_ring_dma;
    u8        *rx_buffers;
    dma_addr_t rx_buffers_dma;
    unsigned   rx_next;

    struct tx_desc *tx_ring;
    dma_addr_t      tx_ring_dma;
    u8             *tx_buffers;
    dma_addr_t      tx_buffers_dma;
    unsigned        tx_next, tx_clean, tx_busy;
};

static u8 r8(struct rtl8125 *t, unsigned reg) { return ioread8((u8 __iomem *)t->io + reg); }

static u16 r16(struct rtl8125 *t, unsigned reg) { return ioread16((u8 __iomem *)t->io + reg); }

static u32 r32(struct rtl8125 *t, unsigned reg) { return ioread32((u8 __iomem *)t->io + reg); }

static void w8(struct rtl8125 *t, unsigned reg, u8 v) { iowrite8(v, (u8 __iomem *)t->io + reg); }

static void w16(struct rtl8125 *t, unsigned reg, u16 v) { iowrite16(v, (u8 __iomem *)t->io + reg); }

static void w32(struct rtl8125 *t, unsigned reg, u32 v) { iowrite32(v, (u8 __iomem *)t->io + reg); }

static void set8(struct rtl8125 *t, unsigned reg, u8 v) { w8(t, reg, r8(t, reg) | v); }

static void clear8(struct rtl8125 *t, unsigned reg, u8 v) { w8(t, reg, r8(t, reg) & ~v); }

static void clear16(struct rtl8125 *t, unsigned reg, u16 v) { w16(t, reg, r16(t, reg) & ~v); }

static void clear32(struct rtl8125 *t, unsigned reg, u32 v) { w32(t, reg, r32(t, reg) & ~v); }

/// The MAC's and the PHY's internal registers, through their OCP windows; the PCIe PHY's and the PCI configuration's.

static void mac_write(struct rtl8125 *t, u16 reg, u16 value)
{ w32(t, REG_MACOCP, ((u32)(reg >> 1) << OCP_ADDR_SHIFT | value) | OCP_BUSY); }

static u16 mac_read(struct rtl8125 *t, u16 reg)
{
    w32(t, REG_MACOCP, (u32)(reg >> 1) << OCP_ADDR_SHIFT);
    return (u16)(r32(t, REG_MACOCP) & OCP_DATA_MASK);
}

static void mac_modify(struct rtl8125 *t, u16 reg, u16 clear, u16 set)
{ mac_write(t, reg, (u16)((mac_read(t, reg) & ~clear) | set)); }

static void phy_write(struct rtl8125 *t, u16 reg, u16 value)
{
    w32(t, REG_PHYOCP, (u32)(reg >> 1) << OCP_ADDR_SHIFT | OCP_BUSY | value);

    for(int i = 0; i < 20000 && (r32(t, REG_PHYOCP) & OCP_BUSY); i++) udelay(1);
}

/** Reads a PHY register: the flag the write clears when done is set by a read when the value is there. */
static u16 phy_read(struct rtl8125 *t, u16 reg)
{
    u32 value = 0;

    w32(t, REG_PHYOCP, (u32)(reg >> 1) << OCP_ADDR_SHIFT);

    for(int i = 0; i < 20000; i++)
    {
        udelay(1);
        value = r32(t, REG_PHYOCP);

        if(value & OCP_BUSY) break;
    }

    return (u16)(value & OCP_DATA_MASK);
}

static void phy_modify(struct rtl8125 *t, u16 reg, u16 clear, u16 set)
{ phy_write(t, reg, (u16)((phy_read(t, reg) & ~clear) | set)); }

/** The address in the OCP window of standard PHY register @p reg (rge's rge_write_phy() with address 0). */
static u16 mii_address(unsigned reg) { return (u16)(((REG_PHYBASE + reg / 8) << 4) + ((reg % 8) << 1)); }

static void mii_write(struct rtl8125 *t, unsigned reg, u16 value) { phy_write(t, mii_address(reg), value); }

static u16 mii_read(struct rtl8125 *t, unsigned reg) { return phy_read(t, mii_address(reg)); }

static void ephy_write(struct rtl8125 *t, u16 reg, u16 value)
{
    w32(t, REG_EPHYAR, (u32)(reg & EPHYAR_ADDR_MASK) << EPHYAR_ADDR_SHIFT | EPHYAR_BUSY | value);

    for(int i = 0; i < 20000 && (r32(t, REG_EPHYAR) & EPHYAR_BUSY); i++) udelay(1);

    udelay(20);
}

static u16 ephy_read(struct rtl8125 *t, u16 reg)
{
    u32 value = 0;

    w32(t, REG_EPHYAR, (u32)(reg & EPHYAR_ADDR_MASK) << EPHYAR_ADDR_SHIFT);

    for(int i = 0; i < 20000; i++)
    {
        udelay(1);
        value = r32(t, REG_EPHYAR);

        if(value & EPHYAR_BUSY) break;
    }

    udelay(20);
    return (u16)(value & EPHYAR_DATA_MASK);
}

static void ephy_modify(struct rtl8125 *t, u16 reg, u16 clear, u16 set)
{ ephy_write(t, reg, (u16)((ephy_read(t, reg) & ~clear) | set)); }

static void csi_write(struct rtl8125 *t, u32 reg, u32 value)
{
    w32(t, REG_CSIDR, value);
    w32(t, REG_CSIAR, (reg & CSIAR_ADDR_MASK) | CSIAR_BYTE_EN << CSIAR_BYTE_EN_SHIFT | CSIAR_BUSY);

    for(int i = 0; i < 20000 && (r32(t, REG_CSIAR) & CSIAR_BUSY); i++) udelay(1);

    udelay(20);
}

static u32 csi_read(struct rtl8125 *t, u32 reg)
{
    w32(t, REG_CSIAR, (reg & CSIAR_ADDR_MASK) | CSIAR_BYTE_EN << CSIAR_BYTE_EN_SHIFT);

    for(int i = 0; i < 20000 && !(r32(t, REG_CSIAR) & CSIAR_BUSY); i++) udelay(1);

    udelay(20);
    return r32(t, REG_CSIDR);
}

static void config_modify(struct rtl8125 *t, int offset, u32 clear, u32 set)
{
    u32 value;

    pci_read_config_dword(t->pdev, offset, &value);
    pci_write_config_dword(t->pdev, offset, (value & ~clear) | set);
}

/// Chip set-up, as rge does it.

static void patch_phy_mcu(struct rtl8125 *t, int set)
{
    phy_modify(t, 0xB820, set ? 0 : 0x0010, set ? 0x0010 : 0);

    for(int i = 0; i < 1000; i++)
    {
        if(!!(phy_read(t, 0xB800) & 0x0040) == !!set) return;

        udelay(100);
    }

    dev_err(&t->pdev->dev, "timeout waiting to patch the PHY's MCU");
}

static void disable_aspm_clkreq(struct rtl8125 *t)
{
    bool unlock = (r8(t, REG_EECMD) & EECMD_WRITECFG) != EECMD_WRITECFG;

    if(unlock) set8(t, REG_EECMD, EECMD_WRITECFG);

    clear8(t, REG_CFG2, CFG2_CLKREQ_EN);
    clear8(t, REG_CFG5, CFG5_PME_STS);

    if(unlock) clear8(t, REG_EECMD, EECMD_WRITECFG);
}

static int reset(struct rtl8125 *t)
{
    clear32(t, REG_RXCFG, RXCFG_FILTER);

    // RXDV gate on, then wait for the FIFOs to empty.
    set8(t, REG_PPSW, 0x08);
    set8(t, REG_CMD, CMD_STOPREQ);
    udelay(200);

    for(int i = 0; i < 3000; i++)
    {
        udelay(50);

        if((r8(t, REG_MCUCMD) & (MCUCMD_RXFIFO_EMPTY | MCUCMD_TXFIFO_EMPTY)) ==
           (MCUCMD_RXFIFO_EMPTY | MCUCMD_TXFIFO_EMPTY))
            break;
    }

    if(t->type != MAC_R25)
        for(int i = 0; i < 3000; i++)
        {
            udelay(50);

            if((r16(t, REG_IM) & 0x0103) == 0x0103) break;
        }

    w8(t, REG_CMD, r8(t, REG_CMD) & (CMD_TXENB | CMD_RXENB));
    w8(t, REG_CMD, CMD_RESET);

    for(int i = 0; i < TIMEOUT; i++)
    {
        udelay(100);

        if(!(r8(t, REG_CMD) & CMD_RESET)) return 0;
    }

    dev_err(&t->pdev->dev, "the reset never completed");
    return -ETIMEDOUT;
}

static int hw_reset(struct rtl8125 *t)
{
    w32(t, REG_IMR, 0);
    w32(t, REG_ISR, r32(t, REG_ISR));
    w32(t, REG_TIMERINT0, 0);
    w32(t, REG_TIMERINT1, 0);
    w32(t, REG_TIMERINT2, 0);
    w32(t, REG_TIMERINT3, 0);
    return reset(t);
}

static int exit_oob(struct rtl8125 *t)
{
    // RealWoW off.
    mac_write(t, 0xC0BC, 0x00FF);

    int r = reset(t);

    if(r) return r;

    clear8(t, REG_MCUCMD, MCUCMD_IS_OOB);
    mac_modify(t, 0xE8DE, 0x4000, 0);

    for(int i = 0; i < 10 && !(r16(t, REG_TWICMD) & 0x0200); i++) udelay(100);

    // The receive FIFO's thresholds; rge's rge_get_rx_fifo_full_r25() for an MTU of 1500.
    mac_write(t, 0xC0AA, 0x06BE);
    mac_write(t, 0xC0A6, (u16)(((14125 + ETH_DATA_LEN) >> 4) & 0xFFFF));
    mac_write(t, 0xC01E, 0x5555);

    for(int i = 0; i < 10 && !(r16(t, REG_TWICMD) & 0x0200); i++) udelay(100);

    if(mac_read(t, 0xD42C) & 0x0100)
    {
        for(int i = 0; i < TIMEOUT && (phy_read(t, 0xA420) & 0x0007) != 2; i++) mdelay(1);

        mac_modify(t, 0xD42C, 0x0100, 0);

        if(t->type != MAC_R25) phy_modify(t, 0xA466, 0x0001, 0);

        phy_modify(t, 0xA468, 0x000A, 0);
    }

    return 0;
}

static void set_phy_power(struct rtl8125 *t, bool on)
{
    if(on)
    {
        set8(t, REG_PMCH, 0xC0);
        mii_write(t, MII_BMCR, BMCR_AUTOEN);

        for(int i = 0; i < TIMEOUT && (phy_read(t, 0xA420) & 0x0007) != 3; i++) mdelay(1);
    }
    else
    {
        mii_write(t, MII_BMCR, BMCR_AUTOEN | BMCR_PDOWN);
        clear8(t, REG_PMCH, 0x80);
        clear8(t, REG_PPSW, 0x40);
    }
}

static void hw_init(struct rtl8125 *t)
{
    disable_aspm_clkreq(t);
    clear8(t, 0xF1, 0x80);

    if(TYPE_R25D(t)) mac_modify(t, 0xD434, 0, 0x0002);

    // UPS off. The MAC's microcode is the firmware file's to load, with the PHY's.
    mac_modify(t, 0xD40A, 0x0010, 0);

    // PHY power saving off.
    if(t->type == MAC_R25 && phy_read(t, 0xC416) != 0x0500)
    {
        patch_phy_mcu(t, 1);
        phy_write(t, 0xC416, 0);
        phy_write(t, 0xC416, 0x0500);
        patch_phy_mcu(t, 0);
    }

    // PCIe uncorrectable error status.
    config_modify(t, 0x108, 0, 0x00100000);
}

static int chip_init(struct rtl8125 *t)
{
    int r = exit_oob(t);

    if(r) return r;

    set_phy_power(t, true);
    hw_init(t);
    return hw_reset(t);
}

static const struct
{
    u16 reg, value;
} r25_ephy[] =
    {
        {0x0004, 0xD000},
        {0x000A, 0x8653},
        {0x0023, 0xAB66},
        {0x0020, 0x9455},
        {0x0021, 0x99FF},
        {0x0029, 0xFE04},
        {0x0044, 0xD000},
        {0x004A, 0x8653},
        {0x0063, 0xAB66},
        {0x0060, 0x9455},
        {0x0061, 0x99FF},
        {0x0069, 0xFE04},
},
  r25b_ephy[] = {
      {0x000B, 0xA908}, {0x001E, 0x20EB}, {0x0022, 0x0023}, {0x0002, 0x60C2}, {0x0029, 0xFF00},
      {0x004B, 0xA908}, {0x005E, 0x28EB}, {0x0062, 0x0023}, {0x0042, 0x60C2}, {0x0069, 0xFF00},
  };

static void ephy_config(struct rtl8125 *t)
{
    if(t->type == MAC_R25)
    {
        for(unsigned i = 0; i < ARRAY_SIZE(r25_ephy); i++) ephy_write(t, r25_ephy[i].reg, r25_ephy[i].value);

        for(u16 lane = 0; lane <= 0x40; lane += 0x40)
        {
            ephy_modify(t, lane + 0x002A, 0x7000, 0x3000);
            ephy_modify(t, lane + 0x0019, 0x0040, 0);
            ephy_modify(t, lane + 0x001B, 0, 0x0E00);
            ephy_modify(t, lane + 0x001B, 0x7000, 0);
            ephy_write(t, lane + 0x0002, 0x6042);
            ephy_write(t, lane + 0x0006, 0x0014);
        }
    }
    else if(t->type == MAC_R25B)
        for(unsigned i = 0; i < ARRAY_SIZE(r25b_ephy); i++) ephy_write(t, r25b_ephy[i].reg, r25b_ephy[i].value);
}

/// The firmware file's program: the PHY's registers are paged from its standard ones, the MAC's from page 0.

static u16 fw_phy_read(void *context, unsigned reg)
{
    struct rtl8125 *t = context;

    if(reg == 0x1F) return t->ocp_base == OCP_STD_PHY_BASE ? 0 : (u16)(t->ocp_base >> 4);

    if(t->ocp_base != OCP_STD_PHY_BASE) reg -= 0x10;

    return phy_read(t, (u16)(t->ocp_base + reg * 2));
}

static void fw_phy_write(void *context, unsigned reg, u16 value)
{
    struct rtl8125 *t = context;

    if(reg == 0x1F)
    {
        t->ocp_base = value ? (u16)(value << 4) : OCP_STD_PHY_BASE;
        return;
    }

    if(t->ocp_base != OCP_STD_PHY_BASE) reg -= 0x10;

    phy_write(t, (u16)(t->ocp_base + reg * 2), value);
}

static u16 fw_mac_read(void *context, unsigned reg)
{
    struct rtl8125 *t = context;

    return mac_read(t, (u16)(t->ocp_base + reg));
}

static void fw_mac_write(void *context, unsigned reg, u16 value)
{
    struct rtl8125 *t = context;

    if(reg == 0x1F)
        t->ocp_base = (u16)(value << 4);
    else
        mac_write(t, (u16)(t->ocp_base + reg), value);
}

/** Runs the firmware file's program, then waits for the PHY's reset it may have started. */
static void apply_firmware(struct rtl8125 *t)
{
    if(!t->fw.code) return;

    const rtl_fw_access access = {t, fw_phy_read, fw_phy_write, fw_mac_read, fw_mac_write};

    t->ocp_base = OCP_STD_PHY_BASE;
    rtl_fw_run(&t->fw, &access);
    t->ocp_base = OCP_STD_PHY_BASE;

    for(int i = 0; i < 600 && (mii_read(t, MII_BMCR) & BMCR_RESET); i++) mdelay(1);
}

/// The PHY's parameters for each chip, from rge, less the loading of its microcode, which the firmware file does.

static void phy_config_r25(struct rtl8125 *t)
{
    unsigned         i;
    static const u16 mac_cfg3_a438_value[] = {0x0043, 0x00a7, 0x00d6, 0x00ec, 0x00f6, 0x00fb, 0x00fd, 0x00ff,
                                              0x00bb, 0x0058, 0x0029, 0x0013, 0x0009, 0x0004, 0x0002};

    static const u16 mac_cfg3_b88e_value[] = {
        0xc091, 0x6e12, 0xc092, 0x1214, 0xc094, 0x1516, 0xc096, 0x171b, 0xc098, 0x1b1c, 0xc09a, 0x1f1f,
        0xc09c, 0x2021, 0xc09e, 0x2224, 0xc0a0, 0x2424, 0xc0a2, 0x2424, 0xc0a4, 0x2424, 0xc018, 0x0af2,
        0xc01a, 0x0d4a, 0xc01c, 0x0f26, 0xc01e, 0x118d, 0xc020, 0x14f3, 0xc022, 0x175a, 0xc024, 0x19c0,
        0xc026, 0x1c26, 0xc089, 0x6050, 0xc08a, 0x5f6e, 0xc08c, 0x6e6e, 0xc08e, 0x6e6e, 0xc090, 0x6e12};

    phy_modify(t, 0xad4e, 0, 0x0010);
    phy_modify(t, 0xad16, 0x03ff, 0x03ff);
    phy_modify(t, 0xad32, 0x003f, 0x0006);
    phy_modify(t, 0xac08, 0x1000, 0);
    phy_modify(t, 0xac08, 0x0100, 0);
    phy_modify(t, 0xacc0, 0x0003, 0x0002);
    phy_modify(t, 0xad40, 0x00e0, 0x0040);
    phy_modify(t, 0xad40, 0x0007, 0x0004);
    phy_modify(t, 0xac14, 0x0080, 0);
    phy_modify(t, 0xac80, 0x0300, 0);
    phy_modify(t, 0xac5e, 0x0007, 0x0002);
    phy_write(t, 0xad4c, 0x00a8);
    phy_write(t, 0xac5c, 0x01ff);
    phy_modify(t, 0xac8a, 0x00f0, 0x0030);
    phy_write(t, 0xb87c, 0x8157);
    phy_modify(t, 0xb87e, 0xff00, 0x0500);
    phy_write(t, 0xb87c, 0x8159);
    phy_modify(t, 0xb87e, 0xff00, 0x0700);
    phy_write(t, 0xb87c, 0x80a2);
    phy_write(t, 0xb87e, 0x0153);
    phy_write(t, 0xb87c, 0x809c);
    phy_write(t, 0xb87e, 0x0153);

    phy_write(t, 0xa436, 0x81b3);
    for(i = 0; i < ARRAY_SIZE(mac_cfg3_a438_value); i++) phy_write(t, 0xa438, mac_cfg3_a438_value[i]);
    for(i = 0; i < 25; i++) phy_write(t, 0xa438, 0);
    phy_write(t, 0xa436, 0x8257);
    phy_write(t, 0xa438, 0x020f);
    phy_write(t, 0xa436, 0x80ea);
    phy_write(t, 0xa438, 0x7843);

    patch_phy_mcu(t, 1);
    phy_modify(t, 0xb896, 0x0001, 0);
    phy_modify(t, 0xb892, 0xff00, 0);
    for(i = 0; i < ARRAY_SIZE(mac_cfg3_b88e_value); i += 2)
    {
        phy_write(t, 0xb88e, mac_cfg3_b88e_value[i]);
        phy_write(t, 0xb890, mac_cfg3_b88e_value[i + 1]);
    }
    phy_modify(t, 0xb896, 0, 0x0001);
    patch_phy_mcu(t, 0);

    phy_modify(t, 0xd068, 0, 0x2000);
    phy_write(t, 0xa436, 0x81a2);
    phy_modify(t, 0xa438, 0, 0x0100);
    phy_modify(t, 0xb54c, 0xff00, 0xdb00);
    phy_modify(t, 0xa454, 0x0001, 0);
    phy_modify(t, 0xa5d4, 0, 0x0020);
    phy_modify(t, 0xad4e, 0x0010, 0);
    phy_modify(t, 0xa86a, 0x0001, 0);
    phy_modify(t, 0xa442, 0, 0x0800);
    phy_modify(t, 0xa424, 0, 0x0008);
}

static void phy_config_r25b(struct rtl8125 *t)
{
    unsigned i;

    phy_modify(t, 0xa442, 0, 0x0800);
    phy_modify(t, 0xac46, 0x00f0, 0x0090);
    phy_modify(t, 0xad30, 0x0003, 0x0001);
    phy_write(t, 0xb87c, 0x80f5);
    phy_write(t, 0xb87e, 0x760e);
    phy_write(t, 0xb87c, 0x8107);
    phy_write(t, 0xb87e, 0x360e);
    phy_write(t, 0xb87c, 0x8551);
    phy_modify(t, 0xb87e, 0xff00, 0x0800);
    phy_modify(t, 0xbf00, 0xe000, 0xa000);
    phy_modify(t, 0xbf46, 0x0f00, 0x0300);
    for(i = 0; i < 10; i++)
    {
        phy_write(t, 0xa436, 0x8044 + i * 6);
        phy_write(t, 0xa438, 0x2417);
    }
    phy_modify(t, 0xa4ca, 0, 0x0040);
    phy_modify(t, 0xbf84, 0xe000, 0xa000);
    phy_write(t, 0xa436, 0x8170);
    phy_modify(t, 0xa438, 0x2700, 0xd800);
    phy_write(t, 0xb87c, 0x8015);
    phy_modify(t, 0xb87e, 0, 0x0100);
    (void)phy_read(t, 0xb906);
    phy_modify(t, 0xa424, 0, 0x0008);
}

static void phy_config_r25bp(struct rtl8125 *t)
{

    phy_modify(t, 0xa442, 0, 0x0800);
    phy_write(t, 0xa436, 0x8010);
    phy_modify(t, 0xa438, 0x0800, 0);
    phy_write(t, 0xb87c, 0x8088);
    phy_modify(t, 0xb87e, 0xff00, 0x9000);
    phy_write(t, 0xb87c, 0x808f);
    phy_modify(t, 0xb87e, 0xff00, 0x9000);
    phy_write(t, 0xa436, 0x8174);
    phy_modify(t, 0xa438, 0x2000, 0x1800);
}

static void phy_config_r25d_1(struct rtl8125 *t)
{
    unsigned i;

    phy_modify(t, 0xa442, 0, 0x0800);

    patch_phy_mcu(t, 1);
    phy_modify(t, 0xbf96, 0, 0x8000);
    phy_modify(t, 0xbf94, 0x0007, 0x0005);
    phy_modify(t, 0xbf8e, 0x3c00, 0x2800);
    phy_modify(t, 0xbcd8, 0xc000, 0x4000);
    phy_modify(t, 0xbcd8, 0, 0xc000);
    phy_modify(t, 0xbcd8, 0xc000, 0x4000);
    phy_modify(t, 0xbc80, 0x001f, 0x0004);
    phy_modify(t, 0xbc82, 0, 0xe000);
    phy_modify(t, 0xbc82, 0, 0x1c00);
    phy_modify(t, 0xbc80, 0x001f, 0x0005);
    phy_modify(t, 0xbc82, 0x00e0, 0x0040);
    phy_modify(t, 0xbc82, 0, 0x001c);
    phy_modify(t, 0xbcd8, 0xc000, 0);
    phy_modify(t, 0xbcd8, 0xc000, 0x8000);
    phy_modify(t, 0xbcd8, 0xc000, 0);
    phy_modify(t, 0xbd70, 0x0100, 0);
    phy_modify(t, 0xa466, 0, 0x0002);
    phy_write(t, 0xa436, 0x836a);
    phy_modify(t, 0xa438, 0xff00, 0);
    patch_phy_mcu(t, 0);

    phy_write(t, 0xb87c, 0x832c);
    phy_modify(t, 0xb87e, 0xff00, 0x0500);
    phy_modify(t, 0xb106, 0x0700, 0x0100);
    phy_modify(t, 0xb206, 0x0700, 0x0200);
    phy_modify(t, 0xb306, 0x0700, 0x0300);
    phy_write(t, 0xb87c, 0x80cb);
    phy_modify(t, 0xb87e, 0xff00, 0x0300);
    phy_write(t, 0xbcf4, 0x0000);
    phy_write(t, 0xbcf6, 0x0000);
    phy_write(t, 0xbc12, 0x0000);
    phy_write(t, 0xb87c, 0x844d);
    phy_modify(t, 0xb87e, 0xff00, 0x0200);

    phy_write(t, 0xb87c, 0x8feb);
    phy_modify(t, 0xb87e, 0xff00, 0x0100);
    phy_write(t, 0xb87c, 0x8fe9);
    phy_modify(t, 0xb87e, 0xff00, 0x0600);

    phy_modify(t, 0xac7e, 0x01fc, 0x00b4);
    phy_write(t, 0xb87c, 0x8105);
    phy_modify(t, 0xb87e, 0xff00, 0x7a00);
    phy_write(t, 0xb87c, 0x8117);
    phy_modify(t, 0xb87e, 0xff00, 0x3a00);
    phy_write(t, 0xb87c, 0x8103);
    phy_modify(t, 0xb87e, 0xff00, 0x7400);
    phy_write(t, 0xb87c, 0x8115);
    phy_modify(t, 0xb87e, 0xff00, 0x3400);
    phy_modify(t, 0xad40, 0x0030, 0);
    phy_modify(t, 0xad66, 0x000f, 0x0007);
    phy_modify(t, 0xad68, 0xf000, 0x8000);
    phy_modify(t, 0xad68, 0x0f00, 0x0500);
    phy_modify(t, 0xad68, 0x000f, 0x0002);
    phy_modify(t, 0xad6a, 0xf000, 0x7000);
    phy_write(t, 0xac50, 0x01e8);
    phy_write(t, 0xa436, 0x81fa);
    phy_modify(t, 0xa438, 0xff00, 0x5400);
    phy_modify(t, 0xa864, 0x00f0, 0x00c0);
    phy_modify(t, 0xa42c, 0x00ff, 0x0002);
    phy_write(t, 0xa436, 0x80e1);
    phy_modify(t, 0xa438, 0xff00, 0x0f00);
    phy_write(t, 0xa436, 0x80de);
    phy_modify(t, 0xa438, 0xf000, 0x0700);
    phy_modify(t, 0xa846, 0, 0x0080);
    phy_write(t, 0xa436, 0x80ba);
    phy_write(t, 0xa438, 0x8a04);
    phy_write(t, 0xa436, 0x80bd);
    phy_modify(t, 0xa438, 0xff00, 0xca00);
    phy_write(t, 0xa436, 0x80b7);
    phy_modify(t, 0xa438, 0xff00, 0xb300);
    phy_write(t, 0xa436, 0x80ce);
    phy_write(t, 0xa438, 0x8a04);
    phy_write(t, 0xa436, 0x80d1);
    phy_modify(t, 0xa438, 0xff00, 0xca00);
    phy_write(t, 0xa436, 0x80cb);
    phy_modify(t, 0xa438, 0xff00, 0xbb00);
    phy_write(t, 0xa436, 0x80a6);
    phy_write(t, 0xa438, 0x4909);
    phy_write(t, 0xa436, 0x80a8);
    phy_write(t, 0xa438, 0x05b8);
    phy_write(t, 0xa436, 0x8200);
    phy_modify(t, 0xa438, 0xff00, 0x5800);
    phy_write(t, 0xa436, 0x8ff1);
    phy_write(t, 0xa438, 0x7078);
    phy_write(t, 0xa436, 0x8ff3);
    phy_write(t, 0xa438, 0x5d78);
    phy_write(t, 0xa436, 0x8ff5);
    phy_write(t, 0xa438, 0x7862);
    phy_write(t, 0xa436, 0x8ff7);
    phy_modify(t, 0xa438, 0xff00, 0x1400);

    phy_write(t, 0xa436, 0x814c);
    phy_write(t, 0xa438, 0x8455);
    phy_write(t, 0xa436, 0x814e);
    phy_write(t, 0xa438, 0x84a6);
    phy_write(t, 0xa436, 0x8163);
    phy_modify(t, 0xa438, 0xff00, 0x0600);
    phy_write(t, 0xa436, 0x816a);
    phy_modify(t, 0xa438, 0xff00, 0x0500);
    phy_write(t, 0xa436, 0x8171);
    phy_modify(t, 0xa438, 0xff00, 0x1f00);

    phy_modify(t, 0xbc3a, 0x000f, 0x0006);
    for(i = 0; i < 10; i++)
    {
        phy_write(t, 0xa436, 0x8064 + i * 3);
        phy_modify(t, 0xa438, 0x0700, 0);
    }
    phy_modify(t, 0xbfa0, 0xff70, 0x5500);
    phy_write(t, 0xbfa2, 0x9d00);
    phy_write(t, 0xa436, 0x8165);
    phy_modify(t, 0xa438, 0x0700, 0x0200);

    phy_write(t, 0xa436, 0x8019);
    phy_modify(t, 0xa438, 0, 0x0100);
    phy_write(t, 0xa436, 0x8fe3);
    phy_write(t, 0xa438, 0x0005);
    phy_write(t, 0xa438, 0x0000);
    phy_write(t, 0xa438, 0x00ed);
    phy_write(t, 0xa438, 0x0502);
    phy_write(t, 0xa438, 0x0b00);
    phy_write(t, 0xa438, 0xd401);
    phy_modify(t, 0xa438, 0xff00, 0x2900);

    phy_write(t, 0xa436, 0x8018);
    phy_modify(t, 0xa438, 0xff00, 0x1700);

    phy_write(t, 0xa436, 0x815b);
    phy_modify(t, 0xa438, 0xff00, 0x1700);

    phy_modify(t, 0xa4e0, 0x8000, 0);
    phy_modify(t, 0xa5d4, 0x0020, 0);
    phy_modify(t, 0xa654, 0x0800, 0);
    phy_modify(t, 0xa430, 0, 0x1001);
    phy_modify(t, 0xa442, 0, 0x0080);
}

static void phy_config_r25d_2(struct rtl8125 *t)
{

    phy_modify(t, 0xa442, 0, 0x0800);

    patch_phy_mcu(t, 1);
    phy_modify(t, 0xbcd8, 0xc000, 0x4000);
    phy_modify(t, 0xbcd8, 0, 0xc000);
    phy_modify(t, 0xbcd8, 0xc000, 0x4000);
    phy_modify(t, 0xbc80, 0x001f, 0x0004);
    phy_modify(t, 0xbc82, 0, 0xe000);
    phy_modify(t, 0xbc82, 0, 0x1c00);
    phy_modify(t, 0xbc80, 0x001f, 0x0005);
    phy_modify(t, 0xbc82, 0x00e0, 0x0040);
    phy_modify(t, 0xbc82, 0, 0x001c);
    phy_modify(t, 0xbcd8, 0xc000, 0);
    phy_modify(t, 0xbcd8, 0xc000, 0x8000);
    phy_modify(t, 0xbcd8, 0xc000, 0);
    patch_phy_mcu(t, 0);

    phy_modify(t, 0xac7e, 0x01fc, 0x00b4);
    phy_write(t, 0xb87c, 0x8105);
    phy_modify(t, 0xb87e, 0xff00, 0x7a00);
    phy_write(t, 0xb87c, 0x8117);
    phy_modify(t, 0xb87e, 0xff00, 0x3a00);
    phy_write(t, 0xb87c, 0x8103);
    phy_modify(t, 0xb87e, 0xff00, 0x7400);
    phy_write(t, 0xb87c, 0x8115);
    phy_modify(t, 0xb87e, 0xff00, 0x3400);
    phy_write(t, 0xb87c, 0x8feb);
    phy_modify(t, 0xb87e, 0xff00, 0x0500);
    phy_write(t, 0xb87c, 0x8fea);
    phy_modify(t, 0xb87e, 0xff00, 0x0700);
    phy_write(t, 0xb87c, 0x80d6);
    phy_modify(t, 0xb87e, 0xff00, 0xef00);
    phy_modify(t, 0xa5d4, 0x0020, 0);
    phy_modify(t, 0xa654, 0x0800, 0);
    phy_modify(t, 0xa448, 0x0400, 0);
    phy_modify(t, 0xa586, 0x0400, 0);
    phy_modify(t, 0xa4e0, 0x8000, 0);
    phy_write(t, 0xa436, 0x8155);
    phy_modify(t, 0xa438, 0xff00, 0x0200);
    phy_write(t, 0xa436, 0x815c);
    phy_modify(t, 0xa438, 0xff00, 0x0200);
    phy_modify(t, 0xa430, 0, 0x1001);
    phy_modify(t, 0xa442, 0, 0x0080);
}

static int phy_config(struct rtl8125 *t)
{
    ephy_config(t);

    // Reset the PHY with nothing advertised.
    mii_write(t, MII_ANAR, mii_read(t, MII_ANAR) & ~(ANAR_TX_FD | ANAR_TX | ANAR_10_FD | ANAR_10));
    mii_write(t, MII_100T2CR, mii_read(t, MII_100T2CR) & ~(GTCR_ADV_1000TFDX | GTCR_ADV_1000THDX));
    phy_modify(t, 0xA5D4, ADV_2500TFDX, 0);
    mii_write(t, MII_BMCR, BMCR_RESET | BMCR_AUTOEN | BMCR_STARTNEG);

    int i;

    for(i = 0; i < 2500 && (mii_read(t, MII_BMCR) & BMCR_RESET); i++) mdelay(1);

    if(i == 2500)
    {
        dev_err(&t->pdev->dev, "the PHY's reset failed");
        return -ETIMEDOUT;
    }

    apply_firmware(t);

    switch(t->type)
    {
        case MAC_R25:
            phy_config_r25(t);
            break;
        case MAC_R25B:
            phy_config_r25b(t);
            break;
        case MAC_R25BP:
            phy_config_r25bp(t);
            break;
        case MAC_R25D_1:
            phy_config_r25d_1(t);
            break;
        case MAC_R25D_2:
            phy_config_r25d_2(t);
            break;
    }

    phy_modify(t, 0xA5B4, 0x8000, 0);

    // EEE off.
    mac_modify(t, 0xE040, 0x0003, 0);

    if(t->type == MAC_R25)
    {
        mac_modify(t, 0xEB62, 0x0006, 0);
        phy_modify(t, 0xA432, 0x0010, 0);
    }
    else
        phy_modify(t, 0xA432, 0, 0x0010);

    phy_modify(t, 0xA5D0, 0x0006, 0);
    phy_modify(t, 0xA6D4, 0x0001, 0);
    phy_modify(t, 0xA6D8, 0x0010, 0);
    phy_modify(t, 0xA428, 0x0080, 0);
    phy_modify(t, 0xA4A2, 0x0200, 0);

    // Advanced EEE off.
    mac_modify(t, 0xE052, 0x0001, 0);
    phy_modify(t, 0xA442, 0x3000, 0);
    phy_modify(t, 0xA430, 0x8000, 0);
    return 0;
}

/** Starts autonegotiation of every speed up to 2.5 Gbit/s, with flow control. */
static void start_autonegotiation(struct rtl8125 *t)
{
    // Gigabit Lite off.
    phy_modify(t, 0xA428, 0x0200, 0);
    phy_modify(t, 0xA5EA, 0x0001, 0);

    mii_write(t, MII_ANAR, ANAR_TX_FD | ANAR_TX | ANAR_10_FD | ANAR_10 | ANAR_PAUSE_ASYM | ANAR_FC);
    mii_write(t, MII_100T2CR, GTCR_ADV_1000TFDX | GTCR_ADV_1000THDX);
    phy_modify(t, 0xA5D4, 0, ADV_2500TFDX);
    mii_write(t, MII_BMCR, BMCR_RESET | BMCR_AUTOEN | BMCR_STARTNEG);
}

static void set_mac_address(struct rtl8125 *t, const u8 *a)
{
    set8(t, REG_EECMD, EECMD_WRITECFG);
    w32(t, REG_MAC0, (u32)a[3] << 24 | (u32)a[2] << 16 | (u32)a[1] << 8 | a[0]);
    w32(t, REG_MAC4, (u32)a[5] << 8 | a[4]);
    clear8(t, REG_EECMD, EECMD_WRITECFG);
}

/// Rings.

static __le32 *rx_status(struct rtl8125 *t, unsigned slot)
{
    if(t->rx_desc_2) return &((struct rx_desc_2 *)t->rx_ring)[slot].cmdsts;

    return &((struct rx_desc *)t->rx_ring)[slot].cmdsts;
}

/** Gives receive slot @p slot back to the card. */
static void rx_give(struct rtl8125 *t, unsigned slot)
{
    dma_addr_t address = t->rx_buffers_dma + (dma_addr_t)slot * BUFFER;
    u32        cmdsts  = BUFFER | (slot == RX_SLOTS - 1 ? RD_EOR : 0);

    if(t->rx_desc_2)
    {
        struct rx_desc_2 *d = &((struct rx_desc_2 *)t->rx_ring)[slot];

        d->address = cpu_to_le64(address);
        d->extsts  = 0;
    }
    else
    {
        struct rx_desc *d = &((struct rx_desc *)t->rx_ring)[slot];

        d->address = cpu_to_le64(address);
        d->extsts  = 0;
    }

    dma_wmb();
    WRITE_ONCE(*rx_status(t, slot), cpu_to_le32(cmdsts | RD_OWN));
}

static void init_rings(struct rtl8125 *t)
{
    memset(t->rx_ring, 0, RX_SLOTS * (t->rx_desc_2 ? sizeof(struct rx_desc_2) : sizeof(struct rx_desc)));
    memset(t->tx_ring, 0, TX_SLOTS * sizeof(struct tx_desc));

    for(unsigned i = 0; i < RX_SLOTS; i++) rx_give(t, i);

    t->tx_ring[TX_SLOTS - 1].cmdsts = cpu_to_le32(TD_EOR);
    t->rx_next                      = 0;
    t->tx_next = t->tx_clean = t->tx_busy = 0;
}

static void check_link(struct rtl8125 *t)
{
    u16  status = r16(t, REG_PHYSTAT);
    bool up     = status & PHYSTAT_LINK;

    if(up && !netif_carrier_ok(t->netdev))
    {
        unsigned speed = status & PHYSTAT_2500MBPS   ? 2500
                         : status & PHYSTAT_1000MBPS ? 1000
                         : status & PHYSTAT_100MBPS  ? 100
                                                     : 10;

        netdev_info(t->netdev, "link up at %u Mbit/s, %s duplex", speed, status & PHYSTAT_FDX ? "full" : "half");
        netif_carrier_on(t->netdev);
    }
    else if(!up && netif_carrier_ok(t->netdev))
        netif_carrier_off(t->netdev);
}

static void reclaim_tx(struct rtl8125 *t)
{
    while(t->tx_busy)
    {
        struct tx_desc *d      = &t->tx_ring[t->tx_clean];
        u32             status = le32_to_cpu(READ_ONCE(d->cmdsts));

        if(status & TD_OWN) break;

        if(status & TD_ERR)
            t->netdev->stats.tx_errors++;
        else
        {
            t->netdev->stats.tx_packets++;
            t->netdev->stats.tx_bytes += status & RD_FRAGLEN;
        }

        if(status & TD_COLL) t->netdev->stats.collisions++;

        t->tx_clean = (t->tx_clean + 1) % TX_SLOTS;
        t->tx_busy--;
    }

    if(netif_queue_stopped(t->netdev) && t->tx_busy < TX_SLOTS) netif_wake_queue(t->netdev);
}

static int rtl8125_poll(struct napi_struct *napi, int budget)
{
    struct rtl8125 *t    = container_of(napi, struct rtl8125, napi);
    int             done = 0;
    u32             sof  = t->rx_desc_2 ? RD_SOF_2 : RD_SOF;
    u32             eof  = t->rx_desc_2 ? RD_EOF_2 : RD_EOF;
    u32             bad  = t->rx_desc_2 ? RD_RXERRSUM_2 : RD_RXERRSUM;

    reclaim_tx(t);

    while(done < budget)
    {
        unsigned slot   = t->rx_next;
        u32      status = le32_to_cpu(READ_ONCE(*rx_status(t, slot)));

        if(status & RD_OWN) break;

        dma_rmb();

        unsigned length = status & RD_FRAGLEN;  // With the checksum, which the card keeps.

        if((status & (sof | eof)) != (sof | eof) || (status & bad) || length < ETH_ZLEN + ETH_FCS_LEN)
            t->netdev->stats.rx_errors++;
        else
        {
            length -= ETH_FCS_LEN;

            struct sk_buff *skb = netdev_alloc_skb_ip_align(t->netdev, length);

            if(skb)
            {
                skb_put_data(skb, t->rx_buffers + (size_t)slot * BUFFER, length);
                skb->protocol = eth_type_trans(skb, t->netdev);
                t->netdev->stats.rx_packets++;
                t->netdev->stats.rx_bytes += length;
                napi_gro_receive(napi, skb);
            }
            else
                t->netdev->stats.rx_dropped++;
        }

        rx_give(t, slot);
        t->rx_next = (slot + 1) % RX_SLOTS;
        done++;
    }

    if(done < budget)
    {
        napi_complete_done(napi, done);
        w32(t, REG_IMR, INTERRUPTS);
    }

    return done;
}

static irqreturn_t rtl8125_interrupt(int irq, void *context)
{
    struct rtl8125 *t = context;
    (void)irq;

    u32 status = r32(t, REG_ISR);

    if(!status || status == 0xFFFFFFFF) return IRQ_NONE;

    w32(t, REG_IMR, 0);
    w32(t, REG_ISR, status);

    if(status & ISR_LINKCHG) check_link(t);

    if(status & (ISR_RX_FIFO_OFLOW | ISR_RX_DESC_UNAVAIL)) t->netdev->stats.rx_over_errors++;

    if(status & ISR_SYSTEM_ERR) netdev_err(t->netdev, "system error (status %08x)", status);

    napi_schedule(&t->napi);
    return IRQ_HANDLED;
}

static netdev_tx_t rtl8125_xmit(struct sk_buff *skb, struct net_device *netdev)
{
    struct rtl8125 *t = netdev_priv(netdev);

    reclaim_tx(t);

    if(skb->len > BUFFER)
    {
        netdev->stats.tx_dropped++;
        dev_kfree_skb_any(skb);
        return NETDEV_TX_OK;
    }

    if(t->tx_busy == TX_SLOTS)
    {
        netif_stop_queue(netdev);
        return NETDEV_TX_BUSY;
    }

    unsigned        slot   = t->tx_next;
    u8             *buffer = t->tx_buffers + (size_t)slot * BUFFER;
    unsigned        length = skb->len < ETH_ZLEN ? ETH_ZLEN : skb->len;
    struct tx_desc *d      = &t->tx_ring[slot];

    memcpy(buffer, skb->data, skb->len);

    if(length > skb->len) memset(buffer + skb->len, 0, length - skb->len);

    dev_consume_skb_any(skb);

    d->address = cpu_to_le64(t->tx_buffers_dma + (dma_addr_t)slot * BUFFER);
    d->extsts  = 0;
    dma_wmb();
    WRITE_ONCE(d->cmdsts, cpu_to_le32(TD_OWN | TD_SOF | TD_EOF | length | (slot == TX_SLOTS - 1 ? TD_EOR : 0)));
    wmb();

    t->tx_next = (slot + 1) % TX_SLOTS;
    t->tx_busy++;
    w16(t, REG_TXSTART, TXSTART_START);

    if(t->tx_busy == TX_SLOTS) netif_stop_queue(netdev);

    return NETDEV_TX_OK;
}

static void rtl8125_set_rx_mode(struct net_device *netdev)
{
    struct rtl8125 *t      = netdev_priv(netdev);
    u32             filter = r32(t, REG_RXCFG) & ~(RXCFG_ALLPHYS | RXCFG_MULTI);

    // Every multicast group passes the hash filter: the stack sorts them out.
    filter |= RXCFG_INDIV | RXCFG_BROAD | RXCFG_MULTI;

    if(netdev->flags & IFF_PROMISC) filter |= RXCFG_ALLPHYS;

    w32(t, REG_RXCFG, filter);
    w32(t, REG_MAR0, ~0U);
    w32(t, REG_MAR4, ~0U);
}

static int rtl8125_set_mac(struct net_device *netdev, void *pointer)
{
    struct rtl8125  *t       = netdev_priv(netdev);
    struct sockaddr *address = pointer;

    if(!is_valid_ether_addr((const u8 *)address->sa_data)) return -EINVAL;

    eth_hw_addr_set(netdev, (const u8 *)address->sa_data);
    set_mac_address(t, netdev->dev_addr);
    return 0;
}

static void rtl8125_tick(struct timer_list *timer)
{
    struct rtl8125 *t = from_timer(t, timer, timer);

    check_link(t);
    mod_timer(&t->timer, jiffies + HZ);
}

/** Stops the card: rge_stop(). */
static void stop_hw(struct rtl8125 *t)
{
    clear32(t, REG_RXCFG, RXCFG_FILTER);
    hw_reset(t);
    mac_modify(t, 0xC0AC, 0x1F80, 0);
}

/** Sets the chip up and starts it: rge_init(), for one queue and without offloads. */
static int start_hw(struct rtl8125 *t)
{
    u32 rxconf;
    int r;

    stop_hw(t);
    set_mac_address(t, t->netdev->dev_addr);
    init_rings(t);

    if((r = chip_init(t)) || (r = phy_config(t))) return r;

    set8(t, REG_EECMD, EECMD_WRITECFG);
    clear8(t, 0xF1, 0x80);
    disable_aspm_clkreq(t);
    w16(t, REG_EEE_TXIDLE_TIMER, JUMBO_FRAMELEN - ETH_FCS_LEN - 4 + 32);

    w32(t, REG_RXDESC_ADDR_LO, lower_32_bits(t->rx_ring_dma));
    w32(t, REG_RXDESC_ADDR_HI, upper_32_bits(t->rx_ring_dma));
    w32(t, REG_TXDESC_ADDR_LO, lower_32_bits(t->tx_ring_dma));
    w32(t, REG_TXDESC_ADDR_HI, upper_32_bits(t->tx_ring_dma));

    rxconf = t->type == MAC_R25 ? RXCFG_CONFIG : t->type == MAC_R25B ? RXCFG_CONFIG_8125B : RXCFG_CONFIG_8125D;

    if(t->rx_desc_2) rxconf &= ~RXCFG_ENBDESCV1;

    w32(t, REG_RXCFG, rxconf);
    w32(t, REG_TXCFG, TXCFG_CONFIG);

    config_modify(t, 0x70C, 0x3F000000, 0x27000000);

    if(t->type != MAC_R25BP && !TYPE_R25D(t)) w16(t, 0x0382, 0x221B);

    w32(t, REG_RSS_CTRL, 0);
    w16(t, REG_RXQUEUE_CTRL, r16(t, REG_RXQUEUE_CTRL) & ~0x001C);

    clear8(t, REG_CFG1, CFG1_SPEED_DOWN);
    mac_write(t, 0xC140, 0xFFFF);
    mac_write(t, 0xC142, 0xFFFF);
    mac_modify(t, 0xEB58, 0, 0x0001);

    if(t->rx_desc_2) set8(t, REG_RXDESC_TYPE_CTRL, 0x02);

    if(t->type == MAC_R25BP || TYPE_R25D(t)) clear8(t, REG_RXDESC_TYPE_CTRL, RXDESC_TYPE_DROP_CRC);

    mac_modify(t, 0xE614, 0x0700, t->type == MAC_R25B ? 0x0200 : 0x0300);
    mac_modify(t, 0xE63E, 0x0C00, 0);
    mac_modify(t, 0xE63E, 0x0030, 0x0020);
    mac_modify(t, 0xC0B4, 0x0001, 0);
    mac_modify(t, 0xC0B4, 0, 0x0001);
    mac_modify(t, 0xC0B4, 0, 0x000C);
    mac_modify(t, 0xEB6A, 0x00FF, 0x0033);
    mac_modify(t, 0xEB50, 0x03E0, 0x0040);
    mac_modify(t, 0xE056, 0x00F0, 0);
    w8(t, REG_TDFNR, 0x10);
    mac_modify(t, 0xE040, 0x1000, 0);
    mac_modify(t, 0xEA1C, 0x0003, 0x0001);
    mac_write(t, 0xE0C0, TYPE_R25D(t) ? 0x4403 : 0x4400);
    mac_modify(t, 0xE052, 0x0088, 0x0060);
    mac_modify(t, 0xD430, 0x0FFF, 0x045F);
    set8(t, REG_DLLPR, DLLPR_PFM_EN | DLLPR_TX_10M_PS_EN);
    set8(t, REG_PPSW, 0x40);

    if(t->type == MAC_R25) set8(t, REG_MCUCMD, 0x01);

    // EEE plus off, and the TCAM entries cleared.
    mac_modify(t, 0xE080, 0x0002, 0);
    mac_modify(t, 0xEA1C, 0x0004, 0);
    mac_modify(t, 0xEB54, 0, 0x0001);
    udelay(1);
    mac_modify(t, 0xEB54, 0x0001, 0);
    clear16(t, 0x1880, 0x0030);

    // One vector, whose mask the driver sets itself.
    if(t->type != MAC_R25)
    {
        u8 value = r8(t, REG_INT_CFG0) & ~INT_CFG0_EN;

        if(t->type == MAC_R25BP || TYPE_R25D(t)) value &= ~INT_CFG0_AUTO_CLEAR_IMR;

        w8(t, REG_INT_CFG0, value);
    }

    w32(t, REG_TIMERINT0, 0);
    w32(t, REG_TIMERINT1, 0);
    w32(t, REG_TIMERINT2, 0);
    w32(t, REG_TIMERINT3, 0);

    for(unsigned i = 0; i < (t->type == MAC_R25B ? 32U : 64U); i++) w32(t, REG_INTMITI(i), 0);

    if(t->type == MAC_R25B)
    {
        clear8(t, REG_INT_CFG0, INT_CFG0_TIMEOUT_BYPASS | INT_CFG0_MITIGATION_BYPASS);
        w16(t, REG_INT_CFG1, 0);
    }

    mac_modify(t, 0xC0AC, 0, 0x1F80);
    mac_write(t, 0xE098, 0xC302);
    mac_modify(t, 0xE032, 0x0003, 0);
    csi_write(t, 0x98, csi_read(t, 0x98) & ~0x0000FF00);
    udelay(20);
    mac_modify(t, 0xE092, 0x00FF, 0);

    if(TYPE_R25D(t))
    {
        mac_modify(t, 0xD3F0, 0x0001, 0);
        mac_modify(t, 0xD3F2, 0x0001, 0);
        mac_modify(t, 0xE85A, 0x0040, 0);
    }

    w16(t, REG_CPLUSCMD, r16(t, REG_CPLUSCMD) | CPLUSCMD_RXCSUM);
    r16(t, REG_CPLUSCMD);

    if(t->type == MAC_R25 || t->type == MAC_R25B)
        w16(t, REG_RXMAXSIZE, JUMBO_FRAMELEN);
    else
        w16(t, REG_RXMAXSIZE, JUMBO_FRAMELEN | RXCFG_VLANPHYS);

    // RXDV gate off.
    clear8(t, REG_PPSW, 0x08);
    rtl8125_set_rx_mode(t->netdev);
    disable_aspm_clkreq(t);
    clear8(t, REG_EECMD, EECMD_WRITECFG);
    udelay(10);

    start_autonegotiation(t);
    w8(t, REG_CMD, CMD_TXENB | CMD_RXENB);

    // Interrupts for each event, without rge's moderation by the card's timer.
    w32(t, REG_TIMERINT0, 0);
    w16(t, REG_IM, 0);
    w32(t, REG_ISR, ~0U);
    w32(t, REG_IMR, INTERRUPTS);
    return 0;
}

static int rtl8125_open(struct net_device *netdev)
{
    struct rtl8125 *t = netdev_priv(netdev);
    int             r = start_hw(t);

    if(r) return r;

    napi_enable(&t->napi);
    netif_start_queue(netdev);
    check_link(t);
    mod_timer(&t->timer, jiffies + HZ);
    return 0;
}

static int rtl8125_stop(struct net_device *netdev)
{
    struct rtl8125 *t = netdev_priv(netdev);

    del_timer(&t->timer);
    netif_stop_queue(netdev);
    napi_disable(&t->napi);
    stop_hw(t);
    netif_carrier_off(netdev);
    return 0;
}

static const struct net_device_ops rtl8125_ops = {
    .ndo_open            = rtl8125_open,
    .ndo_stop            = rtl8125_stop,
    .ndo_start_xmit      = rtl8125_xmit,
    .ndo_set_rx_mode     = rtl8125_set_rx_mode,
    .ndo_set_mac_address = rtl8125_set_mac,
};

static void free_buffers(struct rtl8125 *t)
{
    struct device *dev = &t->pdev->dev;

    if(t->rx_ring) dma_free_coherent(dev, RX_SLOTS * sizeof(struct rx_desc), t->rx_ring, t->rx_ring_dma);

    if(t->rx_buffers) dma_free_coherent(dev, RX_SLOTS * BUFFER, t->rx_buffers, t->rx_buffers_dma);

    if(t->tx_ring) dma_free_coherent(dev, TX_SLOTS * sizeof(struct tx_desc), t->tx_ring, t->tx_ring_dma);

    if(t->tx_buffers) dma_free_coherent(dev, TX_SLOTS * BUFFER, t->tx_buffers, t->tx_buffers_dma);
}

/** Tells the chip from TXCFG's revision bits; false for one rge does not know as an 8125. */
static bool identify(struct rtl8125 *t)
{
    switch(r32(t, REG_TXCFG) & TXCFG_HWREV)
    {
        case 0x60900000:
            t->type = MAC_R25;
            return true;
        case 0x64100000:
            t->type = MAC_R25B;
            return true;
        case 0x68100000:
            t->type      = MAC_R25BP;
            t->rx_desc_2 = true;
            return true;
        case 0x68800000:
            t->type      = MAC_R25D_1;
            t->rx_desc_2 = true;
            return true;
        case 0x68900000:
            t->type      = MAC_R25D_2;
            t->rx_desc_2 = true;
            return true;
        default:
            return false;
    }
}

static const char *const type_names[] = {"Realtek RTL8125A", "Realtek RTL8125B", "Realtek RTL8125BP",
                                         "Realtek RTL8125D", "Realtek RTL8125D"};

/// linux-firmware's file for each chip.
static const char *const firmware_names[] = {"rtl_nic/rtl8125a-3.fw", "rtl_nic/rtl8125b-2.fw", "rtl_nic/rtl8125bp-2.fw",
                                             "rtl_nic/rtl8125d-1.fw", "rtl_nic/rtl8125d-2.fw"};

static int rtl8125_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
    (void)id;

    struct net_device *netdev = alloc_etherdev(sizeof(struct rtl8125));

    if(!netdev) return -ENOMEM;

    struct rtl8125 *t = netdev_priv(netdev);
    int             r = -ENODEV;
    u8              mac[ETH_ALEN];

    t->pdev   = pdev;
    t->netdev = netdev;
    SET_NETDEV_DEV(netdev, &pdev->dev);
    pci_set_drvdata(pdev, t);

    if(pci_enable_device(pdev)) goto fail;

    pci_set_master(pdev);

    // The registers in memory, in BAR 2 (64-bit), else in BAR 1, else the ports in BAR 0.
    if(pci_resource_flags(pdev, 2) & IORESOURCE_MEM)
        t->io = pci_iomap(pdev, 2, 0x10000);
    else if(pci_resource_flags(pdev, 1) & IORESOURCE_MEM)
        t->io = pci_iomap(pdev, 1, 0x10000);
    else
        t->io = pci_iomap(pdev, 0, 0x100);

    if(!t->io) goto fail;

    if(!identify(t))
    {
        dev_err(&pdev->dev, "unknown chip revision %08x", r32(t, REG_TXCFG) & TXCFG_HWREV);
        goto fail;
    }

    if(rtl_fw_load(&t->fw, firmware_names[t->type], &pdev->dev) == 0)
        dev_info(&pdev->dev, "firmware %s", t->fw.version);

    // PCIe ASPM and clock power management off.
    u8 express = pci_find_capability(pdev, PCI_CAP_ID_EXP);

    if(express)
    {
        u16 control;

        pci_read_config_word(pdev, express + 0x10, &control);
        pci_write_config_word(pdev, express + 0x10, control & ~0x0103);
    }

    size_t rx_ring_bytes = RX_SLOTS * sizeof(struct rx_desc);

    t->rx_ring    = dma_alloc_coherent(&pdev->dev, rx_ring_bytes, &t->rx_ring_dma, GFP_KERNEL);
    t->rx_buffers = dma_alloc_coherent(&pdev->dev, RX_SLOTS * BUFFER, &t->rx_buffers_dma, GFP_KERNEL);
    t->tx_ring    = dma_alloc_coherent(&pdev->dev, TX_SLOTS * sizeof(struct tx_desc), &t->tx_ring_dma, GFP_KERNEL);
    t->tx_buffers = dma_alloc_coherent(&pdev->dev, TX_SLOTS * BUFFER, &t->tx_buffers_dma, GFP_KERNEL);

    if(!t->rx_ring || !t->rx_buffers || !t->tx_ring || !t->tx_buffers)
    {
        r = -ENOMEM;
        goto fail;
    }

    // The factory address is in ADDR0 and ADDR1; MAC0 and MAC4 hold what was last set.
    u32 low  = r32(t, REG_ADDR0);
    u16 high = r16(t, REG_ADDR1);

    for(int i = 0; i < 4; i++) mac[i] = (u8)(low >> (8 * i));

    mac[4] = (u8)high;
    mac[5] = (u8)(high >> 8);

    if(!is_valid_ether_addr(mac))
        for(int i = 0; i < ETH_ALEN; i++) mac[i] = r8(t, REG_MAC0 + (unsigned)i);

    if(is_valid_ether_addr(mac))
        eth_hw_addr_set(netdev, mac);
    else
        eth_hw_addr_random(netdev);

    if((r = chip_init(t))) goto fail;

    if((r = request_irq(pdev->irq, rtl8125_interrupt, IRQF_SHARED, DRV_NAME, t)) < 0) goto fail;

    netdev->netdev_ops = &rtl8125_ops;
    netif_napi_add(netdev, &t->napi, rtl8125_poll);
    timer_setup(&t->timer, rtl8125_tick, 0);
    netif_carrier_off(netdev);

    netdev->dos64_card = type_names[t->type];

    if((r = register_netdev(netdev)) < 0)
    {
        free_irq(pdev->irq, t);
        goto fail;
    }

    dev_info(&pdev->dev, "%s card %s", type_names[t->type], netdev->name);
    return 0;

fail:
    rtl_fw_release(&t->fw);
    free_buffers(t);
    free_netdev(netdev);
    return r;
}

static void rtl8125_remove(struct pci_dev *pdev)
{
    struct rtl8125 *t = pci_get_drvdata(pdev);

    unregister_netdev(t->netdev);
    free_irq(pdev->irq, t);
    stop_hw(t);
    rtl_fw_release(&t->fw);
    free_buffers(t);
    free_netdev(t->netdev);
}

static const struct pci_device_id rtl8125_ids[] = {
    {PCI_DEVICE(0x10EC, 0x8125)},  // Realtek RTL8125 family
    {PCI_DEVICE(0x10EC, 0x3000)},  // Realtek Killer E3000, an RTL8125
    {0},
};

MODULE_DEVICE_TABLE(pci, rtl8125_ids);

static struct pci_driver rtl8125_driver = {
    .name     = DRV_NAME,
    .id_table = rtl8125_ids,
    .probe    = rtl8125_probe,
    .remove   = rtl8125_remove,
};

module_pci_driver(rtl8125_driver);