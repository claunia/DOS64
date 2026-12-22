// SPDX-License-Identifier: BSD-2-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2015, 2016, 2019 Kevin Lo <kevlo@openbsd.org>
 * Copyright (c) 2020 Jonathon Fletcher <jonathon.fletcher@gmail.com>
 * Copyright (c) 2026 Natalia Portillo.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
/**
 * @file rtl8152.c
 * @brief RTL8152.SYS: Realtek's USB Ethernet chips, the RTL8152 (Fast Ethernet), the RTL8153 and RTL8153B
 * (Gigabit) and the RTL8156, RTL8156B and RTL8153D (2.5 Gigabit), and the adapters and docks built on them.
 *
 * Ported from OpenBSD's ure(4) driver (if_ure.c 1.39 and if_urereg.h 1.16, BSD-2-Clause, by Kevin Lo and Jonathon
 * Fletcher) to USBNET's common part (usbnet.c): the chip's version detection, its registers reached through vendor
 * requests with byte enables, its PHY reached through the OCP window, the per-chip start-up sequences, the MAC
 * address, the receive filter, the link handling and the descriptors around the frames are ure's. Linux's r8152 is
 * GPL-2.0-only, so it is not ported.
 *
 * The chips batch received frames into large bulk IN transfers. ure lets them fill 16 KiB (RTL8152) or 32 KiB
 * transfers; here every chip is told it has 16 KiB, the size of a receive slot: the early-transfer threshold
 * (URE_USB_RX_EARLY_SIZE) is computed from that size exactly as ure computes it from its own, which leaves room for
 * a whole frame and its descriptor before the chip must end the transfer. The RTL8152 has no early-transfer size; its
 * buffer is ure's 16 KiB already.
 *
 * ure's MII layer (rgephy and rlphy) is replaced by what it does for these chips: a PHY reset and autonegotiation
 * started on every speed the chip has; the link, its speed and duplex are read from the chip's PHY status register,
 * as rgephy reads them. One frame goes out in each bulk OUT transfer.
 *
 * Left out: the RTL8157 and RTL8159, which need Realtek's firmware loaded into their PHY; checksum offload, VLAN
 * tagging, TSO, jumbo frames, wake-on-LAN and power management; manual media selection; the interrupt endpoint (the
 * link is polled each second). Untested on hardware: it was written from ure's source alone.
 */

#define DRV_NAME "rtl8152"

#include "usbnet.h"

/// The vendor request every register access uses (UR_SET_ADDRESS in ure).
#define URE_REQUEST 0x05

#define URE_TIMEOUT           1000
#define URE_PHY_TIMEOUT       2000
#define URE_BYTE_EN_DWORD     0xff
#define URE_BYTE_EN_WORD      0x33
#define URE_BYTE_EN_BYTE      0x11
#define URE_BYTE_EN_SIX_BYTES 0x3f

#define URE_MCU_TYPE_PLA 0x0100
#define URE_MCU_TYPE_USB 0x0000

/// The largest frame the chip takes: the MTU, the Ethernet header, the CRC and a VLAN tag (URE_FRAMELEN in ure).
#define URE_FRAMELEN (ETH_DATA_LEN + ETH_HLEN + ETH_FCS_LEN + 4)

/// PLA registers.
#define URE_PLA_IDR            0xc000
#define URE_PLA_RCR            0xc010
#define URE_PLA_RCR1           0xc012
#define URE_PLA_RMS            0xc016
#define URE_PLA_RXFIFO_CTRL0   0xc0a0
#define URE_PLA_RXFIFO_FULL    0xc0a2
#define URE_PLA_RXFIFO_CTRL1   0xc0a4
#define URE_PLA_RX_FIFO_FULL   0xc0a6
#define URE_PLA_RXFIFO_CTRL2   0xc0a8
#define URE_PLA_RX_FIFO_EMPTY  0xc0aa
#define URE_PLA_DMY_REG0       0xc0b0
#define URE_PLA_FMC            0xc0b4
#define URE_PLA_TEREDO_CFG     0xc0bc
#define URE_PLA_MAR            0xcd00
#define URE_PLA_BACKUP         0xd000
#define URE_PLA_TEREDO_TIMER   0xd2cc
#define URE_PLA_REALWOW_TIMER  0xd2e8
#define URE_PLA_SUSPEND_FLAG   0xd38a
#define URE_PLA_INDICATE_FALG  0xd38c
#define URE_PLA_EXTRA_STATUS   0xd398
#define URE_PLA_GPHY_CTRL      0xd3ae
#define URE_PLA_POL_GPIO_CTRL  0xdc6a
#define URE_PLA_LED_FEATURE    0xdd92
#define URE_PLA_BOOT_CTRL      0xe004
#define URE_PLA_LWAKE_CTRL_REG 0xe007
#define URE_PLA_GPHY_INTR_IMR  0xe022
#define URE_PLA_MAC_PWR_CTRL   0xe0c0
#define URE_PLA_MAC_PWR_CTRL2  0xe0ca
#define URE_PLA_MAC_PWR_CTRL3  0xe0cc
#define URE_PLA_MAC_PWR_CTRL4  0xe0ce
#define URE_PLA_WDT6_CTRL      0xe428
#define URE_PLA_TCR0           0xe610
#define URE_PLA_TCR1           0xe612
#define URE_PLA_MTPS           0xe615
#define URE_PLA_TXFIFO_CTRL    0xe618
#define URE_PLA_TXFIFO_FULL    0xe61a
#define URE_PLA_RSTTALLY       0xe800
#define URE_PLA_CR             0xe813
#define URE_PLA_CRWECR         0xe81c
#define URE_PLA_CONFIG34       0xe820
#define URE_PLA_PHY_PWR        0xe84c
#define URE_PLA_OOB_CTRL       0xe84f
#define URE_PLA_CPCR           0xe854
#define URE_PLA_MISC_1         0xe85a
#define URE_PLA_OCP_GPHY_BASE  0xe86c
#define URE_PLA_SFF_STS_7      0xe8de
#define URE_PLA_PHYSTATUS      0xe908
#define URE_PLA_CONFIG6        0xe90a

/// USB registers.
#define URE_USB_USB2PHY        0xb41e
#define URE_USB_SSPHYLINK1     0xb426
#define URE_USB_SSPHYLINK2     0xb428
#define URE_USB_L1_CTRL        0xb45e
#define URE_USB_U2P3_CTRL      0xb460
#define URE_USB_CSR_DUMMY1     0xb464
#define URE_USB_CSR_DUMMY2     0xb466
#define URE_USB_CONNECT_TIMER  0xcbf8
#define URE_USB_MSC_TIMER      0xcbfc
#define URE_USB_BURST_SIZE     0xcfc0
#define URE_USB_LPM_CONFIG     0xcfd8
#define URE_USB_ECM_OPTION     0xcfee
#define URE_USB_MISC_2         0xcfff
#define URE_USB_ECM_OP         0xd26b
#define URE_USB_GPHY_CTRL      0xd284
#define URE_USB_SPEED_OPTION   0xd32a
#define URE_USB_FW_CTRL        0xd334
#define URE_USB_FC_TIMER       0xd340
#define URE_USB_USB_CTRL       0xd406
#define URE_USB_TX_AGG         0xd40a
#define URE_USB_RX_BUF_TH      0xd40c
#define URE_USB_LPM_CTRL       0xd41a
#define URE_USB_RX_EARLY_AGG   0xd42c
#define URE_USB_RX_EARLY_SIZE  0xd42e
#define URE_USB_PM_CTRL_STATUS 0xd432
#define URE_USB_TX_DMA         0xd434
#define URE_USB_UPT_RXDMA_OWN  0xd437
#define URE_USB_TOLERANCE      0xd490
#define URE_USB_BMU_RESET      0xd4b0
#define URE_USB_BMU_CONFIG     0xd4b4
#define URE_USB_U1U2_TIMER     0xd4da
#define URE_USB_FW_TASK        0xd4e8
#define URE_USB_RX_AGGR_NUM    0xd4ee
#define URE_USB_UPS_CTRL       0xd800
#define URE_USB_POWER_CUT      0xd80a
#define URE_USB_MISC_0         0xd81a
#define URE_USB_AFE_CTRL2      0xd824
#define URE_USB_WDT11_CTRL     0xe43c

/// OCP registers, the PHY's.
#define URE_OCP_ALDPS_CONFIG 0x2010
#define URE_OCP_BASE_MII     0xa400
#define URE_OCP_PHY_STATUS   0xa420
#define URE_OCP_POWER_CFG    0xa430
#define URE_OCP_10GBT_CTRL   0xa5d4
#define URE_OCP_ADC_CFG      0xbc06

/// URE_PLA_RCR
#define URE_RCR_AAP      0x00000001
#define URE_RCR_APM      0x00000002
#define URE_RCR_AM       0x00000004
#define URE_RCR_AB       0x00000008
#define URE_RCR_ACPT_ALL (URE_RCR_AAP | URE_RCR_APM | URE_RCR_AM | URE_RCR_AB)
#define URE_SLOT_EN      0x00000800

/// URE_PLA_RCR1
#define URE_INNER_VLAN 0x0040
#define URE_OUTER_VLAN 0x0080

/// URE_PLA_RXFIFO_CTRL0, URE_PLA_RXFIFO_FULL, URE_PLA_RXFIFO_CTRL1, URE_PLA_RXFIFO_CTRL2, URE_PLA_TXFIFO_CTRL
#define URE_RXFIFO_THR1_NORMAL 0x00080002
#define URE_RXFIFO_FULL_MASK   0x0fff
#define URE_RXFIFO_THR2_FULL   0x00000060
#define URE_RXFIFO_THR2_HIGH   0x00000038
#define URE_RXFIFO_THR2_NORMAL 0x00a0
#define URE_RXFIFO_THR3_FULL   0x00000078
#define URE_RXFIFO_THR3_HIGH   0x00000048
#define URE_RXFIFO_THR3_NORMAL 0x0110
#define URE_TXFIFO_THR_NORMAL  0x00400008
#define URE_TXFIFO_THR_NORMAL2 0x01000008

