// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2018-2019 Realtek Corporation.
 * Copyright (c) 2026-2027 Natalia Portillo.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the copyright holder nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file rtw88.c
 * @brief RTW88.SYS: Realtek's RTL8811CU and RTL8821CU USB Wi-Fi adapters, Wi-Fi devices of the kernel's 802.11 layer.
 *
 * Ported from Linux's rtw88 (main.c, mac.c, mac80211.c, efuse.c, fw.c, phy.c, coex.c, util.c, usb.c, rtw8821c.c and
 * rtw8821cu.c, by Realtek, "GPL-2.0 OR BSD-3-Clause", taken under BSD-3-Clause) to DOS64's driver interface, for the
 * RTL8821C on USB only: the chip's identification, powering it on by its power sequences, the EFUSE, the 3081 CPU's
 * firmware from linux-firmware loaded through the reserved pages and the DDMA, the TX DMA's queues and pages, the H2C
 * queue, the MAC's set-up, the baseband, AGC and RF tables with their conditions, the antenna for Wi-Fi alone, the
 * receive filter, and setting a 20 MHz channel of 2.4 or 5 GHz with its transmit power, in the order rtw_core_start()
 * runs them; receiving is rtw_usb_rx_handler()'s (rx.c), sending a frame rtw_usb_tx_write()'s (tx.c), and port 0 as a
 * station mac80211.c's (port.c).
 *
 * Once brought up, each adapter is a Wi-Fi device of the kernel's 802.11 layer (driver ABI 15, D289, D290, D291, D292):
 * the layer scans with it, tuning its channels, setting its receive filter and sending probe requests through it, and
 * the driver hands it every frame received with its signal and frequency. The bulk IN endpoint is listened to from the
 * start, each transfer copied into a ring in the interrupt and its frames taken out in deferred work. To join a
 * network, the layer sets the filter of its BSSID, which makes port 0 a station linked to it, and sends its management
 * frames, by the management queue, and its data frames, by the queue of their TID at the rate it gives. The CCMP keys
 * the layer agrees go in the security engine's CAM as rtw_ops_set_key() puts them (sec.c), D298, the engine on while
 * the CAM has one: the chip encrypts the protected data frames sent, their descriptor's security type saying CCMP, and
 * decrypts the data frames received, which go to the layer without their MIC (rx.c); management frames go and come as
 * they are, for the layer's CCMP, as mac80211 does them in software for rtw88. Each step is logged with the registers
 * that tell how it went, so that the log of one run shows where it stops; so are the keys put in the CAM, by entry, ID
 * and kind, never their bytes, and the first frames the chip decrypted and passed encrypted.
 *
 * Once associated, the layer's set_peer tunes the network's channel width, 20, 40 or 80 MHz, as rtw8821c_set_channel()
 * does, sets its EDCA parameters and tells the firmware's rate adaptation (RA) of the access point, MAC ID 0, through
 * the H2C mailboxes as rtw_sta_add() does (ra.c); data frames to it then go at the RA's rates, 802.11n and ac's, by the
 * queue of their TID, and the RA's reports, C2H commands in the bulk IN transfers, tell get_rate the rate in use.
 *
 * Block Ack sessions (D309, D316): the chip receives A-MPDUs and answers each with a Block Ack itself, told nothing of
 * a session, as under rtw88, whose rtw_ops_ampdu_action() does nothing to receive in one; the driver hands their frames
 * on as they come, with the access point's Block Ack Requests, which the station's filter lets in, and the layer puts
 * them in order. In a session the layer set up to send in, the QoS data frames of its TID go with the descriptor's
 * AGG_EN, AMPDU_DEN and MAX_AGG_NUM, as rtw_tx_data_pkt_info_update() sets them (tx.c), and the chip sends those that
 * wait in its queue in one A-MPDU; the handshakes' frames are kept out. QoS data frames keep the layer's sequence
 * numbers, as rtw88 sends mac80211's.
 *
 * Left out: the other rtw88 chips, PCI and SDIO, the firmware's IQK and power saving, WEP and TKIP keys, several
 * frames in a bulk transfer either way (rtw88's USB aggregation), the power by rate and the regulatory limits of the
 * transmit power, the power tracking by temperature, DIG and the other dynamic mechanisms, beamforming, Bluetooth
 * coexistence beyond giving the antenna to Wi-Fi, the LED, switching to USB 3, and powering the chip off when the
 * driver lets it go.
 */

#include <dos64/driver.h>
#include <drvargs/drvargs.h>
#include <stdarg.h>
#include <string.h>

#include "ra.h"
#include "regs.h"
#include "rtw88.h"
#include "tables.h"

#define DEVICES_MAX  4
#define RX_RING      (1024 * 1024)  ///< The bytes of transfers received that wait to be taken apart.
#define RX_SIZE      16384          ///< A frame of the largest the chip takes (12 KiB), with its descriptor.
#define RX_SIZE_USB1 4096           ///< What a full-speed controller can listen with.
#define FIRMWARE_MAX (256 * 1024)
#define FW_CHUNK     4096  ///< download_firmware_to_mem()'s max_size.
#define FRAMES_SHOWN 8
#define ERRORS_SHOWN 8
#define SENT_SHOWN   32
#define DATA_SHOWN   16  ///< The first data frames sent and received, logged with their descriptors.
#define TX_SIZE      (RTW88_TX_DESCRIPTOR + FW_CHUNK + 1)  ///< The firmware's chunks are the largest.
#define TX_TIMEOUT   1000
#define CAM_TRIES    10  ///< RTW_SEC_CMD_REG's reads before a CAM write is taken as timed out.
#define CCMP_MIC     8   ///< The MIC's bytes the receive configuration's APP_MIC leaves after a frame decrypted.
#define KEYS_SHOWN   8   ///< Frames decrypted, passed encrypted, dropped, logged.
#define RATES_SHOWN  32  ///< The RA's reports of a new rate logged, then one in a hundred.
#define H2C_TRIES    30  ///< REG_HMETFR's reads before a mailbox is taken as full.

/// The chips' vendor request, to read and write registers (usb.h).
#define RTW_USB_CMD_REQ        0x05
#define UT_WRITE_VENDOR_DEVICE 0x40
#define UT_READ_VENDOR_DEVICE  0xC0

/// The firmware's file, relative to \DOS64.
static const char firmware_file[] = "FIRMWARE\\rtw88\\rtw8821c_fw.bin";

/** A device the driver takes, by its USB IDs. */
typedef struct
{
    uint16_t    vendor, product;
    const char *name;
} rtw88_id;

/** rtw8821cu.c's rtw_8821cu_id_table. */
static const rtw88_id ids[] = {
    {0x0BDA, 0x2006, "Realtek RTL8821CU"},
    {0x0BDA, 0x8731, "Realtek RTL8821CU"},
    {0x0BDA, 0x8811, "Realtek RTL8811CU"},
    {0x0BDA, 0xB820, "Realtek RTL8821CU"},
    {0x0BDA, 0xB82B, "Realtek RTL8821CU"},
    {0x0BDA, 0xC80C, "Realtek RTL8821CU"},
    {0x0BDA, 0xC811, "Realtek RTL8811CU"},
    {0x0BDA, 0xC820, "Realtek RTL8821CU"},
    {0x0BDA, 0xC821, "Realtek RTL8821CU"},
    {0x0BDA, 0xC82A, "Realtek RTL8821CU"},
    {0x0BDA, 0xC82B, "Realtek RTL8821CU"},
    {0x2001, 0x331D, "D-Link RTL8821CU"},
    {0x7392, 0xC811, "Edimax RTL8811CU"},
    {0x7392, 0xD811, "Edimax RTL8811CU"},
    {0x2C4E, 0x0105, "Mercusys RTL8811CU"},
    {0},
};

/// The IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, ids);

typedef struct
{
    dos64_usb_device *usb;
    char              name[24];
    const char       *product;
    rtw88_chip        chip;
    rtw88_efuse       efuse;
    rtw88_fifo        fifo;
    rtw88_rqpn        rqpn;
    rtw88_page_table  pages;
    uint32_t          sys_cfg1;
    uint32_t          ch_param[3];  ///< The CCK TX filter's registers after the tables (hal->ch_param).
    uint32_t          rcr;          ///< The receive configuration (hal->rcr).
    unsigned          ntx;
    uint8_t           in;
    uint8_t           out[4];
    uint16_t          out_max_packet[4];
    uint16_t          in_max_packet;
    uint8_t           channel;  ///< The primary channel tuned,
    uint8_t           center;   ///< the channel at its centre,
    uint8_t           bw;       ///< and its width, RTW88_BW_*.
    uint8_t           hw_bw;    ///< The firmware's report of the hardware: its widths (EFUSE_HW_CAP_*),
    uint8_t           hw_ptcl;  ///< and its protocol.
    uint8_t           h2c_box;  ///< The next HMEBOX mailbox.
    uint16_t          h2c_seq;  ///< The next H2C packet's sequence number.

    bool     failed;
    unsigned errors;
    bool     gone;
    unsigned busy;
    bool     dead;

    uint8_t          *rx;
    uint32_t          rx_size;  ///< The longest transfer listened for.
    rtw88_ring        rx_ring;
    volatile bool     rx_queued;
    volatile uint32_t rx_overruns;
    bool              listening;
    rtw88_rx_stats    stats;
    unsigned          frames_shown;

    dos64_wifi_device wifi;
    bool              registered;
    uint8_t          *tx;
    bool              sending;
    uint32_t          sent, send_failures;
    uint32_t          data_sent, data_failures, data_received;
    bool              station;  ///< Port 0 is a station of the BSSID set_filter gave.

    // The CCMP keys in the CAM: the entries used, the pairwise key's entry and ID (-1 for none), the group keys' by
    // their ID; whether the security engine is on; what came of them.
    uint32_t cam_map;
    int      cam_pairwise_entry, cam_pairwise;
    uint8_t  cam_groups;
    bool     sec_engine;
    uint32_t rx_decrypted, rx_encrypted, rx_key_drops, tx_encrypted;

    // The Block Ack sessions block_ack told of (D309): the TIDs whose frames go in A-MPDUs, a bit each, with the
    // descriptor's MAX_AGG_NUM of each; those A-MPDUs come in; the access point's A-MPDU parameters; and what came.
    uint8_t  tx_ba, rx_ba, ampdu;
    uint8_t  tx_ba_max[8];
    uint32_t tx_aggregated, rx_bars;

    // The access point set_peer told of (D297, D304): the firmware's RA for it, MAC ID 0, and the rate it reports.
    bool            associated;
    rtw88_ra        ra;
    rtw88_tx_rc     rc;
    uint8_t         peer_channel, peer_center, peer_bw;
    dos64_wifi_rate rate;
    bool            rate_known;
    uint8_t         rate_raw;  ///< The last report's descriptor rate, with its short GI in bit 7.
    uint32_t        ra_reports, rate_changes, c2h_other;
    bool            highest_told;
} rtw88;

static rtw88 *volatile devices[DEVICES_MAX];

static bool quiet;

static void trace(const rtw88 *r, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void trace(const rtw88 *r, const char *format, ...)
{
    char    line[200];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    dos64k_log("rtw88: %s: %s", r->name, line);
}

static void say(const rtw88 *r, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(const rtw88 *r, const char *format, ...)
{
    char    line[200];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    if(quiet)
        dos64k_log("rtw88: %s: %s", r->name, line);
    else
        dos64k_print("RTW88.SYS: %s: %s", r->name, line);
}

/** Waits @p us microseconds; each register access is a control transfer, longer than the shortest waits. */
static void delay_us(uint32_t us)
{
    if(us >= 100) dos64k_sleep((us + 999) / 1000);
}

/// Registers, through the vendor request (rtw_usb_read(), rtw_usb_write(), rtw_usb_reg_sec()).

#define REGISTER_TRIES 3

static void transfer_failed(rtw88 *r, const char *what, uint16_t address, int got)
{
    if(r->errors++ < ERRORS_SHOWN) trace(r, "%s register %04X failed (%d)", what, address, got);

    r->failed = true;
}

static bool control(rtw88 *r, uint8_t type, uint16_t address, void *data, uint16_t length)
{
    int got = -1;

    for(int tries = 0; tries < REGISTER_TRIES && !r->gone && got != length; tries++)
    {
        if(tries) dos64k_sleep(10);

        got = dos64k_usb_control(r->usb, type, RTW_USB_CMD_REQ, address, 0, data, length);
    }

    if(got == length) return true;

    transfer_failed(r, type == UT_READ_VENDOR_DEVICE ? "reading" : "writing", address, got);
    return false;
}

/**
 * The RTL8821C's quirk: after each access to a register of the section always powered (0x00 to 0xFF, 0x1000 to
 * 0x10FF), the first byte moved is written to 0x4E0 too.
 */
static void reg_sec(rtw88 *r, uint16_t address, uint8_t first)
{
    if(address <= 0xFF || (address >= 0x1000 && address <= 0x10FF))
        dos64k_usb_control(r->usb, UT_WRITE_VENDOR_DEVICE, RTW_USB_CMD_REQ, 0x4E0, 0, &first, 1);
}

static uint32_t reg_read(rtw88 *r, uint16_t address, uint16_t length)
{
    uint8_t b[4] = {0};

    if(!control(r, UT_READ_VENDOR_DEVICE, address, b, length)) return 0xFFFFFFFFu >> (32 - 8 * length);

    reg_sec(r, address, b[0]);
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void reg_write(rtw88 *r, uint16_t address, uint32_t value, uint16_t length)
{
    uint8_t b[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};

    if(control(r, UT_WRITE_VENDOR_DEVICE, address, b, length)) reg_sec(r, address, b[0]);
}

static uint8_t read8(rtw88 *r, uint16_t a) { return (uint8_t)reg_read(r, a, 1); }

static uint16_t read16(rtw88 *r, uint16_t a) { return (uint16_t)reg_read(r, a, 2); }

static uint32_t read32(rtw88 *r, uint16_t a) { return reg_read(r, a, 4); }

static void write8(rtw88 *r, uint16_t a, uint8_t v) { reg_write(r, a, v, 1); }

static void write16(rtw88 *r, uint16_t a, uint16_t v) { reg_write(r, a, v, 2); }

static void write32(rtw88 *r, uint16_t a, uint32_t v) { reg_write(r, a, v, 4); }

static unsigned lowest_bit(uint32_t mask) { return mask ? (unsigned)__builtin_ctz(mask) : 0; }

static uint32_t read32_mask(rtw88 *r, uint16_t a, uint32_t mask) { return (read32(r, a) & mask) >> lowest_bit(mask); }

static void write32_mask(rtw88 *r, uint16_t a, uint32_t mask, uint32_t data)
{
    uint32_t v = read32(r, a);

    write32(r, a, (v & ~mask) | ((data << lowest_bit(mask)) & mask));
}

static void write8_mask(rtw88 *r, uint16_t a, uint8_t mask, uint8_t data)
{
    uint8_t v = read8(r, a);

    write8(r, a, (uint8_t)((v & ~mask) | ((data << lowest_bit(mask)) & mask)));
}

static void write8_set(rtw88 *r, uint16_t a, uint8_t bits) { write8(r, a, read8(r, a) | bits); }

static void write8_clr(rtw88 *r, uint16_t a, uint8_t bits) { write8(r, a, read8(r, a) & ~bits); }

static void write16_set(rtw88 *r, uint16_t a, uint16_t bits) { write16(r, a, read16(r, a) | bits); }

static void write32_set(rtw88 *r, uint16_t a, uint32_t bits) { write32(r, a, read32(r, a) | bits); }

static void write32_clr(rtw88 *r, uint16_t a, uint32_t bits) { write32(r, a, read32(r, a) & ~bits); }

/** check_hw_ready(): polls until the field is @p target; 1000 reads, a millisecond apart after the first 100. */
static bool hw_ready(rtw88 *r, uint16_t a, uint32_t mask, uint32_t target)
{
    for(int i = 0; i < 1000 && !r->failed; i++)
    {
        if(read32_mask(r, a, mask) == target) return true;

        if(i >= 100) dos64k_sleep(1);
    }

    return false;
}

/// The RF's registers: read directly at 0x2800, written through the SIPI at 0xC90 (rtw_phy_read_rf(),
/// rtw_phy_write_rf_reg_sipi()).

#define RFREG_MASK 0xFFFFFu

static uint32_t rf_read(rtw88 *r, uint8_t address, uint32_t mask)
{ return read32_mask(r, (uint16_t)(0x2800 + ((unsigned)address << 2)), mask & RFREG_MASK); }

static void rf_write(rtw88 *r, uint8_t address, uint32_t mask, uint32_t data)
{
    mask &= RFREG_MASK;

    if(mask != RFREG_MASK)
    {
        uint32_t old = rf_read(r, address, RFREG_MASK);

        data = (old & ~mask) | ((data << lowest_bit(mask)) & mask);
    }

    write32(r, 0xC90, (((uint32_t)address << 20) | (data & RFREG_MASK)) & 0x0FFFFFFF);
    delay_us(13);
}

/// Powering on (rtw_mac_pre_system_cfg(), rtw_mac_power_switch(), __rtw_mac_init_system_cfg()).

static uint8_t pwr_read8(void *context, uint16_t a) { return read8(context, a); }

static void pwr_write8(void *context, uint16_t a, uint8_t v) { write8(context, a, v); }

static void pwr_delay(void *context, uint32_t us)
{
    (void)context;
    delay_us(us);
}

/** do_pwr_poll_cmd(): RTW_PWR_POLLING_CNT tries in the original, 50 us apart; here 2000 reads, the last ones slower. */
static bool pwr_poll(void *context, uint16_t a, uint8_t mask, uint8_t value)
{
    rtw88 *r = context;

    for(int i = 0; i < 2000 && !r->failed; i++)
    {
        if((read8(r, a) & mask) == value) return true;

        if(i >= 200) dos64k_sleep(1);
    }

    return false;
}

static bool power_sequence(rtw88 *r, bool on)
{
    rtw88_pwr_io io       = {r, pwr_read8, pwr_write8, pwr_delay, pwr_poll};
    unsigned     sequence = 0;
    int          failed   = rtw88_pwr_run(on ? rtw88_power_on : rtw88_power_off, r->chip.cut, &io, &sequence);

    if(failed >= 0)
    {
        const rtw88_pwr_cmd *c = &(on ? rtw88_power_on : rtw88_power_off)[sequence][failed];

        say(r, "powering %s: register %03X does not become %02X (mask %02X; read %02X)", on ? "on" : "off", c->offset,
            c->value & c->mask, c->mask, read8(r, c->offset));
        return false;
    }

    return !r->failed;
}

static void pre_system_cfg(rtw88 *r)
{
    write8(r, REG_RSV_CTRL, 0);

    // The pins of the PA and LNA to Wi-Fi and Bluetooth; the RFE's 4 and 5.
    write32(r, REG_PAD_CTRL1, read32(r, REG_PAD_CTRL1) | BIT_PAPE_WLBT_SEL | BIT_LNAON_WLBT_SEL);
    write32(r, REG_LED_CFG, read32(r, REG_LED_CFG) & ~(BIT_PAPE_SEL_EN | BIT_LNAON_SEL_EN));
    write32(r, REG_GPIO_MUXCFG, read32(r, REG_GPIO_MUXCFG) | BIT_WLRFE_4_5_EN);

    // The baseband and the RF off.
    write8(r, REG_SYS_FUNC_EN, read8(r, REG_SYS_FUNC_EN) & ~(BIT_FEN_BB_RSTB | BIT_FEN_BB_GLB_RST));
    write8(r, REG_RF_CTRL, read8(r, REG_RF_CTRL) & ~(BIT_RF_SDM_RSTB | BIT_RF_RSTB | BIT_RF_EN));
    write32(r, REG_WLRF1, read32(r, REG_WLRF1) & ~BIT_WLRF1_BBRF_EN);
}

/** Whether the chip is powered, as rtw_mac_power_switch() tells it. */
static bool powered(rtw88 *r)
{
    if(read8(r, REG_CR) == 0xEA) return false;

    return !(read8(r, REG_SYS_STATUS1 + 1) & BIT(0));
}

static bool power_on(rtw88 *r)
{
    // The 3081's firmware left running is told to leave its power saving first.
    uint8_t  rpwm = read8(r, RTW_USB_RPWM);
    uint16_t fw   = read16(r, REG_MCUFW_CTRL);

    if(fw == 0xC078) write8(r, RTW_USB_RPWM, (rpwm ^ BIT_RPWM_TOGGLE) & BIT_RPWM_TOGGLE);

    trace(r, "before powering on: CR %02X, SYS_STATUS1 %08X, MCUFW_CTRL %04X, RPWM %02X", read8(r, REG_CR),
          read32(r, REG_SYS_STATUS1), fw, rpwm);

    pre_system_cfg(r);

    if(powered(r))
    {
        trace(r, "the chip was left powered: powered off first");

        if(!power_sequence(r, false)) return false;

        pre_system_cfg(r);
    }

    if(!power_sequence(r, true)) return false;

    write8_clr(r, REG_SYS_STATUS1 + 1, BIT(0));

    // __rtw_mac_init_system_cfg(): the platform's reset and the DDMA, the functions, and no boot from flash.
    write32(r, REG_CPU_DMEM_CON, read32(r, REG_CPU_DMEM_CON) | BIT_WL_PLATFORM_RST | BIT_DDMA_EN);
    write8_set(r, REG_SYS_FUNC_EN + 1, RTW88_SYS_FUNC_EN);
    write8(r, REG_CR_EXT + 3, (uint8_t)((read8(r, REG_CR_EXT + 3) & 0xF0) | 0x0C));

    uint32_t mcufw = read32(r, REG_MCUFW_CTRL);

    if(mcufw & BIT_BOOT_FSPI_EN)
    {
        write32(r, REG_MCUFW_CTRL, mcufw & ~BIT_BOOT_FSPI_EN);
        write32(r, REG_GPIO_MUXCFG, read32(r, REG_GPIO_MUXCFG) & ~BIT_FSPI_EN);
    }

    if(r->failed)
    {
        say(r, "it cannot be powered on");
        return false;
    }

    trace(r, "powered on: CR %02X, SYS_FUNC_EN %04X, SYS_STATUS1 %08X, MCUFW_CTRL %08X", read8(r, REG_CR),
          read16(r, REG_SYS_FUNC_EN), read32(r, REG_SYS_STATUS1), read32(r, REG_MCUFW_CTRL));
    return true;
}

/// The EFUSE (rtw_dump_physical_efuse_map(), rtw8821c_cfg_ldo25()).

static bool read_efuse(rtw88 *r)
{
    uint8_t *physical = dos64k_alloc(RTW88_EFUSE_PHYSICAL + RTW88_EFUSE_LOGICAL);

    if(!physical)
    {
        say(r, "no memory for its EFUSE");
        return false;
    }

    uint8_t *logical = physical + RTW88_EFUSE_PHYSICAL;

    // The Wi-Fi bank; the 2.5 V LDO off.
    write32_mask(r, REG_LDO_EFUSE_CTRL, BIT_MASK_EFUSE_BANK_SEL, 0);
    write8(r, REG_LDO_EFUSE_CTRL + 3, read8(r, REG_LDO_EFUSE_CTRL + 3) & ~BIT(7));

    uint32_t ctl = read32(r, REG_EFUSE_CTRL);
    bool     ok  = true;

    for(unsigned address = 0; address < RTW88_EFUSE_PHYSICAL && ok && !r->failed; address++)
    {
        ctl &= ~(BIT_MASK_EF_DATA | BITS_EF_ADDR);
        ctl |= (address & BIT_MASK_EF_ADDR) << BIT_SHIFT_EF_ADDR;
        write32(r, REG_EFUSE_CTRL, ctl & ~BIT_EF_FLAG);

        ok = false;

        for(int tries = 0; tries < 100 && !r->failed; tries++)
        {
            ctl = read32(r, REG_EFUSE_CTRL);

            if(ctl & BIT_EF_FLAG)
            {
                ok = true;
                break;
            }
        }

        if(!ok) trace(r, "the EFUSE's byte %03X cannot be read (EFUSE_CTRL %08X)", address, ctl);

        physical[address] = (uint8_t)(ctl & BIT_MASK_EF_DATA);
    }

    int used = ok && !r->failed ? rtw88_efuse_logical(physical, logical) : -1;

    if(used >= 0) rtw88_efuse_parse(logical, &r->efuse);

    dos64k_free(physical);

    if(used < 0)
    {
        say(r, "its EFUSE cannot be read");
        return false;
    }

    const rtw88_efuse *e = &r->efuse;

    trace(r, "EFUSE: %d bytes used, RTL ID %04X, USB %04X:%04X, RFE option %u, package %u, board option %02X, BT %02X",
          used, e->rtl_id, e->vid, e->pid, e->rfe_option, e->pkg_type, e->rf_board_option, e->bt_setting);
    trace(r, "EFUSE: crystal %02X, thermal %02X, PA %02X, LNA %02X %02X, channel plan %02X, country %c%c, swing %u %u",
          e->crystal_cap, e->thermal_meter, e->pa_type, e->lna_type_2g, e->lna_type_5g, e->channel_plan,
          e->country[0] >= 0x20 && e->country[0] < 0x7F ? e->country[0] : '?',
          e->country[1] >= 0x20 && e->country[1] < 0x7F ? e->country[1] : '?', e->swing_2g, e->swing_5g);
    trace(r, "EFUSE: power CCK %u %u %u %u %u %u, 2.4 GHz %u %u %u %u %u (OFDM %+d), 5 GHz %u %u %u %u (OFDM %+d)",
          e->cck_base[0], e->cck_base[1], e->cck_base[2], e->cck_base[3], e->cck_base[4], e->cck_base[5],
          e->bw40_base_2g[0], e->bw40_base_2g[1], e->bw40_base_2g[2], e->bw40_base_2g[3], e->bw40_base_2g[4],
          e->ofdm_diff_2g, e->bw40_base_5g[0], e->bw40_base_5g[4], e->bw40_base_5g[10], e->bw40_base_5g[13],
          e->ofdm_diff_5g);
    return true;
}

/// The firmware (mac.c's __rtw_download_firmware() for the 3081 CPU, fw.c's rtw_fw_write_data_rsvd_page()).

/**
 * Sends @p size bytes in one bulk OUT transfer, by the endpoint of queue selection @p qsel: the bytes sent, or what
 * dos64k_usb_transfer() returned, -1 too when the queue has no endpoint.
 */
static int bulk_send(rtw88 *r, unsigned qsel, uint32_t size)
{
    int ep = rtw88_qsel_endpoint(&r->rqpn, qsel);

    if(ep < 0 || (unsigned)ep >= r->ntx) return -1;

    int got = dos64k_usb_transfer(r->usb, r->out[ep], r->tx, size, TX_TIMEOUT);

    // URB_ZERO_PACKET: a transfer that fills its last USB packet is ended by one of no bytes.
    if(got == (int)size && r->out_max_packet[ep] && size % r->out_max_packet[ep] == 0)
        got = dos64k_usb_transfer(r->usb, r->out[ep], r->tx, 0, TX_TIMEOUT) == 0 ? (int)size : -1;

    return got;
}

static bool bulk_out(rtw88 *r, unsigned qsel, uint32_t size) { return bulk_send(r, qsel, size) == (int)size; }

/** ltecoex_read_reg() and ltecoex_reg_write(): the LTE coexistence's registers, indirectly. */
static bool ltecoex_read(rtw88 *r, uint16_t offset, uint32_t *value)
{
    if(!hw_ready(r, LTECOEX_ACCESS_CTRL, LTECOEX_READY, 1)) return false;

    write32(r, LTECOEX_ACCESS_CTRL, 0x800F0000u | offset);
    *value = read32(r, LTECOEX_READ_DATA);
    return true;
}

static bool ltecoex_write(rtw88 *r, uint16_t offset, uint32_t value)
{
    if(!hw_ready(r, LTECOEX_ACCESS_CTRL, LTECOEX_READY, 1)) return false;

    write32(r, LTECOEX_WRITE_DATA, value);
    write32(r, LTECOEX_ACCESS_CTRL, 0xC00F0000u | offset);
    return true;
}

/** Writes a chunk to the reserved pages from page 0, through the beacon queue. */
static bool write_reserved_page(rtw88 *r, const uint8_t *data, uint32_t size, bool pad, uint8_t pad_byte)
{
    uint8_t bcn_ctrl = read8(r, REG_BCN_CTRL);
    uint8_t cr1      = read8(r, REG_CR + 1);

    write16(r, REG_FIFOPAGE_CTRL_2, (uint16_t)((0 & BIT_MASK_BCN_HEAD_1_V1) | BIT_BCN_VALID_V1));
    write8(r, REG_CR + 1, cr1 | (uint8_t)(BIT_ENSWBCN >> 8));
    write8(r, REG_BCN_CTRL, (uint8_t)((bcn_ctrl & ~BIT_EN_BCN_FUNCTION) | BIT_DIS_TSF_UDT));

    // A transfer that would fill its last USB packet of 512 bytes gets a byte more, as send_firmware_pkt() does.
    if(pad) r->tx[RTW88_TX_DESCRIPTOR + size] = pad_byte;

    size += pad;
    rtw88_tx_reserved_descriptor(r->tx, size);
    memcpy(r->tx + RTW88_TX_DESCRIPTOR, data, size - pad);

    bool ok = bulk_out(r, RTW88_QSEL_BEACON, RTW88_TX_DESCRIPTOR + size);

    if(!ok)
        trace(r, "the firmware's chunk of %u bytes cannot be sent", size);
    else if(!hw_ready(r, REG_FIFOPAGE_CTRL_2, BIT_BCN_VALID_V1, 1))
    {
        trace(r, "the reserved page is not taken (FIFOPAGE_CTRL_2 %08X)", read32(r, REG_FIFOPAGE_CTRL_2));
        ok = false;
    }

    write16(r, REG_FIFOPAGE_CTRL_2, (uint16_t)(r->fifo.boundary | BIT_BCN_VALID_V1));
    write8(r, REG_BCN_CTRL, bcn_ctrl);
    write8(r, REG_CR + 1, cr1);
    return ok;
}

/** iddma_download_firmware(): the DDMA copies a chunk from the TX buffer to the CPU's memory. */
static bool iddma(rtw88 *r, uint32_t src, uint32_t dst, uint32_t length, bool first)
{
    uint32_t ctrl = BIT_DDMACH0_CHKSUM_EN | BIT_DDMACH0_OWN | (length & BIT_MASK_DDMACH0_DLEN);

    if(!first) ctrl |= BIT_DDMACH0_CHKSUM_CONT;

    if(!hw_ready(r, REG_DDMA_CH0CTRL, BIT_DDMACH0_OWN, 0)) return false;

    write32(r, REG_DDMA_CH0SA, src);
    write32(r, REG_DDMA_CH0DA, dst);
    write32(r, REG_DDMA_CH0CTRL, ctrl);
    return hw_ready(r, REG_DDMA_CH0CTRL, BIT_DDMACH0_OWN, 0);
}

/** download_firmware_to_mem() and check_fw_checksum(). */
static bool download_to_memory(rtw88 *r, const char *what, const uint8_t *data, uint32_t dst, uint32_t size)
{
    write32(r, REG_DDMA_CH0CTRL, read32(r, REG_DDMA_CH0CTRL) | BIT_DDMACH0_RESET_CHKSUM_STS);

    for(uint32_t at = 0; at < size;)
    {
        uint32_t n   = size - at > FW_CHUNK ? FW_CHUNK : size - at;
        bool     pad = !((n + RTW88_TX_DESCRIPTOR) & 511);

        // The byte more is the one after the chunk, as the original's kmemdup() takes it.
        if(!write_reserved_page(r, data + at, n, pad, at + n < size ? data[at + n] : 0)) return false;

        if(!iddma(r, OCPBASE_TXBUF_88XX + RTW88_TX_DESCRIPTOR, dst + at, n, at == 0))
        {
            say(r, "the firmware's %s at %X cannot be copied (DDMA_CH0CTRL %08X)", what, dst + at,
                read32(r, REG_DDMA_CH0CTRL));
            return false;
        }

        at += n;
    }

    uint8_t fw_ctrl = read8(r, REG_MCUFW_CTRL);
    bool    bad     = (read32(r, REG_DDMA_CH0CTRL) & BIT_DDMACH0_CHKSUM_STS) != 0;
    bool    imem    = dst < OCPBASE_DMEM_88XX;

    if(bad)
        fw_ctrl = (uint8_t)((fw_ctrl | (imem ? BIT_IMEM_DW_OK : BIT_DMEM_DW_OK)) &
                            ~(imem ? BIT_IMEM_CHKSUM_OK : BIT_DMEM_CHKSUM_OK));
    else
        fw_ctrl |= imem ? BIT_IMEM_DW_OK | BIT_IMEM_CHKSUM_OK : BIT_DMEM_DW_OK | BIT_DMEM_CHKSUM_OK;

    write8(r, REG_MCUFW_CTRL, fw_ctrl);

    trace(r, "firmware %s: %u bytes to %08X, checksum %s, MCUFW_CTRL %02X", what, size, dst, bad ? "wrong" : "right",
          fw_ctrl);
    return !bad;
}

static bool load_firmware(rtw88 *r)
{
    size_t   size  = 0;
    int      error = 0;
    uint8_t *image = dos64k_read_file(firmware_file, FIRMWARE_MAX, &size, &error);

    if(!image)
    {
        say(r, "its firmware, \\DOS64\\%s, cannot be read (error %d)", firmware_file, -error);
        return false;
    }

    rtw88_firmware fw;
    bool           ok      = false;
    uint32_t       ltecoex = 0;

    if(!rtw88_firmware_parse(image, size, &fw))
    {
        say(r, "its firmware, \\DOS64\\%s, is not one (%zu bytes)", firmware_file, size);
        goto done;
    }

    trace(r,
          "firmware \\DOS64\\%s: signature %04X, version %u.%u.%u, built %04u-%02u-%02u %02u:%02u, features %08X, "
          "DMEM %u bytes at %X, IMEM %u at %X, EMEM %u",
          firmware_file, fw.signature, fw.version, fw.subversion, fw.subindex, fw.year, fw.month, fw.day, fw.hour,
          fw.minute, fw.feature, fw.dmem_size, fw.dmem_address, fw.imem_size, fw.imem_address, fw.emem_size);

    if(!ltecoex_read(r, 0x38, &ltecoex))
    {
        say(r, "its LTE coexistence registers do not answer");
        goto done;
    }

    // The CPU off.
    write8_clr(r, REG_SYS_FUNC_EN + 1, BIT_FEN_CPUEN);
    write8_clr(r, REG_RSV_CTRL + 1, BIT_WLMCU_IOIF);

    // download_firmware_reg_backup(): the high queue to the high priority, the TX DMA alone, 0x200 pages for it, no
    // beacons.
    uint8_t  pq_map1  = read8(r, REG_TXDMA_PQ_MAP + 1);
    uint8_t  cr       = read8(r, REG_CR);
    uint16_t fifopage = read16(r, REG_FIFOPAGE_INFO_1);
    uint32_t rqpn     = read32(r, REG_RQPN_CTRL_2) | BIT_LD_RQPN;
    uint8_t  bcn_ctrl = read8(r, REG_BCN_CTRL);

    write8(r, REG_TXDMA_PQ_MAP + 1, RTW88_DMA_HIGH << 6);
    write8(r, REG_CR, BIT_HCI_TXDMA_EN | BIT_TXDMA_EN);
    write32(r, REG_H2CQ_CSR, BIT_H2CQ_FULL);
    write16(r, REG_FIFOPAGE_INFO_1, 0x200);
    write32(r, REG_RQPN_CTRL_2, rqpn);
    write8(r, REG_BCN_CTRL, (uint8_t)((bcn_ctrl & ~BIT_EN_BCN_FUNCTION) | BIT_DIS_TSF_UDT));

    // download_firmware_reset_platform().
    write8_clr(r, REG_CPU_DMEM_CON + 2, BIT_WL_PLATFORM_RST >> 16);
    write8_clr(r, REG_SYS_CLK_CTRL + 1, BIT_CPU_CLK_EN >> 8);
    write8_set(r, REG_CPU_DMEM_CON + 2, BIT_WL_PLATFORM_RST >> 16);
    write8_set(r, REG_SYS_CLK_CTRL + 1, BIT_CPU_CLK_EN >> 8);

    // start_download_firmware().
    write16(r, REG_MCUFW_CTRL, (uint16_t)((read16(r, REG_MCUFW_CTRL) & 0x3800) | BIT_MCUFWDL_EN));

    bool loaded = download_to_memory(r, "DMEM", fw.dmem, fw.dmem_address, fw.dmem_size) &&
                  download_to_memory(r, "IMEM", fw.imem, fw.imem_address, fw.imem_size) &&
                  (!fw.emem || download_to_memory(r, "EMEM", fw.emem, fw.emem_address, fw.emem_size));

    if(!loaded)
    {
        // dlfw_fail.
        write8_clr(r, REG_MCUFW_CTRL, BIT_MCUFWDL_EN);
        write8_set(r, REG_SYS_FUNC_EN + 1, BIT_FEN_CPUEN);
        say(r, "its firmware cannot be loaded (MCUFW_CTRL %08X)", read32(r, REG_MCUFW_CTRL));
        goto done;
    }

    // download_firmware_reg_restore(), in the order backed up.
    write8(r, REG_TXDMA_PQ_MAP + 1, pq_map1);
    write8(r, REG_CR, cr);
    write32(r, REG_H2CQ_CSR, BIT_H2CQ_FULL);
    write16(r, REG_FIFOPAGE_INFO_1, fifopage);
    write32(r, REG_RQPN_CTRL_2, rqpn);
    write8(r, REG_BCN_CTRL, bcn_ctrl);

    // download_firmware_end_flow().
    write32(r, REG_TXDMA_STATUS, BTI_PAGE_OVF);

    uint16_t fw_ctrl = read16(r, REG_MCUFW_CTRL);

    if((fw_ctrl & BIT_CHECK_SUM_OK) == BIT_CHECK_SUM_OK)
        write16(r, REG_MCUFW_CTRL, (uint16_t)((fw_ctrl | BIT_FW_DW_RDY) & ~BIT_MCUFWDL_EN));

    // The CPU on.
    write8_set(r, REG_RSV_CTRL + 1, BIT_WLMCU_IOIF);
    write8_set(r, REG_SYS_FUNC_EN + 1, BIT_FEN_CPUEN);

    if(!ltecoex_write(r, 0x38, ltecoex))
    {
        say(r, "its LTE coexistence registers do not answer after the firmware");
        goto done;
    }

    // download_firmware_validate().
    if(!hw_ready(r, REG_MCUFW_CTRL, FW_READY_MASK, FW_READY))
    {
        uint32_t key = read32(r, REG_FW_DBG7) & FW_KEY_MASK;

        say(r, "the firmware does not start (MCUFW_CTRL %08X, FW_DBG7 %08X%s)", read32(r, REG_MCUFW_CTRL),
            read32(r, REG_FW_DBG7), key == ILLEGAL_KEY_GROUP ? ", an invalid key" : "");
        goto done;
    }

    say(r, "firmware %u.%u.%u loaded from \\DOS64\\%s", fw.version, fw.subversion, fw.subindex, firmware_file);
    trace(r, "firmware running: MCUFW_CTRL %08X", read32(r, REG_MCUFW_CTRL));
    ok = true;

done:
    dos64k_free(image);
    return ok;
}

/** rtw_dump_hw_feature(): the firmware's report of what the chip can, asked for before it started. */
static void hw_feature(rtw88 *r)
{
    uint8_t id = read8(r, REG_C2HEVT);

    if(id != C2H_HW_FEATURE_REPORT)
    {
        trace(r, "no report of the hardware's features (C2HEVT %02X)", id);
        return;
    }

    uint8_t f[13];

    for(unsigned i = 0; i < sizeof(f); i++) f[i] = read8(r, (uint16_t)(REG_C2HEVT + 2 + i));

    write8(r, REG_C2HEVT, 0);

    uint32_t w1 = (uint32_t)f[4] | (uint32_t)f[5] << 8 | (uint32_t)f[6] << 16 | (uint32_t)f[7] << 24;

    r->hw_bw   = (uint8_t)((w1 >> 16) & 7);
    r->hw_ptcl = (uint8_t)((w1 >> 26) & 3);

    trace(r, "hardware: interface %u, bandwidth %u, streams %u, antennas %u, protocol %u", w1 & 0x0F, (w1 >> 16) & 7,
          (w1 >> 19) & 3, (w1 >> 21) & 7, (w1 >> 26) & 3);
}

/// The firmware's H2C commands (fw.c).

/**
 * Sends an H2C command through the next of the four HMEBOX mailboxes, as rtw_fw_send_h2c_command() does: once the
 * firmware took the mailbox's last command, REG_HMETFR's bit of it clear, its second word, then its first, which hands
 * it over.
 */
static bool h2c_command(rtw88 *r, const char *what, const uint8_t h2c[RTW88_H2C_SIZE])
{
    unsigned box   = r->h2c_box;
    uint8_t  state = 0;
    uint32_t w0    = (uint32_t)h2c[0] | (uint32_t)h2c[1] << 8 | (uint32_t)h2c[2] << 16 | (uint32_t)h2c[3] << 24;
    uint32_t w1    = (uint32_t)h2c[4] | (uint32_t)h2c[5] << 8 | (uint32_t)h2c[6] << 16 | (uint32_t)h2c[7] << 24;

    for(int i = 0; i < H2C_TRIES && !r->failed; i++)
    {
        state = read8(r, REG_HMETFR);

        if(!((state >> box) & 1)) break;

        if(i >= 10) dos64k_sleep(1);
    }

    if((state >> box) & 1 || r->failed)
    {
        trace(r, "H2C %s: mailbox %u stays full (HMETFR %02X)", what, box, state);
        return false;
    }

    write32(r, (uint16_t)(REG_HMEBOX0_EX + 4 * box), w1);
    write32(r, (uint16_t)(REG_HMEBOX0 + 4 * box), w0);
    r->h2c_box = (uint8_t)((box + 1) & 3);

    trace(r, "H2C %s sent by mailbox %u: %08X %08X", what, box, w0, w1);
    return !r->failed;
}

/** Sends an H2C packet through the H2C queue, as rtw_fw_send_h2c_packet() has rtw_usb_write_data_h2c() send it. */
static bool h2c_packet(rtw88 *r, const char *what, const uint8_t pkt[RTW88_H2C_PKT_SIZE])
{
    rtw88_tx_h2c_descriptor(r->tx, RTW88_H2C_PKT_SIZE);
    memcpy(r->tx + RTW88_TX_DESCRIPTOR, pkt, RTW88_H2C_PKT_SIZE);

    int  got = bulk_send(r, RTW88_QSEL_H2C, RTW88_TX_DESCRIPTOR + RTW88_H2C_PKT_SIZE);
    bool ok  = got == RTW88_TX_DESCRIPTOR + RTW88_H2C_PKT_SIZE;

    trace(r, "H2C packet %s, sequence %u: %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X: %s (%d)",
          what, r->h2c_seq, pkt[3], pkt[2], pkt[1], pkt[0], pkt[7], pkt[6], pkt[5], pkt[4], pkt[11], pkt[10], pkt[9],
          pkt[8], pkt[15], pkt[14], pkt[13], pkt[12], ok ? "sent" : "failed", got);
    r->h2c_seq++;
    return ok;
}

/**
 * Tells the firmware of the chip, as rtw_core_start() does once the USB transfers run: its TX buffer's place
 * (rtw_fw_send_general_info()) and the board, one path, its cut and RFE option, for its PHY and rate adaptation
 * (rtw_fw_send_phydm_info()).
 */
static void fw_info(rtw88 *r)
{
    uint8_t pkt[RTW88_H2C_PKT_SIZE];

    rtw88_h2c_general_info(r->h2c_seq, (uint8_t)(r->fifo.fw_txbuf - r->fifo.boundary), pkt);
    h2c_packet(r, "general information", pkt);
    rtw88_h2c_phydm_info(r->h2c_seq, r->efuse.rfe_option, r->chip.cut, pkt);
    h2c_packet(r, "PHY information", pkt);
}

/// The MAC (rtw_mac_init(): txdma_queue_mapping(), priority_queue_cfg(), init_h2c(), rtw8821c_mac_init(),
/// rtw_drv_info_cfg(), rtw_usb_interface_cfg()).

static bool trx_cfg(rtw88 *r)
{
    const rtw88_rqpn *q = &r->rqpn;

    write16(r, REG_TXDMA_PQ_MAP,
            (uint16_t)(BIT_TXDMA_HIQ_MAP(q->hi) | BIT_TXDMA_MGQ_MAP(q->mg) | BIT_TXDMA_BKQ_MAP(q->bk) |
                       BIT_TXDMA_BEQ_MAP(q->be) | BIT_TXDMA_VIQ_MAP(q->vi) | BIT_TXDMA_VOQ_MAP(q->vo)));
    write8(r, REG_CR, 0);
    write8(r, REG_CR, MAC_TRX_ENABLE);
    write32(r, REG_H2CQ_CSR, BIT_H2CQ_FULL);
    write8_set(r, REG_TXDMA_PQ_MAP, BIT_RXDMA_ARBBW_EN);

    // The queues' pages, the public queue taking the rest.
    const rtw88_page_table *p    = &r->pages;
    uint16_t                pubq = (uint16_t)(r->fifo.acq_pages - p->hq - p->lq - p->nq - p->exq - p->gapq);

    write16(r, REG_FIFOPAGE_INFO_1, p->hq);
    write16(r, REG_FIFOPAGE_INFO_2, p->lq);
    write16(r, REG_FIFOPAGE_INFO_3, p->nq);
    write16(r, REG_FIFOPAGE_INFO_4, p->exq);
    write16(r, REG_FIFOPAGE_INFO_5, pubq);
    write32_set(r, REG_RQPN_CTRL_2, BIT_LD_RQPN);

    write16(r, REG_FIFOPAGE_CTRL_2, r->fifo.boundary);
    write8_set(r, REG_FWHW_TXQ_CTRL + 2, BIT_EN_WR_FREE_TAIL >> 16);
    write16(r, REG_BCNQ_BDNY_V1, r->fifo.boundary);
    write16(r, REG_FIFOPAGE_CTRL_2 + 2, r->fifo.boundary);
    write16(r, REG_BCNQ1_BDNY_V1, r->fifo.boundary);
    write32(r, REG_RXFF_BNDY, RTW88_RXFF_SIZE - C2H_PKT_BUF - 1);

    write8_mask(r, REG_AUTO_LLT_V1, BIT_MASK_BLK_DESC_NUM, RTW88_USB_TX_AGG_DESC_NUM);
    write8(r, REG_AUTO_LLT_V1 + 3, RTW88_USB_TX_AGG_DESC_NUM);
    write8_set(r, REG_TXDMA_OFFSET_CHK + 1, BIT(1));
    write8_set(r, REG_AUTO_LLT_V1, BIT_AUTO_INIT_LLT_V1);

    if(!hw_ready(r, REG_AUTO_LLT_V1, BIT_AUTO_INIT_LLT_V1, 0))
    {
        say(r, "its LLT does not initialise (AUTO_LLT_V1 %08X)", read32(r, REG_AUTO_LLT_V1));
        return false;
    }

    write8(r, REG_CR + 3, 0);

    // init_h2c(): the H2C queue in its reserved pages.
    uint32_t addr = (uint32_t)r->fifo.h2cq << TX_PAGE_SIZE_SHIFT;
    uint32_t size = RSVD_PG_H2CQ_NUM << TX_PAGE_SIZE_SHIFT;

    write32(r, REG_H2C_HEAD, (read32(r, REG_H2C_HEAD) & 0xFFFC0000) | addr);
    write32(r, REG_H2C_READ_ADDR, (read32(r, REG_H2C_READ_ADDR) & 0xFFFC0000) | addr);
    write32(r, REG_H2C_TAIL, (read32(r, REG_H2C_TAIL) & 0xFFFC0000) | (addr + size));
    write8(r, REG_H2C_INFO, (uint8_t)((read8(r, REG_H2C_INFO) & 0xFC) | 0x01));
    write8(r, REG_H2C_INFO, (uint8_t)((read8(r, REG_H2C_INFO) & 0xFB) | 0x04));
    write8(r, REG_TXDMA_OFFSET_CHK + 1, (uint8_t)((read8(r, REG_TXDMA_OFFSET_CHK + 1) & 0x7F) | 0x80));

    uint32_t wp   = read32(r, REG_H2C_PKT_WRITEADDR) & 0x3FFFF;
    uint32_t rp   = read32(r, REG_H2C_PKT_READADDR) & 0x3FFFF;
    uint32_t free = wp >= rp ? size - (wp - rp) : rp - wp;

    trace(r, "queues: TXDMA_PQ_MAP %04X, public %u pages, boundary %u, H2C queue at %X, %u bytes free of %u",
          read16(r, REG_TXDMA_PQ_MAP), pubq, r->fifo.boundary, addr, free, size);

    if(free != size)
    {
        say(r, "its H2C queue is not empty (write %X, read %X)", wp, rp);
        return false;
    }

    return !r->failed;
}

static void mac_init(rtw88 *r)
{
    // The protocol.
    write8(r, REG_AMPDU_MAX_TIME_V1, WLAN_AMPDU_MAX_TIME);
    write8_set(r, REG_TX_HANG_CTRL, BIT_EN_EOF_V1);

    uint16_t pre_txcnt = WLAN_PRE_TXCNT_TIME_TH | BIT_EN_PRECNT;

    write8(r, REG_PRECNT_CTRL, (uint8_t)pre_txcnt);
    write8(r, REG_PRECNT_CTRL + 1, (uint8_t)(pre_txcnt >> 8));
    write32(r, REG_PROT_MODE_CTRL,
            WLAN_RTS_LEN_TH | (WLAN_RTS_TX_TIME_TH << 8) | (WLAN_MAX_AGG_PKT_LIMIT << 16) |
                ((uint32_t)WLAN_RTS_MAX_AGG_PKT_LIMIT << 24));
    write16(r, REG_BAR_MODE_CTRL + 2, WLAN_BAR_RETRY_LIMIT | WLAN_RA_TRY_RATE_AGG_LIMIT << 8);
    write8(r, REG_FAST_EDCA_VOVI_SETTING, FAST_EDCA_VO_TH);
    write8(r, REG_FAST_EDCA_VOVI_SETTING + 2, FAST_EDCA_VI_TH);
    write8(r, REG_FAST_EDCA_BEBK_SETTING, FAST_EDCA_BE_TH);
    write8(r, REG_FAST_EDCA_BEBK_SETTING + 2, FAST_EDCA_BK_TH);
    write8_set(r, REG_INIRTS_RATE_SEL, BIT(5));

    // EDCA.
    write8_clr(r, REG_TIMER0_SRC_SEL, BIT_TSFT_SEL_TIMER0);
    write16(r, REG_TXPAUSE, 0);
    write8(r, REG_SLOT, WLAN_SLOT_TIME);
    write8(r, REG_PIFS, WLAN_PIFS_TIME);
    write32(r, REG_SIFS, WLAN_SIFS_CFG);
    write16(r, REG_EDCA_VO_PARAM + 2, WLAN_VO_TXOP_LIMIT);
    write16(r, REG_EDCA_VI_PARAM + 2, WLAN_VI_TXOP_LIMIT);
    write32(r, REG_RD_NAV_NXT, WLAN_NAV_CFG);
    write16(r, REG_RXTSF_OFFSET_CCK, WLAN_RX_TSF_CFG);

    // Beacons.
    write8_set(r, REG_BCN_CTRL, BIT_EN_BCN_FUNCTION);
    write32(r, REG_TBTT_PROHIBIT, WLAN_TBTT_TIME);
    write8(r, REG_DRVERLYINT, WLAN_DRV_EARLY_INT);
    write8(r, REG_BCNDMATIM, WLAN_BCN_DMA_TIME);
    write8_clr(r, REG_TX_PTCL_CTRL + 1, BIT_SIFS_BK_EN >> 8);

    // The WMAC.
    write16(r, REG_RXFLTMAP0, WLAN_RX_FILTER0);
    write16(r, REG_RXFLTMAP1, WLAN_RX_FILTER1);
    write16(r, REG_RXFLTMAP2, WLAN_RX_FILTER2);
    write32(r, REG_RCR, WLAN_RCR_CFG);
    write8(r, REG_RX_PKT_LIMIT, WLAN_RXPKT_MAX_SZ_512);
    write8(r, REG_TCR + 2, WLAN_TX_FUNC_CFG2);
    write8(r, REG_TCR + 1, WLAN_TX_FUNC_CFG1);
    write8(r, REG_ACKTO_CCK, 0x40);
    write8_set(r, REG_WMAC_TRXPTCL_CTL_H, BIT(1));
    write8_set(r, REG_SND_PTCL_CTRL, BIT_DIS_CHK_VHTSIGB_CRC);
    write32(r, REG_WMAC_OPTION_FUNCTION + 8, WLAN_MAC_OPT_FUNC2);
    write8(r, REG_WMAC_OPTION_FUNCTION + 4, WLAN_MAC_OPT_NORM_FUNC1);

    // rtw_drv_info_cfg(): the PHY status before each frame.
    write8(r, REG_RX_DRVINFO_SZ, PHY_STATUS_SIZE);
    write8(r, REG_TRXFF_BNDY + 1, (uint8_t)((read8(r, REG_TRXFF_BNDY + 1) & 0xF0) | 0x0F));
    write32_set(r, REG_RCR, BIT_APP_PHYSTS);
    write32_clr(r, REG_WMAC_OPTION_FUNCTION + 4, BIT(8) | BIT(9));

    // rtw_usb_init_burst_pkt_len(), by the speed the bulk IN endpoint's packets tell.
    uint8_t burst = r->in_max_packet >= 1024  ? BIT_DMA_BURST_SIZE_1024
                    : r->in_max_packet >= 512 ? BIT_DMA_BURST_SIZE_512
                                              : BIT_DMA_BURST_SIZE_64;

    write8(r, REG_RXDMA_MODE, (uint8_t)(BIT_DMA_BURST_CNT | BIT_DMA_MODE | (burst << 4)));
    write16_set(r, REG_TXDMA_OFFSET_CHK, BIT_DROP_DATA_EN);

    // rtw_usb_dynamic_rx_agg_v1(), off, as rtw88 leaves it while little goes on.
    write8_set(r, REG_TXDMA_PQ_MAP, BIT_RXDMA_AGG_EN);
    write8_clr(r, REG_RXDMA_AGG_PG_TH + 3, BIT(7));
    write16(r, REG_RXDMA_AGG_PG_TH, (uint16_t)(0x0 | (0x1 << 8)));
}

/// The baseband and the RF (rtw8821c_phy_set_param(), rtw_phy_load_tables(), rtw_phy_cfg_*()).

static void cfg_mac(void *context, uint32_t a, uint32_t d) { write8(context, (uint16_t)a, (uint8_t)d); }

static void cfg_agc(void *context, uint32_t a, uint32_t d) { write32(context, (uint16_t)a, d); }

static void cfg_bb(void *context, uint32_t a, uint32_t d)
{
    switch(a)
    {
        case 0xFE:
            dos64k_sleep(50);
            break;
        case 0xFD:
            dos64k_sleep(5);
            break;
        case 0xFC:
            dos64k_sleep(1);
            break;
        case 0xFB:
        case 0xFA:
        case 0xF9:
            break;  // Shorter than a control transfer.
        default:
            write32(context, (uint16_t)a, d);
            break;
    }
}

static void cfg_rf(void *context, uint32_t a, uint32_t d)
{
    if(a == 0xFFE)
        dos64k_sleep(50);
    else if(a == 0xFE)
        delay_us(100);
    else
        rf_write(context, (uint8_t)a, RFREG_MASK, d);
}

static void phy_set_param(rtw88 *r)
{
    // The BB and RF's power, and the BB's reset toggled.
    uint8_t val = read8(r, REG_SYS_FUNC_EN) | BIT_FEN_PCIEA;

    write8(r, REG_SYS_FUNC_EN, val);
    val |= BIT_FEN_BB_RSTB | BIT_FEN_BB_GLB_RST;
    write8(r, REG_SYS_FUNC_EN, val);
    val &= (uint8_t)~(BIT_FEN_BB_RSTB | BIT_FEN_BB_GLB_RST);
    write8(r, REG_SYS_FUNC_EN, val);
    val |= BIT_FEN_BB_RSTB | BIT_FEN_BB_GLB_RST;
    write8(r, REG_SYS_FUNC_EN, val);

    write8(r, REG_RF_CTRL, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);
    write8(r, REG_WLRF1 + 3, BIT_RF_EN | BIT_RF_RSTB | BIT_RF_SDM_RSTB);

    write32_clr(r, REG_RXPSEL, BIT_RX_PSEL_RST);

    uint32_t cond = rtw88_phy_condition(r->chip.cut, r->efuse.pkg_type, r->efuse.rfe_option);
    unsigned mac  = rtw88_table_walk(rtw88_mac, rtw88_mac_words, cond, cfg_mac, r);
    unsigned bb   = rtw88_table_walk(rtw88_bb, rtw88_bb_words, cond, cfg_bb, r);
    unsigned agc  = rtw88_table_walk(rtw88_agc, rtw88_agc_words, cond, cfg_agc, r);
    unsigned btg  = rtw88_rfe_agc_btg(r->efuse.rfe_option)
                        ? rtw88_table_walk(rtw88_agc_btg, rtw88_agc_btg_words, cond, cfg_agc, r)
                        : 0;
    unsigned rf   = rtw88_table_walk(rtw88_rf_a, rtw88_rf_a_words, cond, cfg_rf, r);

    trace(r, "tables for condition %08X: MAC %u, BB %u, AGC %u, AGC for BTG %u, RF %u registers written", cond, mac, bb,
          agc, btg, rf);

    // The crystal's capacitance.
    uint8_t crystal = r->efuse.crystal_cap & 0x3F;

    write32_mask(r, REG_AFE_XTAL_CTRL, 0x7E000000, crystal);
    write32_mask(r, REG_AFE_PLL_CTRL, 0x7E, crystal);
    write32_mask(r, REG_CCK0_FAREPORT, BIT(18) | BIT(22), 0);

    write32_set(r, REG_RXPSEL, BIT_RX_PSEL_RST);
    r->ch_param[0] = read32(r, REG_TXSF2);
    r->ch_param[1] = read32(r, REG_TXSF6);
    r->ch_param[2] = read32(r, REG_TXFILTER);
}

/// The antenna, for Wi-Fi alone (rtw_coex_power_on_setting() and __rtw_coex_init_hw_config() with wifi_only, by
/// rtw8821c_coex_cfg_init(), rtw8821c_coex_cfg_ant_switch() and rtw8821c_coex_cfg_gnt_debug()).

static void coex_indirect(rtw88 *r, uint16_t addr, uint32_t mask, uint32_t value)
{
    uint32_t v = 0;

    if(!ltecoex_read(r, addr, &v) || !ltecoex_write(r, addr, (v & ~mask) | ((value << lowest_bit(mask)) & mask)))
        trace(r, "the LTE coexistence register %02X cannot be written", addr);
}

/**
 * rtw8821c_coex_cfg_ant_switch() by the baseband's switch, for COEX_SET_ANT_WONLY: to Wi-Fi at 2.4 GHz, a board whose
 * WLG is at the BT switch taking Wi-Fi's 5 GHz position when its polarity is inverted, else Wi-Fi and Bluetooth's.
 */
static void ant_switch(rtw88 *r)
{
    uint8_t rfe        = r->efuse.rfe_option;
    bool    inverse    = rfe == 3 || rfe == 11 || rfe == 4 || rfe == 12;
    bool    wlg_at_btg = rfe == 2 || rfe == 10 || rfe == 7 || rfe == 15 || rfe == 4 || rfe == 12;
    uint8_t regval;

    if(wlg_at_btg && inverse)
        regval = 0x2;  // COEX_SWITCH_TO_WLA, inverted.
    else if(wlg_at_btg)
        regval = rfe != 0x4 && rfe != 0x2 ? 0x3 : 0x2;  // COEX_SWITCH_TO_WLG_BT.
    else
        regval = inverse ? 0x1 : 0x2;  // COEX_SWITCH_TO_WLG.

    write32_clr(r, REG_LED_CFG, BIT_DPDT_SEL_EN);
    write32_set(r, REG_LED_CFG, BIT_DPDT_WL_SEL);
    write8_mask(r, REG_RFE_CTRL8, BIT_MASK_RFE_SEL89, DPDT_CTRL_PIN);
    write32_mask(r, REG_RFE_CTRL8, BIT_MASK_R_RFE_SEL_15, regval);
    write8_set(r, REG_CTRL_TYPE, BIT_CTRL_TYPE1);
    write8_set(r, REG_CTRL_TYPE, BIT_CTRL_TYPE2);
}

static bool rfe_has_switch(uint8_t rfe) { return !(rfe == 5 || rfe == 13 || rfe == 6 || rfe == 14); }

static void coex_wifi_only(rtw88 *r)
{
    // rtw_coex_power_on_setting(): the baseband on, so that 0x948 can be written; the table; the "red x" fix.
    write8_set(r, REG_SYS_FUNC_EN, BIT_FEN_BB_GLB_RST | BIT_FEN_BB_RSTB);

    if(r->efuse.share_ant)
    {
        write32(r, REG_BT_COEX_TABLE0, 0x55555555);
        write32(r, REG_BT_COEX_TABLE1, 0x55555555);
        write32(r, REG_BT_COEX_BRK_TABLE, 0xF0FFFFFF);
    }

    write8(r, 0xFF1A, 0x0);

    // rtw8821c_coex_cfg_gnt_debug().
    write32_clr(r, REG_PAD_CTRL1, BIT_BTGP_SPI_EN);
    write32_clr(r, REG_PAD_CTRL1, BIT_BTGP_JTAG_EN);
    write32_clr(r, REG_GPIO_MUXCFG, BIT_FSPI_EN);
    write32_clr(r, REG_PAD_CTRL1, BIT_LED1DIS);
    write32_clr(r, REG_SYS_SDIO_CTRL, BIT_SDIO_INT);
    write32_clr(r, REG_SYS_SDIO_CTRL, BIT_DBG_GNT_WL_BT);

    // __rtw_coex_init_hw_config(): beacons, rtw8821c_coex_cfg_init(), Wi-Fi's priorities.
    write8_set(r, REG_BCN_CTRL, BIT_EN_BCN_FUNCTION);
    write8_mask(r, REG_BT_TDMA_TIME, BIT_MASK_SAMPLE_RATE, 0x5);
    write8(r, REG_BT_STAT_CTRL, BT_CNT_ENABLE);
    write32_set(r, REG_GPIO_MUXCFG, BIT_BT_PTA_EN);
    write32_set(r, REG_GPIO_MUXCFG, BIT_PO_BT_PTA_PINS);
    write8_set(r, REG_QUEUE_CTRL, BIT_PTA_WL_TX_EN);
    write8_clr(r, REG_QUEUE_CTRL, BIT_PTA_EDCCA_EN);
    write16_set(r, REG_BT_COEX_V2, BIT_GNT_BT_POLARITY);
    write8_mask(r, REG_BT_COEX_TABLE_H + 3, BIT_BCN_QUEUE, BCN_PRI_EN);

    // COEX_WLPRI_TX_RSP (3), COEX_WLPRI_TX_BEACON (4), COEX_WLPRI_TX_BEACONQ (27).
    write8_mask(r, REG_BT_COEX_TABLE_H + 0, BIT(3), 1);
    write8_mask(r, REG_BT_COEX_TABLE_H + 0, BIT(4), 1);
    write8_mask(r, REG_BT_COEX_TABLE_H + 3, BIT(3), 1);

    // COEX_SET_ANT_WONLY: GNT_BT low and GNT_WL high by software, the path Wi-Fi's, the switch to 2.4 GHz.
    coex_indirect(r, LTE_COEX_CTRL, 0xC000, COEX_GNT_SET_SW_LOW);
    coex_indirect(r, LTE_COEX_CTRL, 0x0C00, COEX_GNT_SET_SW_LOW);
    coex_indirect(r, LTE_COEX_CTRL, 0x3000, COEX_GNT_SET_SW_HIGH);
    coex_indirect(r, LTE_COEX_CTRL, 0x0300, COEX_GNT_SET_SW_HIGH);
    write8_set(r, REG_SYS_SDIO_CTRL + 3, BIT_LTE_MUX_CTRL_PATH >> 24);

    if(rfe_has_switch(r->efuse.rfe_option)) ant_switch(r);

    // The scoreboard: active and on.
    write16(r, REG_WIFI_BT_INFO, 0x2 | COEX_SCBD_ACTIVE | COEX_SCBD_ONOFF | BIT_BT_INT_EN);

    uint32_t lte = 0;

    ltecoex_read(r, LTE_COEX_CTRL, &lte);
    trace(r, "antenna to Wi-Fi: LTE_COEX_CTRL %08X, RFE_CTRL8 %08X, LED_CFG %08X, SYS_SDIO_CTRL %08X", lte,
          read32(r, REG_RFE_CTRL8), read32(r, REG_LED_CFG), read32(r, REG_SYS_SDIO_CTRL));
}

/// Channels (rtw8821c_set_channel(), rtw_set_channel_mac(), rtw_phy_set_tx_power_level()).

/** rtw8821c_switch_rf_set(). */
static void switch_rf_set(rtw88 *r, bool five_ghz)
{
    write32_set(r, REG_DMEM_CTRL, BIT_WL_RST);
    write32_set(r, REG_SYS_CTRL, BIT_FEN_EN);

    uint32_t reg = read32(r, REG_RFECTL);

    if(five_ghz)
    {
        reg |= B_WL_SWITCH | B_WLA_SWITCH;
        reg &= ~(B_BTG_SWITCH | B_CTRL_SWITCH | B_WLG_SWITCH);
    }
    else if(r->efuse.rfe_btg)
    {
        reg |= B_BTG_SWITCH;
        reg &= ~(B_CTRL_SWITCH | B_WL_SWITCH | B_WLG_SWITCH | B_WLA_SWITCH);
        write32_mask(r, REG_ENRXCCA, MASKBYTE2, BTG_CCA);
        write32_mask(r, REG_ENTXCCK, MASKLWORD, BTG_LNA);
    }
    else
    {
        reg |= B_WL_SWITCH | B_WLG_SWITCH;
        reg &= ~(B_BTG_SWITCH | B_CTRL_SWITCH | B_WLA_SWITCH);
        write32_mask(r, REG_ENRXCCA, MASKBYTE2, WLG_CCA);
        write32_mask(r, REG_ENTXCCK, MASKLWORD, WLG_LNA);
    }

    write32(r, REG_RFECTL, reg);
}

static void set_channel_bb(rtw88 *r, uint8_t ch, const rtw88_channel_width *w)
{
    if(ch <= 14)
    {
        write32_mask(r, REG_RXPSEL, BIT(28), 0x1);
        write32_mask(r, REG_CCK_CHECK, BIT(7), 0x0);
        write32_mask(r, REG_ENTXCCK, BIT(18), 0x0);
        write32_mask(r, REG_RXCCAMSK, 0x0000FC00, 15);
        write32_mask(r, REG_TXSCALE_A, 0xF00, 0x0);
        write32_mask(r, REG_CLKTRK, 0x1FFE0000, 0x96A);

        // The CCK TX filter, for every regulatory domain but China's.
        if(ch == 14)
        {
            write32(r, REG_TXSF2, 0x0000B81C);
            write32_mask(r, REG_TXSF6, MASKLWORD, 0x0000);
            write32(r, REG_TXFILTER, 0x00003667);
        }
        else
        {
            write32(r, REG_TXSF2, r->ch_param[0]);
            write32_mask(r, REG_TXSF6, MASKLWORD, r->ch_param[1] & MASKLWORD);
            write32(r, REG_TXFILTER, r->ch_param[2]);
        }
    }
    else
    {
        write32_mask(r, REG_ENTXCCK, BIT(18), 0x1);
        write32_mask(r, REG_CCK_CHECK, BIT(7), 0x1);
        write32_mask(r, REG_RXPSEL, BIT(28), 0x0);
        write32_mask(r, REG_RXCCAMSK, 0x0000FC00, 15);

        if(ch <= 64)
            write32_mask(r, REG_TXSCALE_A, 0xF00, 0x1);
        else if(ch <= 144)
            write32_mask(r, REG_TXSCALE_A, 0xF00, 0x2);
        else
            write32_mask(r, REG_TXSCALE_A, 0xF00, 0x3);

        if(ch <= 48)
            write32_mask(r, REG_CLKTRK, 0x1FFE0000, 0x494);
        else if(ch <= 64)
            write32_mask(r, REG_CLKTRK, 0x1FFE0000, 0x453);
        else if(ch <= 116)
            write32_mask(r, REG_CLKTRK, 0x1FFE0000, 0x452);
        else
            write32_mask(r, REG_CLKTRK, 0x1FFE0000, 0x412);
    }

    // The width, with the primary channel's place at 40 MHz and 80.
    if(w->rxsb > 0)
        write32_set(r, REG_RXSB, BIT(4));
    else if(w->rxsb == 0)
        write32_clr(r, REG_RXSB, BIT(4));

    write32(r, REG_ADCCLK, (read32(r, REG_ADCCLK) & w->adcclk_keep) | w->adcclk_set);
    write32_mask(r, REG_ADC160, BIT(30), 0x1);
}

/** Writes the transmit power of the rates of path A, four to a register, as rtw8821c_set_tx_power_index() does. */
static void set_tx_power(rtw88 *r, uint8_t ch, unsigned bw)
{
    // CCK's at 2.4 GHz, OFDM's, then one stream's MCS 0 to 7 and VHT-MCS 0 to 9, the last register half filled.
    static const uint8_t sections[][2] = {
        {         RTW88_RATE_1M,         RTW88_RATE_11M},
        {         RTW88_RATE_6M,         RTW88_RATE_54M},
        {       RTW88_RATE_MCS0,        RTW88_RATE_MCS7},
        {RTW88_RATE_VHT1SS_MCS0, RTW88_RATE_VHT1SS_MCS9},
    };

    for(unsigned s = ch > 14 ? 1 : 0; s < sizeof(sections) / sizeof(sections[0]); s++)
        for(unsigned rate = sections[s][0]; rate <= sections[s][1]; rate += 4)
        {
            uint32_t v = 0;

            for(unsigned i = 0; i < 4 && rate + i <= sections[s][1]; i++)
                v |= (uint32_t)rtw88_tx_power_index_bw(&r->efuse, ch, (uint8_t)(rate + i), bw) << (8 * i);

            write32(r, (uint16_t)(0x1D00 + rate), v);
        }
}

/**
 * Tunes the channel of primary channel @p primary centred on @p center, of width @p bw (RTW88_BW_*), as
 * rtw_set_channel() has rtw8821c_set_channel() do it: the baseband, its swing, the MAC, the RF and the RX DFIR, then
 * the transmit power of the centre channel.
 */
static void set_channel_width(rtw88 *r, uint8_t primary, uint8_t center, unsigned bw)
{
    uint8_t             ch   = center;
    bool                five = ch > 14;
    rtw88_channel_width w;

    rtw88_channel_width_settings(primary, center, bw, &w);
    set_channel_bb(r, ch, &w);

    // rtw8821c_set_channel_bb_swing(): the TX scale from the EFUSE's setting.
    static const uint32_t swing[4] = {0x200, 0x16A, 0x101, 0x0B6};
    uint8_t               s        = five ? r->efuse.swing_5g : r->efuse.swing_2g;

    write32_mask(r, REG_TXSCALE_A, 0xFFE00000, swing[(s > 9 ? 0 : s) / 3]);

    // rtw_set_channel_mac(): the sub-channels and the width, the MAC's clock, CCK checked at 5 GHz.
    write8(r, REG_DATA_SC, w.data_sc);
    write32(r, REG_WMAC_TRXPTCL_CTL, (read32(r, REG_WMAC_TRXPTCL_CTL) & ~BIT_RFMOD) | w.rfmod);
    write32(r, REG_AFE_CTRL1,
            (read32(r, REG_AFE_CTRL1) & ~BIT_MAC_CLK_SEL) | (MAC_CLK_HW_DEF_80M << BIT_SHIFT_MAC_CLK_SEL));
    write8(r, REG_USTIME_TSF, MAC_CLK_SPEED);
    write8(r, REG_USTIME_EDCA, MAC_CLK_SPEED);
    write8(r, REG_CCK_CHECK, (uint8_t)((read8(r, REG_CCK_CHECK) & ~BIT_CHECK_CCK_EN) | (five ? BIT_CHECK_CCK_EN : 0)));

    // rtw8821c_set_channel_rf().
    uint32_t rf18 = rf_read(r, 0x18, RFREG_MASK);

    rf18 &= ~(RF18_BAND_MASK | RF18_CHANNEL_MASK | RF18_RFSI_MASK | RF18_BW_MASK);
    rf18 |= five ? RF18_BAND_5G : RF18_BAND_2G;
    rf18 |= ch & RF18_CHANNEL_MASK;

    if(ch >= 100 && ch <= 140)
        rf18 |= RF18_RFSI_GE;
    else if(ch > 140)
        rf18 |= RF18_RFSI_GT;

    rf18 |= w.rf18_bw;

    switch_rf_set(r, five);

    if(!five)
    {
        rf_write(r, RF_LUTDBG, BIT(6), 0x1);
        rf_write(r, 0x64, 0xF, 0xF);
    }
    else
        rf_write(r, RF_LUTDBG, BIT(6), 0x0);

    rf_write(r, 0x18, RFREG_MASK, rf18);
    rf_write(r, RF_XTALX2, BIT(19), 0);
    rf_write(r, RF_XTALX2, BIT(19), 1);

    // rtw8821c_set_channel_rxdfir().
    write32_mask(r, REG_ACBB0, BIT(29) | BIT(28), 0x2);
    write32_mask(r, REG_ACBBRXFIR, BIT(29) | BIT(28), w.acbbrxfir);
    write32_mask(r, REG_TXDFIR, BIT(31), w.txdfir);
    write32_mask(r, REG_CHFIR, BIT(31), w.chfir);

    set_tx_power(r, ch, bw);

    r->channel = primary;
    r->center  = center;
    r->bw      = (uint8_t)bw;
}

/** A 20 MHz channel, as the scan and the authentication tune them. */
static void set_channel(rtw88 *r, uint8_t ch) { set_channel_width(r, ch, ch, RTW88_BW_20); }

/// Receiving: the interrupt copies each bulk IN transfer, deferred work takes its frames apart.

static rtw88 *enter(void *slot)
{
    rtw88 *r = *(rtw88 *volatile *)slot;

    if(r) r->busy++;

    return r;
}

static void destroy(rtw88 *r)
{
    dos64k_free(r->tx);
    dos64k_free(r->rx);
    dos64k_free(r);
}

static void leave(rtw88 *r)
{
    if(--r->busy == 0 && r->dead) destroy(r);
}

static void frame_received(void *context, const rtw88_rx_frame *f);
static void c2h_received(void *context, const uint8_t *c2h, uint32_t length);

static void process(void *slot)
{
    rtw88 *r = enter(slot);

    if(!r) return;

    r->rx_queued = false;

    const uint8_t *transfer;
    uint32_t       length;

    while(!r->dead && (transfer = rtw88_ring_peek(&r->rx_ring, &length)) != NULL)
    {
        rtw88_rx_transfer_c2h(transfer, length, r->efuse.rfe_option, frame_received, c2h_received, r, &r->stats);
        rtw88_ring_drop(&r->rx_ring);
    }

    leave(r);
}

static void received(void *slot, const uint8_t *data, uint32_t length)
{
    rtw88 *r = *(rtw88 *volatile *)slot;

    if(!r || !r->listening || r->dead || length == 0) return;

    // Dropped here, a frame is one the chip already acknowledged, which only its sender's TCP sends again.
    if(length > r->rx_size || !rtw88_ring_put(&r->rx_ring, data, length))
    {
        r->rx_overruns++;
        return;
    }

    if(!r->rx_queued)
    {
        r->rx_queued = true;

        if(!dos64k_defer(process, slot)) r->rx_queued = false;
    }
}

static bool start_rx(rtw88 *r, void *slot)
{
    r->rx_size = RX_SIZE;
    r->rx      = dos64k_alloc(RX_RING);

    if(!r->rx)
    {
        say(r, "no memory for its receive buffers");
        return false;
    }

    rtw88_ring_init(&r->rx_ring, r->rx, RX_RING);
    r->listening = true;

    if(dos64k_usb_listen(r->usb, r->in, RX_SIZE, received, slot))
    {
        trace(r, "listening to bulk IN endpoint %02X, %u bytes at a time", r->in, RX_SIZE);
        return true;
    }

    // Behind a full-speed controller.
    r->rx_size = RX_SIZE_USB1;

    if(dos64k_usb_listen(r->usb, r->in, RX_SIZE_USB1, received, slot))
    {
        trace(r, "listening to bulk IN endpoint %02X, %u bytes at a time", r->in, RX_SIZE_USB1);
        return true;
    }

    r->listening = false;
    say(r, "its bulk IN endpoint %02X cannot be listened to", r->in);
    return false;
}

/// The kernel's 802.11 layer.

/**
 * The channels: 2.4 GHz's, 12 to 14 passive as not every country has them, and 5 GHz's of 20 MHz, those of radar
 * detection (52 to 144) passive, and 149 to 165 passive too, as not every country has them either.
 */
static const dos64_wifi_channel channels[] = {
    {2412,   1,                          0},
    {2417,   2,                          0},
    {2422,   3,                          0},
    {2427,   4,                          0},
    {2432,   5,                          0},
    {2437,   6,                          0},
    {2442,   7,                          0},
    {2447,   8,                          0},
    {2452,   9,                          0},
    {2457,  10,                          0},
    {2462,  11,                          0},
    {2467,  12, DOS64_WIFI_CHANNEL_PASSIVE},
    {2472,  13, DOS64_WIFI_CHANNEL_PASSIVE},
    {2484,  14, DOS64_WIFI_CHANNEL_PASSIVE},
    {5180,  36,                          0},
    {5200,  40,                          0},
    {5220,  44,                          0},
    {5240,  48,                          0},
    {5260,  52, DOS64_WIFI_CHANNEL_PASSIVE},
    {5280,  56, DOS64_WIFI_CHANNEL_PASSIVE},
    {5300,  60, DOS64_WIFI_CHANNEL_PASSIVE},
    {5320,  64, DOS64_WIFI_CHANNEL_PASSIVE},
    {5500, 100, DOS64_WIFI_CHANNEL_PASSIVE},
    {5520, 104, DOS64_WIFI_CHANNEL_PASSIVE},
    {5540, 108, DOS64_WIFI_CHANNEL_PASSIVE},
    {5560, 112, DOS64_WIFI_CHANNEL_PASSIVE},
    {5580, 116, DOS64_WIFI_CHANNEL_PASSIVE},
    {5600, 120, DOS64_WIFI_CHANNEL_PASSIVE},
    {5620, 124, DOS64_WIFI_CHANNEL_PASSIVE},
    {5640, 128, DOS64_WIFI_CHANNEL_PASSIVE},
    {5660, 132, DOS64_WIFI_CHANNEL_PASSIVE},
    {5680, 136, DOS64_WIFI_CHANNEL_PASSIVE},
    {5700, 140, DOS64_WIFI_CHANNEL_PASSIVE},
    {5720, 144, DOS64_WIFI_CHANNEL_PASSIVE},
    {5745, 149, DOS64_WIFI_CHANNEL_PASSIVE},
    {5765, 153, DOS64_WIFI_CHANNEL_PASSIVE},
    {5785, 157, DOS64_WIFI_CHANNEL_PASSIVE},
    {5805, 161, DOS64_WIFI_CHANNEL_PASSIVE},
    {5825, 165, DOS64_WIFI_CHANNEL_PASSIVE},
};

#define CHANNEL_COUNT (sizeof(channels) / sizeof(channels[0]))

static unsigned channel_mhz(uint8_t number)
{
    for(unsigned i = 0; i < CHANNEL_COUNT; i++)
        if(channels[i].number == number) return channels[i].mhz;

    return 0;
}

/**
 * Port 0 as @p port says (rtw_vif_port_config() with PORT_SET_BSSID, PORT_SET_NET_TYPE and PORT_SET_BCN_CTRL), with
 * @p bssid, and the receive configuration and filters (rtw_ops_configure_filter()).
 */
static void port_config(rtw88 *r, const rtw88_port *port, const uint8_t bssid[6])
{
    for(int i = 0; i < 6; i++) write8(r, (uint16_t)(REG_BSSID + i), bssid[i]);

    write32_mask(r, REG_CR, BIT_MASK_NETTYPE0, port->net_type);
    write8(r, REG_BCN_CTRL, port->bcn_ctrl);

    r->rcr = port->rcr;
    write32(r, REG_RCR, r->rcr);
    write16(r, REG_RXFLTMAP0, port->rxfltmap0);
    write16(r, REG_RXFLTMAP1, port->rxfltmap1);
    write16(r, REG_RXFLTMAP2, port->rxfltmap2);
}

/**
 * The security engine off and its CAM empty, so that the chip sends the frames it is given as they are and passes
 * protected frames up as they were received, for the layer's CCMP, until it has a key: rtw_sec_clear_cam() for every
 * entry, and neither rtw_sec_enable_sec_engine()'s bits in REG_CR nor in RTW_SEC_CONFIG, which the first key sets.
 */
static void security_off(rtw88 *r)
{
    for(uint32_t i = 0; i < RTW_MAX_SEC_CAM_NUM; i++)
    {
        write32(r, RTW_SEC_WRITE_REG, 0);
        write32(r, RTW_SEC_CMD_REG, RTW_SEC_CMD_WRITE_ENABLE | RTW_SEC_CMD_POLLING | (i << RTW_SEC_CAM_ENTRY_SHIFT));
    }

    write16(r, REG_CR, read16(r, REG_CR) & ~BIT_MAC_SEC_EN);
    write16(r, RTW_SEC_CONFIG, 0);

    trace(r, "security engine off: CR %08X, SEC_CONFIG %04X, %u CAM entries cleared", read32(r, REG_CR),
          read16(r, RTW_SEC_CONFIG), RTW_MAX_SEC_CAM_NUM);
}

/** The receive filter of a scan: every frame of any network, no link, and the greatest coverage of the DIG
 * (rtw_phy_dig_set_max_coverage()). */
static void filter_all(rtw88 *r)
{
    static const uint8_t none[6] = {0};
    rtw88_port           port;

    rtw88_port_scan(r->rcr, &port);
    port_config(r, &port, none);
    r->station = false;
    write32_mask(r, RTW88_DIG_ADDR, RTW88_DIG_MASK, DIG_CVRG_MIN);

    trace(r, "receive filter: RCR %08X, RXFLTMAP0 %04X, RXFLTMAP1 %04X, RXFLTMAP2 %04X, IGI %02X, CR %08X",
          read32(r, REG_RCR), read16(r, REG_RXFLTMAP0), read16(r, REG_RXFLTMAP1), read16(r, REG_RXFLTMAP2),
          read32_mask(r, RTW88_DIG_ADDR, RTW88_DIG_MASK), read32(r, REG_CR));
}

/**
 * Port 0 as a station of @p bssid, linked, as rtw_ops_bss_info_changed() leaves it once associated: its BSSID, an
 * infrastructure network, the TSF following its beacons, the network's beacons and data frames only, and the EDCA
 * parameters of a network without QoS in every access category (rtw_conf_tx()). It is set before the authentication,
 * as the layer asks for it once, so that the access point's answers and data frames come up from the start.
 */
static void filter_bssid(rtw88 *r, const uint8_t bssid[6])
{
    rtw88_port port;
    uint32_t   edca = rtw88_edca_noqos(r->channel > 14);

    rtw88_port_station(r->rcr, &port);
    port_config(r, &port, bssid);
    write32(r, REG_EDCA_VO_PARAM, edca);
    write32(r, REG_EDCA_VI_PARAM, edca);
    write32(r, REG_EDCA_BE_PARAM, edca);
    write32(r, REG_EDCA_BK_PARAM, edca);
    write16(r, REG_TXPAUSE, 0);
    r->station       = true;
    r->data_sent     = 0;
    r->data_failures = 0;
    r->data_received = 0;

    trace(r,
          "station of %02X:%02X:%02X:%02X:%02X:%02X on channel %u: BSSID %08X%04X, CR %08X (network type %u), "
          "BCN_CTRL %02X",
          bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], r->channel, read32(r, REG_BSSID),
          read16(r, REG_BSSID + 4), read32(r, REG_CR), read32_mask(r, REG_CR, BIT_MASK_NETTYPE0),
          read8(r, REG_BCN_CTRL));
    trace(r,
          "station's filter: RCR %08X, RXFLTMAP0 %04X, RXFLTMAP1 %04X, RXFLTMAP2 %04X, EDCA BE %08X, TXPAUSE %04X, "
          "SEC_CONFIG %04X",
          read32(r, REG_RCR), read16(r, REG_RXFLTMAP0), read16(r, REG_RXFLTMAP1), read16(r, REG_RXFLTMAP2),
          read32(r, REG_EDCA_BE_PARAM), read16(r, REG_TXPAUSE), read16(r, RTW_SEC_CONFIG));
}

static int wifi_set_channel(void *context, const dos64_wifi_channel *channel)
{
    rtw88 *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    if(!channel_mhz(channel->number)) return -DOS64_E_INVALID_PARAMETER;

    r->busy++;

    // The network's channel, once joined on a wider one, stays as wide (a scan coming back to it).
    if(r->associated && channel->number == r->peer_channel && r->peer_bw != RTW88_BW_20)
        set_channel_width(r, r->peer_channel, r->peer_center, r->peer_bw);
    else
        set_channel(r, channel->number);

    int result = r->failed ? -DOS64_E_NOT_READY : 0;

    leave(r);
    return result;
}

static int wifi_set_filter(void *context, unsigned filter, const uint8_t bssid[6])
{
    rtw88 *r = context;

    if(filter != DOS64_WIFI_FILTER_ALL && filter != DOS64_WIFI_FILTER_BSSID) return -DOS64_E_NOT_SUPPORTED;

    if(filter == DOS64_WIFI_FILTER_BSSID && !bssid) return -DOS64_E_INVALID_PARAMETER;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    r->busy++;

    if(filter == DOS64_WIFI_FILTER_BSSID)
        filter_bssid(r, bssid);
    else
        filter_all(r);

    int result = r->failed ? -DOS64_E_NOT_READY : 0;

    leave(r);
    return result;
}

/**
 * Sends a frame in one bulk OUT transfer, after its descriptor, as rtw_usb_tx_write() does: a data frame by the queue
 * of its TID at the layer's rate (rtw_tx_data_pkt_info_update()), any other by the management queue
 * (rtw_tx_mgmt_pkt_info_update()). Protected frames come encrypted by the layer and go as they are.
 */
static int wifi_transmit(void *context, const void *frame, size_t length, unsigned rate)
{
    rtw88         *r     = context;
    bool           five  = r->channel > 14;
    int            index = rtw88_tx_rate(rate, five);
    const uint8_t *f     = frame;

    if(length < 24 || RTW88_TX_DESCRIPTOR + length > TX_SIZE || index < 0) return -DOS64_E_INVALID_PARAMETER;

    if(r->dead || r->gone || r->sending) return -DOS64_E_NOT_READY;

    bool     data = rtw88_tx_is_data(f, length);
    unsigned qsel = data ? rtw88_tx_data_qsel(f, length) : RTW88_QSEL_MGMT;

    // A data frame to the access point without a rate goes at the firmware's RA, once it was told of the access point.
    bool ra = data && rate == 0 && r->associated && !(f[4] & 0x01);

    // A protected data frame to the access point, when the pairwise key is in the CAM, is the chip's to encrypt.
    bool     encrypt = data && (f[1] & 0x40) && !(f[4] & 0x01) && r->cam_pairwise >= 0;
    uint32_t size    = (uint32_t)(RTW88_TX_DESCRIPTOR + length);

    r->busy++;
    r->sending = true;

    if(ra)
        rtw88_tx_data_descriptor_rc(r->tx, f, length, &r->rc);
    else if(data)
        rtw88_tx_data_descriptor(r->tx, f, length, (unsigned)index, five);
    else
        rtw88_tx_descriptor(r->tx, f, length, (unsigned)index, five);

    // In a Block Ack session of its TID: for the chip to send in an A-MPDU, but the handshakes' frames.
    if(ra && (f[0] & 0x80) && (r->tx_ba >> qsel & 1) && !rtw88_tx_is_eapol(f, length))
    {
        rtw88_tx_aggregate(r->tx, r->ampdu, r->tx_ba_max[qsel]);

        if(++r->tx_aggregated <= DATA_SHOWN)
            trace(r,
                  "QoS data frame of TID %u, sequence number %u, %zu bytes, sent for an A-MPDU: least spacing %u, "
                  "MAX_AGG_NUM %u; descriptor words 2 and 3: %02X%02X%02X%02X %02X%02X%02X%02X",
                  qsel, (unsigned)((f[22] | f[23] << 8) >> 4), length, (r->ampdu >> 2) & 7u, r->tx_ba_max[qsel],
                  r->tx[11], r->tx[10], r->tx[9], r->tx[8], r->tx[15], r->tx[14], r->tx[13], r->tx[12]);
    }

    if(encrypt)
    {
        rtw88_tx_encrypt(r->tx);
        r->tx_encrypted++;
    }

    memcpy(r->tx + RTW88_TX_DESCRIPTOR, frame, length);

    int  got = bulk_send(r, qsel, size);
    bool ok  = got == (int)size;
    int  ep  = rtw88_qsel_endpoint(&r->rqpn, qsel);

    if(ok)
        r->sent++;
    else
        r->send_failures++;

    if(data)
    {
        if(ok)
            r->data_sent++;
        else
            r->data_failures++;

        if(r->data_sent + r->data_failures <= DATA_SHOWN || (!ok && r->data_failures % 100 == 0))
        {
            const uint8_t *d = r->tx;

            trace(r,
                  "sent data frame %u, %zu bytes%s%s, to %02X:%02X:%02X:%02X:%02X:%02X on channel %u: queue %u, rate "
                  "%d%s, bulk OUT endpoint %02X: %s (%d)",
                  r->data_sent + r->data_failures, length, f[0] & 0x80 ? ", QoS" : "",
                  encrypt       ? ", for the chip to encrypt"
                  : f[1] & 0x40 ? ", encrypted by the layer"
                                : "",
                  f[4], f[5], f[6], f[7], f[8], f[9], r->channel, qsel, ra ? r->rc.rate : index,
                  ra ? " and down by the firmware's RA" : "", ep >= 0 ? r->out[ep] : 0, ok ? "done" : "failed", got);
            trace(
                r,
                "its descriptor: %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X %02X%02X%02X%02X "
                "...",
                d[3], d[2], d[1], d[0], d[7], d[6], d[5], d[4], d[15], d[14], d[13], d[12], d[19], d[18], d[17], d[16],
                d[23], d[22], d[21], d[20]);
        }
    }
    else if(r->sent + r->send_failures <= SENT_SHOWN || (!ok && r->send_failures % 100 == 0))
        trace(r,
              "sent a frame of type %u subtype %u, %zu bytes, to %02X:%02X:%02X:%02X:%02X:%02X on channel %u at rate "
              "%d, by bulk OUT endpoint %02X: %s (%d)",
              (f[0] >> 2) & 3, f[0] >> 4, length, f[4], f[5], f[6], f[7], f[8], f[9], r->channel, index,
              ep >= 0 ? r->out[ep] : 0, ok ? "done" : "failed", got);

    r->sending = false;
    leave(r);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

static void frame_received(void *context, const rtw88_rx_frame *f)
{
    rtw88 *r = context;

    if(r->frames_shown < FRAMES_SHOWN)
    {
        const uint8_t *p = f->frame;

        r->frames_shown++;

        if(f->length >= 16)
            trace(r,
                  "frame %u on channel %u: %u bytes, type %u subtype %u, rate %u, %d dBm%s, from "
                  "%02X:%02X:%02X:%02X:%02X:%02X",
                  r->frames_shown, r->channel, f->length, (p[0] >> 2) & 3, p[0] >> 4, f->rate, f->signal,
                  f->signal_known ? "" : " (none)", p[10], p[11], p[12], p[13], p[14], p[15]);
        else
            trace(r, "frame %u on channel %u: %u bytes, type %u subtype %u, rate %u", r->frames_shown, r->channel,
                  f->length, (p[0] >> 2) & 3, p[0] >> 4, f->rate);
    }

    // The first data frames of the network joined, with what the descriptor said of their security.
    if(r->station && f->length >= 24 && ((f->frame[0] >> 2) & 3) == 2 && r->data_received++ < DATA_SHOWN)
    {
        const uint8_t *p = f->frame;
        char           rate_name[16];

        trace(r,
              "data frame %u received: %u bytes, subtype %u, flags %02X%s, from %02X:%02X:%02X:%02X:%02X:%02X, rate %s "
              "at %u MHz, %d dBm; descriptor: security %u, SWDEC %u, decrypted %u, ICV error %u",
              r->data_received, f->length, p[0] >> 4, p[1], p[1] & 0x40 ? " (protected)" : "", p[10], p[11], p[12],
              p[13], p[14], p[15], rtw88_rate_name(f->rate, rate_name, sizeof(rate_name)), 20u << (f->bw & 3),
              f->signal, f->enc_type, f->swdec, f->decrypted, f->icv_error);
    }

    // A Block Ack Request in a session, which moves the layer's window; a scan's filter lets in other networks'.
    if(r->rx_ba && f->length >= 16 && (f->frame[0] & 0xFC) == 0x84 && ++r->rx_bars <= KEYS_SHOWN)
        trace(r, "Block Ack Request %u received: %u bytes, BAR control %02X%02X, for the layer's window", r->rx_bars,
              f->length, f->length >= 18 ? f->frame[17] : 0, f->length >= 18 ? f->frame[16] : 0);

    // A data frame the chip decrypted goes without its MIC; one of a key in the CAM it did not decrypt, not at all.
    const uint8_t *p      = f->frame;
    uint32_t       length = f->length;
    unsigned       sec    = rtw88_rx_security(f, r->cam_pairwise, r->cam_groups);

    if(sec == RTW88_RX_DROP)
    {
        if(++r->rx_key_drops <= KEYS_SHOWN)
            trace(
                r,
                "a protected frame of type %u subtype %u, %u bytes, dropped: security %u, SWDEC %u, decrypted %u, ICV "
                "error %u",
                (p[0] >> 2) & 3, p[0] >> 4, length, f->enc_type, f->swdec, f->decrypted, f->icv_error);

        return;
    }

    if(sec == RTW88_RX_DECRYPTED)
    {
        length -= CCMP_MIC;

        if(++r->rx_decrypted <= KEYS_SHOWN)
            trace(r, "data frame decrypted by the chip: %u bytes, to %02X:%02X:%02X:%02X:%02X:%02X; security %u",
                  f->length, p[4], p[5], p[6], p[7], p[8], p[9], f->enc_type);
    }
    else if(length >= 24 && (p[1] & 0x40) && ++r->rx_encrypted <= KEYS_SHOWN)
        trace(r,
              "protected frame of type %u subtype %u passed encrypted, for the layer: %u bytes; security %u, SWDEC %u",
              (p[0] >> 2) & 3, p[0] >> 4, length, f->enc_type, f->swdec);

    if(r->registered)
        dos64k_wifi_receive(&r->wifi, p, length, f->signal_known ? f->signal : DOS64_WIFI_NO_SIGNAL,
                            channel_mhz(r->channel));
}

/// The CCMP keys of the security engine's CAM (sec.c), as rtw_ops_set_key() puts them.

/** Writes register writes of the CAM, waiting for each command: RTW_SEC_CMD_REG's polling bit stays set until done. */
static bool cam_apply(rtw88 *r, const rtw88_reg_write *writes, unsigned count, unsigned entry)
{
    for(unsigned i = 0; i < count && !r->failed; i++)
    {
        write32(r, writes[i].address, writes[i].value);

        if(writes[i].address != RTW_SEC_CMD_REG) continue;

        unsigned tries = 0;

        while(read32(r, RTW_SEC_CMD_REG) & RTW_SEC_CMD_POLLING)
            if(++tries >= CAM_TRIES || r->failed)
            {
                trace(r, "CAM entry %u: the write of word %u timed out (SEC_CMD %08X)", entry, writes[i].value & 7,
                      read32(r, RTW_SEC_CMD_REG));
                return false;
            }
    }

    return !r->failed;
}

/** The security engine on, as rtw_sec_enable_sec_engine() turns it on, or off as start-up leaves it: as keys need. */
static void sec_engine(rtw88 *r, bool on)
{
    if(r->sec_engine == on) return;

    r->sec_engine = on;

    if(on)
    {
        write16(r, REG_CR, read16(r, REG_CR) | BIT_MAC_SEC_EN);
        write16(r, RTW_SEC_CONFIG, rtw88_sec_config(read16(r, RTW_SEC_CONFIG)));
    }
    else
    {
        write16(r, REG_CR, read16(r, REG_CR) & ~BIT_MAC_SEC_EN);
        write16(r, RTW_SEC_CONFIG, 0);
    }

    trace(r, "security engine %s: CR %08X, SEC_CONFIG %04X", on ? "on" : "off", read32(r, REG_CR),
          read16(r, RTW_SEC_CONFIG));
}

static int wifi_set_key(void *context, const dos64_wifi_key *key)
{
    rtw88 *r = context;

    if(key->cipher != DOS64_WIFI_CIPHER_CCMP || key->length != 16) return -DOS64_E_NOT_SUPPORTED;

    if(key->index > 3) return -DOS64_E_INVALID_PARAMETER;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    static const uint8_t group_address[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    int                  entry = rtw88_sec_cam_entry(key->group, key->index, r->cam_pairwise_entry, r->cam_map);

    if(entry < 0) return -DOS64_E_TOO_MANY_OPEN;

    r->busy++;

    // A key the entry had is the chip's no longer, whatever comes of the write.
    if(key->group)
        r->cam_groups &= (uint8_t)~(1u << key->index);
    else
        r->cam_pairwise = -1;

    sec_engine(r, true);

    rtw88_reg_write writes[RTW88_SEC_CAM_WRITES];
    unsigned n  = rtw88_sec_cam_write((unsigned)entry, key->group, key->index, key->group ? group_address : key->peer,
                                      key->key, writes);
    bool     ok = cam_apply(r, writes, n, (unsigned)entry);

    memset(writes, 0, sizeof(writes));

    if(ok)
    {
        r->cam_map |= 1u << entry;

        if(key->group)
            r->cam_groups |= (uint8_t)(1u << key->index);
        else
        {
            r->cam_pairwise_entry = entry;
            r->cam_pairwise       = key->index;
        }
    }
    else
    {
        // Half written: made invalid, so that the chip does not decrypt with it.
        n = rtw88_sec_cam_clear((unsigned)entry, writes);
        cam_apply(r, writes, n, (unsigned)entry);
        r->cam_map &= ~(1u << entry);

        if(!key->group) r->cam_pairwise_entry = -1;

        if(!r->cam_map) sec_engine(r, false);
    }

    trace(r, "%s key %u, CCMP, %s CAM entry %d%s", key->group ? "group" : "pairwise", key->index,
          ok ? "in" : "not put in", entry, ok ? "" : " (the layer does its CCMP)");

    leave(r);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

static void wifi_delete_key(void *context, const dos64_wifi_key *key)
{
    rtw88 *r = context;

    if(key->index > 3) return;

    int entry = key->group ? ((r->cam_groups >> key->index) & 1 ? key->index : -1)
                           : (r->cam_pairwise == key->index ? r->cam_pairwise_entry : -1);

    if(entry < 0) return;

    if(key->group)
        r->cam_groups &= (uint8_t)~(1u << key->index);
    else
    {
        r->cam_pairwise       = -1;
        r->cam_pairwise_entry = -1;
    }

    r->cam_map &= ~(1u << entry);

    if(r->dead || r->gone) return;

    r->busy++;

    rtw88_reg_write writes[2];
    unsigned        n = rtw88_sec_cam_clear((unsigned)entry, writes);

    trace(r, "%s key %u taken out of CAM entry %d%s", key->group ? "group" : "pairwise", key->index, entry,
          cam_apply(r, writes, n, (unsigned)entry) ? "" : ": failed");

    // The last key out: the engine off again, as start-up leaves it.
    if(!r->cam_map) sec_engine(r, false);

    leave(r);
}

/// The access point once associated (D297, D304): rtw_sta_add() and rtw_ops_bss_info_changed() for it.

/**
 * What the chip does of 802.11n, 802.11ac and wider channels, as rtw_init_ht_cap() and rtw_init_vht_cap() declare it
 * for the RTL8821C, with the widths and protocol the firmware's report of the hardware allows (hw_bw_cap_to_bitamp()):
 * the firmware's RA chooses the data rate, and QoS data frames go by the queue of their TID with the network's EDCA
 * parameters. Its HT capabilities: one stream's MCS 0 to 7 (and 32 at 40 MHz), short GI at 20 and 40 MHz, 40 MHz, DSSS
 * and CCK at 40 MHz, RX STBC of one stream, SM power save off as mac80211 sends it, no LDPC nor TX STBC, which the
 * RTL8821C has not, A-MPDUs of 64 KiB 2 microseconds apart; A-MSDUs of 3839 bytes, the layer's, rather than rtw88's
 * 7935. Its VHT capabilities: VHT-MCS 0 to 9 of one stream both ways, 390 Mbit/s, short GI at 80 MHz, RX STBC of one
 * stream, +HTC-VHT, A-MPDUs of 1 MiB, MPDUs of 11454 bytes, which the layer lowers to its 3895; not a beamformee, as
 * the driver does not set the chip's beamforming up (rtw_bf_assoc()).
 */
static int wifi_set_peer(void *context, const dos64_wifi_peer *peer);
static int wifi_get_rate(void *context, dos64_wifi_rate *rate);
static int wifi_block_ack(void *context, const dos64_wifi_block_ack *session);

static void declare_wide(rtw88 *r)
{
    // EFUSE_HW_CAP_IGNORE (0) and SUPP_BW80 (7) allow 80 MHz and 40, SUPP_BW40 (6) 40; VHT unless the protocol is
    // another than EFUSE_HW_CAP_PTCL_VHT (3).
    bool forty  = r->hw_bw == 0 || r->hw_bw == 7 || r->hw_bw == 6;
    bool eighty = r->hw_bw == 0 || r->hw_bw == 7;
    bool vht    = eighty && (r->hw_ptcl == 0 || r->hw_ptcl == 3);

    // Block Ack sessions (D309): A-MPDUs received, which the chip acknowledges, their frames left to the layer to put
    // in order, as rtw88 leaves them to mac80211; and sent, by the chip, in the sessions the layer sets up.
    r->wifi.flags           = DOS64_WIFI_DEVICE_RATE_CONTROL | DOS64_WIFI_DEVICE_QOS | DOS64_WIFI_DEVICE_AMPDU_RX |
                              DOS64_WIFI_DEVICE_AMPDU_TX;
    r->wifi.ht.capabilities = DOS64_WIFI_HT_SMPS_OFF | DOS64_WIFI_HT_SHORT_GI_20 | DOS64_WIFI_HT_RX_STBC_1 |
                              (forty ? DOS64_WIFI_HT_40MHZ | DOS64_WIFI_HT_SHORT_GI_40 | 0x1000 : 0);
    r->wifi.ht.ampdu        = 0x03 | 0x04 << 2;  // IEEE80211_HT_MAX_AMPDU_64K, IEEE80211_HT_MPDU_DENSITY_2.
    memset(r->wifi.ht.mcs, 0, sizeof(r->wifi.ht.mcs));
    r->wifi.ht.mcs[0]  = 0xFF;
    r->wifi.ht.mcs[4]  = forty ? 0x01 : 0;  // MCS 32, of 40 MHz.
    r->wifi.ht.mcs[10] = 150;               // rx_highest: 150 Mbit/s.
    r->wifi.ht.mcs[12] = 0x01;              // IEEE80211_HT_MCS_TX_DEFINED.

    memset(&r->wifi.wide, 0, sizeof(r->wifi.wide));
    r->wifi.wide.widths = (uint8_t)((forty ? DOS64_WIFI_WIDTH_40 : 0) | (eighty ? DOS64_WIFI_WIDTH_80 : 0));

    if(vht)
        r->wifi.wide.vht = (dos64_wifi_vht){
            0x00000002u | DOS64_WIFI_VHT_SHORT_GI_80 | DOS64_WIFI_VHT_RX_STBC_1 | 0x00400000u |
                DOS64_WIFI_VHT_AMPDU_MASK,
            0xFFFE,
            390,
            0xFFFE,
            390,
        };

    r->wifi.set_peer  = wifi_set_peer;
    r->wifi.get_rate  = wifi_get_rate;
    r->wifi.block_ack = wifi_block_ack;

    say(r, "802.11n%s, channels of 20%s%s MHz: the firmware chooses the rates", vht ? " and 802.11ac" : "",
        forty ? ", 40" : "", eighty ? ", 80" : "");
    trace(r, "HT capabilities %04X, A-MPDU parameters %02X, MCS %02X %02X; VHT capabilities %08X, MCS map %04X",
          r->wifi.ht.capabilities, r->wifi.ht.ampdu, r->wifi.ht.mcs[0], r->wifi.ht.mcs[4],
          r->wifi.wide.vht.capabilities, r->wifi.wide.vht.rx_mcs);
}

static const char *const ac_names[4] = {"BE", "BK", "VI", "VO"};

/** The rate @p info, for the log: "72.2 Mbit/s (MCS7, short GI, 20 MHz)". */
static void rate_text(const dos64_wifi_rate *info, uint8_t rate, char *text, size_t size)
{
    char name[16];

    dos64k_format(text, size, "%u.%u Mbit/s (%s%s, %u MHz)", info->kbps / 1000, info->kbps % 1000 / 100,
                  rtw88_rate_name(rate, name, sizeof(name)), info->flags & DOS64_WIFI_RATE_SHORT_GI ? ", short GI" : "",
                  info->flags & DOS64_WIFI_RATE_80MHZ   ? 80u
                  : info->flags & DOS64_WIFI_RATE_40MHZ ? 40u
                                                        : 20u);
}

/**
 * The EDCA parameters of each access category, as rtw_conf_tx() writes mac80211's: the network's WMM ones with QoS,
 * else those of a station without QoS, AIFS of the short slot, which a network at 5 GHz always has, or of its
 * capabilities' slot at 2.4 GHz (BSS_CHANGED_ERP_SLOT).
 */
static void conf_tx(rtw88 *r, const dos64_wifi_peer *peer)
{
    static const uint16_t regs[4] = {REG_EDCA_BE_PARAM, REG_EDCA_BK_PARAM, REG_EDCA_VI_PARAM, REG_EDCA_VO_PARAM};
    bool                  five    = peer->channel > 14;
    bool                  slot    = five || (peer->capabilities & 0x0400);
    bool                  qos     = (peer->flags & DOS64_WIFI_PEER_QOS) != 0;

    for(unsigned ac = 0; ac < 4; ac++)
    {
        const dos64_wifi_edca *e = &peer->edca[ac];
        uint32_t               v = qos ? rtw88_edca(e->aifsn, e->ecw_min, e->ecw_max, e->txop, five, slot)
                                       : rtw88_edca(2, 4, 10, 0, five, slot);

        write32(r, regs[ac], v);
        trace(r, "EDCA %s: AIFSN %u, CW %u to %u, TXOP %u us%s: EDCA_%s_PARAM %08X", ac_names[ac], qos ? e->aifsn : 2,
              (1u << (qos ? e->ecw_min : 4)) - 1, (1u << (qos ? e->ecw_max : 10)) - 1, qos ? e->txop * 32u : 0,
              qos ? ", the network's WMM" : ", without QoS", ac_names[ac], read32(r, regs[ac]));
    }

    trace(r, "%s slot; %s preamble and HT protection %u as the network has them, which rtw88 leaves to the hardware",
          slot ? "short" : "long", peer->capabilities & 0x0020 ? "short" : "long",
          peer->flags & DOS64_WIFI_PEER_HT ? peer->ht_operation[2] & 3 : 0);
}

/** The access point gone: media status disconnected (rtw_sta_remove()), the channel back to its 20 MHz. */
static int peer_gone(rtw88 *r)
{
    uint8_t h2c[RTW88_H2C_SIZE];

    if(!r->associated) return 0;

    r->associated = false;
    r->rate_known = false;

    // Every Block Ack session ended with the connection.
    if(r->tx_ba || r->rx_ba)
        trace(r, "the Block Ack sessions end: %u frames sent for A-MPDUs, %u Block Ack Requests received",
              r->tx_aggregated, r->rx_bars);

    r->tx_ba = 0;
    r->rx_ba = 0;
    rtw88_h2c_media_status(0, false, h2c);

    bool ok = h2c_command(r, "media status (MAC ID 0 disconnected)", h2c);

    if(r->bw != RTW88_BW_20 && r->channel == r->peer_channel)
    {
        set_channel(r, r->peer_channel);
        trace(r, "back on channel %u at 20 MHz", r->channel);
    }

    write32_mask(r, RTW_PORT0_AID, 0x7FF, 0);
    trace(r, "the access point is gone: %u RA reports, %u rate changes", r->ra_reports, r->rate_changes);
    trace(r, "received so far: %u transfers, %u frames, %u reports; %u transfers dropped for want of room",
          r->stats.transfers, r->stats.frames, r->stats.c2h, r->rx_overruns);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

static int wifi_set_peer(void *context, const dos64_wifi_peer *peer)
{
    rtw88 *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    r->busy++;

    if(!peer)
    {
        int result = peer_gone(r);

        leave(r);
        return result;
    }

    bool    wide   = peer->size >= offsetof(dos64_wifi_peer, wide) + sizeof(peer->wide);
    uint8_t width  = wide ? peer->wide.width : 20;
    uint8_t center = wide && width > 20 ? peer->wide.center : peer->channel;
    uint8_t bw     = width == 80 ? RTW88_BW_80 : width == 40 ? RTW88_BW_40 : RTW88_BW_20;

    // The channel's width, which the layer tuned at 20 MHz (rtw_set_channel() of the access point's channel).
    if(bw != RTW88_BW_20)
    {
        set_channel_width(r, peer->channel, center, bw);
        trace(r,
              "channel %u at %u MHz, centred on channel %u: DATA_SC %02X, WMAC_TRXPTCL_CTL %08X, ADCCLK %08X, RF 18 "
              "%05X, TXAGC MCS %08X %08X, VHT %08X %08X %08X",
              r->channel, width, center, read8(r, REG_DATA_SC), read32(r, REG_WMAC_TRXPTCL_CTL), read32(r, REG_ADCCLK),
              rf_read(r, 0x18, RFREG_MASK), read32(r, 0x1D0C), read32(r, 0x1D10), read32(r, 0x1D2C), read32(r, 0x1D30),
              read32(r, 0x1D34));
    }

    r->peer_channel = peer->channel;
    r->peer_center  = center;
    r->peer_bw      = bw;

    // No Block Ack session yet; the access point's A-MPDU parameters, for those to send in.
    r->tx_ba         = 0;
    r->rx_ba         = 0;
    r->tx_aggregated = 0;
    r->rx_bars       = 0;
    r->ampdu         = peer->flags & DOS64_WIFI_PEER_HT ? peer->ht.ampdu : 0;

    // PORT_SET_AID, and the EDCA parameters.
    write32_mask(r, RTW_PORT0_AID, 0x7FF, peer->aid & 0x7FF);
    conf_tx(r, peer);

    // rtw_update_sta_info() and rtw_fw_send_ra_info(), then rtw_fw_media_status_report(), as rtw_sta_add() does.
    uint8_t h2c[RTW88_H2C_SIZE];
    char    name[16];

    rtw88_ra_from_peer(peer, &r->ra);
    trace(r,
          "RA of the access point, AID %u: %s%s at %s, rate table %u, wireless modes %02X, mask %08X, %u MHz, short "
          "GI %s, starting at %s",
          peer->aid,
          r->ra.vht                          ? "802.11ac"
          : peer->flags & DOS64_WIFI_PEER_HT ? "802.11n"
                                             : "legacy",
          peer->flags & DOS64_WIFI_PEER_QOS ? " with QoS" : "", peer->channel > 14 ? "5 GHz" : "2.4 GHz", r->ra.rate_id,
          r->ra.wireless, r->ra.mask, 20u << r->ra.bw, r->ra.sgi ? "yes" : "no",
          rtw88_rate_name(r->ra.highest, name, sizeof(name)));

    rtw88_h2c_ra_info(&r->ra, true, h2c);

    bool ok = h2c_command(r, "RA information", h2c);

    rtw88_h2c_media_status(0, true, h2c);
    ok = h2c_command(r, "media status (MAC ID 0 connected)", h2c) && ok;

    r->rc           = (rtw88_tx_rc){r->ra.mac_id, r->ra.rate_id, r->ra.highest, r->ra.bw, r->ra.stbc, r->ra.ldpc};
    r->associated   = ok;
    r->rate_known   = false;
    r->highest_told = false;
    r->ra_reports   = 0;
    r->rate_changes = 0;

    if(!ok) trace(r, "the firmware was not told: data frames go at the layer's rates, without its RA");

    leave(r);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

/**
 * The rate data goes at: the one the firmware's last RA report told (rtw_fw_ra_report_iter()), or until one comes,
 * the highest the RA was given, which it starts from.
 */
static int wifi_get_rate(void *context, dos64_wifi_rate *rate)
{
    rtw88 *r = context;

    if(!r->associated) return -DOS64_E_NOT_READY;

    if(r->rate_known)
    {
        *rate = r->rate;
        return 0;
    }

    if(!rtw88_rate_info(r->ra.highest, r->ra.sgi, r->ra.bw, rate)) return -DOS64_E_NOT_READY;

    if(!r->highest_told)
    {
        char text[64];

        r->highest_told = true;
        rate_text(rate, r->ra.highest, text, sizeof(text));
        trace(r, "no RA report yet: the rate told is the highest the RA starts from, %s", text);
    }

    return 0;
}

/**
 * A Block Ack session of the layer's (D309), as rtw_ops_ampdu_action() takes mac80211's. The chip receives A-MPDUs and
 * answers them with Block Acks without being told of a session, and rtw88 leaves their order to mac80211: one to
 * receive in is only noted, and the layer puts its frames in order. One to send in has the QoS data frames of its TID
 * go with the descriptor's aggregation bits from then on (RTW_TXQ_AMPDU), for the chip to put those waiting in its
 * queue in an A-MPDU.
 */
static int wifi_block_ack(void *context, const dos64_wifi_block_ack *session)
{
    rtw88 *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    if(session->tid >= 8 || !r->associated || !(r->ra.wireless & (RTW88_WIRELESS_HT | RTW88_WIRELESS_VHT)))
        return -DOS64_E_NOT_SUPPORTED;

    uint8_t bit = (uint8_t)(1u << session->tid);

    switch(session->action)
    {
        case DOS64_WIFI_BA_RX_START:
            r->rx_ba |= bit;
            trace(r,
                  "Block Ack session of TID %u: A-MPDUs received, of up to %u frames from sequence number %u, which "
                  "the chip acknowledges",
                  session->tid, session->buffer, session->start);
            return 0;
        case DOS64_WIFI_BA_RX_STOP:
            r->rx_ba &= (uint8_t)~bit;
            trace(r, "Block Ack session of TID %u, A-MPDUs received, ended", session->tid);
            return 0;
        case DOS64_WIFI_BA_TX_START:
        {
            unsigned max = rtw88_tx_max_agg(r->ampdu, session->buffer);

            if(!max) return -DOS64_E_NOT_SUPPORTED;

            r->tx_ba_max[session->tid] = (uint8_t)max;
            r->tx_ba |= bit;
            trace(r,
                  "Block Ack session of TID %u: A-MPDUs sent, the access point's window %u frames, from sequence "
                  "number %u: MAX_AGG_NUM %u, least spacing %u, of A-MPDU parameters %02X",
                  session->tid, session->buffer, session->start, max, (r->ampdu >> 2) & 7u, r->ampdu);
            return 0;
        }
        case DOS64_WIFI_BA_TX_STOP:
            r->tx_ba &= (uint8_t)~bit;
            trace(r, "Block Ack session of TID %u, A-MPDUs sent, ended: %u frames sent for A-MPDUs so far",
                  session->tid, r->tx_aggregated);
            return 0;
        default:
            return -DOS64_E_NOT_SUPPORTED;
    }
}

/** The firmware's reports: its RA's of the rate it sends at (rtw_fw_c2h_cmd_handle()'s C2H_RA_RPT). */
static void c2h_received(void *context, const uint8_t *c2h, uint32_t length)
{
    rtw88          *r = context;
    rtw88_ra_report report;

    if(!rtw88_c2h_ra_report(c2h, length, r->ra.bw, &report))
    {
        if(r->c2h_other++ < FRAMES_SHOWN)
            trace(r, "firmware report %02X, sequence %u, %u bytes, not read", c2h[0], c2h[1], length);

        return;
    }

    r->ra_reports++;

    dos64_wifi_rate info;
    uint8_t         raw = (uint8_t)(report.rate | (report.sgi ? 0x80 : 0));

    if(report.mac_id != 0 || !r->associated || !rtw88_rate_info(report.rate, report.sgi, report.bw, &info)) return;

    bool changed = !r->rate_known || raw != r->rate_raw || info.flags != r->rate.flags;

    r->rate       = info;
    r->rate_raw   = raw;
    r->rate_known = true;

    if(changed && (r->rate_changes++ < RATES_SHOWN || r->rate_changes % 100 == 0))
    {
        char text[64];

        rate_text(&info, report.rate, text, sizeof(text));
        trace(r, "RA report %u: %s, ratio %u, change %u", r->ra_reports, text, report.ratio, r->rate_changes);
    }
}

static bool start_wifi(rtw88 *r)
{
    r->wifi.size          = sizeof(r->wifi);
    r->wifi.driver        = "RTW88";
    r->wifi.context       = r;
    r->wifi.channel_count = CHANNEL_COUNT;
    r->wifi.channels      = channels;
    r->wifi.set_channel   = wifi_set_channel;
    r->wifi.set_filter    = wifi_set_filter;
    r->wifi.transmit      = wifi_transmit;
    r->wifi.set_key       = wifi_set_key;
    r->wifi.delete_key    = wifi_delete_key;
    memcpy(r->wifi.mac, r->efuse.mac, 6);
    declare_wide(r);

    r->registered = true;

    int index = dos64k_wifi_register(&r->wifi);

    if(index < 0)
    {
        r->registered = false;
        say(r, "the kernel does not take it as a Wi-Fi device (error %d)", -index);
        return false;
    }

    say(r, "Wi-Fi device %s, 2.4 and 5 GHz; %u bulk OUT endpoints, management frames by %02X", r->wifi.name, r->ntx,
        r->out[rtw88_qsel_endpoint(&r->rqpn, RTW88_QSEL_MGMT)]);
    trace(r, "received so far: %u transfers, %u frames, %u reports; dropped %u with a bad FCS, %u invalid",
          r->stats.transfers, r->stats.frames, r->stats.c2h, r->stats.crc_errors, r->stats.invalid);
    trace(r, "data frames by the queues of their TID: best effort by bulk OUT endpoint %02X, voice by %02X",
          r->out[rtw88_qsel_endpoint(&r->rqpn, 0)], r->out[rtw88_qsel_endpoint(&r->rqpn, 6)]);
    return !r->failed;
}

/// The bring-up, in rtw_chip_info_setup() and rtw_core_start()'s order.

static bool bring_up(rtw88 *r, void *slot)
{
    r->sys_cfg1 = read32(r, REG_SYS_CFG1);

    if(r->failed)
    {
        say(r, "its registers cannot be read");
        return false;
    }

    rtw88_identify(r->sys_cfg1, &r->chip);

    trace(r, "SYS_CFG1 %08X, SYS_CFG2 %08X, cut %c, %s chip, %s", r->sys_cfg1, read32(r, REG_SYS_CFG2),
          'A' + r->chip.cut, r->chip.mp_chip ? "production" : "test", r->chip.two_path ? "2T2R" : "1T1R");

    if(r->chip.two_path)
    {
        say(r, "two RF paths: not an RTL8821C, which has one (SYS_CFG1 %08X)", r->sys_cfg1);
        return false;
    }

    if(!rtw88_fifo_layout(&r->fifo) || !rtw88_queues(r->ntx, &r->rqpn, &r->pages))
    {
        say(r, "%u bulk OUT endpoints: 2 to 4 are known", r->ntx);
        return false;
    }

    r->tx = dos64k_alloc(TX_SIZE);

    if(!r->tx)
    {
        say(r, "no memory for its transmit buffer");
        return false;
    }

    if(!power_on(r)) return false;

    // The firmware reports the hardware's features once it runs.
    write8(r, REG_C2HEVT, C2H_HW_FEATURE_DUMP);

    if(!read_efuse(r)) return false;

    const uint8_t *m = r->efuse.mac;

    say(r, "%s, Realtek RTL8821C cut %c, RFE option %u, address %02X:%02X:%02X:%02X:%02X:%02X", r->product,
        'A' + r->chip.cut, r->efuse.rfe_option, m[0], m[1], m[2], m[3], m[4], m[5]);

    if(!rtw88_rfe_supported(r->efuse.rfe_option))
    {
        say(r, "its RFE option %u is not one the driver knows", r->efuse.rfe_option);
        return false;
    }

    if(!load_firmware(r)) return false;

    hw_feature(r);

    if(!trx_cfg(r)) return false;

    mac_init(r);

    if(r->failed)
    {
        say(r, "the MAC cannot be set up");
        return false;
    }

    trace(r, "MAC set up: CR %08X, RCR %08X, RXDMA_MODE %02X, TXDMA_PQ_MAP %04X", read32(r, REG_CR), read32(r, REG_RCR),
          read8(r, REG_RXDMA_MODE), read16(r, REG_TXDMA_PQ_MAP));

    phy_set_param(r);
    coex_wifi_only(r);

    // The receive configuration (rtw_core_init()'s hal->rcr, with the VHT acknowledgements).
    r->rcr = BIT_APP_FCS | BIT_APP_MIC | BIT_APP_ICV | BIT_PKTCTL_DLEN | BIT_HTC_LOC_CTRL | BIT_APP_PHYSTS | BIT_AB |
             BIT_AM | BIT_APM | BIT_VHT_DACK;
    write32(r, REG_RCR, r->rcr);

    // Every multicast group passes the hash filter, whatever it holds after a reset: the stack sorts them out.
    write32(r, REG_MAR, ~0U);
    write32(r, REG_MAR + 4, ~0U);

    // The station's port 0 (rtw_ops_add_interface()): its address, no link, beacons' functions.
    for(int i = 0; i < 6; i++) write8(r, (uint16_t)(REG_MACID + i), m[i]);

    write32_mask(r, REG_CR, BIT_MASK_NETTYPE0, RTW_NET_NO_LINK);
    write8(r, REG_BCN_CTRL, BIT_EN_BCN_FUNCTION);
    security_off(r);

    if(r->failed)
    {
        say(r, "the baseband and RF cannot be set up");
        return false;
    }

    set_channel(r, 1);

    if(r->failed)
    {
        say(r, "it cannot be tuned");
        return false;
    }

    trace(r, "on channel 1: RF 18 %05X, RFECTL %08X, TXAGC %08X %08X %08X, CR %08X", rf_read(r, 0x18, RFREG_MASK),
          read32(r, REG_RFECTL), read32(r, 0x1D00), read32(r, 0x1D04), read32(r, 0x1D08), read32(r, REG_CR));

    if(!start_rx(r, slot)) return false;

    fw_info(r);
    return start_wifi(r);
}

/// The USB driver.

static const rtw88_id *find_id(uint16_t vendor, uint16_t product)
{
    for(const rtw88_id *i = ids; i->vendor; i++)
        if(i->vendor == vendor && i->product == product) return i;

    return NULL;
}

static bool rtw88_probe(void *context, dos64_usb_device *usb, const dos64_usb_interface *interface)
{
    (void)context;

    const rtw88_id *id = find_id(interface->vendor, interface->product);

    if(!id) return false;

    // The bulk IN endpoint the frames come in by, and the bulk OUT endpoints, up to 4, in the device's order.
    const dos64_usb_endpoint *in                = NULL;
    unsigned                  ntx               = 0;
    uint8_t                   out[4]            = {0};
    uint16_t                  out_max_packet[4] = {0};

    for(unsigned e = 0; e < interface->endpoint_count && e < 8; e++)
    {
        const dos64_usb_endpoint *ep = &interface->endpoints[e];

        if(ep->type != 2) continue;

        if(ep->address & 0x80)
        {
            if(!in) in = ep;
        }
        else if(ntx++ < 4)
        {
            out[ntx - 1]            = ep->address;
            out_max_packet[ntx - 1] = ep->max_packet;
        }
    }

    int slot = -1;

    for(int i = 0; i < DEVICES_MAX && slot < 0; i++)
        if(!devices[i]) slot = i;

    rtw88 *r = slot < 0 ? NULL : dos64k_alloc(sizeof(*r));

    if(!r)
    {
        dos64k_log("rtw88: %s: %s", interface->name, slot < 0 ? "too many adapters" : "no memory");
        return false;
    }

    r->usb                = usb;
    r->product            = id->name;
    r->ntx                = ntx;
    r->cam_pairwise_entry = -1;
    r->cam_pairwise       = -1;
    memcpy(r->out, out, sizeof(out));
    memcpy(r->out_max_packet, out_max_packet, sizeof(out_max_packet));

    for(size_t i = 0; i + 1 < sizeof(r->name) && interface->name[i]; i++) r->name[i] = interface->name[i];

    trace(r, "%04X:%04X, interface %u: %u endpoints, bulk IN %02X (%u bytes), %u bulk OUT %02X %02X %02X %02X",
          interface->vendor, interface->product, interface->number, interface->endpoint_count, in ? in->address : 0,
          in ? in->max_packet : 0, ntx, out[0], out[1], out[2], out[3]);

    if(!in || ntx < 2 || ntx > 4)
    {
        say(r, "%s: no bulk IN endpoint, or not 2 to 4 bulk OUT endpoints", id->name);
        dos64k_free(r);
        return false;
    }

    for(unsigned e = 0; e < interface->endpoint_count && e < 8; e++)
        if(interface->endpoints[e].type == 2 && !dos64k_usb_configure_endpoint(usb, &interface->endpoints[e]))
        {
            say(r, "its endpoint %02X cannot be set up", interface->endpoints[e].address);
            dos64k_free(r);
            return false;
        }

    r->in            = in->address;
    r->in_max_packet = in->max_packet;
    devices[slot]    = r;
    r->busy          = 1;

    // A device that does not come up stays the driver's, idle, until it is unplugged.
    if(!bring_up(r, (void *)&devices[slot]) && !r->dead)
    {
        r->listening = false;

        if(r->registered) dos64k_wifi_unregister(&r->wifi);

        r->registered = false;
        say(r, "not started: unplug it and plug it in again to try again");
    }

    leave(r);
    return true;
}

static void rtw88_disconnect(void *context, dos64_usb_device *usb)
{
    (void)context;

    for(int i = 0; i < DEVICES_MAX; i++)
    {
        rtw88 *r = devices[i];

        if(!r || r->usb != usb) continue;

        devices[i]   = NULL;
        r->gone      = true;
        r->listening = false;

        if(r->registered) dos64k_wifi_unregister(&r->wifi);

        r->registered = false;
        say(r, "unplugged; sent %u frames, %u failed; received %u frames, %u overruns", r->sent, r->send_failures,
            r->stats.frames, r->rx_overruns);

        r->dead = true;
        r->busy++;
        leave(r);
    }
}

static const dos64_usb_driver rtw88_driver = {
    .name       = "RTW88",
    .probe      = rtw88_probe,
    .disconnect = rtw88_disconnect,
};

/** Registers with the USB core and stays loaded: adapters are taken as they are plugged in, now or later. */
int DriverEntry(const dos64_driver_info *info)
{
    if(info->abi < 15)
    {
        dos64k_print("RTW88.SYS: needs a DOS64 kernel of driver ABI 15 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    int result = dos64k_usb_register(&rtw88_driver);

    if(result < 0) return result;

    if(!quiet) dos64k_print("RTW88.SYS: waiting for Realtek RTL8811CU and RTL8821CU USB Wi-Fi adapters");

    return 0;
}