/// URE_PLA_DMY_REG0, URE_PLA_FMC, URE_PLA_WDT6_CTRL, URE_PLA_TCR0, URE_PLA_TCR1, URE_PLA_MTPS, URE_PLA_RSTTALLY
#define URE_ECM_ALDPS      0x0002
#define URE_FMC_FCR_MCU_EN 0x0001
#define URE_WDT6_SET_MODE  0x0010
#define URE_TCR0_AUTO_FIFO 0x0080
#define URE_VERSION_MASK   0x7cf0
#define MTPS_JUMBO         192
#define URE_TALLY_RESET    0x0001

/// URE_PLA_CR, URE_PLA_CRWECR
#define URE_CR_RST        0x10
#define URE_CR_RE         0x08
#define URE_CR_TE         0x04
#define URE_CRWECR_NORAML 0x00
#define URE_CRWECR_CONFIG 0xc0

/// URE_PLA_OOB_CTRL, URE_PLA_MISC_1, URE_PLA_SFF_STS_7, URE_PLA_CPCR
#define URE_LINK_LIST_READY 0x02
#define URE_NOW_IS_OOB      0x80
#define URE_RXDY_GATED_EN   0x0008
#define URE_MCU_BORW_EN     0x4000
#define URE_RE_INIT_LL      0x8000
#define URE_FLOW_CTRL_EN    0x0001
#define URE_CPCR_RX_VLAN    0x0040

/// URE_PLA_TEREDO_CFG
#define URE_TEREDO_SEL           0x8000
#define URE_TEREDO_RS_EVENT_MASK 0x00fe
#define URE_OOB_TEREDO_EN        0x0001

/// URE_PLA_CONFIG34, URE_PLA_LED_FEATURE, URE_PLA_PHY_PWR
#define URE_LINK_OFF_WAKE_EN 0x0008
#define URE_LED_MODE_MASK    0x0700
#define URE_TX_10M_IDLE_EN   0x0080
#define URE_PFM_PWM_SWITCH   0x0040

/// URE_PLA_MAC_PWR_CTRL, URE_PLA_MAC_PWR_CTRL2, URE_PLA_MAC_PWR_CTRL3, URE_PLA_MAC_PWR_CTRL4
#define URE_D3_CLK_GATED_EN    0x00004000
#define URE_MCU_CLK_RATIO      0x07010f07
#define URE_MCU_CLK_RATIO_MASK 0x0f0f0f0f
#define URE_MAC_CLK_SPDWN_EN   0x8000
#define URE_PLA_MCU_SPDWN_EN   0x4000
#define URE_IDLE_SPDWN_EN      0x0040

/// URE_PLA_GPHY_INTR_IMR
#define URE_GPHY_STS_MSK      0x0001
#define URE_SPEED_DOWN_MSK    0x0002
#define URE_SPDWN_RXDV_MSK    0x0004
#define URE_SPDWN_LINKCHG_MSK 0x0008

/// URE_PLA_BOOT_CTRL, URE_PLA_LWAKE_CTRL_REG, URE_PLA_SUSPEND_FLAG, URE_PLA_INDICATE_FALG, URE_PLA_EXTRA_STATUS
#define URE_AUTOLOAD_DONE       0x0002
#define URE_LANWAKE_PIN         0x80
#define URE_LINK_CHG_EVENT      0x01
#define URE_UPCOMING_RUNTIME_D3 0x01
#define URE_POLL_LINK_CHG       0x0001
#define URE_LINK_CHANGE_FLAG    0x0100
#define URE_CUR_LINK_OK         0x8000

/// URE_PLA_GPHY_CTRL, URE_PLA_POL_GPIO_CTRL
#define URE_GPHY_FLASH  0x0002
#define URE_DACK_DET_EN 0x8000

/// URE_PLA_PHYSTATUS
#define URE_PHYSTATUS_FDX      0x0001
#define URE_PHYSTATUS_LINK     0x0002
#define URE_PHYSTATUS_10MBPS   0x0004
#define URE_PHYSTATUS_100MBPS  0x0008
#define URE_PHYSTATUS_1000MBPS 0x0010
#define URE_PHYSTATUS_2500MBPS 0x0400

/// URE_PLA_CONFIG6
#define URE_LANWAKE_CLR_EN 0x01

/// URE_USB_USB2PHY, URE_USB_SSPHYLINK1, URE_USB_SSPHYLINK2, URE_USB_CSR_DUMMY1, URE_USB_CSR_DUMMY2
#define URE_USB2PHY_SUSPEND   0x0001
#define URE_USB2PHY_L1        0x0002
#define URE_DELAY_PHY_PWR_CHG 0x0002
#define URE_PWD_DN_SCALE_MASK 0x3ffe
#define URE_PWD_DN_SCALE(x)   ((x) << 1)
#define URE_DYNAMIC_BURST     0x0001
#define URE_EP4_FULL_FC       0x0001

/// URE_USB_LPM_CONFIG, URE_USB_MISC_2, URE_USB_ECM_OPTION, URE_USB_GPHY_CTRL, URE_USB_SPEED_OPTION
#define LPM_U1U2_EN            0x0001
#define URE_UPS_FORCE_PWR_DOWN 0x01
#define URE_UPS_NO_UPS         0x80
#define URE_BYPASS_MAC_RESET   0x0020
#define URE_GPHY_PATCH_DONE    0x0004
#define URE_BYPASS_FLASH       0x0020
#define URE_RG_PWRDN_EN        0x0100
#define URE_ALL_SPEED_OFF      0x0200

/// URE_USB_FW_CTRL, URE_USB_FC_TIMER, URE_USB_ECM_OP, URE_USB_TX_AGG, URE_USB_RX_BUF_TH, URE_USB_TX_DMA
#define URE_AUTO_SPEEDUP         0x0008
#define URE_FLOW_CTRL_PATCH_2    0x0100
#define URE_CTRL_TIMER_EN        0x8000
#define URE_EN_ALL_SPEED         0x0001
#define URE_TX_AGG_MAX_THRESHOLD 0x03
#define URE_RX_THR_HIGH          0x7a120180
#define URE_RX_THR_B             0x00010001
#define URE_TEST_MODE_DISABLE    0x00000001
#define URE_TX_SIZE_ADJUST1      0x00000100

/// URE_USB_UPT_RXDMA_OWN, URE_USB_BMU_RESET, URE_USB_BMU_CONFIG, URE_USB_FW_TASK, URE_USB_RX_AGGR_NUM
#define URE_OWN_UPDATE       0x01
#define URE_OWN_CLEAR        0x02
#define BMU_RESET_EP_IN      0x01
#define BMU_RESET_EP_OUT     0x02
#define URE_ACT_ODMA         0x02
#define URE_FC_PATCH_TASK    0x0002
#define URE_RX_AGGR_NUM_MASK 0x1ff

/// URE_USB_UPS_CTRL, URE_USB_PM_CTRL_STATUS, URE_USB_USB_CTRL, URE_USB_U2P3_CTRL
#define URE_POWER_CUT       0x0100
#define URE_RESUME_INDICATE 0x0001
#define URE_CDC_ECM_EN      0x0008
#define URE_RX_AGG_DISABLE  0x0010
#define URE_RX_ZERO_EN      0x0080
#define URE_U2P3_ENABLE     0x0001
#define URE_RX_DETECT8      0x0008

/// URE_USB_POWER_CUT, URE_USB_MISC_0
#define URE_PWR_EN      0x0001
#define URE_PHASE2_EN   0x0008
#define URE_UPS_EN      0x0010
#define URE_USP_PREWAKE 0x0020
#define URE_PCUT_STATUS 0x0001

/// URE_USB_RX_EARLY_AGG
#define URE_COALESCE_SUPER 85000U
#define URE_COALESCE_HIGH  250000U
#define URE_COALESCE_SLOW  524280U

/// URE_USB_WDT11_CTRL, URE_USB_LPM_CTRL, URE_USB_AFE_CTRL2
#define URE_TIMER11_EN      0x0001
#define URE_FIFO_EMPTY_1FB  0x30
#define URE_LPM_TIMER_500MS 0x04
#define URE_LPM_TIMER_500US 0x0c
#define URE_ROK_EXIT_LPM    0x02
#define URE_SEN_VAL_MASK    0xf800
#define URE_SEN_VAL_NORMAL  0xa000
#define URE_SEL_RXIDLE      0x0100

/// URE_OCP_ALDPS_CONFIG, URE_OCP_PHY_STATUS, URE_OCP_POWER_CFG, URE_OCP_ADC_CFG
#define URE_ENPWRSAVE         0x8000
#define URE_ENPDNPS           0x0200
#define URE_LINKENA           0x0100
#define URE_DIS_SDSAVE        0x0010
#define URE_PHY_STAT_MASK     0x0007
#define URE_PHY_STAT_EXT_INIT 2
#define URE_PHY_STAT_LAN_ON   3
#define URE_PHY_STAT_PWRDN    5
#define URE_EN_ALDPS          0x0004
#define URE_EN_EMI_L          0x0040
#define URE_ADC_EN            0x0080
#define URE_CKADSEL_L         0x0100

#define URE_ADV_2500TFDX 0x0080

/// The descriptors: 24 bytes before each received frame, 8 before each sent one.
#define URE_RXPKT_SIZE     24
#define URE_RXPKT_LEN_MASK 0x7fff
#define URE_TXPKT_SIZE     8
#define URE_TXPKT_TX_FS    (1U << 31)
#define URE_TXPKT_TX_LS    (1U << 30)
#define URE_RX_BUF_ALIGN   8

/// What a receive slot holds, and what the chip is told its receive buffer is.
#define URE_RX_BUFSZ 16384

/// The chip's family, read from its version register.
#define URE_FLAG_8152  0x0010
#define URE_FLAG_8153B 0x0020
#define URE_FLAG_8156  0x0040
#define URE_FLAG_8156B 0x0080

/// The chip's version within its family.
#define URE_CHIP_VER_4C00 0x01
#define URE_CHIP_VER_4C10 0x02
#define URE_CHIP_VER_5C00 0x04
#define URE_CHIP_VER_5C10 0x08
#define URE_CHIP_VER_5C20 0x10
#define URE_CHIP_VER_5C30 0x20
#define URE_CHIP_VER_6010 0x40
#define URE_CHIP_VER_7420 0x80

/** The chip's state, in u->chip_state. */
struct ure
{
    u32      flags;   ///< Its family, URE_FLAG_*: none for an RTL8153.
    u32      chip;    ///< Its version, URE_CHIP_VER_*.
    bool     link;    ///< The link is up, as ure's URE_FLAG_LINK.
    unsigned failed;  ///< Register accesses the chip did not answer.
    u8       mac[8];  ///< The station address, 4-byte padded as the chip reads and writes it.
};

#define URE(u) usbnet_state(u, struct ure)

/// The bus speed, from the bulk endpoints' packet size.
static bool usb_super(struct usbnet *u) { return u->in_max_packet >= 1024; }

static bool usb_high(struct usbnet *u) { return u->in_max_packet == 512; }

static int ure_read_mem(struct usbnet *u, u16 addr, u16 index, void *buf, u16 len)
{
    if(usbnet_read(u, URE_REQUEST, addr, index, buf, len) != len)
    {
        URE(u)->failed++;
        return -1;
    }

    return 0;
}

static int ure_write_mem(struct usbnet *u, u16 addr, u16 index, const void *buf, u16 len)
{
    if(usbnet_write(u, URE_REQUEST, addr, index, buf, len) != len)
    {
        URE(u)->failed++;
        return -1;
    }

    return 0;
}

/*
 * The chip's registers are read and written 4 bytes at a time, at an address aligned to 4: the byte enables in the
 * request's index say which of the 4 bytes a write changes.
 */
static u8 ure_read_1(struct usbnet *u, u16 reg, u16 index)
{
    u8       temp[4] = {0};
    unsigned shift   = (reg & 3) << 3;

    ure_read_mem(u, reg & ~3, index, temp, 4);
    return (u8)(usbnet_get32(temp) >> shift);
}

static u16 ure_read_2(struct usbnet *u, u16 reg, u16 index)
{
    u8       temp[4] = {0};
    unsigned shift   = (reg & 2) << 3;

    ure_read_mem(u, reg & ~3, index, temp, 4);
    return (u16)(usbnet_get32(temp) >> shift);
}

static u32 ure_read_4(struct usbnet *u, u16 reg, u16 index)
{
    u8 temp[4] = {0};

    ure_read_mem(u, reg, index, temp, 4);
    return usbnet_get32(temp);
}

static int ure_write_1(struct usbnet *u, u16 reg, u16 index, u32 val)
{
    u16      byen  = URE_BYTE_EN_BYTE;
    unsigned shift = reg & 3;
    u8       temp[4];

    val &= 0xff;

    if(reg & 3)
    {
        byen <<= shift;
        val <<= shift << 3;
        reg &= ~3;
    }

    usbnet_put32(temp, val);
    return ure_write_mem(u, reg, index | byen, temp, 4);
}

static int ure_write_2(struct usbnet *u, u16 reg, u16 index, u32 val)
{
    u16      byen  = URE_BYTE_EN_WORD;
    unsigned shift = reg & 2;
    u8       temp[4];

    val &= 0xffff;

    if(reg & 2)
    {
        byen <<= shift;
        val <<= shift << 3;
        reg &= ~3;
    }

    usbnet_put32(temp, val);
    return ure_write_mem(u, reg, index | byen, temp, 4);
}

static int ure_write_4(struct usbnet *u, u16 reg, u16 index, u32 val)
{
    u8 temp[4];

    usbnet_put32(temp, val);
    return ure_write_mem(u, reg, index | URE_BYTE_EN_DWORD, temp, 4);
}

#define URE_SETBIT_1(u, reg, index, x) ure_write_1(u, reg, index, ure_read_1(u, reg, index) | (x))
#define URE_SETBIT_2(u, reg, index, x) ure_write_2(u, reg, index, ure_read_2(u, reg, index) | (x))
#define URE_SETBIT_4(u, reg, index, x) ure_write_4(u, reg, index, ure_read_4(u, reg, index) | (x))
#define URE_CLRBIT_1(u, reg, index, x) ure_write_1(u, reg, index, ure_read_1(u, reg, index) & ~(x))
#define URE_CLRBIT_2(u, reg, index, x) ure_write_2(u, reg, index, ure_read_2(u, reg, index) & ~(x))
#define URE_CLRBIT_4(u, reg, index, x) ure_write_4(u, reg, index, ure_read_4(u, reg, index) & ~(x))

/** A PHY register, through the OCP window: its upper 4 bits select the window, the rest are read at 0xb000. */
static u16 ure_phy_read(struct usbnet *u, u16 addr)
{
    ure_write_2(u, URE_PLA_OCP_GPHY_BASE, URE_MCU_TYPE_PLA, addr & 0xf000);
    return ure_read_2(u, (addr & 0x0fff) | 0xb000, URE_MCU_TYPE_PLA);
}

static void ure_phy_write(struct usbnet *u, u16 addr, u16 data)
{
    ure_write_2(u, URE_PLA_OCP_GPHY_BASE, URE_MCU_TYPE_PLA, addr & 0xf000);
    ure_write_2(u, (addr & 0x0fff) | 0xb000, URE_MCU_TYPE_PLA, data);
}

/** The PHY's standard MII registers are at URE_OCP_BASE_MII, 2 bytes each. */
static u16 ure_mii_read(struct usbnet *u, u16 reg) { return ure_phy_read(u, URE_OCP_BASE_MII + reg * 2); }

static void ure_mii_write(struct usbnet *u, u16 reg, u16 data) { ure_phy_write(u, URE_OCP_BASE_MII + reg * 2, data); }

/** Waits for the PHY to reach state @p desired, or any settled state with 0: the state it reached. */
static u16 ure_rtl8153_phy_status(struct usbnet *u, u16 desired)
{
    u16 reg = 0;
    int i;

    for(i = 0; i < 500; i++)
    {
        reg = ure_phy_read(u, URE_OCP_PHY_STATUS) & URE_PHY_STAT_MASK;

        if(desired)
        {
            if(reg == desired) break;
        }
        else if(reg == URE_PHY_STAT_LAN_ON || reg == URE_PHY_STAT_PWRDN || reg == URE_PHY_STAT_EXT_INIT)
            break;

        msleep(20);
    }

    if(i == 500) dev_warn(&u->dev, "timeout waiting for the PHY to stabilize");

    return reg;
}

/** Waits for the chip to load its PHY's patch from its flash, when it has one: 0, or -ETIMEDOUT. */
static int ure_wait_for_flash(struct usbnet *u)
{
    if((ure_read_2(u, URE_PLA_GPHY_CTRL, URE_MCU_TYPE_PLA) & URE_GPHY_FLASH) &&
       !(ure_read_2(u, URE_USB_GPHY_CTRL, URE_MCU_TYPE_USB) & URE_BYPASS_FLASH))
    {
        int i;

        for(i = 0; i < 100; i++)
        {
            if(ure_read_2(u, URE_USB_GPHY_CTRL, URE_MCU_TYPE_USB) & URE_GPHY_PATCH_DONE) break;

            msleep(1);
        }

        if(i == 100)
        {
            dev_err(&u->dev, "timeout waiting for the flash to load");
            return -ETIMEDOUT;
        }
    }

    return 0;
}

static void ure_reset_bmu(struct usbnet *u)
{
    u8 reg = ure_read_1(u, URE_USB_BMU_RESET, URE_MCU_TYPE_USB);

    reg &= ~(BMU_RESET_EP_IN | BMU_RESET_EP_OUT);
    ure_write_1(u, URE_USB_BMU_RESET, URE_MCU_TYPE_USB, reg);
    reg |= BMU_RESET_EP_IN | BMU_RESET_EP_OUT;
    ure_write_1(u, URE_USB_BMU_RESET, URE_MCU_TYPE_USB, reg);
}

static void ure_disable_teredo(struct usbnet *u)
{
    if(URE(u)->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
        ure_write_1(u, URE_PLA_TEREDO_CFG, URE_MCU_TYPE_PLA, 0xff);
    else
        URE_CLRBIT_2(u, URE_PLA_TEREDO_CFG, URE_MCU_TYPE_PLA,
                     URE_TEREDO_SEL | URE_TEREDO_RS_EVENT_MASK | URE_OOB_TEREDO_EN);

    ure_write_2(u, URE_PLA_WDT6_CTRL, URE_MCU_TYPE_PLA, URE_WDT6_SET_MODE);
    ure_write_2(u, URE_PLA_REALWOW_TIMER, URE_MCU_TYPE_PLA, 0);
    ure_write_4(u, URE_PLA_TEREDO_TIMER, URE_MCU_TYPE_PLA, 0);
}

/** Turns the chip's VLAN tag stripping off: the frames come with their tags, as the stack sends them. */
static void ure_rxvlan(struct usbnet *u)
{
    if(URE(u)->flags & (URE_FLAG_8156 | URE_FLAG_8156B))
        URE_CLRBIT_2(u, URE_PLA_RCR1, URE_MCU_TYPE_PLA, URE_INNER_VLAN | URE_OUTER_VLAN);
    else
        URE_CLRBIT_2(u, URE_PLA_CPCR, URE_MCU_TYPE_PLA, URE_CPCR_RX_VLAN);
}

/** Stops the receiver and the transmitter, resetting the MAC on all but the RTL8156. */
static void ure_reset(struct usbnet *u)
{
    if(URE(u)->flags & URE_FLAG_8156)
    {
        URE_CLRBIT_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, URE_CR_TE);
        URE_CLRBIT_2(u, URE_USB_BMU_RESET, URE_MCU_TYPE_USB, BMU_RESET_EP_IN);
        URE_SETBIT_2(u, URE_USB_USB_CTRL, URE_MCU_TYPE_USB, URE_CDC_ECM_EN);
        URE_CLRBIT_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, URE_CR_RE);
        URE_SETBIT_2(u, URE_USB_BMU_RESET, URE_MCU_TYPE_USB, BMU_RESET_EP_IN);
        URE_CLRBIT_2(u, URE_USB_USB_CTRL, URE_MCU_TYPE_USB, URE_CDC_ECM_EN);
        return;
    }

    ure_write_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, URE_CR_RST);

    int i;

    for(i = 0; i < URE_TIMEOUT; i++)
    {
        if(!(ure_read_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA) & URE_CR_RST)) break;

        udelay(100);
    }

    if(i == URE_TIMEOUT) dev_warn(&u->dev, "reset never completed");
}

/** Waits for the chip's link list to be ready, as the nic resets do twice: 0, or -ETIMEDOUT. */
static int ure_wait_link_list(struct usbnet *u)
{
    for(int i = 0; i < URE_TIMEOUT; i++)
    {
        if(ure_read_1(u, URE_PLA_OOB_CTRL, URE_MCU_TYPE_PLA) & URE_LINK_LIST_READY) return 0;

        msleep(1);
    }

    dev_err(&u->dev, "timeout waiting for OOB control");
    return -ETIMEDOUT;
}

/** The RTL8152's start-up, once its version is known. */
static void ure_rtl8152_init(struct usbnet *u)
{
    // Disable ALDPS.
    ure_phy_write(u, URE_OCP_ALDPS_CONFIG, URE_ENPDNPS | URE_LINKENA | URE_DIS_SDSAVE);
    msleep(20);

    if(URE(u)->chip & URE_CHIP_VER_4C00) URE_CLRBIT_2(u, URE_PLA_LED_FEATURE, URE_MCU_TYPE_PLA, URE_LED_MODE_MASK);

    URE_CLRBIT_2(u, URE_USB_UPS_CTRL, URE_MCU_TYPE_USB, URE_POWER_CUT);
    URE_CLRBIT_2(u, URE_USB_PM_CTRL_STATUS, URE_MCU_TYPE_USB, URE_RESUME_INDICATE);

    URE_SETBIT_2(u, URE_PLA_PHY_PWR, URE_MCU_TYPE_PLA, URE_TX_10M_IDLE_EN | URE_PFM_PWM_SWITCH);

    u32 pwrctrl = ure_read_4(u, URE_PLA_MAC_PWR_CTRL, URE_MCU_TYPE_PLA);

    pwrctrl &= ~URE_MCU_CLK_RATIO_MASK;
    pwrctrl |= URE_MCU_CLK_RATIO | URE_D3_CLK_GATED_EN;
    ure_write_4(u, URE_PLA_MAC_PWR_CTRL, URE_MCU_TYPE_PLA, pwrctrl);
    ure_write_2(u, URE_PLA_GPHY_INTR_IMR, URE_MCU_TYPE_PLA,
                URE_GPHY_STS_MSK | URE_SPEED_DOWN_MSK | URE_SPDWN_RXDV_MSK | URE_SPDWN_LINKCHG_MSK);

    URE_SETBIT_2(u, URE_PLA_RSTTALLY, URE_MCU_TYPE_PLA, URE_TALLY_RESET);

    // Enable Rx aggregation.
    URE_CLRBIT_2(u, URE_USB_USB_CTRL, URE_MCU_TYPE_USB, URE_RX_AGG_DISABLE | URE_RX_ZERO_EN);
}

/** The RTL8153's start-up: 0, or a negative error. */
static int ure_rtl8153_init(struct usbnet *u)
{
    struct ure *sc = URE(u);
    u8          u1u2[8];
    u16         reg;
    int         i;

    memset(u1u2, 0x00, sizeof(u1u2));
    ure_write_mem(u, URE_USB_TOLERANCE, URE_BYTE_EN_SIX_BYTES, u1u2, sizeof(u1u2));

    for(i = 0; i < 500; i++)
    {
        if(ure_read_2(u, URE_PLA_BOOT_CTRL, URE_MCU_TYPE_PLA) & URE_AUTOLOAD_DONE) break;

        msleep(20);
    }

    if(i == 500)
    {
        dev_err(&u->dev, "timeout waiting for chip autoload");
        return -ETIMEDOUT;
    }

    ure_rtl8153_phy_status(u, 0);

    if(sc->chip & (URE_CHIP_VER_5C00 | URE_CHIP_VER_5C10 | URE_CHIP_VER_5C20))
        ure_phy_write(u, URE_OCP_ADC_CFG, URE_CKADSEL_L | URE_ADC_EN | URE_EN_EMI_L);

    ure_rtl8153_phy_status(u, URE_PHY_STAT_LAN_ON);

    URE_CLRBIT_2(u, URE_USB_U2P3_CTRL, URE_MCU_TYPE_USB, URE_U2P3_ENABLE);

    if(sc->chip & URE_CHIP_VER_5C10)
    {
        reg = ure_read_2(u, URE_USB_SSPHYLINK2, URE_MCU_TYPE_USB);
        reg &= ~URE_PWD_DN_SCALE_MASK;
        reg |= URE_PWD_DN_SCALE(96);
        ure_write_2(u, URE_USB_SSPHYLINK2, URE_MCU_TYPE_USB, reg);

        URE_SETBIT_1(u, URE_USB_USB2PHY, URE_MCU_TYPE_USB, URE_USB2PHY_L1 | URE_USB2PHY_SUSPEND);
    }
    else if(sc->chip & URE_CHIP_VER_5C20)
        URE_CLRBIT_1(u, URE_PLA_DMY_REG0, URE_MCU_TYPE_PLA, URE_ECM_ALDPS);

    if(sc->chip & (URE_CHIP_VER_5C20 | URE_CHIP_VER_5C30))
    {
        if(ure_read_2(u, URE_USB_BURST_SIZE, URE_MCU_TYPE_USB))
            URE_SETBIT_1(u, URE_USB_CSR_DUMMY1, URE_MCU_TYPE_USB, URE_DYNAMIC_BURST);
        else
            URE_CLRBIT_1(u, URE_USB_CSR_DUMMY1, URE_MCU_TYPE_USB, URE_DYNAMIC_BURST);
    }

    URE_SETBIT_1(u, URE_USB_CSR_DUMMY2, URE_MCU_TYPE_USB, URE_EP4_FULL_FC);

    URE_CLRBIT_2(u, URE_USB_WDT11_CTRL, URE_MCU_TYPE_USB, URE_TIMER11_EN);

    URE_CLRBIT_2(u, URE_PLA_LED_FEATURE, URE_MCU_TYPE_PLA, URE_LED_MODE_MASK);

    if((sc->chip & URE_CHIP_VER_5C10) && !usb_super(u))
        reg = URE_LPM_TIMER_500MS;
    else
        reg = URE_LPM_TIMER_500US;

    ure_write_1(u, URE_USB_LPM_CTRL, URE_MCU_TYPE_USB, URE_FIFO_EMPTY_1FB | URE_ROK_EXIT_LPM | reg);

    reg = ure_read_2(u, URE_USB_AFE_CTRL2, URE_MCU_TYPE_USB);
    reg &= ~URE_SEN_VAL_MASK;
    reg |= URE_SEN_VAL_NORMAL | URE_SEL_RXIDLE;
    ure_write_2(u, URE_USB_AFE_CTRL2, URE_MCU_TYPE_USB, reg);

    ure_write_2(u, URE_USB_CONNECT_TIMER, URE_MCU_TYPE_USB, 0x0001);

    URE_CLRBIT_2(u, URE_USB_POWER_CUT, URE_MCU_TYPE_USB, URE_PWR_EN | URE_PHASE2_EN);
    URE_CLRBIT_2(u, URE_USB_MISC_0, URE_MCU_TYPE_USB, URE_PCUT_STATUS);

    memset(u1u2, 0xff, sizeof(u1u2));
    ure_write_mem(u, URE_USB_TOLERANCE, URE_BYTE_EN_SIX_BYTES, u1u2, sizeof(u1u2));

    ure_write_2(u, URE_PLA_MAC_PWR_CTRL, URE_MCU_TYPE_PLA, 0);
    ure_write_2(u, URE_PLA_MAC_PWR_CTRL2, URE_MCU_TYPE_PLA, 0);
    ure_write_2(u, URE_PLA_MAC_PWR_CTRL3, URE_MCU_TYPE_PLA, 0);
    ure_write_2(u, URE_PLA_MAC_PWR_CTRL4, URE_MCU_TYPE_PLA, 0);

    // Enable Rx aggregation.
    URE_CLRBIT_2(u, URE_USB_USB_CTRL, URE_MCU_TYPE_USB, URE_RX_AGG_DISABLE | URE_RX_ZERO_EN);

    URE_SETBIT_2(u, URE_PLA_RSTTALLY, URE_MCU_TYPE_PLA, URE_TALLY_RESET);

    return 0;
}

/** The start-up of the RTL8153B, the RTL8156 and the RTL8156B: 0, or a negative error. */
static int ure_rtl8153b_init(struct usbnet *u)
{
    struct ure *sc = URE(u);
    u16         reg;
    int         i;

    if(sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B))
    {
        URE_CLRBIT_1(u, URE_USB_ECM_OP, URE_MCU_TYPE_USB, URE_EN_ALL_SPEED);
        ure_write_2(u, URE_USB_SPEED_OPTION, URE_MCU_TYPE_USB, 0);
        URE_SETBIT_2(u, URE_USB_ECM_OPTION, URE_MCU_TYPE_USB, URE_BYPASS_MAC_RESET);

        if(sc->flags & URE_FLAG_8156B) URE_SETBIT_2(u, URE_USB_U2P3_CTRL, URE_MCU_TYPE_USB, URE_RX_DETECT8);
    }

    URE_CLRBIT_2(u, URE_USB_LPM_CONFIG, URE_MCU_TYPE_USB, LPM_U1U2_EN);

    if((sc->flags & URE_FLAG_8156B) && ure_wait_for_flash(u)) return -ETIMEDOUT;

    for(i = 0; i < 500; i++)
    {
        if(ure_read_2(u, URE_PLA_BOOT_CTRL, URE_MCU_TYPE_PLA) & URE_AUTOLOAD_DONE) break;

        msleep(20);
    }

    if(i == 500)
    {
        dev_err(&u->dev, "timeout waiting for chip autoload");
        return -ETIMEDOUT;
    }

    ure_rtl8153_phy_status(u, 0);
    ure_rtl8153_phy_status(u, URE_PHY_STAT_LAN_ON);

    URE_CLRBIT_2(u, URE_USB_U2P3_CTRL, URE_MCU_TYPE_USB, URE_U2P3_ENABLE);

    // MSC timer, 32760 ms.
    ure_write_2(u, URE_USB_MSC_TIMER, URE_MCU_TYPE_USB, 4095);

    // U1/U2/L1 idle timer, 500 us.
    if(!(sc->flags & URE_FLAG_8153B)) ure_write_2(u, URE_USB_U1U2_TIMER, URE_MCU_TYPE_USB, 500);

    URE_CLRBIT_2(u, URE_USB_POWER_CUT, URE_MCU_TYPE_USB, URE_PWR_EN);
    URE_CLRBIT_2(u, URE_USB_MISC_0, URE_MCU_TYPE_USB, URE_PCUT_STATUS);

    URE_CLRBIT_1(u, URE_USB_POWER_CUT, URE_MCU_TYPE_USB, URE_UPS_EN | URE_USP_PREWAKE);
    URE_CLRBIT_1(u, URE_USB_MISC_2, URE_MCU_TYPE_USB, URE_UPS_FORCE_PWR_DOWN | URE_UPS_NO_UPS);

    URE_CLRBIT_1(u, URE_PLA_INDICATE_FALG, URE_MCU_TYPE_PLA, URE_UPCOMING_RUNTIME_D3);
    URE_CLRBIT_1(u, URE_PLA_SUSPEND_FLAG, URE_MCU_TYPE_PLA, URE_LINK_CHG_EVENT);
    URE_CLRBIT_2(u, URE_PLA_EXTRA_STATUS, URE_MCU_TYPE_PLA, URE_LINK_CHANGE_FLAG);

    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_CONFIG);
    URE_CLRBIT_2(u, URE_PLA_CONFIG34, URE_MCU_TYPE_PLA, URE_LINK_OFF_WAKE_EN);
    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_NORAML);

    if(sc->flags & URE_FLAG_8153B)
    {
        reg = ure_read_2(u, URE_PLA_EXTRA_STATUS, URE_MCU_TYPE_PLA);

        if(ure_read_2(u, URE_PLA_PHYSTATUS, URE_MCU_TYPE_PLA) & URE_PHYSTATUS_LINK)
            reg |= URE_CUR_LINK_OK;
        else
            reg &= ~URE_CUR_LINK_OK;

        ure_write_2(u, URE_PLA_EXTRA_STATUS, URE_MCU_TYPE_PLA, reg | URE_POLL_LINK_CHG);
    }

    if(usb_super(u)) URE_SETBIT_2(u, URE_USB_LPM_CONFIG, URE_MCU_TYPE_USB, LPM_U1U2_EN);

    if(sc->flags & URE_FLAG_8156B)
    {
        URE_CLRBIT_2(u, URE_PLA_RCR, URE_MCU_TYPE_PLA, URE_SLOT_EN);
        URE_SETBIT_2(u, URE_PLA_CPCR, URE_MCU_TYPE_PLA, URE_FLOW_CTRL_EN);

        // Enable the flow control timer and set it to 600 ms.
        ure_write_2(u, URE_USB_FC_TIMER, URE_MCU_TYPE_USB, URE_CTRL_TIMER_EN | 75);

        reg = ure_read_2(u, URE_USB_FW_CTRL, URE_MCU_TYPE_USB);

        if(!(ure_read_2(u, URE_PLA_POL_GPIO_CTRL, URE_MCU_TYPE_PLA) & URE_DACK_DET_EN)) reg |= URE_FLOW_CTRL_PATCH_2;

        reg &= ~URE_AUTO_SPEEDUP;
        ure_write_2(u, URE_USB_FW_CTRL, URE_MCU_TYPE_USB, reg);

        URE_SETBIT_2(u, URE_USB_FW_TASK, URE_MCU_TYPE_USB, URE_FC_PATCH_TASK);
    }

    if(sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B))
    {
        // MAC clock speed down.
        URE_CLRBIT_2(u, URE_PLA_MAC_PWR_CTRL3, URE_MCU_TYPE_PLA, URE_PLA_MCU_SPDWN_EN);

        reg = ure_read_2(u, URE_PLA_EXTRA_STATUS, URE_MCU_TYPE_PLA);
        reg &= ~URE_CUR_LINK_OK;

        if(ure_read_2(u, URE_PLA_PHYSTATUS, URE_MCU_TYPE_PLA) & URE_PHYSTATUS_LINK) reg |= URE_CUR_LINK_OK;

        ure_write_2(u, URE_PLA_EXTRA_STATUS, URE_MCU_TYPE_PLA, reg | URE_POLL_LINK_CHG);
    }
    else
        URE_SETBIT_2(u, URE_PLA_MAC_PWR_CTRL2, URE_MCU_TYPE_PLA, URE_MAC_CLK_SPDWN_EN);

    // Enable Rx aggregation.
    URE_CLRBIT_2(u, URE_USB_USB_CTRL, URE_MCU_TYPE_USB, URE_RX_AGG_DISABLE | URE_RX_ZERO_EN);

    if(sc->flags & URE_FLAG_8156) URE_SETBIT_1(u, URE_USB_BMU_CONFIG, URE_MCU_TYPE_USB, URE_ACT_ODMA);

    // Select the PHY's force mode through 0xa5b4 bit 15: 0 is MDIO force mode, 1 MMD force mode.
    if(!(sc->flags & URE_FLAG_8153B)) ure_phy_write(u, 0xa5b4, ure_phy_read(u, 0xa5b4) & ~0x8000);

    URE_SETBIT_2(u, URE_PLA_RSTTALLY, URE_MCU_TYPE_PLA, URE_TALLY_RESET);

    return 0;
}

/** The RTL8152's reset before it is brought up: 0, or a negative error. */
static int ure_rtl8152_nic_reset(struct usbnet *u)
{
    u32 rx_fifo1, rx_fifo2;

    // Disable ALDPS.
    ure_phy_write(u, URE_OCP_ALDPS_CONFIG, URE_ENPDNPS | URE_LINKENA | URE_DIS_SDSAVE);
    msleep(20);

    URE_CLRBIT_4(u, URE_PLA_RCR, URE_MCU_TYPE_PLA, URE_RCR_ACPT_ALL);

    URE_SETBIT_2(u, URE_PLA_MISC_1, URE_MCU_TYPE_PLA, URE_RXDY_GATED_EN);
    ure_disable_teredo(u);
    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_NORAML);
    ure_write_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, 0);

    URE_CLRBIT_1(u, URE_PLA_OOB_CTRL, URE_MCU_TYPE_PLA, URE_NOW_IS_OOB);
    URE_CLRBIT_2(u, URE_PLA_SFF_STS_7, URE_MCU_TYPE_PLA, URE_MCU_BORW_EN);

    if(ure_wait_link_list(u)) return -ETIMEDOUT;

    URE_SETBIT_2(u, URE_PLA_SFF_STS_7, URE_MCU_TYPE_PLA, URE_RE_INIT_LL);

    if(ure_wait_link_list(u)) return -ETIMEDOUT;

    ure_reset(u);

    // Configure the Rx FIFO threshold.
    ure_write_4(u, URE_PLA_RXFIFO_CTRL0, URE_MCU_TYPE_PLA, URE_RXFIFO_THR1_NORMAL);

    if(!usb_super(u) && !usb_high(u))
    {
        rx_fifo1 = URE_RXFIFO_THR2_FULL;
        rx_fifo2 = URE_RXFIFO_THR3_FULL;
    }
    else
    {
        rx_fifo1 = URE_RXFIFO_THR2_HIGH;
        rx_fifo2 = URE_RXFIFO_THR3_HIGH;
    }

    ure_write_4(u, URE_PLA_RXFIFO_CTRL1, URE_MCU_TYPE_PLA, rx_fifo1);
    ure_write_4(u, URE_PLA_RXFIFO_CTRL2, URE_MCU_TYPE_PLA, rx_fifo2);

    // Configure the Tx FIFO threshold.
    ure_write_4(u, URE_PLA_TXFIFO_CTRL, URE_MCU_TYPE_PLA, URE_TXFIFO_THR_NORMAL);

    ure_write_1(u, URE_USB_TX_AGG, URE_MCU_TYPE_USB, URE_TX_AGG_MAX_THRESHOLD);
    ure_write_4(u, URE_USB_RX_BUF_TH, URE_MCU_TYPE_USB, URE_RX_THR_HIGH);
    ure_write_4(u, URE_USB_TX_DMA, URE_MCU_TYPE_USB, URE_TEST_MODE_DISABLE | URE_TX_SIZE_ADJUST1);

    ure_rxvlan(u);
    ure_write_2(u, URE_PLA_RMS, URE_MCU_TYPE_PLA, ETH_FRAME_LEN + ETH_FCS_LEN + 4);
    URE_SETBIT_2(u, URE_PLA_TCR0, URE_MCU_TYPE_PLA, URE_TCR0_AUTO_FIFO);

    // Enable ALDPS.
    ure_phy_write(u, URE_OCP_ALDPS_CONFIG, URE_ENPWRSAVE | URE_ENPDNPS | URE_LINKENA | URE_DIS_SDSAVE);

    return 0;
}

/** The reset of the RTL8153 and its successors before they are brought up: 0, or a negative error. */
static int ure_rtl8153_nic_reset(struct usbnet *u)
{
    struct ure *sc      = URE(u);
    u8          u1u2[8] = {0};
    u32         reg;

    if(sc->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
        URE_CLRBIT_2(u, URE_USB_LPM_CONFIG, URE_MCU_TYPE_USB, LPM_U1U2_EN);
    else
        ure_write_mem(u, URE_USB_TOLERANCE, URE_BYTE_EN_SIX_BYTES, u1u2, sizeof(u1u2));

    URE_CLRBIT_2(u, URE_USB_U2P3_CTRL, URE_MCU_TYPE_USB, URE_U2P3_ENABLE);

    // Disable ALDPS.
    ure_phy_write(u, URE_OCP_POWER_CFG, ure_phy_read(u, URE_OCP_POWER_CFG) & ~URE_EN_ALDPS);

    for(int i = 0; i < 20; i++)
    {
        msleep(1);

        if(ure_read_2(u, 0xe000, URE_MCU_TYPE_PLA) & 0x0100) break;
    }

    URE_SETBIT_2(u, URE_PLA_MISC_1, URE_MCU_TYPE_PLA, URE_RXDY_GATED_EN);
    ure_disable_teredo(u);

    URE_CLRBIT_4(u, URE_PLA_RCR, URE_MCU_TYPE_PLA, URE_RCR_ACPT_ALL);

    ure_reset(u);
    ure_reset_bmu(u);

    URE_CLRBIT_1(u, URE_PLA_OOB_CTRL, URE_MCU_TYPE_PLA, URE_NOW_IS_OOB);
    URE_CLRBIT_2(u, URE_PLA_SFF_STS_7, URE_MCU_TYPE_PLA, URE_MCU_BORW_EN);

    if(!(sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B)))
    {
        if(ure_wait_link_list(u)) return -ETIMEDOUT;

        URE_SETBIT_2(u, URE_PLA_SFF_STS_7, URE_MCU_TYPE_PLA, URE_RE_INIT_LL);

        if(ure_wait_link_list(u)) return -ETIMEDOUT;
    }

    ure_rxvlan(u);

    ure_write_2(u, URE_PLA_RMS, URE_MCU_TYPE_PLA, URE_FRAMELEN);
    ure_write_1(u, URE_PLA_MTPS, URE_MCU_TYPE_PLA, MTPS_JUMBO);

    if(sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B))
    {
        ure_write_2(u, URE_PLA_RX_FIFO_FULL, URE_MCU_TYPE_PLA, (sc->flags & URE_FLAG_8156) ? 1024 : 512);
        ure_write_2(u, URE_PLA_RX_FIFO_EMPTY, URE_MCU_TYPE_PLA, (sc->flags & URE_FLAG_8156) ? 2048 : 1024);

        // Tx share fifo free credit full threshold.
        ure_write_2(u, URE_PLA_TXFIFO_CTRL, URE_MCU_TYPE_PLA, 8);
        ure_write_2(u, URE_PLA_TXFIFO_FULL, URE_MCU_TYPE_PLA, 128);

        if(sc->flags & URE_FLAG_8156) URE_SETBIT_2(u, URE_USB_BMU_CONFIG, URE_MCU_TYPE_USB, URE_ACT_ODMA);

        // FIFO settings.
        reg = ure_read_2(u, URE_PLA_RXFIFO_FULL, URE_MCU_TYPE_PLA);
        reg &= ~URE_RXFIFO_FULL_MASK;
        ure_write_2(u, URE_PLA_RXFIFO_FULL, URE_MCU_TYPE_PLA, reg | 0x0008);

        URE_CLRBIT_2(u, URE_PLA_MAC_PWR_CTRL3, URE_MCU_TYPE_PLA, URE_PLA_MCU_SPDWN_EN);

        URE_CLRBIT_2(u, URE_USB_SPEED_OPTION, URE_MCU_TYPE_USB, URE_RG_PWRDN_EN | URE_ALL_SPEED_OFF);

        ure_write_4(u, URE_USB_RX_BUF_TH, URE_MCU_TYPE_USB, 0x00600400);
    }
    else
    {
        URE_SETBIT_2(u, URE_PLA_TCR0, URE_MCU_TYPE_PLA, URE_TCR0_AUTO_FIFO);
        ure_reset(u);

        // Configure the Rx FIFO threshold.
        ure_write_4(u, URE_PLA_RXFIFO_CTRL0, URE_MCU_TYPE_PLA, URE_RXFIFO_THR1_NORMAL);
        ure_write_2(u, URE_PLA_RXFIFO_CTRL1, URE_MCU_TYPE_PLA, URE_RXFIFO_THR2_NORMAL);
        ure_write_2(u, URE_PLA_RXFIFO_CTRL2, URE_MCU_TYPE_PLA, URE_RXFIFO_THR3_NORMAL);

        // Configure the Tx FIFO threshold.
        ure_write_4(u, URE_PLA_TXFIFO_CTRL, URE_MCU_TYPE_PLA, URE_TXFIFO_THR_NORMAL2);

        if(sc->flags & URE_FLAG_8153B)
        {
            ure_write_4(u, URE_USB_RX_BUF_TH, URE_MCU_TYPE_USB, URE_RX_THR_B);

            URE_CLRBIT_2(u, URE_PLA_MAC_PWR_CTRL3, URE_MCU_TYPE_PLA, URE_PLA_MCU_SPDWN_EN);
        }
        else
        {
            URE_SETBIT_1(u, URE_PLA_CONFIG6, URE_MCU_TYPE_PLA, URE_LANWAKE_CLR_EN);
            URE_CLRBIT_1(u, URE_PLA_LWAKE_CTRL_REG, URE_MCU_TYPE_PLA, URE_LANWAKE_PIN);
            URE_CLRBIT_2(u, URE_USB_SSPHYLINK1, URE_MCU_TYPE_USB, URE_DELAY_PHY_PWR_CHG);
        }
    }

    // Enable ALDPS.
    ure_phy_write(u, URE_OCP_POWER_CFG, ure_phy_read(u, URE_OCP_POWER_CFG) | URE_EN_ALDPS);

    if((sc->chip & (URE_CHIP_VER_5C20 | URE_CHIP_VER_5C30)) || (sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B)))
        URE_SETBIT_2(u, URE_USB_U2P3_CTRL, URE_MCU_TYPE_USB, URE_U2P3_ENABLE);

    if(sc->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
    {
        if(usb_super(u)) URE_SETBIT_2(u, URE_USB_LPM_CONFIG, URE_MCU_TYPE_USB, LPM_U1U2_EN);
    }
    else
    {
        memset(u1u2, 0xff, sizeof(u1u2));
        ure_write_mem(u, URE_USB_TOLERANCE, URE_BYTE_EN_SIX_BYTES, u1u2, sizeof(u1u2));
    }

    return 0;
}

/**
 * Sets the station address, the receive aggregation, and enables the receiver and the transmitter (ure's
 * ure_ifmedia_init): at start-up, and again each time the link comes up, since a link change resets the chip's media
 * settings.
 */
static void ure_ifmedia_init(struct usbnet *u)
{
    struct ure *sc  = URE(u);
    u32         reg = 0;

    // Set the MAC address.
    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_CONFIG);
    ure_write_mem(u, URE_PLA_IDR, URE_MCU_TYPE_PLA | URE_BYTE_EN_SIX_BYTES, sc->mac, 8);
    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_NORAML);

    if(!(sc->flags & URE_FLAG_8152))
    {
        if(sc->flags & URE_FLAG_8156B) URE_CLRBIT_2(u, URE_USB_RX_AGGR_NUM, URE_MCU_TYPE_USB, URE_RX_AGGR_NUM_MASK);

        /*
         * The early transfer size: the chip ends a bulk IN transfer once it holds this much, in units of 8 bytes (4 on
         * the RTL8153). It is what is left of the receive buffer, a receive slot's 16 KiB, once a whole frame, its
         * descriptor and the alignment are taken out, so that the frame that crosses it still fits.
         */
        reg = URE_RX_BUFSZ - URE_FRAMELEN - URE_RXPKT_SIZE - URE_RX_BUF_ALIGN;

        if(sc->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
        {
            ure_write_2(u, URE_USB_RX_EARLY_SIZE, URE_MCU_TYPE_USB, reg / URE_RX_BUF_ALIGN);
            ure_write_2(u, URE_USB_RX_EARLY_AGG, URE_MCU_TYPE_USB, (sc->flags & URE_FLAG_8153B) ? 158 : 80);
            ure_write_2(u, URE_USB_PM_CTRL_STATUS, URE_MCU_TYPE_USB, 1875);

            if(usb_high(u))
            {
                reg = ure_read_2(u, URE_USB_L1_CTRL, URE_MCU_TYPE_USB);
                reg &= ~0x0f;
                ure_write_2(u, URE_USB_L1_CTRL, URE_MCU_TYPE_USB, reg | 0x01);
            }
        }
        else
        {
            ure_write_2(u, URE_USB_RX_EARLY_SIZE, URE_MCU_TYPE_USB, reg / 4);

            if(usb_super(u))
                reg = URE_COALESCE_SUPER / 8;
            else if(usb_high(u))
                reg = URE_COALESCE_HIGH / 8;
            else
                reg = URE_COALESCE_SLOW / 8;

            ure_write_2(u, URE_USB_RX_EARLY_AGG, URE_MCU_TYPE_USB, reg);
        }

        if(sc->chip & URE_CHIP_VER_7420) URE_SETBIT_2(u, URE_PLA_MAC_PWR_CTRL4, URE_MCU_TYPE_PLA, URE_IDLE_SPDWN_EN);

        if((sc->chip & URE_CHIP_VER_6010) || (sc->flags & URE_FLAG_8156B))
        {
            URE_CLRBIT_2(u, URE_USB_FW_TASK, URE_MCU_TYPE_USB, URE_FC_PATCH_TASK);
            mdelay(1);
            URE_SETBIT_2(u, URE_USB_FW_TASK, URE_MCU_TYPE_USB, URE_FC_PATCH_TASK);
        }
    }

    // Reset the packet filter.
    URE_CLRBIT_2(u, URE_PLA_FMC, URE_MCU_TYPE_PLA, URE_FMC_FCR_MCU_EN);
    URE_SETBIT_2(u, URE_PLA_FMC, URE_MCU_TYPE_PLA, URE_FMC_FCR_MCU_EN);

    // Enable transmit and receive.
    URE_SETBIT_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, URE_CR_RE | URE_CR_TE);

    if(sc->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
        ure_write_1(u, URE_USB_UPT_RXDMA_OWN, URE_MCU_TYPE_USB, URE_OWN_UPDATE | URE_OWN_CLEAR);

    URE_CLRBIT_2(u, URE_PLA_MISC_1, URE_MCU_TYPE_PLA, URE_RXDY_GATED_EN);
}

/**
 * Starts autonegotiation on every speed the chip has (ure's ure_ifmedia_upd, with automatic media). The RTL8156's
 * PHY is set as ure sets it; the RTL8152's and RTL8153's, which ure leaves to its rlphy and rgephy drivers, are reset
 * and set as those drivers' automatic media does.
 */
static int ure_ifmedia_upd(struct usbnet *u)
{
    struct ure *sc = URE(u);

    if(sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B))
    {
        u16 reg = 0;

        if(!(sc->chip & URE_CHIP_VER_7420))
        {
            reg = ure_phy_read(u, URE_OCP_10GBT_CTRL);

            if(reg == 0xffff) return -EIO;

            reg |= URE_ADV_2500TFDX;
        }

        // ure leaves out the IEEE 802.3 selector bit (ANAR_CSMA) here; Linux keeps it, and so does this driver.
        ure_mii_write(u, USBNET_MII_ADVERTISE, USBNET_ADVERTISE_ALL | USBNET_ADVERTISE_PAUSE);
        ure_mii_write(u, USBNET_MII_CTRL1000, USBNET_ADVERTISE_1000FULL | USBNET_ADVERTISE_1000HALF);

        if(!(sc->chip & URE_CHIP_VER_7420)) ure_phy_write(u, URE_OCP_10GBT_CTRL, reg);

        ure_mii_write(u, USBNET_MII_BMCR, USBNET_BMCR_ANENABLE | USBNET_BMCR_ANRESTART);
        return 0;
    }

    // The PHY's reset, as mii_phy_reset() does it.
    ure_mii_write(u, USBNET_MII_BMCR, USBNET_BMCR_RESET);

    for(int i = 0; i < 100; i++)
    {
        msleep(1);

        if(!(ure_mii_read(u, USBNET_MII_BMCR) & USBNET_BMCR_RESET)) break;
    }

    // Autonegotiation, as rgephy's and the generic mii_phy_auto() start it; pause on all but the RTL8152.
    u16 anar = USBNET_ADVERTISE_ALL;

    if(!(sc->flags & URE_FLAG_8152)) anar |= USBNET_ADVERTISE_PAUSE;

    ure_mii_write(u, USBNET_MII_ADVERTISE, anar);
    mdelay(1);

    if(!(sc->flags & URE_FLAG_8152))
    {
        ure_mii_write(u, USBNET_MII_CTRL1000, USBNET_ADVERTISE_1000FULL | USBNET_ADVERTISE_1000HALF);
        mdelay(1);
    }

    ure_mii_write(u, USBNET_MII_BMCR, USBNET_BMCR_ANENABLE | USBNET_BMCR_ANRESTART);
    udelay(100);
    return 0;
}

/** The receive filter: our station address, broadcast, every multicast group, and everything when promiscuous. */
static void ure_set_rx_mode(struct usbnet *u)
{
    u8  hashes[8];
    u32 rxmode = ure_read_4(u, URE_PLA_RCR, URE_MCU_TYPE_PLA);

    rxmode &= ~URE_RCR_ACPT_ALL;
    rxmode |= URE_RCR_APM | URE_RCR_AB | URE_RCR_AM;

    if(u->netdev->flags & IFF_PROMISC) rxmode |= URE_RCR_AAP;

    memset(hashes, 0xff, sizeof(hashes));
    ure_write_mem(u, URE_PLA_MAR, URE_MCU_TYPE_PLA | URE_BYTE_EN_DWORD, hashes, sizeof(hashes));
    ure_write_4(u, URE_PLA_RCR, URE_MCU_TYPE_PLA, rxmode);
}

/** Reads the chip's version into its state: false for a chip this driver does not drive. */
static bool ure_identify(struct usbnet *u)
{
    struct ure *sc  = URE(u);
    u16         ver = ure_read_2(u, URE_PLA_TCR1, URE_MCU_TYPE_PLA) & URE_VERSION_MASK;
    const char *name;

    switch(ver)
    {
        case 0x4c00:
            sc->flags = URE_FLAG_8152;
            sc->chip  = URE_CHIP_VER_4C00;
            name      = "RTL8152";
            break;
        case 0x4c10:
            sc->flags = URE_FLAG_8152;
            sc->chip  = URE_CHIP_VER_4C10;
            name      = "RTL8152";
            break;
        case 0x5c00:
            sc->chip = URE_CHIP_VER_5C00;
            name     = "RTL8153";
            break;
        case 0x5c10:
            sc->chip = URE_CHIP_VER_5C10;
            name     = "RTL8153";
            break;
        case 0x5c20:
            sc->chip = URE_CHIP_VER_5C20;
            name     = "RTL8153";
            break;
        case 0x5c30:
            sc->chip = URE_CHIP_VER_5C30;
            name     = "RTL8153";
            break;
        case 0x6000:
        case 0x6010:
            // ure does not mark the 0x6010 as URE_CHIP_VER_6010, so its flow control patch task is not restarted.
            sc->flags = URE_FLAG_8153B;
            name      = "RTL8153B";
            break;
        case 0x7020:
        case 0x7030:
            sc->flags = URE_FLAG_8156;
            name      = "RTL8156";
            break;
        case 0x7410:
            sc->flags = URE_FLAG_8156B;
            name      = "RTL8156B";
            break;
        case 0x7420:
            sc->flags = URE_FLAG_8156B;
            sc->chip  = URE_CHIP_VER_7420;
            name      = "RTL8153D";
            break;
        case 0x1030:
        case 0x2020:
            dev_err(&u->dev, "%s (version %04x): it needs firmware this driver does not load",
                    ver == 0x1030 ? "RTL8157" : "RTL8159", ver);
            return false;
        default:
            dev_err(&u->dev, "unknown Realtek chip version %04x%s", ver,
                    sc->failed ? ", the chip does not answer" : "");
            return false;
    }

    dev_info(&u->dev, "%s (version %04x), USB %s speed", name, ver,
             usb_super(u)  ? "super"
             : usb_high(u) ? "high"
                           : "full");
    return true;
}

static int ure_init(struct usbnet *u, u8 *mac)
{
    struct ure *sc = URE(u);

    memset(sc, 0, sizeof(*sc));

    if(!ure_identify(u)) return -ENODEV;

    int error = 0;

    if(sc->flags & URE_FLAG_8152)
        ure_rtl8152_init(u);
    else if(sc->flags & (URE_FLAG_8153B | URE_FLAG_8156 | URE_FLAG_8156B))
        error = ure_rtl8153b_init(u);
    else
        error = ure_rtl8153_init(u);

    if(error) return error;

    // The address: the RTL8152's first version has it in its ID registers, the others in their backup registers.
    ure_read_mem(u, (sc->chip & URE_CHIP_VER_4C00) ? URE_PLA_IDR : URE_PLA_BACKUP, URE_MCU_TYPE_PLA, sc->mac, 8);

    if(!is_valid_ether_addr(sc->mac))
    {
        dev_warn(&u->dev, "the chip has no valid address: a random address is used");
        eth_random_addr(sc->mac);
    }

    memcpy(mac, sc->mac, ETH_ALEN);

    // ure_init(): stop, reset, set the address and the aggregation, the receive filter, then the PHY.
    ure_reset(u);
    error = (sc->flags & URE_FLAG_8152) ? ure_rtl8152_nic_reset(u) : ure_rtl8153_nic_reset(u);

    if(error) return error;

    ure_ifmedia_init(u);
    ure_set_rx_mode(u);

    if(ure_ifmedia_upd(u)) dev_warn(&u->dev, "the PHY does not answer: autonegotiation is not started");

    if(sc->failed)
    {
        dev_err(&u->dev, "the chip did not answer %u register accesses", sc->failed);
        return -EIO;
    }

    sc->link = false;
    return 0;
}

/**
 * Takes the frames out of a bulk IN transfer: each behind a 24-byte descriptor whose first word has its length, CRC
 * included, the next descriptor 8-byte aligned after it.
 */
static void ure_receive(struct usbnet *u, struct napi_struct *napi, const u8 *data, u32 length)
{
    u32 at = 0;

    while(at + URE_RXPKT_SIZE <= length)
    {
        u32 pktlen = usbnet_get32(data + at) & URE_RXPKT_LEN_MASK;
        u32 frame  = at + URE_RXPKT_SIZE;

        if(pktlen < ETH_HLEN + ETH_FCS_LEN || pktlen > length - frame)
        {
            u->netdev->stats.rx_errors++;
            return;
        }

        usbnet_deliver(u, napi, data + frame, pktlen - ETH_FCS_LEN);
        at = frame + ((pktlen + URE_RX_BUF_ALIGN - 1) & ~(u32)(URE_RX_BUF_ALIGN - 1));
    }

    // ure counts what is left too short for a descriptor as an error.
    if(at < length) u->netdev->stats.rx_errors++;
}

/**
 * Puts a frame behind its 8-byte descriptor, first and last segment of itself. ure ends a transfer that is a whole
 * number of packets with a zero-length packet, which the common part cannot send: such a frame is made a byte longer
 * instead, a zero byte the chip sends after it on the wire, which protocols ignore as they ignore Ethernet's padding.
 */
static unsigned ure_wrap(struct usbnet *u, const u8 *frame, unsigned length)
{
    unsigned sent = length;

    if(u->out_max_packet && (URE_TXPKT_SIZE + sent) % u->out_max_packet == 0) sent++;

    if(URE_TXPKT_SIZE + sent > sizeof(u->tx)) return 0;

    usbnet_put32(u->tx, sent | URE_TXPKT_TX_FS | URE_TXPKT_TX_LS);
    usbnet_put32(u->tx + 4, 0);
    memcpy(u->tx + URE_TXPKT_SIZE, frame, length);

    if(sent > length) u->tx[URE_TXPKT_SIZE + length] = 0;

    return URE_TXPKT_SIZE + sent;
}

/**
 * The link, from the chip's PHY status register, as ure's tick reads it. When it comes up on the RTL8152 and RTL8153
 * the address and aggregation are set again (ure_miibus_statchg); on the RTL8156 the receiver and transmitter are
 * enabled again each second the link is up (ure_link_state).
 */
static bool ure_link(struct usbnet *u)
{
    struct ure *sc     = URE(u);
    u16         status = ure_read_2(u, URE_PLA_PHYSTATUS, URE_MCU_TYPE_PLA);
    bool        up     = status & URE_PHYSTATUS_LINK;

    // The RTL8152 is a Fast Ethernet chip: ure takes a gigabit link on it as no link.
    if((sc->flags & URE_FLAG_8152) && (status & URE_PHYSTATUS_1000MBPS)) up = false;

    if(up && (sc->flags & (URE_FLAG_8156 | URE_FLAG_8156B)))
        URE_SETBIT_1(u, URE_PLA_CR, URE_MCU_TYPE_PLA, URE_CR_RE | URE_CR_TE);
    else if(up && !sc->link)
        ure_ifmedia_init(u);

    if(up && !sc->link)
    {
        unsigned speed = status & URE_PHYSTATUS_2500MBPS   ? 2500
                         : status & URE_PHYSTATUS_1000MBPS ? 1000
                         : status & URE_PHYSTATUS_100MBPS  ? 100
                         : status & URE_PHYSTATUS_10MBPS   ? 10
                                                           : 0;
        bool     full  = (status & URE_PHYSTATUS_FDX) || (status & URE_PHYSTATUS_2500MBPS);

        dev_info(&u->dev, "link up, %u Mbit/s, %s duplex", speed, full ? "full" : "half");
    }
    else if(!up && sc->link)
        dev_info(&u->dev, "link down");

    sc->link = up;
    return up;
}

/** Writes the address the chip takes frames for, as ure_ifmedia_init() does at start. */
static int ure_set_address(struct usbnet *u, const u8 *mac)
{
    struct ure *sc = URE(u);

    memcpy(sc->mac, mac, ETH_ALEN);
    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_CONFIG);

    int failed = ure_write_mem(u, URE_PLA_IDR, URE_MCU_TYPE_PLA | URE_BYTE_EN_SIX_BYTES, sc->mac, 8);

    ure_write_1(u, URE_PLA_CRWECR, URE_MCU_TYPE_PLA, URE_CRWECR_NORAML);
    return failed ? -EIO : 0;
}

static const struct usbnet_chip rtl8152 = {
    .rx_size     = URE_RX_BUFSZ,
    .init        = ure_init,
    .receive     = ure_receive,
    .wrap        = ure_wrap,
    .set_rx_mode = ure_set_rx_mode,
    .link        = ure_link,
    .set_address = ure_set_address,
};

/// ure's devices, but for Realtek's RTL8157 and RTL8159, whose PHY needs firmware.
static const struct usbnet_match devices[] = {
    {0x0b05, 0x18d1, &rtl8152, 0, "ASUS RTL8156 USB Ethernet"},
    {0x050d, 0x047a, &rtl8152, 0, "Belkin RTL8152B USB Ethernet"},
    {0x050d, 0x048a, &rtl8152, 0, "Belkin RTL8153 USB Ethernet"},
    {0x13b1, 0x0041, &rtl8152, 0, "Cisco-Linksys USB3GIGV1"},
    {0x30da, 0x5101, &rtl8152, 0, "CLEVO RTL8153B USB Ethernet"},
    {0x2d1c, 0x8153, &rtl8152, 0, "Club 3D RTL8153 USB Ethernet"},
    {0x2001, 0x7e34, &rtl8152, 0, "D-Link RTL8153 USB Ethernet"},
    {0x2001, 0xa710, &rtl8152, 0, "D-Link RTL8153 USB Ethernet"},
    {0x30f3, 0x0419, &rtl8152, 0, "Dynabook RTL8153B USB Ethernet"},
    {0x30f3, 0x0425, &rtl8152, 0, "Dynabook RTL8153B USB Ethernet"},
    {0x056e, 0x4013, &rtl8152, 0, "Elecom RTL8153B USB Ethernet"},
    {0x056e, 0x4017, &rtl8152, 0, "Elecom RTL8156B USB Ethernet"},
    {0x0f21, 0x8153, &rtl8152, 0, "IOI RTL8153 USB Ethernet"},
    {0x17ef, 0x3062, &rtl8152, 0, "Lenovo USB-C Dock Ethernet"},
    {0x17ef, 0x720a, &rtl8152, 0, "Lenovo OneLink"},
    {0x17ef, 0x3054, &rtl8152, 0, "Lenovo OneLink+ Dock"},
    {0x17ef, 0x304f, &rtl8152, 0, "Lenovo OneLink Pro"},
    {0x17ef, 0x3069, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x3098, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x309b, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x309c, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x309d, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x7214, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x721e, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x8153, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0xa359, &rtl8152, 0, "Lenovo RTL8153B USB Ethernet"},
    {0x17ef, 0x7205, &rtl8152, 0, "Lenovo RTL8153 USB Ethernet"},
    {0x17ef, 0x720b, &rtl8152, 0, "Lenovo RTL8153 USB Ethernet"},
    {0x17ef, 0x720c, &rtl8152, 0, "Lenovo RTL8153 USB Ethernet"},
    {0x17ef, 0x3052, &rtl8152, 0, "Lenovo Tablet Dock"},
    {0x17ef, 0xa3c1, &rtl8152, 0, "Lenovo Thunderbolt 3 Dock"},
    {0x17ef, 0x3082, &rtl8152, 0, "Lenovo Thunderbolt 3 Dock Gen 2"},
    {0x17ef, 0x3065, &rtl8152, 0, "Lenovo Thunderbolt 3 Graphics Dock"},
    {0x17ef, 0xa387, &rtl8152, 0, "Lenovo USB-C Dock Gen 2"},
    {0x17ef, 0x3057, &rtl8152, 0, "Lenovo WiGig Dock"},
    {0x043e, 0x9819, &rtl8152, 0, "LG RTL8153 USB Ethernet"},
    {0x043e, 0x9820, &rtl8152, 0, "LG RTL8153B USB Ethernet"},
    {0x208e, 0xd003, &rtl8152, 0, "Luxshare RTL8153 USB Ethernet"},
    {0x045e, 0x07ab, &rtl8152, 0, "Microsoft Surface Dock Ethernet"},
    {0x045e, 0x07c6, &rtl8152, 0, "Microsoft Surface Dock Ethernet"},
    {0x045e, 0x0927, &rtl8152, 0, "Microsoft Surface Ethernet"},
    {0x045e, 0x0c5e, &rtl8152, 0, "Microsoft Windows Dev Kit Ethernet"},
    {0x0955, 0x09ff, &rtl8152, 0, "Nvidia Tegra Ethernet"},
    {0x2b73, 0x0007, &rtl8152, 0, "Pioneer DJ RTL8152B USB Ethernet"},
    {0x2b73, 0x0031, &rtl8152, 0, "Pioneer DJ RTL8153B USB Ethernet"},
    {0x0bda, 0x8152, &rtl8152, 0, "Realtek RTL8152 USB Fast Ethernet"},
    {0x0bda, 0x8050, &rtl8152, 0, "Realtek RTL8152B USB Fast Ethernet"},
    {0x0bda, 0x8153, &rtl8152, 0, "Realtek RTL8153 USB Gigabit Ethernet"},
    {0x0bda, 0x8156, &rtl8152, 0, "Realtek RTL8156 USB 2.5 Gigabit Ethernet"},
    {0x04e8, 0xa101, &rtl8152, 0, "Samsung RTL8153 USB Ethernet"},
    {0x0930, 0x0416, &rtl8152, 0, "Toshiba RTL8153B USB Ethernet"},
    {0x2357, 0x0601, &rtl8152, 0, "TP-Link UE300"},
    {0x2357, 0x0602, &rtl8152, 0, "TP-Link RTL8152B USB Ethernet"},
    {0x2357, 0x0603, &rtl8152, 0, "TP-Link RTL8152B USB Ethernet"},
    {0x20f4, 0xe02b, &rtl8152, 0, "TRENDnet RTL8156 USB Ethernet"},
    {0x1025, 0x104e, &rtl8152, 0, "TTL RTL8153 USB Ethernet"},
    {0x14ff, 0x1400, &rtl8152, 0, "Twinhead RTL8153B USB Ethernet"},
    {0x2717, 0x0011, &rtl8152, 0, "Xiaomi RTL8152B USB Ethernet"},
    {0},
};

/// The chips' IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, devices);

const char dos64_link_name[] = "RTL8152";

const struct usbnet_module usbnet_module = {
    .chips   = devices,
    .waiting = "Realtek RTL8152, RTL8153 and RTL8156 USB Ethernet adapters",
};