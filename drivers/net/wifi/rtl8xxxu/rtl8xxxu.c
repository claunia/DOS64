// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2016 Nathanial Sloss <nathanialsloss@yahoo.com.au>
 * Copyright (c) 2016 Andriy Voskoboinyk <avos@FreeBSD.org>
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
 * @file rtl8xxxu.c
 * @brief RTL8XXXU.SYS: Realtek's RTL8188CUS, RTL8192CU and RTL8188EUS USB Wi-Fi adapters, Wi-Fi devices of the
 * kernel's 802.11 layer.
 *
 * Ported from OpenBSD's urtwn(4) and rtwn (if_urtwn.c 1.115, rtwn.c 1.63, r92creg.h 1.32, ISC license, by Damien
 * Bergamini, Kevin Lo, Stefan Sperling and Nathanial Sloss), with what OpenBSD's rtwn lacks of 802.11n from FreeBSD's
 * rtwn (ISC license, by Andriy Voskoboinyk), to DOS64's driver interface, for the RTL8188C, RTL8192C
 * and RTL8188E on USB only: the chip's identification, its EFUSE ROM, powering it on, the LLT, DMA, MAC, baseband and
 * RF set-up, the 8051's firmware from linux-firmware, the receive filter, EDCA, the CAM, IQ and LC calibration, the PA
 * bias, and setting a 20 MHz channel are rtwn's and urtwn's, in the order rtwn_init() runs them, and sending a
 * management frame is urtwn_tx()'s (tx.c). The RTL8188E, which its USB IDs tell, takes the branches rtwn and urtwn
 * have for it: its power-on (urtwn_r88e_power_on()), its ROM (rtwn_r88e_read_rom()), its firmware, rtl8188eufw.bin,
 * and its 8051's reset (rtwn_r88e_fw_reset()), its pages, interrupts and aggregation, its MAC, baseband and RF
 * programs, its crystal, its transmit power (rtwn_r88e_get_txpower()) and channel, its signal, and its transmit
 * descriptor; its interrupt endpoint is not used, as urtwn does not. Linux's rtl8xxxu and rtlwifi are GPL-2.0-only,
 * and were not used.
 *
 * Once brought up, each adapter is a Wi-Fi device of the kernel's 802.11 layer (driver ABI 15, D289, D291): the layer
 * scans with it and joins networks, tuning its channels, setting its receive filter, every frame or a joined network's
 * as rtwn_newstate()'s RUN state sets it, and sending frames through it; the driver hands it every frame received. The
 * bulk IN endpoint is listened to from the start, each transfer copied into a ring in the interrupt and its frames
 * taken out in deferred work (rx.c). A frame sent goes in one bulk OUT transfer, after its descriptor: a unicast data
 * frame by the best effort queue's endpoint at the rate the layer gives, any other by the management queue's (tx.c).
 * The CCMP keys the layer agrees go in the CAM (cam.c), as urtwn_set_key() has rtwn_set_key() put them, D298: the chip
 * encrypts the protected data frames sent, their descriptor's CIPHER saying AES, and decrypts the data frames received,
 * which go to the layer without their MIC (rx.c); management frames, protected or not, go and come as they are, for
 * the layer's CCMP. Each step of the bring-up is logged, with the registers that tell how it went, so that the log of
 * one run shows where it stops; so are the first frames received and sent, the keys put in the CAM, by entry, ID and
 * kind, never their bytes, and the first frames the chip decrypted and passed encrypted.
 *
 * 802.11n (D297): the device declares its HT capabilities, QoS and rate control (ht.c). Once associated, set_peer
 * tells it of the access point, and the rate adaptation is set up for it as rtwn_ra_init() does: on the RTL8188C and
 * RTL8192C, the firmware's, by its MACID_CONFIG commands (rtwn_r92c_ra_init()) with the MCS and the short guard
 * interval as FreeBSD's r92c_init_ra() adds them, after FreeBSD's media status, and told the average signal every 2
 * seconds (rtwn_calib()); on the RTL8188E, which has none in its firmware, urtwn's AMRR in the driver, from the chip's
 * reports of frames sent, every 2 seconds (urtwn_calib_cb()). The slot, and with QoS the network's EDCA parameters,
 * are set as rtwn_updateslot() and rtwn_updateedca() set them; data frames go by their TID's queue and endpoint.
 *
 * Block Ack sessions (D309): the chip receives A-MPDUs and answers each with a Block Ack itself, as it does under
 * FreeBSD's rtwn, which tells it nothing of a session; the driver hands their frames on as they come, with the access
 * point's Block Ack Requests, the one kind of control frame a network's filter lets in (rtwn_run()'s RXFLTMAP1), and
 * the layer puts them in order. In a session the layer set up to send in, the frames of its TID go with the
 * descriptor's aggregation bits, as FreeBSD's r92c_fill_tx_desc() sets them (tx.c), and the chip sends those that wait
 * in its queue in one A-MPDU; the handshakes' frames are kept out of them.
 *
 * Protection (D310): a data frame to the access point goes after an RTS or a CTS to itself when the network's HT
 * Operation or ERP element, as set_peer gave them, ask for it, as FreeBSD's r92c_tx_protection() sets the descriptor
 * (tx.c), and with the short preamble at CCK's rates when the network has it, the chip's own answers too
 * (rtwn_set_ack_preamble()).
 *
 * Left out: the RTL8188F, RTL8192E and RTL8723A, the PCI chips, WEP and TKIP keys, TSF synchronization and power
 * saving, the LEDs, the periodic temperature calibration, and powering the chip off when the driver lets it go.
 */

#include <dos64/driver.h>
#include <drvargs/drvargs.h>
#include <stdarg.h>
#include <string.h>

#include "rtl8xxxu.h"
#include "tables.h"

#define DEVICES_MAX  4
#define RX_RING      (1024 * 1024)  ///< The bytes of transfers received that wait to be taken apart.
#define RX_SIZE      16384          ///< urtwn's URTWN_RXBUFSZ.
#define RX_SIZE_USB1 4096  ///< What a full-speed controller can listen with: without the chip's aggregation then.
#define FIRMWARE_MAX (64 * 1024)
#define FRAMES_SHOWN 8                                ///< The first frames received go in the log.
#define ERRORS_SHOWN 8                                ///< And the first transfers that fail.
#define SENT_SHOWN   32                               ///< And the first frames sent.
#define TX_SIZE      (RTL8XXXU_TX_DESCRIPTOR + 2346)  ///< A descriptor and the longest 802.11 frame.
#define TX_TIMEOUT   1000                             ///< Milliseconds a frame sent may take.
#define CAM_TRIES    10                               ///< CAMCMD's reads before a CAM write is taken as timed out.
#define CCMP_MIC     8                                ///< The MIC's bytes the chip leaves after a frame it decrypted.
#define KEYS_SHOWN   8                                ///< Frames decrypted, passed encrypted, dropped, logged.
#define STATS_EVERY  15                               ///< Rate adaptation periods between the counters in the log.
#define CALIB_MS     2000                             ///< urtwn_next_calib()'s period: the rate adaptation's.
#define RATES_SHOWN  32                               ///< The rate changes logged, then one in a hundred.
#define QOS_SHOWN    8                                ///< And the first QoS data frames sent.
#define FW_TRIES     100                              ///< HMETFR's reads before a mailbox is taken as busy.

/// The chips' vendor request, to read and write registers.
#define R92C_REQ_REGS          0x05
#define UT_WRITE_VENDOR_DEVICE 0x40
#define UT_READ_VENDOR_DEVICE  0xC0

/// The transmit and receive buffers' pages (if_urtwn.c).
#define R92C_HQ_NPAGES       12
#define R92C_LQ_NPAGES       2
#define R92C_NQ_NPAGES       2
#define R92C_TXPKTBUF_COUNT  256
#define R92C_TX_PAGE_COUNT   248
#define R92C_MAX_RX_DMA_SIZE 0x2800
#define R88E_HQ_NPAGES       0
#define R88E_LQ_NPAGES       9
#define R88E_NQ_NPAGES       0
#define R88E_TXPKTBUF_COUNT  177
#define R88E_TX_PAGE_COUNT   168
#define R88E_MAX_RX_DMA_SIZE 0x2400

/// 802.11's times, in microseconds: the long slot, and SIFS.
#define DUR_DS_SLOT 20
#define DUR_DS_SIFS 10

/** A device the driver takes, by its USB IDs, with OpenBSD's name for it (usbdevs) and its chip. */
typedef struct
{
    uint16_t    vendor, product;
    const char *name;
    uint32_t    chip;  ///< URTWN_DEV_8192CU()'s and URTWN_DEV_8188EU()'s RTL8XXXU_CHIP_* flags.
} rtl8xxxu_id;

/// The chips urtwn_devs tells: an RTL8188C or RTL8192C, which their registers tell apart, or an RTL8188E.
#define USB_92C (RTL8XXXU_CHIP_92C | RTL8XXXU_CHIP_88C)
#define USB_88E RTL8XXXU_CHIP_88E

/** OpenBSD's urtwn_devs of the RTL8188C, RTL8192C and RTL8188E, whose IDs are those of OpenBSD's usbdevs. */
static const rtl8xxxu_id ids[] = {
    {0x07B8, 0x8188, "AboCom RTL8188CU", USB_92C},
    {0x07B8, 0x8189, "AboCom RTL8188CU", USB_92C},
    {0x07B8, 0x8178, "AboCom RTL8192CU", USB_92C},
    {0x0B05, 0x17AB, "ASUS RTL8192CU", USB_92C},
    {0x0B05, 0x17BA, "ASUS RTL8192CU", USB_92C},
    {0x0B05, 0x17C0, "ASUS RTL8192CU", USB_92C},
    {0x13D3, 0x3358, "AzureWave RTL8188CE", USB_92C},
    {0x13D3, 0x3359, "AzureWave RTL8188CE", USB_92C},
    {0x13D3, 0x3357, "AzureWave RTL8188CU", USB_92C},
    {0x050D, 0x2103, "Belkin F7D2102", USB_92C},
    {0x050D, 0x1004, "Belkin F9L1004V1", USB_92C},
    {0x050D, 0x1102, "Belkin RTL8188CU", USB_92C},
    {0x050D, 0x11F2, "Belkin RTL8188CUS", USB_92C},
    {0x050D, 0x2102, "Belkin RTL8192CU", USB_92C},
    {0x050D, 0x21F2, "Belkin RTL8192CU", USB_92C},
    {0x04F2, 0xAFF7, "Chicony RTL8188CUS", USB_92C},
    {0x04F2, 0xAFF8, "Chicony RTL8188CUS", USB_92C},
    {0x04F2, 0xAFF9, "Chicony RTL8188CUS", USB_92C},
    {0x04F2, 0xAFFA, "Chicony RTL8188CUS", USB_92C},
    {0x04F2, 0xAFFB, "Chicony RTL8188CUS", USB_92C},
    {0x04F2, 0xAFFC, "Chicony RTL8188CUS", USB_92C},
    {0xCDAB, 0x8010, "Compare RTL8192CU", USB_92C},
    {0x07AA, 0x0056, "Corega RTL8192CU", USB_92C},
    {0x2001, 0x330D, "D-Link DWA-131 rev B", USB_92C},
    {0x2001, 0x3308, "D-Link RTL8188CU", USB_92C},
    {0x2001, 0x3307, "D-Link RTL8192CU", USB_92C},
    {0x2001, 0x3309, "D-Link RTL8192CU", USB_92C},
    {0x2001, 0x330A, "D-Link RTL8192CU", USB_92C},
    {0x2001, 0x330B, "D-Link RTL8192CU", USB_92C},
    {0x7392, 0x7811, "Edimax EW-7811Un", USB_92C},
    {0x7392, 0x7822, "Edimax RTL8192CU", USB_92C},
    {0x4855, 0x0090, "FeiXun RTL8188CU", USB_92C},
    {0x4855, 0x0091, "FeiXun RTL8192CU", USB_92C},
    {0x06F8, 0xE033, "Guillemot HWNUP-150", USB_92C},
    {0x06F8, 0xE035, "Guillemot RTL8192CU", USB_92C},
    {0x0E66, 0x0019, "Hawking RTL8192CU", USB_92C},
    {0x0E66, 0x0020, "Hawking RTL8192CU", USB_92C},
    {0x103C, 0x1629, "HP RTL8188CU", USB_92C},
    {0x04BB, 0x094C, "I-O DATA WN-G150UM", USB_92C},
    {0x04BB, 0x0950, "I-O DATA RTL8192CU", USB_92C},
    {0x0846, 0xF001, "Netgear N300MA", USB_92C},
    {0x0846, 0x9041, "Netgear WNA1000M", USB_92C},
    {0x0846, 0x9043, "Netgear WNA1000Mv2", USB_92C},
    {0x0846, 0x9021, "Netgear RTL8192CU", USB_92C},
    {0x9846, 0x9041, "Netgear RTL8188CU", USB_92C},
    {0x4856, 0x0091, "NetweeN RTL8192CU", USB_92C},
    {0x0EB0, 0x9071, "NovaTech RTL8188CU", USB_92C},
    {0x2019, 0xAB2A, "Planex RTL8188CU", USB_92C},
    {0x2019, 0xED17, "Planex RTL8188CU", USB_92C},
    {0x2019, 0x4902, "Planex RTL8188CU", USB_92C},
    {0x2019, 0xAB2E, "Planex RTL8188CU", USB_92C},
    {0x2019, 0x1201, "Planex RTL8188CUS", USB_92C},
    {0x2019, 0xAB2B, "Planex RTL8192CU", USB_92C},
    {0x0BDA, 0x8170, "Realtek RTL8188CE", USB_92C},
    {0x0BDA, 0x817E, "Realtek RTL8188CE", USB_92C},
    {0x0BDA, 0x018A, "Realtek RTL8188CTV", USB_92C},
    {0x0BDA, 0x8176, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x817A, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x817B, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x8191, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x5088, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x819A, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x8754, "Realtek RTL8188CU", USB_92C},
    {0x0BDA, 0x818A, "Realtek RTL8188CUS", USB_92C},
    {0x0BDA, 0x817D, "Realtek RTL8188RU", USB_92C},
    {0x0BDA, 0x317F, "Realtek RTL8188RU", USB_92C},
    {0x0BDA, 0x817F, "Realtek RTL8188RU", USB_92C},
    {0x0BDA, 0x8177, "Realtek RTL8191CU", USB_92C},
    {0x0BDA, 0x817C, "Realtek RTL8192CE", USB_92C},
    {0x0BDA, 0x8186, "Realtek RTL8192CE", USB_92C},
    {0x0BDA, 0x8178, "Realtek RTL8192CU", USB_92C},
    {0x0DF6, 0x0052, "Sitecom RTL8188CU", USB_92C},
    {0x0DF6, 0x005C, "Sitecom RTL8188CU", USB_92C},
    {0x0DF6, 0x0061, "Sitecom RTL8192CU", USB_92C},
    {0x0DF6, 0x0070, "Sitecom RTL8192CU", USB_92C},
    {0x0DF6, 0x0077, "Sitecom WLA-2100 v2", USB_92C},
    {0x2357, 0x0100, "TP-Link RTL8192CU", USB_92C},
    {0x20F4, 0x648B, "TRENDnet RTL8188CU", USB_92C},
    {0x20F4, 0x624D, "TRENDnet RTL8192CU", USB_92C},
    {0x0586, 0x341F, "ZyXEL RTL8192CU", USB_92C},
    // The RTL8188E's: TP-Link's TL-WN725N is Realtek's 0BDA:8179.
    {0x0BDA, 0x8179, "Realtek RTL8188EU", USB_88E},
    {0x0BDA, 0x0179, "Realtek RTL8188ETV", USB_88E},
    {0x07B8, 0x8179, "AboCom RTL8188EU", USB_88E},
    {0x0B05, 0x18F0, "ASUS RTL8188EUS", USB_88E},
    {0x2001, 0x331B, "D-Link DWA-121 rev B1", USB_88E},
    {0x2001, 0x3310, "D-Link DWA-123 rev D1", USB_88E},
    {0x2001, 0x330F, "D-Link DWA-125 rev D1", USB_88E},
    {0x7392, 0xB811, "Edimax EW-7811Un V2", USB_88E},
    {0x056E, 0x4008, "Elecom WDC-150SU2M", USB_88E},
    {0x2C4E, 0x0102, "Mercusys MW150US V2", USB_88E},
    {0x2357, 0x010C, "TP-Link RTL8188EUS", USB_88E},
    {0},
};

/// The IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, ids);

typedef struct
{
    dos64_usb_device *usb;
    char              name[24];
    const char       *product;
    uint32_t          usb_chip;  ///< The RTL8XXXU_CHIP_* flags of its USB IDs.
    uint32_t          chip;      ///< RTL8XXXU_CHIP_*.
    uint8_t           cut;
    uint8_t           board_type, regulatory, pa_setting;
    uint8_t           crystal_cap;  ///< The RTL8188E's.
    unsigned          ntxchains, nrxchains;
    unsigned          ntx;  ///< Bulk OUT endpoints: the transmit queues' mapping depends on it.
    bool              cck_high_power;
    uint32_t          rf_chnlbw[R92C_MAX_CHAINS];
    struct r92c_rom   rom;
    struct r88e_rom   rom88e;  ///< The RTL8188E's, instead.
    uint8_t           mac[6];
    uint8_t           in;
    uint8_t           out[3];  ///< The bulk OUT endpoints, as the device lists them: by priority, the highest first.
    uint16_t          out_max_packet[3];
    uint8_t           channel;

    // Failures: a transfer that did not go through, and the device gone.
    bool     failed;
    unsigned errors;
    bool     gone;
    unsigned busy;  ///< Deferred work using the device: it is freed when the last ends.
    bool     dead;  ///< Unplugged: freed once not busy.

    // Receiving: each bulk IN transfer, copied in the interrupt, taken apart in deferred work.
    uint8_t          *rx;
    uint32_t          rx_size;  ///< The longest transfer listened for.
    rtl8xxxu_ring     rx_ring;
    volatile bool     rx_queued;
    volatile uint32_t rx_overruns;
    bool              listening;
    rtl8xxxu_rx_stats stats;
    uint32_t          calibrations, stats_logged;  ///< The timer's ticks, and the frames received as last logged.
    unsigned          frames_shown;

    // The kernel's 802.11 layer: the device it drives, and the frames it sends.
    dos64_wifi_device wifi;
    bool              registered;
    uint8_t          *tx;
    bool              sending;
    uint32_t          sent, send_failures;

    // The CCMP keys in the CAM: the pairwise key's ID, -1 for none, and the group keys' by their ID; what came of them.
    int      cam_pairwise;
    uint8_t  cam_groups;
    uint32_t rx_decrypted, rx_encrypted, rx_key_drops, tx_encrypted;

    // The access point set_peer told of, and the rate adaptation for it: the RTL8188C and RTL8192C's firmware's, told
    // the average signal every 2 seconds; the RTL8188E's AMRR, from its reports of frames sent, every 2 seconds.
    void         *slot;
    unsigned      fwcur;  ///< The firmware's next mailbox.
    bool          linked;
    rtl8xxxu_link link;
    rtl8xxxu_amrr amrr;
    uint32_t      amrr_acked, amrr_retried;  ///< The reports' counts AMRR last took.
    int           avg_pwdb;
    int           heard_dbm;  ///< The signal of the last frame heard, the access point's as a network is joined.
    bool          heard;
    int           timer;
    uint32_t      rate_changes, qos_sent;
    uint32_t      protection_updates;  ///< update_peer's since set_peer (D317).
    unsigned      ht_frames_shown;

    // The Block Ack sessions block_ack told of (D309): the TIDs whose frames go in A-MPDUs, a bit each, with the
    // descriptor's MAX_AGG of each; those A-MPDUs come in; and what came of them.
    uint8_t  tx_ba, rx_ba;
    uint8_t  tx_ba_max[8];
    uint32_t tx_aggregated, rx_bars;
    uint32_t tx_protected;  ///< Data frames sent after an RTS or a CTS to itself (D310).
} rtl8xxxu;

/// The devices, by slot: a listen's and deferred work's context is its slot, which empties as it goes.
static rtl8xxxu *volatile devices[DEVICES_MAX];

static bool quiet;

/** A line in the log. */
static void trace(const rtl8xxxu *r, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void trace(const rtl8xxxu *r, const char *format, ...)
{
    char    line[200];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    dos64k_log("rtl8xxxu: %s: %s", r->name, line);
}

/** A line on the console, unless /Q, and in the log. */
static void say(const rtl8xxxu *r, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(const rtl8xxxu *r, const char *format, ...)
{
    char    line[200];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    if(quiet)
        dos64k_log("rtl8xxxu: %s: %s", r->name, line);
    else
        dos64k_print("RTL8XXXU.SYS: %s: %s", r->name, line);
}

/**
 * Waits @p us microseconds, as OpenBSD's DELAY(). Each register access is a control transfer, which takes longer than
 * the shortest waits, so those under 100 microseconds are left to the transfers; the others take whole milliseconds.
 */
static void delay_us(uint32_t us)
{
    if(us >= 100) dos64k_sleep((us + 999) / 1000);
}

/// Registers, through the vendor request: urtwn_write_region_1() and urtwn_read_region_1(), and their kin.

static void transfer_failed(rtl8xxxu *r, const char *what, uint16_t address, int got)
{
    if(r->errors++ < ERRORS_SHOWN) trace(r, "%s register %03X failed (%d)", what, address, got);

    r->failed = true;
}

/// Tries of a register's transfer: the chip may not answer for a moment, as while its 8051 starts again.
#define REGISTER_TRIES 3

static bool write_region(rtl8xxxu *r, uint16_t address, const void *data, uint16_t length)
{
    int got = -1;

    for(int tries = 0; tries < REGISTER_TRIES && !r->gone && got != length; tries++)
    {
        if(tries) dos64k_sleep(10);

        got = dos64k_usb_control(r->usb, UT_WRITE_VENDOR_DEVICE, R92C_REQ_REGS, address, 0, (void *)data, length);
    }

    if(got == length) return true;

    transfer_failed(r, "writing", address, got);
    return false;
}

static bool read_region(rtl8xxxu *r, uint16_t address, void *data, uint16_t length)
{
    int got = -1;

    for(int tries = 0; tries < REGISTER_TRIES && !r->gone && got != length; tries++)
    {
        if(tries) dos64k_sleep(10);

        got = dos64k_usb_control(r->usb, UT_READ_VENDOR_DEVICE, R92C_REQ_REGS, address, 0, data, length);
    }

    if(got == length) return true;

    transfer_failed(r, "reading", address, got);
    return false;
}

static void write_1(rtl8xxxu *r, uint16_t address, uint8_t value) { write_region(r, address, &value, 1); }

static void write_2(rtl8xxxu *r, uint16_t address, uint16_t value)
{
    uint8_t b[2] = {(uint8_t)value, (uint8_t)(value >> 8)};

    write_region(r, address, b, 2);
}

static void write_4(rtl8xxxu *r, uint16_t address, uint32_t value)
{
    uint8_t b[4] = {(uint8_t)value, (uint8_t)(value >> 8), (uint8_t)(value >> 16), (uint8_t)(value >> 24)};

    write_region(r, address, b, 4);
}

static uint8_t read_1(rtl8xxxu *r, uint16_t address)
{
    uint8_t b;

    return read_region(r, address, &b, 1) ? b : 0xFF;
}

static uint16_t read_2(rtl8xxxu *r, uint16_t address)
{
    uint8_t b[2];

    return read_region(r, address, b, 2) ? (uint16_t)(b[0] | b[1] << 8) : 0xFFFF;
}

static uint32_t read_4(rtl8xxxu *r, uint16_t address)
{
    uint8_t b[4];

    if(!read_region(r, address, b, 4)) return 0xFFFFFFFF;

    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

/// The baseband's registers are 32-bit MAC registers.
#define bb_write write_4
#define bb_read  read_4

/// The RF's registers, through the baseband (rtwn_rf_write(), rtwn_rf_read()).

static void rf_write(rtl8xxxu *r, unsigned chain, uint16_t address, uint32_t value)
{
    // The RTL8188E's address field is wider.
    uint32_t param_addr =
        r->chip & RTL8XXXU_CHIP_88E ? SM(R88E_LSSI_PARAM_ADDR, address) : SM(R92C_LSSI_PARAM_ADDR, address);

    bb_write(r, R92C_LSSI_PARAM(chain), param_addr | SM(R92C_LSSI_PARAM_DATA, value));
    delay_us(1);
}

static uint32_t rf_read(rtl8xxxu *r, unsigned chain, uint8_t address)
{
    uint32_t reg[R92C_MAX_CHAINS], value;

    reg[0] = bb_read(r, R92C_HSSI_PARAM2(0));

    if(chain != 0) reg[chain] = bb_read(r, R92C_HSSI_PARAM2(chain));

    bb_write(r, R92C_HSSI_PARAM2(0), reg[0] & ~R92C_HSSI_PARAM2_READ_EDGE);
    delay_us(1000);

    bb_write(r, R92C_HSSI_PARAM2(chain),
             RW(reg[chain], R92C_HSSI_PARAM2_READ_ADDR, address) | R92C_HSSI_PARAM2_READ_EDGE);
    delay_us(1000);

    // The RTL8188E reads without the last edge.
    if(!(r->chip & RTL8XXXU_CHIP_88E))
    {
        bb_write(r, R92C_HSSI_PARAM2(0), reg[0] | R92C_HSSI_PARAM2_READ_EDGE);
        delay_us(1000);
    }

    if(bb_read(r, R92C_HSSI_PARAM1(chain)) & R92C_HSSI_PARAM1_PI)
        value = bb_read(r, R92C_HSPI_READBACK(chain));
    else
        value = bb_read(r, R92C_LSSI_READBACK(chain));

    return MS(value, R92C_LSSI_READBACK_DATA);
}

/// The EFUSE ROM (rtwn_efuse_read_1(), rtwn_efuse_switch_power(), rtwn_efuse_read(), rtwn_r92c_read_rom(),
/// rtwn_r88e_read_rom()).

static uint8_t efuse_read_1(void *context, uint16_t address)
{
    rtl8xxxu *r   = context;
    uint32_t  reg = read_4(r, R92C_EFUSE_CTRL);

    reg = RW(reg, R92C_EFUSE_CTRL_ADDR, address);
    reg &= ~R92C_EFUSE_CTRL_VALID;
    write_4(r, R92C_EFUSE_CTRL, reg);

    // Wait for the read to complete.
    for(int tries = 0; tries < 100 && !r->failed; tries++)
    {
        reg = read_4(r, R92C_EFUSE_CTRL);

        if(reg & R92C_EFUSE_CTRL_VALID) return (uint8_t)MS(reg, R92C_EFUSE_CTRL_DATA);

        delay_us(5);
    }

    trace(r, "the EFUSE's byte %03X cannot be read", address);
    return 0xFF;
}

static void efuse_switch_power(rtl8xxxu *r)
{
    uint16_t reg = read_2(r, R92C_SYS_ISO_CTRL);

    if(!(reg & R92C_SYS_ISO_CTRL_PWC_EV12V)) write_2(r, R92C_SYS_ISO_CTRL, reg | R92C_SYS_ISO_CTRL_PWC_EV12V);

    reg = read_2(r, R92C_SYS_FUNC_EN);

    if(!(reg & R92C_SYS_FUNC_EN_ELDR)) write_2(r, R92C_SYS_FUNC_EN, reg | R92C_SYS_FUNC_EN_ELDR);

    reg = read_2(r, R92C_SYS_CLKR);

    if((reg & (R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M)) != (R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M))
        write_2(r, R92C_SYS_CLKR, reg | R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_ANA8M);
}

/** The RTL8188E's ROM: its own layout, in an EFUSE of 256 bytes with extended headers, opened to be read. */
static bool read_rom_88e(rtl8xxxu *r)
{
    write_1(r, R92C_EFUSE_ACCESS, R92C_EFUSE_ACCESS_ON);
    efuse_switch_power(r);

    unsigned used =
        rtl8xxxu_efuse_decode(efuse_read_1, r, (uint8_t *)&r->rom88e, sizeof(r->rom88e), RTL8XXXU_EFUSE_88E, true);

    write_1(r, R92C_EFUSE_ACCESS, R92C_EFUSE_ACCESS_OFF);

    const struct r88e_rom *rom = &r->rom88e;

    r->crystal_cap = rom->xtal;
    r->regulatory  = rtl8xxxu_r88e_regulatory(rom);
    memcpy(r->mac, rom->macaddr, 6);

    const uint8_t *m = r->mac;

    trace(r,
          "EFUSE: %u bytes used, ROM ID %04X, crystal %02X, regulatory %u, channel plan %02X, thermal meter %02X, "
          "EEPROM version %u, customer %02X, board options %02X",
          used, rom->id, rom->xtal, r->regulatory, rom->channel_plan, rom->thermal_meter, rom->version,
          rom->customer_id, rom->rf_board_opt);
    trace(r, "EFUSE: address %02X:%02X:%02X:%02X:%02X:%02X, USB %04X:%04X, USB options %02X", m[0], m[1], m[2], m[3],
          m[4], m[5], rom->vid, rom->pid, rom->usb_opt);
    trace(r, "EFUSE: CCK power %u %u %u %u %u %u, HT40 power %u %u %u %u %u, HT20/OFDM differences %02X",
          rom->txpwr.cck_tx_pwr[0], rom->txpwr.cck_tx_pwr[1], rom->txpwr.cck_tx_pwr[2], rom->txpwr.cck_tx_pwr[3],
          rom->txpwr.cck_tx_pwr[4], rom->txpwr.cck_tx_pwr[5], rom->txpwr.ht40_tx_pwr[0], rom->txpwr.ht40_tx_pwr[1],
          rom->txpwr.ht40_tx_pwr[2], rom->txpwr.ht40_tx_pwr[3], rom->txpwr.ht40_tx_pwr[4],
          rom->txpwr.ht20_ofdm_tx_pwr_diff);

    return !r->failed;
}

static bool read_rom(rtl8xxxu *r)
{
    if(r->chip & RTL8XXXU_CHIP_88E) return read_rom_88e(r);

    efuse_switch_power(r);

    unsigned used =
        rtl8xxxu_efuse_decode(efuse_read_1, r, (uint8_t *)&r->rom, sizeof(r->rom), RTL8XXXU_EFUSE_92C, false);

    // Weird, but what the vendor's driver does, says OpenBSD.
    r->pa_setting = efuse_read_1(r, 0x1FA);
    r->board_type = rtl8xxxu_board_type(&r->rom);
    r->regulatory = rtl8xxxu_regulatory(&r->rom);
    memcpy(r->mac, r->rom.macaddr, 6);

    const uint8_t *m = r->rom.macaddr;

    trace(r, "EFUSE: %u bytes used, ROM ID %04X, board type %u, regulatory %u, PA setting %02X, EEPROM version %u",
          used, r->rom.id, r->board_type, r->regulatory, r->pa_setting, r->rom.version);
    trace(r, "EFUSE: address %02X:%02X:%02X:%02X:%02X:%02X, USB %04X:%04X, CCK power %u %u %u, HT40 power %u %u %u",
          m[0], m[1], m[2], m[3], m[4], m[5], r->rom.vid, r->rom.pid, r->rom.cck_tx_pwr[0][0], r->rom.cck_tx_pwr[0][1],
          r->rom.cck_tx_pwr[0][2], r->rom.ht40_1s_tx_pwr[0][0], r->rom.ht40_1s_tx_pwr[0][1],
          r->rom.ht40_1s_tx_pwr[0][2]);

    return !r->failed;
}

/// Powering on and off (urtwn_r92c_power_on(), urtwn_r88e_power_on(), urtwn_r92c_power_off(), rtwn_r92c_fw_reset(),
/// rtwn_r88e_fw_reset()).

/** Resets the RTL8188E's 8051: its MCU's IO wrapper and the CPU held in reset, then let go. */
static void fw_reset_88e(rtl8xxxu *r)
{
    write_1(r, R92C_RSV_CTRL, read_1(r, R92C_RSV_CTRL) & ~R92C_RSV_CTRL_WLOCK_00);
    write_2(r, R92C_RSV_CTRL, read_2(r, R92C_RSV_CTRL) & ~R88E_RSV_CTRL_MCU_RST);
    write_2(r, R92C_SYS_FUNC_EN, read_2(r, R92C_SYS_FUNC_EN) & ~R92C_SYS_FUNC_EN_CPUEN);

    write_1(r, R92C_RSV_CTRL, read_1(r, R92C_RSV_CTRL) & ~R92C_RSV_CTRL_WLOCK_00);
    write_2(r, R92C_RSV_CTRL, read_2(r, R92C_RSV_CTRL) | R88E_RSV_CTRL_MCU_RST);
    write_2(r, R92C_SYS_FUNC_EN, read_2(r, R92C_SYS_FUNC_EN) | R92C_SYS_FUNC_EN_CPUEN);

    trace(r, "8051 reset: RSV_CTRL %04X, SYS_FUNC_EN %04X", read_2(r, R92C_RSV_CTRL), read_2(r, R92C_SYS_FUNC_EN));
}

static void fw_reset(rtl8xxxu *r)
{
    uint16_t reg = 0;

    if(r->chip & RTL8XXXU_CHIP_88E)
    {
        fw_reset_88e(r);
        return;
    }

    // Tell the 8051 to reset itself, and wait until it has.
    write_1(r, R92C_HMETFR + 3, 0x20);

    for(int tries = 0; tries < 100 && !r->failed; tries++)
    {
        reg = read_2(r, R92C_SYS_FUNC_EN);

        if(!(reg & R92C_SYS_FUNC_EN_CPUEN)) return;

        delay_us(50);
    }

    // Force its reset.
    trace(r, "the 8051 does not reset itself: forced");
    write_2(r, R92C_SYS_FUNC_EN, reg & ~R92C_SYS_FUNC_EN_CPUEN);
}

/** Powers the RTL8188E on, as urtwn_r88e_power_on() does; each wait's polls go in the log. */
static bool power_on_88e(rtl8xxxu *r)
{
    int tries;

    trace(r, "power on: APS_FSMCO %08X, SYS_FUNC_EN %04X, SYS_ISO_CTRL %04X, RSV_CTRL %04X before",
          read_4(r, R92C_APS_FSMCO), read_2(r, R92C_SYS_FUNC_EN), read_2(r, R92C_SYS_ISO_CTRL),
          read_2(r, R92C_RSV_CTRL));

    // Wait for the power ready bit.
    for(tries = 0; tries < 5000 && !r->failed; tries++)
    {
        if(read_4(r, R92C_APS_FSMCO) & R92C_APS_FSMCO_SUS_HOST) break;

        delay_us(10);
    }

    if(tries == 5000 || r->failed)
    {
        say(r, "the chip does not power up (APS_FSMCO %08X)", read_4(r, R92C_APS_FSMCO));
        return false;
    }

    trace(r, "power ready after %d polls: APS_FSMCO %08X", tries + 1, read_4(r, R92C_APS_FSMCO));

    // Reset the baseband.
    write_1(r, R92C_SYS_FUNC_EN,
            read_1(r, R92C_SYS_FUNC_EN) & ~(R92C_SYS_FUNC_EN_BBRSTB | R92C_SYS_FUNC_EN_BB_GLB_RST));

    write_1(r, R92C_AFE_XTAL_CTRL + 2, read_1(r, R92C_AFE_XTAL_CTRL + 2) | 0x80);

    // Disable HWPDN; disable WL suspend.
    write_2(r, R92C_APS_FSMCO, read_2(r, R92C_APS_FSMCO) & ~R92C_APS_FSMCO_APDM_HPDN);
    write_2(r, R92C_APS_FSMCO, read_2(r, R92C_APS_FSMCO) & ~(R92C_APS_FSMCO_AFSM_HSUS | R92C_APS_FSMCO_AFSM_PCIE));

    // Auto enable WLAN.
    write_2(r, R92C_APS_FSMCO, read_2(r, R92C_APS_FSMCO) | R92C_APS_FSMCO_APFM_ONMAC);

    for(tries = 0; tries < 5000 && !r->failed; tries++)
    {
        if(!(read_2(r, R92C_APS_FSMCO) & R92C_APS_FSMCO_APFM_ONMAC)) break;

        delay_us(10);
    }

    if(tries == 5000 || r->failed)
    {
        say(r, "the MAC does not turn on (APS_FSMCO %08X)", read_4(r, R92C_APS_FSMCO));
        return false;
    }

    trace(r, "MAC on after %d polls: APS_FSMCO %08X", tries + 1, read_4(r, R92C_APS_FSMCO));

    // Enable LDO normal mode.
    write_1(r, R92C_LPLDO_CTRL, read_1(r, R92C_LPLDO_CTRL) & ~0x10);

    // Enable the MAC's DMA, WMAC, schedule and security blocks: the MAC's transmitter and receiver come after the RF.
    write_2(r, R92C_CR, 0);

    uint32_t reg = read_2(r, R92C_CR);

    reg |= R92C_CR_HCI_TXDMA_EN | R92C_CR_HCI_RXDMA_EN | R92C_CR_TXDMA_EN | R92C_CR_RXDMA_EN | R92C_CR_PROTOCOL_EN |
           R92C_CR_SCHEDULE_EN | R92C_CR_ENSEC | R92C_CR_CALTMR_EN;
    write_2(r, R92C_CR, (uint16_t)reg);

    trace(r, "powered on: APS_FSMCO %08X, SYS_FUNC_EN %04X, CR %04X, LPLDO_CTRL %02X", read_4(r, R92C_APS_FSMCO),
          read_2(r, R92C_SYS_FUNC_EN), read_2(r, R92C_CR), read_1(r, R92C_LPLDO_CTRL));
    return !r->failed;
}

static bool power_on(rtl8xxxu *r)
{
    int tries;

    if(r->chip & RTL8XXXU_CHIP_88E) return power_on_88e(r);

    // Wait for the autoload done bit.
    for(tries = 0; tries < 1000 && !r->failed; tries++)
    {
        if(read_1(r, R92C_APS_FSMCO) & R92C_APS_FSMCO_PFM_ALDN) break;

        delay_us(5);
    }

    if(tries == 1000 || r->failed)
    {
        say(r, "the chip does not finish its autoload (APS_FSMCO %08X)", read_4(r, R92C_APS_FSMCO));
        return false;
    }

    // Unlock the ISO, clock and power control registers; move SPS into PWM mode.
    write_1(r, R92C_RSV_CTRL, 0);
    write_1(r, R92C_SPS0_CTRL, 0x2B);
    delay_us(100);

    uint32_t reg = read_1(r, R92C_LDOV12D_CTRL);

    if(!(reg & R92C_LDOV12D_CTRL_LDV12_EN))
    {
        write_1(r, R92C_LDOV12D_CTRL, (uint8_t)(reg | R92C_LDOV12D_CTRL_LDV12_EN));
        delay_us(100);
        write_1(r, R92C_SYS_ISO_CTRL, read_1(r, R92C_SYS_ISO_CTRL) & ~R92C_SYS_ISO_CTRL_MD2PP);
    }

    // Auto enable WLAN.
    write_2(r, R92C_APS_FSMCO, read_2(r, R92C_APS_FSMCO) | R92C_APS_FSMCO_APFM_ONMAC);

    for(tries = 0; tries < 1000 && !r->failed; tries++)
    {
        if(!(read_2(r, R92C_APS_FSMCO) & R92C_APS_FSMCO_APFM_ONMAC)) break;

        delay_us(5);
    }

    if(tries == 1000 || r->failed)
    {
        say(r, "the MAC does not turn on (APS_FSMCO %08X)", read_4(r, R92C_APS_FSMCO));
        return false;
    }

    // Enable the radio, GPIO and LED functions; release the RF's digital isolation.
    write_2(r, R92C_APS_FSMCO, R92C_APS_FSMCO_AFSM_HSUS | R92C_APS_FSMCO_PDN_EN | R92C_APS_FSMCO_PFM_ALDN);
    write_2(r, R92C_SYS_ISO_CTRL, read_2(r, R92C_SYS_ISO_CTRL) & ~R92C_SYS_ISO_CTRL_DIOR);

    // Initialize the MAC.
    write_1(r, R92C_APSD_CTRL, read_1(r, R92C_APSD_CTRL) & ~R92C_APSD_CTRL_OFF);

    for(tries = 0; tries < 1000 && !r->failed; tries++)
    {
        if(!(read_1(r, R92C_APSD_CTRL) & R92C_APSD_CTRL_OFF_STATUS)) break;

        delay_us(50);
    }

    if(tries == 1000 || r->failed)
    {
        say(r, "the MAC does not initialize (APSD_CTRL %02X)", read_1(r, R92C_APSD_CTRL));
        return false;
    }

    // Enable the MAC's DMA, WMAC, schedule and security blocks.
    reg = read_2(r, R92C_CR);
    reg |= R92C_CR_HCI_TXDMA_EN | R92C_CR_HCI_RXDMA_EN | R92C_CR_TXDMA_EN | R92C_CR_RXDMA_EN | R92C_CR_PROTOCOL_EN |
           R92C_CR_SCHEDULE_EN | R92C_CR_MACTXEN | R92C_CR_MACRXEN | R92C_CR_ENSEC;
    write_2(r, R92C_CR, (uint16_t)reg);

    write_1(r, 0xFE10, 0x19);

    trace(r, "powered on: APS_FSMCO %08X, SYS_FUNC_EN %04X, CR %04X", read_4(r, R92C_APS_FSMCO),
          read_2(r, R92C_SYS_FUNC_EN), read_2(r, R92C_CR));
    return !r->failed;
}

/** Powers the chip off, as OpenBSD does when it stops it, so that a chip left running starts as after a replug. */
static void power_off(rtl8xxxu *r)
{
    uint32_t reg;

    // Block all transmit queues; disable the RF.
    write_1(r, R92C_TXPAUSE, R92C_TXPAUSE_ALL);
    rf_write(r, 0, 0, 0);

    write_1(r, R92C_APSD_CTRL, R92C_APSD_CTRL_OFF);

    // Reset the baseband's state machine.
    write_1(r, R92C_SYS_FUNC_EN, R92C_SYS_FUNC_EN_USBD | R92C_SYS_FUNC_EN_USBA | R92C_SYS_FUNC_EN_BB_GLB_RST);
    write_1(r, R92C_SYS_FUNC_EN, R92C_SYS_FUNC_EN_USBD | R92C_SYS_FUNC_EN_USBA);

    // Reset the digital sequence: the MCU's ready status, and the 8051 when it runs the firmware from RAM.
    if(read_1(r, R92C_MCUFWDL) & R92C_MCUFWDL_RDY)
    {
        write_1(r, R92C_MCUFWDL, 0);
        fw_reset(r);
    }

    // Reset the MAC and enable the 8051.
    write_1(r, R92C_SYS_FUNC_EN + 1, (R92C_SYS_FUNC_EN_CPUEN | R92C_SYS_FUNC_EN_ELDR | R92C_SYS_FUNC_EN_HWPDN) >> 8);

    write_1(r, R92C_MCUFWDL, 0);

    // Disable the MAC's clock and the AFE's PLL; gate the AFE's digital clock; isolate the digital part to PON.
    write_2(r, R92C_SYS_CLKR,
            R92C_SYS_CLKR_ANAD16V_EN | R92C_SYS_CLKR_ANA8M | R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_80M_SSC_DIS |
                R92C_SYS_CLKR_SYS_EN | R92C_SYS_CLKR_RING_EN | 0x4000);
    write_1(r, R92C_AFE_PLL_CTRL, 0x80);
    write_2(r, R92C_AFE_XTAL_CTRL, 0x880F);
    write_1(r, R92C_SYS_ISO_CTRL,
            R92C_SYS_ISO_CTRL_MD2PP | R92C_SYS_ISO_CTRL_PA2PCIE | R92C_SYS_ISO_CTRL_PD2CORE | R92C_SYS_ISO_CTRL_IP2MAC |
                R92C_SYS_ISO_CTRL_DIOP | R92C_SYS_ISO_CTRL_DIOE);

    // Pull the GPIO pins to a balanced level: GPIO 0 to 7, then 8 to 10; disable LEDs 0 and 1.
    write_2(r, R92C_GPIO_PIN_CTRL + 2, 0x0000);
    reg = read_4(r, R92C_GPIO_PIN_CTRL) & ~0x0000FF00u;
    reg |= ((reg << 8) & 0x0000FF00) | 0x00FF0000;
    write_4(r, R92C_GPIO_PIN_CTRL, reg);

    write_1(r, R92C_MAC_PINMUX_CFG, 0x00);
    reg = read_2(r, R92C_GPIO_IO_SEL) & ~0x00F0u;
    reg |= ((reg & 0x000F) << 4) | 0x0780;
    write_2(r, R92C_GPIO_IO_SEL, (uint16_t)reg);

    write_2(r, R92C_LEDCFG0, 0x8080);

    // Disable the ELDR clock; isolate ELDR to PON.
    write_2(r, R92C_SYS_CLKR,
            R92C_SYS_CLKR_ANAD16V_EN | R92C_SYS_CLKR_ANA8M | R92C_SYS_CLKR_LOADER_EN | R92C_SYS_CLKR_80M_SSC_DIS |
                R92C_SYS_CLKR_SYS_EN | R92C_SYS_CLKR_RING_EN | 0x4000);
    write_1(r, R92C_SYS_ISO_CTRL + 1, (R92C_SYS_ISO_CTRL_DIOR | R92C_SYS_ISO_CTRL_PWC_EV12V) >> 8);

    // Disable the analog sequence: A15 power, the digital core's power; enter PFM mode; USB suspend; lock.
    write_1(r, R92C_LDOA15_CTRL, R92C_LDOA15_CTRL_OBUF);
    write_1(r, R92C_LDOV12D_CTRL, read_1(r, R92C_LDOV12D_CTRL) & ~R92C_LDOV12D_CTRL_LDV12_EN);
    write_1(r, R92C_SPS0_CTRL, 0x23);
    write_2(r, R92C_APS_FSMCO, R92C_APS_FSMCO_APDM_HOST | R92C_APS_FSMCO_AFSM_HSUS | R92C_APS_FSMCO_PFM_ALDN);
    write_1(r, R92C_RSV_CTRL, 0x0E);
}

/// DMA (urtwn_llt_write(), urtwn_llt_init(), urtwn_dma_init(), urtwn_aggr_init()).

static bool llt_write(rtl8xxxu *r, uint32_t address, uint32_t data)
{
    write_4(r, R92C_LLT_INIT,
            SM(R92C_LLT_INIT_OP, R92C_LLT_INIT_OP_WRITE) | SM(R92C_LLT_INIT_ADDR, address) |
                SM(R92C_LLT_INIT_DATA, data));

    // Wait for the write to complete.
    for(int tries = 0; tries < 20 && !r->failed; tries++)
    {
        if(MS(read_4(r, R92C_LLT_INIT), R92C_LLT_INIT_OP) == R92C_LLT_INIT_OP_NO_ACTIVE) return true;

        delay_us(5);
    }

    return false;
}

static bool llt_init(rtl8xxxu *r, unsigned page_count, unsigned pktbuf_count)
{
    unsigned i;

    // Reserve pages [0; page_count]; 0xFF ends the list.
    for(i = 0; i < page_count; i++)
        if(!llt_write(r, i, i + 1)) return false;

    if(!llt_write(r, i, 0xFF)) return false;

    // Pages [page_count + 1; pktbuf_count - 1] are a ring, the last pointing back to the first.
    for(++i; i < pktbuf_count - 1; i++)
        if(!llt_write(r, i, i + 1)) return false;

    return llt_write(r, i, page_count + 1);
}

static bool dma_init(rtl8xxxu *r)
{
    bool     r88e    = (r->chip & RTL8XXXU_CHIP_88E) != 0;
    unsigned hqpages = r88e ? R88E_HQ_NPAGES : R92C_HQ_NPAGES;
    unsigned lqpages = r88e ? R88E_LQ_NPAGES : R92C_LQ_NPAGES;
    unsigned nqpages = r88e ? R88E_NQ_NPAGES : R92C_NQ_NPAGES;
    unsigned pagecnt = r88e ? R88E_TX_PAGE_COUNT : R92C_TX_PAGE_COUNT, boundary = pagecnt + 1;
    uint16_t dmasize = r88e ? R88E_MAX_RX_DMA_SIZE : R92C_MAX_RX_DMA_SIZE;
    bool     hashq = false, hasnq = false, haslq = false;

    if(!llt_init(r, pagecnt, r88e ? R88E_TXPKTBUF_COUNT : R92C_TXPKTBUF_COUNT))
    {
        say(r, "the LLT cannot be written (LLT_INIT %08X)", read_4(r, R92C_LLT_INIT));
        return false;
    }

    // The transmit queues each bulk OUT endpoint takes.
    switch(r->ntx)
    {
        case 3:
            haslq = true;
            pagecnt -= lqpages;
            // Fall through.
        case 2:
            hasnq = true;
            pagecnt -= nqpages;
            // Fall through.
        case 1:
            hashq = true;
            pagecnt -= hqpages;
            break;
    }

    // The pages of the normal, public, high and low priority queues.
    write_1(r, R92C_RQPN_NPQ, (uint8_t)(hasnq ? nqpages : 0));
    write_4(r, R92C_RQPN,
            SM(R92C_RQPN_PUBQ, pagecnt) | SM(R92C_RQPN_HPQ, hashq ? hqpages : 0) |
                SM(R92C_RQPN_LPQ, haslq ? lqpages : 0) | R92C_RQPN_LD);

    write_1(r, R92C_TXPKTBUF_BCNQ_BDNY, (uint8_t)boundary);
    write_1(r, R92C_TXPKTBUF_MGQ_BDNY, (uint8_t)boundary);
    write_1(r, R92C_TXPKTBUF_WMAC_LBK_BF_HD, (uint8_t)boundary);
    write_1(r, R92C_TRXFF_BNDY, (uint8_t)boundary);
    write_1(r, R92C_TDECTRL + 1, (uint8_t)boundary);

    // The queues' mapping to the USB endpoints.
    uint32_t reg = read_2(r, R92C_TRXDMA_CTRL) & ~R92C_TRXDMA_CTRL_QMAP_M;

    if(haslq)
        reg |= R92C_TRXDMA_CTRL_QMAP_3EP;
    else if(hashq)
        reg |= hasnq ? R92C_TRXDMA_CTRL_QMAP_HQ_NQ : R92C_TRXDMA_CTRL_QMAP_HQ;

    write_2(r, R92C_TRXDMA_CTRL, (uint16_t)reg);

    // The transmit and receive buffers' boundary, and their pages of 128 bytes.
    write_2(r, R92C_TRXFF_BNDY + 2, (uint16_t)(dmasize - 1));
    write_1(r, R92C_PBP, SM(R92C_PBP_PSRX, R92C_PBP_128) | SM(R92C_PBP_PSTX, R92C_PBP_128));

    trace(r, "DMA: %u bulk OUT endpoints, RQPN %08X, TRXDMA_CTRL %04X", r->ntx, read_4(r, R92C_RQPN),
          read_2(r, R92C_TRXDMA_CTRL));
    return !r->failed;
}

static void aggr_init(rtl8xxxu *r)
{
    bool r88e = (r->chip & RTL8XXXU_CHIP_88E) != 0;

    // Transmit aggregation: 6 descriptors, 1 for the RTL8188E.
    write_4(r, R92C_TDECTRL, RW(read_4(r, R92C_TDECTRL), R92C_TDECTRL_BLK_DESC_NUM, r88e ? 1 : 6));

    // Receive aggregation: up to 48 pages, or 4 units of time, which the RTL8188E takes beside the pages.
    write_1(r, R92C_TRXDMA_CTRL, read_1(r, R92C_TRXDMA_CTRL) | R92C_TRXDMA_CTRL_RXDMA_AGG_EN);
    write_1(r, R92C_RXDMA_AGG_PG_TH, 48);
    write_1(r, r88e ? R92C_RXDMA_AGG_PG_TH + 1 : R92C_USB_DMA_AGG_TO, 4);

    // Drop an incorrect bulk OUT.
    write_4(r, R92C_TXDMA_OFFSET_CHK, read_4(r, R92C_TXDMA_OFFSET_CHK) | R92C_TXDMA_OFFSET_CHK_DROP_DATA_EN);
}

/// The MAC (rtwn_set_nettype(), rtwn_rxfilter_init(), rtwn_updateedca(), rtwn_edca_init(),
/// rtwn_rate_fallback_init(), urtwn_mac_init(), rtwn_cam_init()).

static void rxfilter_init(rtl8xxxu *r)
{
    write_4(r, R92C_RCR,
            R92C_RCR_AAP | R92C_RCR_APM | R92C_RCR_AM | R92C_RCR_AB | R92C_RCR_APP_ICV | R92C_RCR_AMF |
                R92C_RCR_HTC_LOC_CTRL | R92C_RCR_APP_MIC | R92C_RCR_APP_PHYSTS);

    // Every multicast frame, every management frame, no control frame, every data frame.
    write_4(r, R92C_MAR + 0, 0xFFFFFFFF);
    write_4(r, R92C_MAR + 4, 0xFFFFFFFF);
    write_2(r, R92C_RXFLTMAP0, 0xFFFF);
    write_2(r, R92C_RXFLTMAP1, 0x0000);
    write_2(r, R92C_RXFLTMAP2, 0xFFFF);
}

static void edca_init(rtl8xxxu *r)
{
    // 802.11's default EDCA parameters for 802.11g: ECWmin, ECWmax, AIFSN, TXOP limit, for BE, BK, VI and VO.
    static const struct
    {
        uint16_t reg;
        uint8_t  ecwmin, ecwmax, aifsn;
        uint16_t txop;
    } ac[] = {
        {R92C_EDCA_BE_PARAM, 4, 10, 3,  0},
        {R92C_EDCA_BK_PARAM, 4, 10, 7,  0},
        {R92C_EDCA_VI_PARAM, 3,  4, 2, 94},
        {R92C_EDCA_VO_PARAM, 2,  3, 2, 47},
    };

    // SIFS: 16 microseconds for OFDM, 10 for CCK.
    write_2(r, R92C_SPEC_SIFS, 0x100A);
    write_2(r, R92C_MAC_SPEC_SIFS, 0x100A);
    write_2(r, R92C_SIFS_CCK, 0x100A);
    write_2(r, R92C_SIFS_OFDM, 0x100A);
    write_2(r, R92C_RESP_SIFS_CCK, 0x100A);
    write_2(r, R92C_RESP_SIFS_OFDM, 0x100A);

    // AIFS[AC] = AIFSN[AC] * aSlotTime + aSIFSTime, with the long slot.
    for(unsigned i = 0; i < sizeof(ac) / sizeof(ac[0]); i++)
        write_4(r, ac[i].reg,
                SM(R92C_EDCA_PARAM_TXOP, ac[i].txop) | SM(R92C_EDCA_PARAM_ECWMIN, ac[i].ecwmin) |
                    SM(R92C_EDCA_PARAM_ECWMAX, ac[i].ecwmax) |
                    SM(R92C_EDCA_PARAM_AIFS, ac[i].aifsn * DUR_DS_SLOT + DUR_DS_SIFS));

    // Hardware admission control, mandatory for no queue.
    write_1(r, R92C_ACMHWCTRL, R92C_ACMHW_HWEN);

    uint32_t seed;

    dos64k_random(&seed, sizeof(seed));
    write_4(r, R92C_EDCA_RANDOM_GEN, seed);
}

static void mac_init(rtl8xxxu *r)
{
    size_t                    count;
    const rtl8xxxu_mac_value *mac = rtl8xxxu_mac_program(r->chip, &count);

    for(size_t i = 0; i < count; i++) write_1(r, mac[i].reg, mac[i].val);

    if(r->chip & RTL8XXXU_CHIP_88E) write_1(r, R92C_MAX_AGGR_NUM, 0x07);

    trace(r, "MAC: %zu registers written", count);
}

/// The 8051's firmware (urtwn_fw_loadpage(), rtwn_load_firmware()).

static bool fw_loadpage(rtl8xxxu *r, unsigned page, const uint8_t *data, size_t length)
{
    write_4(r, R92C_MCUFWDL, RW(read_4(r, R92C_MCUFWDL), R92C_MCUFWDL_PAGE, page));

    for(uint16_t at = R92C_FW_START_ADDR; length > 0 && !r->failed;)
    {
        // 196 bytes at a time, then 4, then 1.
        size_t n = length > 196 ? 196 : length > 4 ? 4 : 1;

        if(!write_region(r, at, data, (uint16_t)n)) return false;

        at += (uint16_t)n;
        data += n;
        length -= n;
    }

    return !r->failed;
}

static bool load_firmware(rtl8xxxu *r)
{
    const char *file  = rtl8xxxu_firmware_file(r->chip, r->cut);
    size_t      size  = 0;
    int         error = 0;
    uint8_t    *image = dos64k_read_file(file, FIRMWARE_MAX, &size, &error);

    // An RTL8188C or RTL8192C falls back on TSMC's; the RTL8188E has one file.
    if(!image && file != rtl8xxxu_firmware_fallback && !(r->chip & RTL8XXXU_CHIP_88E))
    {
        trace(r, "\\DOS64\\%s cannot be read (%d): the TSMC chips' firmware is tried", file, error);
        file  = rtl8xxxu_firmware_fallback;
        image = dos64k_read_file(file, FIRMWARE_MAX, &size, &error);
    }

    if(!image)
    {
        say(r, "its firmware, \\DOS64\\%s, cannot be read (error %d)", file, -error);
        return false;
    }

    rtl8xxxu_firmware fw;
    bool              ok = false;
    uint32_t          reg;
    int               tries;

    if(!rtl8xxxu_firmware_parse(image, size, &fw))
    {
        say(r, "its firmware, \\DOS64\\%s, is too short (%zu bytes)", file, size);
        goto done;
    }

    if(fw.header)
        trace(r, "firmware \\DOS64\\%s: signature %04X, version %u.%u, built %02X-%02X %02X:%02X, %zu bytes", file,
              fw.signature, fw.version, fw.subversion, fw.month, fw.date, fw.hour, fw.minute, fw.length);
    else
        trace(r, "firmware \\DOS64\\%s: no header, %zu bytes", file, fw.length);

    // A file of another chip's, which the chip would not run, is said in the log, and loaded all the same.
    if(fw.header && (fw.signature >> 4 == 0x88E) != ((r->chip & RTL8XXXU_CHIP_88E) != 0))
        trace(r, "the firmware's signature %04X is not the RTL%s's", fw.signature,
              rtl8xxxu_chip_name(r->chip, r->board_type));

    trace(r, "MCUFWDL %08X before the download", read_4(r, R92C_MCUFWDL));

    // A program running from RAM is stopped first.
    if(read_1(r, R92C_MCUFWDL) & R92C_MCUFWDL_RAM_DL_SEL)
    {
        write_1(r, R92C_MCUFWDL, 0);
        fw_reset(r);
    }

    // Enable the download; reset its checksum.
    write_1(r, R92C_MCUFWDL, read_1(r, R92C_MCUFWDL) | R92C_MCUFWDL_EN);
    write_4(r, R92C_MCUFWDL, read_4(r, R92C_MCUFWDL) & ~R92C_MCUFWDL_ROM_DLEN);
    write_1(r, R92C_MCUFWDL, read_1(r, R92C_MCUFWDL) | R92C_MCUFWDL_CHKSUM_RPT);
    delay_us(50);

    const uint8_t *code   = fw.code;
    size_t         length = fw.length;

    for(unsigned page = 0; length > 0; page++)
    {
        size_t n = length > R92C_FW_PAGE_SIZE ? R92C_FW_PAGE_SIZE : length;

        if(!fw_loadpage(r, page, code, n))
        {
            say(r, "the firmware's page %u cannot be written", page);
            goto done;
        }

        code += n;
        length -= n;
    }

    // Wait for the checksum's report.
    for(tries = 0; tries < 1000 && !r->failed; tries++)
    {
        if(read_4(r, R92C_MCUFWDL) & R92C_MCUFWDL_CHKSUM_RPT) break;

        delay_us(5);
    }

    if(tries == 1000 || r->failed)
    {
        say(r, "no checksum report after the firmware's download (MCUFWDL %08X)", read_4(r, R92C_MCUFWDL));
        goto done;
    }

    // Disable the download; the byte reserved for the firmware's extension.
    write_1(r, R92C_MCUFWDL, read_1(r, R92C_MCUFWDL) & ~R92C_MCUFWDL_EN);
    write_1(r, R92C_MCUFWDL + 1, 0);

    reg = read_4(r, R92C_MCUFWDL);
    reg = (reg & ~R92C_MCUFWDL_WINTINI_RDY) | R92C_MCUFWDL_RDY;
    write_4(r, R92C_MCUFWDL, reg);

    // Restart the 8051: the RTL8188E's by resetting it.
    if(r->chip & RTL8XXXU_CHIP_88E)
        fw_reset(r);
    else
    {
        uint16_t func = read_2(r, R92C_SYS_FUNC_EN);

        write_2(r, R92C_SYS_FUNC_EN, func & ~R92C_SYS_FUNC_EN_CPUEN);
        write_2(r, R92C_SYS_FUNC_EN, func | R92C_SYS_FUNC_EN_CPUEN);
    }

    // Wait for the firmware to be ready.
    for(tries = 0; tries < 1000 && !r->failed; tries++)
    {
        if(read_4(r, R92C_MCUFWDL) & R92C_MCUFWDL_WINTINI_RDY) break;

        delay_us(10);
    }

    reg = read_4(r, R92C_MCUFWDL);

    if(tries == 1000 || r->failed)
    {
        say(r, "the firmware does not become ready (MCUFWDL %08X)", reg);
        goto done;
    }

    trace(r, "firmware ready after %d polls: MCUFWDL %08X", tries + 1, reg);

    if(fw.header)
        say(r, "firmware %u.%u loaded from \\DOS64\\%s", fw.version, fw.subversion, file);
    else
        say(r, "firmware loaded from \\DOS64\\%s", file);

    ok = true;

done:
    dos64k_free(image);
    return ok;
}

/// The baseband and the RF (urtwn_bb_init(), rtwn_rf_init(), rtwn_pa_bias_init()).

static void bb_init(rtl8xxxu *r)
{
    const rtl8xxxu_bb_prog *prog;
    uint32_t                reg;
    bool                    r88e = (r->chip & RTL8XXXU_CHIP_88E) != 0;

    // Enable the baseband and the RF.
    write_2(r, R92C_SYS_FUNC_EN,
            read_2(r, R92C_SYS_FUNC_EN) | R92C_SYS_FUNC_EN_BBRSTB | R92C_SYS_FUNC_EN_BB_GLB_RST |
                R92C_SYS_FUNC_EN_DIO_RF);

    if(!r88e) write_2(r, R92C_AFE_PLL_CTRL, 0xDB83);

    write_1(r, R92C_RF_CTRL, R92C_RF_CTRL_EN | R92C_RF_CTRL_RSTB | R92C_RF_CTRL_SDMRSTB);
    write_1(r, R92C_SYS_FUNC_EN,
            R92C_SYS_FUNC_EN_USBA | R92C_SYS_FUNC_EN_USBD | R92C_SYS_FUNC_EN_BB_GLB_RST | R92C_SYS_FUNC_EN_BBRSTB);

    if(!r88e)
    {
        write_1(r, R92C_LDOHCI12_CTRL, 0x0F);
        write_1(r, 0x15, 0xE9);
        write_1(r, R92C_AFE_XTAL_CTRL + 1, 0x80);
    }

    // The baseband's program, by the chip and the board's type.
    prog = rtl8xxxu_bb_program(r->chip, r->board_type);

    for(size_t i = 0; i < prog->count && !r->failed; i++)
    {
        bb_write(r, prog->regs[i], prog->vals[i]);
        delay_us(1);
    }

    if(r->chip & RTL8XXXU_CHIP_92C_1T2R)
    {
        // An RTL8192C with one transmit chain.
        reg = bb_read(r, R92C_FPGA0_TXINFO);
        bb_write(r, R92C_FPGA0_TXINFO, (reg & ~0x00000003u) | 0x2);

        reg = bb_read(r, R92C_FPGA1_TXINFO);
        bb_write(r, R92C_FPGA1_TXINFO, (reg & ~0x00300033u) | 0x00200022);

        reg = bb_read(r, R92C_CCK0_AFESETTING);
        bb_write(r, R92C_CCK0_AFESETTING, (reg & ~0xFF000000u) | 0x45u << 24);

        reg = bb_read(r, R92C_OFDM0_TRXPATHENA);
        bb_write(r, R92C_OFDM0_TRXPATHENA, (reg & ~0x000000FFu) | 0x23);

        reg = bb_read(r, R92C_OFDM0_AGCPARAM1);
        bb_write(r, R92C_OFDM0_AGCPARAM1, (reg & ~0x00000030u) | 1 << 4);

        static const uint16_t more[] = {0xE74, 0xE78, 0xE7C, 0xE80, 0xE88};

        for(unsigned i = 0; i < sizeof(more) / sizeof(more[0]); i++)
        {
            reg = bb_read(r, more[i]);
            bb_write(r, more[i], (reg & ~0x0C000000u) | 2u << 26);
        }
    }

    // The AGC's values.
    for(size_t i = 0; i < prog->agccount && !r->failed; i++)
    {
        bb_write(r, R92C_OFDM0_AGCRSSITABLE, prog->agcvals[i]);
        delay_us(1);
    }

    if(r88e)
    {
        // The RTL8188E's AGC core, and its crystal's capacitance from the ROM.
        bb_write(r, R92C_OFDM0_AGCCORE1(0), 0x69553422);
        delay_us(1);
        bb_write(r, R92C_OFDM0_AGCCORE1(0), 0x69553420);
        delay_us(1);

        uint32_t xtal = r->crystal_cap & 0x3F;

        bb_write(r, R92C_AFE_XTAL_CTRL, RW(bb_read(r, R92C_AFE_XTAL_CTRL), R92C_AFE_XTAL_CTRL_ADDR, xtal | xtal << 6));
        trace(r, "crystal capacitance %02X: AFE_XTAL_CTRL %08X", xtal, bb_read(r, R92C_AFE_XTAL_CTRL));
    }

    r->cck_high_power = (bb_read(r, R92C_HSSI_PARAM2(0)) & R92C_HSSI_PARAM2_CCK_HIPWR) != 0;

    trace(r, "baseband: %zu registers and %zu AGC values written, CCK high power %s, FPGA0_RFMOD %08X", prog->count,
          prog->agccount, r->cck_high_power ? "on" : "off", bb_read(r, R92C_FPGA0_RFMOD));
}

static void rf_init(rtl8xxxu *r)
{
    // The RF's program, by the chip and the board's type.
    const rtl8xxxu_rf_prog *prog = rtl8xxxu_rf_program(r->chip, r->board_type);

    for(unsigned i = 0; i < r->nrxchains && !r->failed; i++)
    {
        // Save the RF_ENV control type.
        unsigned idx = i / 2, off = (i % 2) * 16;
        uint32_t reg  = bb_read(r, R92C_FPGA0_RFIFACESW(idx));
        uint32_t type = (reg >> off) & 0x10;

        // Set RF_ENV enable, then its output high.
        bb_write(r, R92C_FPGA0_RFIFACEOE(i), bb_read(r, R92C_FPGA0_RFIFACEOE(i)) | 0x100000);
        delay_us(50);
        bb_write(r, R92C_FPGA0_RFIFACEOE(i), bb_read(r, R92C_FPGA0_RFIFACEOE(i)) | 0x10);
        delay_us(50);

        // The RF registers' address and data lengths.
        bb_write(r, R92C_HSSI_PARAM2(i), bb_read(r, R92C_HSSI_PARAM2(i)) & ~R92C_HSSI_PARAM2_ADDR_LENGTH);
        delay_us(50);
        bb_write(r, R92C_HSSI_PARAM2(i), bb_read(r, R92C_HSSI_PARAM2(i)) & ~R92C_HSSI_PARAM2_DATA_LENGTH);
        delay_us(50);

        // The chain's values; registers 0xF9 to 0xFE are waits.
        for(size_t j = 0; j < prog[i].count && !r->failed; j++)
        {
            switch(prog[i].regs[j])
            {
                case 0xFE:
                case 0xFFE:
                    delay_us(50000);
                    continue;
                case 0xFD:
                    delay_us(5000);
                    continue;
                case 0xFC:
                    delay_us(1000);
                    continue;
                case 0xFB:
                    delay_us(50);
                    continue;
                case 0xFA:
                    delay_us(5);
                    continue;
                case 0xF9:
                    delay_us(1);
                    continue;
            }

            rf_write(r, i, prog[i].regs[j], prog[i].vals[j]);
            delay_us(5);
        }

        // Restore the RF_ENV control type, as rtwn_rf_init() does.
        reg = bb_read(r, R92C_FPGA0_RFIFACESW(idx));
        reg &= ~(0x10u << off) | (type << off);
        bb_write(r, R92C_FPGA0_RFIFACESW(idx), reg);

        // Keep the RF's CHNLBW register.
        r->rf_chnlbw[i] = rf_read(r, i, R92C_RF_CHNLBW);
        trace(r, "RF chain %u: %zu values written, CHNLBW %05X", i, prog[i].count, r->rf_chnlbw[i]);
    }

    // UMC's A cut of the RTL8188C.
    if((r->chip & (RTL8XXXU_CHIP_UMC_A_CUT | RTL8XXXU_CHIP_92C)) == RTL8XXXU_CHIP_UMC_A_CUT)
    {
        rf_write(r, 0, R92C_RF_RX_G1, 0x30255);
        rf_write(r, 0, R92C_RF_RX_G2, 0x50A00);
    }
}

static void pa_bias_init(rtl8xxxu *r)
{
    for(unsigned i = 0; i < r->nrxchains; i++)
    {
        if(r->pa_setting & (1u << i)) continue;

        rf_write(r, i, R92C_RF_IPA, 0x0F406);
        rf_write(r, i, R92C_RF_IPA, 0x4F406);
        rf_write(r, i, R92C_RF_IPA, 0x8F406);
        rf_write(r, i, R92C_RF_IPA, 0xCF406);
    }

    if(!(r->pa_setting & 0x10)) write_1(r, 0x16, (read_1(r, 0x16) & ~0xF0) | 0x90);
}

/// Calibration (rtwn_iq_calib_chain(), rtwn_iq_calib_run(), rtwn_iq_calib_compare_results(),
/// rtwn_iq_calib_write_results(), rtwn_iq_calib(), rtwn_lc_calib()), for the RTL8192C.

/** The registers to save and restore during IQ calibration. */
typedef struct
{
    uint32_t adda[16];
    uint8_t  txpause, bcn_ctrl, bcn_ctrl1;
    uint32_t gpio_muxcfg;
    uint32_t ofdm0_trxpathena, ofdm0_trmuxpar;
    uint32_t fpga0_rfifacesw0, fpga0_rfifacesw1, fpga0_rfifaceoe0, fpga0_rfifaceoe1;
    uint32_t config_ant_a, config_ant_b;
    uint32_t cck0_afesetting;
} iq_cal_regs;

/** One IQ calibration of @p chain: 0 when transmitting failed, 1 when receiving did, 3 when both went well. */
static int iq_calib_chain(rtl8xxxu *r, unsigned chain, uint16_t tx[2], uint16_t rx[2])
{
    static const uint32_t tone[] = {0x10008C1F, 0x10008C1F, 0x82140102, 0x28160202, 0x10008C22};
    unsigned              offset = chain * 0x20;

    if(chain == 0)
    {
        // The IQ calibration's settings for chain 0.
        bb_write(r, R92C_TX_IQK_TONE_A, tone[0]);
        bb_write(r, R92C_RX_IQK_TONE_B, tone[1]);
        bb_write(r, R92C_TX_IQK_PI_A, tone[2]);

        if(r->ntxchains > 1)
        {
            bb_write(r, R92C_RX_IQK_PI_A, tone[3]);
            // And for chain 1.
            bb_write(r, R92C_TX_IQK_TONE_B, tone[4]);
            bb_write(r, R92C_RX_IQK_TONE_B, tone[4]);
            bb_write(r, R92C_TX_IQK_PI_B, 0x82140102);
            bb_write(r, R92C_RX_IQK_PI_B, 0x28160202);
        }
        else
            bb_write(r, R92C_RX_IQK_PI_A, 0x28160502);

        // The LO calibration's settings, the RTL8188E's its own; LO and IQ calibration in one shot.
        bb_write(r, R92C_IQK_AGC_RSP, r->chip & RTL8XXXU_CHIP_88E ? 0x00462911 : 0x001028D1);
        bb_write(r, R92C_IQK_AGC_PTS, 0xF9000000);
        bb_write(r, R92C_IQK_AGC_PTS, 0xF8000000);
    }
    else
    {
        bb_write(r, R92C_IQK_AGC_CONT, 0x00000002);
        bb_write(r, R92C_IQK_AGC_CONT, 0x00000000);
    }

    // Give the calibrations the time to complete.
    delay_us(1000);

    uint32_t status = bb_read(r, 0xEAC);

    if(status & (1u << (28 + chain * 3))) return 0;

    tx[0] = (bb_read(r, R92C_TX_POWER_BEFORE_IQK_A + offset) >> 16) & 0x3FF;
    tx[1] = (bb_read(r, R92C_TX_POWER_AFTER_IQK_A + offset) >> 16) & 0x3FF;

    if(tx[0] == 0x142 || tx[1] == 0x042) return 0;

    if(status & (1u << (27 + chain * 3))) return 1;

    rx[0] = (bb_read(r, R92C_RX_POWER_BEFORE_IQK_A_2 + offset) >> 16) & 0x3FF;
    rx[1] = (bb_read(r, R92C_RX_POWER_AFTER_IQK_A_2 + offset) >> 16) & 0x3FF;

    if(rx[0] == 0x132 || rx[1] == 0x036) return 1;

    return 3;
}

static void iq_calib_run(rtl8xxxu *r, int n, uint16_t tx[2][2], uint16_t rx[2][2], iq_cal_regs *saved)
{
    static const uint16_t reg_adda[16] = {0x85C, 0xE6C, 0xE70, 0xE74, 0xE78, 0xE7C, 0xE80, 0xE84,
                                          0xE88, 0xE8C, 0xED0, 0xED4, 0xED8, 0xEDC, 0xEE0, 0xEEC};
    static const uint32_t adda[]       = {0x0B1B25A0, 0x0BDB25A0, 0x04DB25A4, 0x0B1B25A4};
    const unsigned        count        = sizeof(reg_adda) / sizeof(reg_adda[0]);

    uint8_t xa_agc = bb_read(r, R92C_OFDM0_AGCCORE1(0)) & 0xFF;
    uint8_t xb_agc = bb_read(r, R92C_OFDM0_AGCCORE1(1)) & 0xFF;

    if(n == 0)
    {
        for(unsigned i = 0; i < count; i++) saved->adda[i] = bb_read(r, reg_adda[i]);

        saved->txpause     = read_1(r, R92C_TXPAUSE);
        saved->bcn_ctrl    = read_1(r, R92C_BCN_CTRL);
        saved->bcn_ctrl1   = read_1(r, R92C_BCN_CTRL1);
        saved->gpio_muxcfg = read_4(r, R92C_GPIO_MUXCFG);
    }

    if(r->ntxchains == 1)
    {
        bb_write(r, reg_adda[0], adda[0]);

        for(unsigned i = 1; i < count; i++) bb_write(r, reg_adda[i], adda[1]);
    }
    else
        for(unsigned i = 0; i < count; i++) bb_write(r, reg_adda[i], adda[2]);

    if(n == 0)
    {
        saved->ofdm0_trxpathena = bb_read(r, R92C_OFDM0_TRXPATHENA);
        saved->ofdm0_trmuxpar   = bb_read(r, R92C_OFDM0_TRMUXPAR);
        saved->fpga0_rfifacesw0 = bb_read(r, R92C_FPGA0_RFIFACESW(0));
        saved->fpga0_rfifacesw1 = bb_read(r, R92C_FPGA0_RFIFACESW(1));
        saved->fpga0_rfifaceoe0 = bb_read(r, R92C_FPGA0_RFIFACEOE(0));
        saved->fpga0_rfifaceoe1 = bb_read(r, R92C_FPGA0_RFIFACEOE(1));
        saved->config_ant_a     = bb_read(r, R92C_CONFIG_ANT_A);
        saved->config_ant_b     = bb_read(r, R92C_CONFIG_ANT_B);
        saved->cck0_afesetting  = bb_read(r, R92C_CCK0_AFESETTING);
    }

    uint32_t hssi_param1 = bb_read(r, R92C_HSSI_PARAM1(0));

    if(!(hssi_param1 & R92C_HSSI_PARAM1_PI))
    {
        bb_write(r, R92C_HSSI_PARAM1(0), hssi_param1 | R92C_HSSI_PARAM1_PI);
        bb_write(r, R92C_HSSI_PARAM1(1), hssi_param1 | R92C_HSSI_PARAM1_PI);
    }

    bb_write(r, R92C_OFDM0_TRXPATHENA, 0x03A05600);
    bb_write(r, R92C_OFDM0_TRMUXPAR, 0x000800E4);
    bb_write(r, R92C_FPGA0_RFIFACESW(1), 0x22204000);

    if(r->ntxchains > 1)
    {
        bb_write(r, R92C_LSSI_PARAM(0), 0x00010000);
        bb_write(r, R92C_LSSI_PARAM(1), 0x00010000);
    }

    write_1(r, R92C_TXPAUSE,
            R92C_TXPAUSE_AC_VO | R92C_TXPAUSE_AC_VI | R92C_TXPAUSE_AC_BE | R92C_TXPAUSE_AC_BK | R92C_TXPAUSE_MGNT |
                R92C_TXPAUSE_HIGH);
    write_1(r, R92C_BCN_CTRL, saved->bcn_ctrl & ~R92C_BCN_CTRL_EN_BCN);
    write_1(r, R92C_BCN_CTRL1, saved->bcn_ctrl1 & ~R92C_BCN_CTRL_EN_BCN);
    write_1(r, R92C_GPIO_MUXCFG, (uint8_t)(saved->gpio_muxcfg & ~R92C_GPIO_MUXCFG_ENBT));

    bb_write(r, R92C_CONFIG_ANT_A, 0x00080000);

    if(r->ntxchains > 1) bb_write(r, R92C_CONFIG_ANT_B, 0x00080000);

    bb_write(r, R92C_FPGA0_IQK, 0x80800000);
    bb_write(r, R92C_TX_IQK, 0x01007C00);
    bb_write(r, R92C_RX_IQK, 0x01004800);

    bb_write(r, R92C_CONFIG_ANT_A, 0x00080000);

    for(unsigned chain = 0; chain < r->ntxchains; chain++)
    {
        if(chain > 0)
        {
            // Put chain 0 on standby, and enable chain 1.
            bb_write(r, R92C_FPGA0_IQK, 0x00);
            bb_write(r, R92C_LSSI_PARAM(0), 0x00010000);
            bb_write(r, R92C_FPGA0_IQK, 0x80800000);

            for(unsigned i = 0; i < count; i++) bb_write(r, reg_adda[i], adda[3]);
        }

        // Run the IQ calibration twice.
        for(int i = 0; i < 2; i++)
        {
            int ret = iq_calib_chain(r, chain, tx[chain], rx[chain]);

            if(ret == 0)
            {
                tx[chain][0] = tx[chain][1] = 0xFF;
                rx[chain][0] = rx[chain][1] = 0xFF;
            }
            else if(ret == 1)
                rx[chain][0] = rx[chain][1] = 0xFF;
        }
    }

    bb_write(r, R92C_FPGA0_IQK, 0x00);
    bb_write(r, R92C_LSSI_PARAM(0), 0x00032ED3);

    if(r->ntxchains > 1) bb_write(r, R92C_LSSI_PARAM(1), 0x00032ED3);

    if(n != 0)
    {
        if(!(hssi_param1 & R92C_HSSI_PARAM1_PI))
        {
            bb_write(r, R92C_HSSI_PARAM1(0), hssi_param1);
            bb_write(r, R92C_HSSI_PARAM1(1), hssi_param1);
        }

        for(unsigned i = 0; i < count; i++) bb_write(r, reg_adda[i], saved->adda[i]);

        write_1(r, R92C_TXPAUSE, saved->txpause);
        write_1(r, R92C_BCN_CTRL, saved->bcn_ctrl);
        write_1(r, R92C_BCN_CTRL1, saved->bcn_ctrl1);
        write_4(r, R92C_GPIO_MUXCFG, saved->gpio_muxcfg);

        bb_write(r, R92C_OFDM0_TRXPATHENA, saved->ofdm0_trxpathena);
        bb_write(r, R92C_FPGA0_RFIFACESW(0), saved->fpga0_rfifacesw0);
        bb_write(r, R92C_FPGA0_RFIFACESW(1), saved->fpga0_rfifacesw1);
        bb_write(r, R92C_FPGA0_RFIFACEOE(0), saved->fpga0_rfifaceoe0);
        bb_write(r, R92C_FPGA0_RFIFACEOE(1), saved->fpga0_rfifaceoe1);
        bb_write(r, R92C_OFDM0_TRMUXPAR, saved->ofdm0_trmuxpar);
        bb_write(r, R92C_CONFIG_ANT_A, saved->config_ant_a);
        bb_write(r, R92C_CONFIG_ANT_B, saved->config_ant_b);
        bb_write(r, R92C_CCK0_AFESETTING, saved->cck0_afesetting);

        uint32_t reg = bb_read(r, R92C_OFDM0_AGCCORE1(0)) & ~0xFFu;

        bb_write(r, R92C_OFDM0_AGCCORE1(0), reg | 0x50);
        bb_write(r, R92C_OFDM0_AGCCORE1(0), reg | xa_agc);

        reg = bb_read(r, R92C_OFDM0_AGCCORE1(1)) & ~0xFFu;
        bb_write(r, R92C_OFDM0_AGCCORE1(1), reg | 0x50);
        bb_write(r, R92C_OFDM0_AGCCORE1(1), reg | xb_agc);

        bb_write(r, R92C_TX_IQK_TONE_A, 0x01008C00);
        bb_write(r, R92C_RX_IQK_TONE_A, 0x01008C00);
    }
}

/** Whether two runs' results are within 5 of each other, as valid results stay. */
static bool iq_calib_compare_results(uint16_t tx1[2][2], uint16_t rx1[2][2], uint16_t tx2[2][2], uint16_t rx2[2][2],
                                     unsigned ntxchains)
{
    bool tx_ok[2] = {false, false}, rx_ok[2] = {false, false};

    for(unsigned chain = 0; chain < ntxchains; chain++)
        for(int i = 0; i < 2; i++)
        {
            if(tx1[chain][i] == 0xFF || tx2[chain][i] == 0xFF || rx1[chain][i] == 0xFF || rx2[chain][i] == 0xFF)
                continue;

            int dt = tx1[chain][i] - tx2[chain][i], dr = rx1[chain][i] - rx2[chain][i];

            tx_ok[chain] = dt >= -5 && dt <= 5;
            rx_ok[chain] = dr >= -5 && dr <= 5;
        }

    if(ntxchains > 1) return tx_ok[0] && tx_ok[1] && rx_ok[0] && rx_ok[1];

    return tx_ok[0] && rx_ok[0];
}

static void iq_calib_write_results(rtl8xxxu *r, uint16_t tx[2], uint16_t rx[2], unsigned chain)
{
    uint32_t reg, val, x;
    int64_t  y, tx_c;

    if(tx[0] == 0xFF || tx[1] == 0xFF) return;

    reg = bb_read(r, R92C_OFDM0_TXIQIMBALANCE(chain));
    val = (reg >> 22) & 0x3FF;
    x   = tx[0];

    if(x & 0x00000200) x |= 0xFFFFFC00;

    reg &= ~0x3FFu;
    reg |= ((x * val) >> 8) & 0x3FF;
    bb_write(r, R92C_OFDM0_TXIQIMBALANCE(chain), reg);

    reg = bb_read(r, R92C_OFDM0_ECCATHRESHOLD);

    if(((x * val) >> 7) & 0x01)
        reg |= 0x80000000;
    else
        reg &= ~0x80000000u;

    bb_write(r, R92C_OFDM0_ECCATHRESHOLD, reg);

    y = tx[1];

    if(y & 0x00000200) y |= 0xFFFFFC00;

    tx_c = (y * val) >> 8;
    reg  = bb_read(r, R92C_OFDM0_TXAFE(chain));
    reg &= ~0xF0000000u;
    reg |= (uint32_t)((tx_c & 0x3C0) << 22);
    bb_write(r, R92C_OFDM0_TXAFE(chain), reg);

    reg = bb_read(r, R92C_OFDM0_TXIQIMBALANCE(chain));
    reg &= ~0x003F0000u;
    reg |= (uint32_t)((tx_c & 0x3F) << 16);
    bb_write(r, R92C_OFDM0_TXIQIMBALANCE(chain), reg);

    reg = bb_read(r, R92C_OFDM0_ECCATHRESHOLD);

    if(((y * val) >> 7) & 0x01)
        reg |= 0x20000000;
    else
        reg &= ~0x20000000u;

    bb_write(r, R92C_OFDM0_ECCATHRESHOLD, reg);

    if(rx[0] == 0xFF || rx[1] == 0xFF) return;

    reg = bb_read(r, R92C_OFDM0_RXIQIMBALANCE(chain));
    reg &= ~0x3FFu;
    reg |= rx[0] & 0x3FF;
    bb_write(r, R92C_OFDM0_RXIQIMBALANCE(chain), reg);

    reg &= ~0xFC00u;
    reg |= (rx[1] & 0x03Fu) << 10;
    bb_write(r, R92C_OFDM0_RXIQIMBALANCE(chain), reg);

    if(chain == 0)
    {
        reg = bb_read(r, R92C_OFDM0_RXIQEXTANTA);
        reg &= ~0xF0000000u;
        reg |= (rx[1] & 0x3C0u) << 22;
        bb_write(r, R92C_OFDM0_RXIQEXTANTA, reg);
    }
    else
    {
        reg = bb_read(r, R92C_OFDM0_AGCRSSITABLE);
        reg &= ~0xF000u;
        reg |= (rx[1] & 0x3C0u) << 6;
        bb_write(r, R92C_OFDM0_AGCRSSITABLE, reg);
    }
}

static void iq_calib(rtl8xxxu *r)
{
    enum
    {
        RUNS = 3
    };

    uint16_t    tx[RUNS][2][2], rx[RUNS][2][2];
    iq_cal_regs saved;
    bool        valid = false;
    int         n;

    memset(&saved, 0, sizeof(saved));
    memset(tx, 0xFF, sizeof(tx));
    memset(rx, 0xFF, sizeof(rx));

    for(n = 0; n < RUNS; n++)
    {
        iq_calib_run(r, n, tx[n], rx[n], &saved);

        if(n == 0) continue;

        // Valid results stay the same from one run to the next.
        valid = iq_calib_compare_results(tx[n - 1], rx[n - 1], tx[n], rx[n], r->ntxchains);

        if(valid) break;
    }

    if(!valid)
    {
        trace(r, "IQ calibration: no stable result in %d runs (chain 0: TX %03X %03X, RX %03X %03X), none applied",
              RUNS, tx[RUNS - 1][0][0], tx[RUNS - 1][0][1], rx[RUNS - 1][0][0], rx[RUNS - 1][0][1]);
        return;
    }

    trace(r, "IQ calibration: stable after %d runs; chain 0: TX %03X %03X, RX %03X %03X", n + 1, tx[n][0][0],
          tx[n][0][1], rx[n][0][0], rx[n][0][1]);

    iq_calib_write_results(r, tx[n][0], rx[n][0], 0);

    if(r->ntxchains > 1) iq_calib_write_results(r, tx[n][1], rx[n][1], 1);
}

static void lc_calib(rtl8xxxu *r)
{
    uint32_t rf_ac[R92C_MAX_CHAINS] = {0, 0};
    uint8_t  txmode                 = read_1(r, R92C_OFDM1_LSTF + 3);

    if(txmode & 0x70)
    {
        // Disable all continuous transmission; put the RF in standby.
        write_1(r, R92C_OFDM1_LSTF + 3, txmode & ~0x70);

        for(unsigned i = 0; i < r->nrxchains; i++)
        {
            rf_ac[i] = rf_read(r, i, R92C_RF_AC);
            rf_write(r, i, R92C_RF_AC, RW(rf_ac[i], R92C_RF_AC_MODE, R92C_RF_AC_MODE_STANDBY));
        }
    }
    else
        write_1(r, R92C_TXPAUSE, R92C_TXPAUSE_ALL);

    // Start the calibration, and give it the time to complete.
    rf_write(r, 0, R92C_RF_CHNLBW, rf_read(r, 0, R92C_RF_CHNLBW) | R92C_RF_CHNLBW_LCSTART);
    delay_us(100);

    // Restore the configuration.
    if(txmode & 0x70)
    {
        write_1(r, R92C_OFDM1_LSTF + 3, txmode);

        for(unsigned i = 0; i < r->nrxchains; i++) rf_write(r, i, R92C_RF_AC, rf_ac[i]);
    }
    else
        write_1(r, R92C_TXPAUSE, 0x00);

    trace(r, "LC calibration done: RF CHNLBW %05X", rf_read(r, 0, R92C_RF_CHNLBW));
}

/// Channels (rtwn_write_txpower(), rtwn_set_txpower(), rtwn_set_chan()), at 20 and 40 MHz.

static void write_txpower(rtl8xxxu *r, unsigned chain, const uint16_t power[RTL8XXXU_POWER_COUNT])
{
    uint32_t reg;

    // Each CCK rate's power.
    if(chain == 0)
    {
        reg = bb_read(r, R92C_TXAGC_A_CCK1_MCS32);
        reg = RW(reg, R92C_TXAGC_A_CCK1, power[0]);
        bb_write(r, R92C_TXAGC_A_CCK1_MCS32, reg);

        reg = bb_read(r, R92C_TXAGC_B_CCK11_A_CCK2_11);
        reg = RW(reg, R92C_TXAGC_A_CCK2, power[1]);
        reg = RW(reg, R92C_TXAGC_A_CCK55, power[2]);
        reg = RW(reg, R92C_TXAGC_A_CCK11, (uint32_t)power[3]);
        bb_write(r, R92C_TXAGC_B_CCK11_A_CCK2_11, reg);
    }
    else
    {
        reg = bb_read(r, R92C_TXAGC_B_CCK1_55_MCS32);
        reg = RW(reg, R92C_TXAGC_B_CCK1, power[0]);
        reg = RW(reg, R92C_TXAGC_B_CCK2, power[1]);
        reg = RW(reg, R92C_TXAGC_B_CCK55, (uint32_t)power[2]);
        bb_write(r, R92C_TXAGC_B_CCK1_55_MCS32, reg);

        reg = bb_read(r, R92C_TXAGC_B_CCK11_A_CCK2_11);
        reg = RW(reg, R92C_TXAGC_B_CCK11, power[3]);
        bb_write(r, R92C_TXAGC_B_CCK11_A_CCK2_11, reg);
    }

    // Each OFDM rate's power.
    bb_write(r, R92C_TXAGC_RATE18_06(chain),
             SM(R92C_TXAGC_RATE06, power[4]) | SM(R92C_TXAGC_RATE09, power[5]) | SM(R92C_TXAGC_RATE12, power[6]) |
                 SM(R92C_TXAGC_RATE18, (uint32_t)power[7]));
    bb_write(r, R92C_TXAGC_RATE54_24(chain),
             SM(R92C_TXAGC_RATE24, power[8]) | SM(R92C_TXAGC_RATE36, power[9]) | SM(R92C_TXAGC_RATE48, power[10]) |
                 SM(R92C_TXAGC_RATE54, (uint32_t)power[11]));

    // Each MCS's power.
    bb_write(r, R92C_TXAGC_MCS03_MCS00(chain),
             SM(R92C_TXAGC_MCS00, power[12]) | SM(R92C_TXAGC_MCS01, power[13]) | SM(R92C_TXAGC_MCS02, power[14]) |
                 SM(R92C_TXAGC_MCS03, (uint32_t)power[15]));
    bb_write(r, R92C_TXAGC_MCS07_MCS04(chain),
             SM(R92C_TXAGC_MCS04, power[16]) | SM(R92C_TXAGC_MCS05, power[17]) | SM(R92C_TXAGC_MCS06, power[18]) |
                 SM(R92C_TXAGC_MCS07, (uint32_t)power[19]));

    if(r->ntxchains > 1)
    {
        bb_write(r, R92C_TXAGC_MCS11_MCS08(chain),
                 SM(R92C_TXAGC_MCS08, power[20]) | SM(R92C_TXAGC_MCS09, power[21]) | SM(R92C_TXAGC_MCS10, power[22]) |
                     SM(R92C_TXAGC_MCS11, (uint32_t)power[23]));
        bb_write(r, R92C_TXAGC_MCS15_MCS12(chain),
                 SM(R92C_TXAGC_MCS12, power[24]) | SM(R92C_TXAGC_MCS13, power[25]) | SM(R92C_TXAGC_MCS14, power[26]) |
                     SM(R92C_TXAGC_MCS15, (uint32_t)power[27]));
    }
}

/**
 * Tunes to @p channel as rtwn_set_chan() does: at 20 MHz, or at the joined network's 40 MHz on its primary channel,
 * the radio on the channel between the primary and the secondary one (FreeBSD's rtwn_chan2centieee()), the transmit
 * power of 40 MHz.
 */
static void set_chan(rtl8xxxu *r, uint8_t channel)
{
    uint16_t power[RTL8XXXU_POWER_COUNT];

    bool     r88e   = (r->chip & RTL8XXXU_CHIP_88E) != 0;
    bool     bw40   = r->linked && r->link.bw40 && channel == r->link.primary;
    bool     above  = r->link.sco == R92C_TXDW4_SCO_SCA;
    unsigned center = bw40 ? r->link.center : channel;

    // The transmit power for the channel, of its group by the channel between at 40 MHz, as FreeBSD's rtwn takes it.
    for(unsigned i = 0; i < r->ntxchains; i++)
    {
        if(r88e)
            rtl8xxxu_r88e_tx_power(&r->rom88e, center, bw40, power);
        else
            rtl8xxxu_tx_power(&r->rom, r->chip, r->board_type, r->regulatory, i, center, bw40, power);

        write_txpower(r, i, power);
    }

    rtl8xxxu_bw_regs regs = {
        .bwopmode  = read_1(r, R92C_BWOPMODE),
        .rfmod     = {bb_read(r, R92C_FPGA0_RFMOD), bb_read(r, R92C_FPGA1_RFMOD)},
        .anaparam2 = r88e ? 0 : bb_read(r, R92C_FPGA0_ANAPARAM2),
    };

    for(unsigned i = 0; i < R92C_MAX_CHAINS; i++) regs.chnlbw[i] = r->rf_chnlbw[i];

    // At 40 MHz, rtwn_set_chan() sets the responses' subchannel, CCK's and OFDM's side bands too.
    if(bw40)
    {
        regs.rrsr2      = read_1(r, R92C_RRSR + 2);
        regs.cck0       = bb_read(r, R92C_CCK0_SYSTEM);
        regs.lstf       = bb_read(r, R92C_OFDM1_LSTF);
        regs.power_save = bb_read(r, R92C_FPGA0_POWER_SAVE);
    }

    rtl8xxxu_bw_set(&regs, r->chip, r->nrxchains, center, bw40, above);

    write_1(r, R92C_BWOPMODE, regs.bwopmode);

    if(bw40) write_1(r, R92C_RRSR + 2, regs.rrsr2);

    bb_write(r, R92C_FPGA0_RFMOD, regs.rfmod[0]);
    bb_write(r, R92C_FPGA1_RFMOD, regs.rfmod[1]);

    if(bw40)
    {
        bb_write(r, R92C_CCK0_SYSTEM, regs.cck0);
        bb_write(r, R92C_OFDM1_LSTF, regs.lstf);
    }

    if(!r88e) bb_write(r, R92C_FPGA0_ANAPARAM2, regs.anaparam2);

    if(bw40) bb_write(r, R92C_FPGA0_POWER_SAVE, regs.power_save);

    for(unsigned i = 0; i < r->nrxchains; i++) rf_write(r, i, R92C_RF_CHNLBW, regs.chnlbw[i]);

    r->channel = channel;

    if(bw40)
        trace(r,
              "channel %u at 40 MHz, the secondary channel %s, the radio on channel %u: BWOPMODE %02X, RRSR %08X, "
              "RFMOD %08X %08X, CCK0_SYSTEM %08X, OFDM1_LSTF %08X, 818h %08X, RF CHNLBW %05X",
              channel, above ? "above" : "below", center, read_1(r, R92C_BWOPMODE), read_4(r, R92C_RRSR),
              bb_read(r, R92C_FPGA0_RFMOD), bb_read(r, R92C_FPGA1_RFMOD), bb_read(r, R92C_CCK0_SYSTEM),
              bb_read(r, R92C_OFDM1_LSTF), bb_read(r, R92C_FPGA0_POWER_SAVE), rf_read(r, 0, R92C_RF_CHNLBW));
}

/// Receiving: the interrupt copies each bulk IN transfer, deferred work takes its frames apart.

/** Takes a device for deferred work; leave() ends it, and frees the device if it went away meanwhile. */
static rtl8xxxu *enter(void *slot)
{
    rtl8xxxu *r = *(rtl8xxxu *volatile *)slot;

    if(r) r->busy++;

    return r;
}

static void destroy(rtl8xxxu *r)
{
    dos64k_free(r->tx);
    dos64k_free(r->rx);
    dos64k_free(r);
}

static void leave(rtl8xxxu *r)
{
    if(--r->busy == 0 && r->dead) destroy(r);
}

static void frame_received(void *context, const rtl8xxxu_rx_frame *f);
static void rate_text(char *text, size_t size, unsigned rate_index);

static void process(void *slot)
{
    rtl8xxxu *r = enter(slot);

    if(!r) return;

    r->rx_queued = false;

    const uint8_t *transfer;
    uint32_t       length;

    while(!r->dead && (transfer = rtl8xxxu_ring_peek(&r->rx_ring, &length)) != NULL)
    {
        rtl8xxxu_rx_transfer(transfer, length, r->chip, r->cck_high_power, frame_received, r, &r->stats);
        rtl8xxxu_ring_drop(&r->rx_ring);
    }

    leave(r);
}

/** Each bulk IN transfer, in the interrupt: copied into the ring. The context is the device's slot. */
static void received(void *slot, const uint8_t *data, uint32_t length)
{
    rtl8xxxu *r = *(rtl8xxxu *volatile *)slot;

    if(!r || !r->listening || r->dead || length == 0) return;

    if(length > r->rx_size || !rtl8xxxu_ring_put(&r->rx_ring, data, length))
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

/** Starts listening to the bulk IN endpoint: 16 KiB at a time, or 4 KiB without the chip's aggregation. */
static bool start_rx(rtl8xxxu *r, void *slot)
{
    r->rx_size = RX_SIZE;
    r->rx      = dos64k_alloc(RX_RING);

    if(!r->rx)
    {
        say(r, "no memory for its receive buffers");
        return false;
    }

    rtl8xxxu_ring_init(&r->rx_ring, r->rx, RX_RING);
    r->listening = true;

    if(dos64k_usb_listen(r->usb, r->in, RX_SIZE, received, slot))
    {
        trace(r, "listening to bulk IN endpoint %02X, %u bytes at a time", r->in, RX_SIZE);
        return true;
    }

    // Behind a full-speed controller: each frame in a transfer of its own.
    write_1(r, R92C_TRXDMA_CTRL, read_1(r, R92C_TRXDMA_CTRL) & ~R92C_TRXDMA_CTRL_RXDMA_AGG_EN);
    r->rx_size = RX_SIZE_USB1;

    if(dos64k_usb_listen(r->usb, r->in, RX_SIZE_USB1, received, slot))
    {
        trace(r, "listening to bulk IN endpoint %02X, %u bytes at a time, without receive aggregation", r->in,
              RX_SIZE_USB1);
        return true;
    }

    r->listening = false;
    say(r, "its bulk IN endpoint %02X cannot be listened to", r->in);
    return false;
}

/// The kernel's 802.11 layer: what it asks of the device, and what the device hears.

/** The channels of 2.4 GHz: 12 to 14 passive, as not every country has them, until a beacon there is heard. */
static const dos64_wifi_channel channels[] = {
    {2412,  1,                          0},
    {2417,  2,                          0},
    {2422,  3,                          0},
    {2427,  4,                          0},
    {2432,  5,                          0},
    {2437,  6,                          0},
    {2442,  7,                          0},
    {2447,  8,                          0},
    {2452,  9,                          0},
    {2457, 10,                          0},
    {2462, 11,                          0},
    {2467, 12, DOS64_WIFI_CHANNEL_PASSIVE},
    {2472, 13, DOS64_WIFI_CHANNEL_PASSIVE},
    {2484, 14, DOS64_WIFI_CHANNEL_PASSIVE},
};

/** The AGC cores whose gain rtwn_newstate() sets: both, the RTL8188E's first only. */
static unsigned agc_chains(const rtl8xxxu *r) { return r->chip & RTL8XXXU_CHIP_88E ? 1 : R92C_MAX_CHAINS; }

/** Lets every frame in, from any BSSID, as OpenBSD's rtwn_newstate() does for a scan, and its monitor mode. */
static void filter_all(rtl8xxxu *r)
{
    // No link, as a network left.
    write_1(r, R92C_MSR, (read_1(r, R92C_MSR) & ~R92C_MSR_NETTYPE_MASK) | R92C_MSR_NETTYPE_NOLINK);

    // Any BSSID; the gain for scanning.
    write_4(r, R92C_RCR, read_4(r, R92C_RCR) & ~(R92C_RCR_CBSSID_DATA | R92C_RCR_CBSSID_BCN));

    for(unsigned i = 0; i < agc_chains(r); i++)
        bb_write(r, R92C_OFDM0_AGCCORE1(i), RW(bb_read(r, R92C_OFDM0_AGCCORE1(i)), R92C_OFDM0_AGCCORE1_GAIN, 0x20));

    // Pause the AC transmit queues: the management queue, which probe requests go by, is not paused.
    write_1(r, R92C_TXPAUSE,
            read_1(r, R92C_TXPAUSE) | R92C_TXPAUSE_AC_VO | R92C_TXPAUSE_AC_VI | R92C_TXPAUSE_AC_BE |
                R92C_TXPAUSE_AC_BK);

    // Every data, control and management frame, whoever it is for.
    write_2(r, R92C_RXFLTMAP2, 0xFFFF);
    write_2(r, R92C_RXFLTMAP1, 0xFFFF);
    write_4(r, R92C_RCR, read_4(r, R92C_RCR) | R92C_RCR_AAP | R92C_RCR_ADF | R92C_RCR_ACF | R92C_RCR_AMF);

    trace(r, "receive filter: RCR %08X, RXFLTMAP0 %04X, RXFLTMAP1 %04X, RXFLTMAP2 %04X", read_4(r, R92C_RCR),
          read_2(r, R92C_RXFLTMAP0), read_2(r, R92C_RXFLTMAP1), read_2(r, R92C_RXFLTMAP2));
}

/**
 * Takes the frames of the network of @p bssid, as rtwn_newstate() does for the AUTH and RUN states of a station: the
 * gain under link, the media status of an infrastructure network, the BSSID, the RTS rate of 802.11b and g, data
 * frames, the AC queues going again, and beacons and data of that BSSID only. Management frames to the station still
 * come from any BSSID, as RCR's AAP takes them; the layer drops those of other networks.
 */
static void filter_bssid(rtl8xxxu *r, const uint8_t bssid[6])
{
    for(unsigned i = 0; i < agc_chains(r); i++)
        bb_write(r, R92C_OFDM0_AGCCORE1(i), RW(bb_read(r, R92C_OFDM0_AGCCORE1(i)), R92C_OFDM0_AGCCORE1_GAIN, 0x32));

    write_1(r, R92C_MSR, (read_1(r, R92C_MSR) & ~R92C_MSR_NETTYPE_MASK) | R92C_MSR_NETTYPE_INFRA);
    write_4(r, R92C_BSSID + 0,
            (uint32_t)bssid[0] | (uint32_t)bssid[1] << 8 | (uint32_t)bssid[2] << 16 | (uint32_t)bssid[3] << 24);
    write_2(r, R92C_BSSID + 4, (uint16_t)(bssid[4] | bssid[5] << 8));
    write_1(r, R92C_INIRTS_RATE_SEL, 3);

    // Data and management frames; of the control frames, which a scan's filter let in, the Block Ack Requests
    // alone, subtype 8, as FreeBSD's rtwn_run() takes them: they move the windows of the layer's sessions.
    write_2(r, R92C_RXFLTMAP0, 0xFFFF);
    write_2(r, R92C_RXFLTMAP1, 1 << 8);
    write_2(r, R92C_RXFLTMAP2, 0xFFFF);
    write_1(r, R92C_TXPAUSE, 0x00);
    write_4(r, R92C_RCR,
            (read_4(r, R92C_RCR) & ~(R92C_RCR_ADF | R92C_RCR_ACF)) | R92C_RCR_CBSSID_DATA | R92C_RCR_CBSSID_BCN);

    trace(r,
          "receive filter: BSSID %02X:%02X:%02X:%02X:%02X:%02X, MSR %02X, RCR %08X, RXFLTMAP1 %04X, RXFLTMAP2 %04X, "
          "TXPAUSE %02X",
          bssid[0], bssid[1], bssid[2], bssid[3], bssid[4], bssid[5], read_1(r, R92C_MSR), read_4(r, R92C_RCR),
          read_2(r, R92C_RXFLTMAP1), read_2(r, R92C_RXFLTMAP2), read_1(r, R92C_TXPAUSE));
}

/** The layer's calls take the device as deferred work does, so that unplugging it meanwhile does not free it. */
static int wifi_set_channel(void *context, const dos64_wifi_channel *channel)
{
    rtl8xxxu *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    if(channel->number < 1 || channel->number > 14) return -DOS64_E_INVALID_PARAMETER;

    r->busy++;
    set_chan(r, channel->number);

    int result = r->failed ? -DOS64_E_NOT_READY : 0;

    leave(r);
    return result;
}

static int wifi_set_filter(void *context, unsigned filter, const uint8_t bssid[6])
{
    rtl8xxxu *r = context;

    if(filter != DOS64_WIFI_FILTER_ALL && filter != DOS64_WIFI_FILTER_BSSID) return -DOS64_E_NOT_SUPPORTED;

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
 * Sends a frame in one bulk OUT transfer, after its descriptor: a unicast data frame by its TID's queue's endpoint, at
 * the rate adaptation's rate once set_peer told of the access point, or at the rate the layer gives; any other frame
 * by the management queue's.
 */
static int wifi_transmit(void *context, const void *frame, size_t length, unsigned rate)
{
    rtl8xxxu      *r     = context;
    const uint8_t *f     = frame;
    int            index = rtl8xxxu_tx_rate(rate);
    bool           udata = rtl8xxxu_tx_is_data(frame, length);

    // A protected data frame, when the pairwise key is in the CAM, is the chip's to encrypt: it goes as a data frame
    // even without a rate, as an EAPOL frame's, at 1 Mbit/s then, as urtwn sends every data frame.
    bool encrypt = udata && (f[1] & 0x40) && r->cam_pairwise >= 0;
    bool linked  = udata && r->linked && rate == 0;
    bool data    = (rate || encrypt || linked) && udata;

    if(length < 24 || RTL8XXXU_TX_DESCRIPTOR + length > TX_SIZE || index < 0) return -DOS64_E_INVALID_PARAMETER;

    if(r->dead || r->gone || r->sending) return -DOS64_E_NOT_READY;

    r->busy++;
    r->sending = true;

    unsigned ac = RTL8XXXU_AC_VO;

    if(linked)
    {
        // The rate adaptation's: the RTL8188E's AMRR's rate, reported back; the firmware's for the others.
        bool r88e = (r->chip & RTL8XXXU_CHIP_88E) != 0;

        index = r88e ? r->link.ladder[r->amrr.rate] : -1;
        rtl8xxxu_tx_link_descriptor(r->tx, frame, length, r->chip, &r->link, index, r88e);
        ac = rtl8xxxu_tid_ac(rtl8xxxu_tx_tid(frame, length));

        if((f[0] & 0x80) && ++r->qos_sent <= QOS_SHOWN)
            trace(r, "QoS data frame %u sent: TID %u, queue %u, %zu bytes, %s", r->qos_sent,
                  rtl8xxxu_tx_tid(frame, length), ac, length, index < 0 ? "at the firmware's rate" : "at AMRR's rate");

        // Protected as the network asks (D310): an RTS or a CTS to itself first; and the short preamble.
        rtl8xxxu_tx_protect(r->tx, &r->link, index);

        if(rtl8xxxu_tx_protection(&r->link, index) != RTL8XXXU_PROT_NONE && ++r->tx_protected <= QOS_SHOWN)
            trace(r, "data frame %u protected: %s at rate %u, before a frame at rate %d; TXDW4 %08X", r->tx_protected,
                  rtl8xxxu_tx_protection(&r->link, index) == RTL8XXXU_PROT_RTSCTS ? "RTS and CTS" : "CTS to itself",
                  rtl8xxxu_tx_rts_rate(&r->link, index), index,
                  (unsigned)(r->tx[16] | r->tx[17] << 8 | r->tx[18] << 16 | (uint32_t)r->tx[19] << 24));

        // In a Block Ack session of its TID: for the chip to send in an A-MPDU, but the handshakes' frames.
        unsigned tid = rtl8xxxu_tx_tid(frame, length);

        if((f[0] & 0x80) && tid < 8 && (r->tx_ba >> tid & 1) && !rtl8xxxu_tx_is_eapol(frame, length))
        {
            rtl8xxxu_tx_aggregate(r->tx, r->chip, r->link.density, r->tx_ba_max[tid]);

            if(++r->tx_aggregated <= QOS_SHOWN)
                trace(r,
                      "QoS data frame of TID %u, sequence number %u, %zu bytes, sent for an A-MPDU: least spacing "
                      "%u, MAX_AGG %u; TXDW1 %08X, TXDW2 %08X, TXDW6 %08X",
                      tid, (unsigned)((f[22] | f[23] << 8) >> 4), length, r->link.density, r->tx_ba_max[tid],
                      (unsigned)(r->tx[4] | r->tx[5] << 8 | r->tx[6] << 16 | (uint32_t)r->tx[7] << 24),
                      (unsigned)(r->tx[8] | r->tx[9] << 8 | r->tx[10] << 16 | (uint32_t)r->tx[11] << 24),
                      (unsigned)(r->tx[24] | r->tx[25] << 8 | r->tx[26] << 16 | (uint32_t)r->tx[27] << 24));
        }
    }
    else if(data)
    {
        rtl8xxxu_tx_data_descriptor(r->tx, frame, length, (unsigned)index, r->chip);
        ac = RTL8XXXU_AC_BE;
    }
    else
        rtl8xxxu_tx_descriptor(r->tx, frame, length, (unsigned)index);

    if(encrypt) rtl8xxxu_tx_encrypt(r->tx);

    memcpy(r->tx + RTL8XXXU_TX_DESCRIPTOR, frame, length);

    unsigned pipe     = rtl8xxxu_tx_pipe(r->ntx, ac);
    uint32_t transfer = (uint32_t)(RTL8XXXU_TX_DESCRIPTOR + length);
    int      got      = dos64k_usb_transfer(r->usb, r->out[pipe], r->tx, transfer, TX_TIMEOUT);

    // A transfer that fills its last USB packet is ended by one of no bytes, as OpenBSD's USBD_FORCE_SHORT_XFER does.
    if(got == (int)transfer && r->out_max_packet[pipe] && transfer % r->out_max_packet[pipe] == 0)
        got = dos64k_usb_transfer(r->usb, r->out[pipe], r->tx, 0, TX_TIMEOUT) == 0 ? (int)transfer : -1;

    bool ok = got == (int)transfer;

    if(ok)
        r->sent++;
    else
        r->send_failures++;

    if(encrypt) r->tx_encrypted++;

    if(r->sent + r->send_failures <= SENT_SHOWN || (!ok && r->send_failures % 100 == 0) ||
       (encrypt && r->tx_encrypted <= KEYS_SHOWN))
        trace(r,
              "sent a frame of type %u subtype %u, %zu bytes%s, to %02X:%02X:%02X:%02X:%02X:%02X on channel %u at "
              "rate %d, by bulk OUT endpoint %02X: %s (%d)",
              (f[0] >> 2) & 3, f[0] >> 4, length,
              encrypt       ? ", for the chip to encrypt"
              : f[1] & 0x40 ? ", encrypted by the layer"
                            : "",
              f[4], f[5], f[6], f[7], f[8], f[9], r->channel, index, r->out[pipe], ok ? "done" : "failed", got);

    r->sending = false;
    leave(r);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

static void frame_received(void *context, const rtl8xxxu_rx_frame *f)
{
    rtl8xxxu *r = context;

    if(f->rssi_known)
    {
        r->heard_dbm = f->rssi;
        r->heard     = true;
    }

    // The signal the firmware's rate adaptation is told, while joined.
    if(r->linked && f->rssi_known) r->avg_pwdb = rtl8xxxu_avg_pwdb(r->chip, f->rate, f->rssi, r->avg_pwdb);

    // The first frames, and the first HT frames once joined: their type and subtype, and their transmitter.
    bool show = r->frames_shown < FRAMES_SHOWN || (r->linked && f->ht && r->ht_frames_shown < FRAMES_SHOWN);

    if(show)
    {
        const uint8_t *p = f->frame;
        char           rate[16];

        r->frames_shown++;

        if(r->linked && f->ht) r->ht_frames_shown++;

        rate_text(rate, sizeof(rate), f->rate < RTL8XXXU_RATE_COUNT ? f->rate : 0);

        if(f->length >= 16)
            trace(r,
                  "frame %u on channel %u: %u bytes, type %u subtype %u, at %s%s, %d dBm%s, from %02X:%02X:%02X:"
                  "%02X:%02X:%02X",
                  r->frames_shown, r->channel, f->length, (p[0] >> 2) & 3, p[0] >> 4, rate, f->ht ? " (HT)" : "",
                  f->rssi, f->rssi_known ? "" : " (none)", p[10], p[11], p[12], p[13], p[14], p[15]);
        else
            trace(r, "frame %u on channel %u: %u bytes, type %u subtype %u, at %s%s", r->frames_shown, r->channel,
                  f->length, (p[0] >> 2) & 3, p[0] >> 4, rate, f->ht ? " (HT)" : "");
    }

    // A Block Ack Request, the one control frame the filter of a network lets in.
    if(f->length >= 16 && (f->frame[0] & 0xFC) == 0x84 && ++r->rx_bars <= KEYS_SHOWN)
        trace(r, "Block Ack Request %u received: %u bytes, BAR control %02X%02X, for the layer's window", r->rx_bars,
              f->length, f->length >= 18 ? f->frame[17] : 0, f->length >= 18 ? f->frame[16] : 0);

    // A data frame the chip decrypted goes without its MIC; one of a key in the CAM it did not decrypt, not at all.
    const uint8_t *p      = f->frame;
    uint32_t       length = f->length;
    unsigned       sec    = rtl8xxxu_rx_security(p, length, r->cam_pairwise, r->cam_groups);
    bool           bit27  = (f->rxdw0 & R92C_RXDW0_DECRYPTED) != 0;

    if(sec == RTL8XXXU_RX_DROP)
    {
        if(++r->rx_key_drops <= KEYS_SHOWN)
            trace(r,
                  "a protected data frame of %u bytes to %02X:%02X:%02X:%02X:%02X:%02X dropped: not of a key the CAM "
                  "decrypts with",
                  length, p[4], p[5], p[6], p[7], p[8], p[9]);

        return;
    }

    if(sec == RTL8XXXU_RX_DECRYPTED)
    {
        length -= CCMP_MIC;

        if(++r->rx_decrypted <= KEYS_SHOWN)
            trace(r,
                  "data frame decrypted by the chip: %u bytes, to %02X:%02X:%02X:%02X:%02X:%02X; RXDW0 %08X (bit 27 "
                  "%u)",
                  f->length, p[4], p[5], p[6], p[7], p[8], p[9], f->rxdw0, bit27);
    }
    else if(length >= 24 && (p[1] & 0x40) && ++r->rx_encrypted <= KEYS_SHOWN)
        trace(r,
              "protected frame of type %u subtype %u passed encrypted, for the layer: %u bytes; RXDW0 %08X (bit 27 "
              "%u)",
              (p[0] >> 2) & 3, p[0] >> 4, length, f->rxdw0, bit27);

    if(r->registered)
        dos64k_wifi_receive(&r->wifi, p, length, f->rssi_known ? f->rssi : DOS64_WIFI_NO_SIGNAL,
                            r->channel >= 1 && r->channel <= 14 ? channels[r->channel - 1].mhz : 0);
}

/// The CCMP keys of the CAM (cam.c), as urtwn_set_key_cb() and urtwn_delete_key_cb() have rtwn put them.

/** Writes a CAM entry's words, waiting for each: CAMCMD's POLLING bit stays set until the chip wrote the word. */
static bool cam_apply(rtl8xxxu *r, const rtl8xxxu_reg_write *writes, unsigned entry)
{
    for(unsigned i = 0; i < RTL8XXXU_CAM_WRITES && !r->failed; i++)
    {
        write_4(r, writes[i].address, writes[i].value);

        if(writes[i].address != R92C_CAMCMD) continue;

        unsigned tries = 0;

        while(read_4(r, R92C_CAMCMD) & R92C_CAMCMD_POLLING)
            if(++tries >= CAM_TRIES || r->failed)
            {
                trace(r, "CAM entry %u: the write of CAM address %02X timed out (CAMCMD %08X)", entry,
                      writes[i].value & R92C_CAMCMD_ADDR_M, read_4(r, R92C_CAMCMD));
                return false;
            }
    }

    return !r->failed;
}

static int wifi_set_key(void *context, const dos64_wifi_key *key)
{
    rtl8xxxu *r = context;

    if(key->cipher != DOS64_WIFI_CIPHER_CCMP || key->length != 16) return -DOS64_E_NOT_SUPPORTED;

    if(key->index > 3) return -DOS64_E_INVALID_PARAMETER;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    r->busy++;

    // A key the CAM had in that entry is the chip's no longer, whatever comes of the write.
    if(key->group)
        r->cam_groups &= (uint8_t)~(1u << key->index);
    else
        r->cam_pairwise = -1;

    rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES];
    unsigned           entry = rtl8xxxu_cam_set(key->group, key->index, key->peer, key->key, writes);
    bool               ok    = cam_apply(r, writes, entry);

    memset(writes, 0, sizeof(writes));

    if(ok && key->group)
        r->cam_groups |= (uint8_t)(1u << key->index);
    else if(ok)
        r->cam_pairwise = key->index;
    else
    {
        // Half written: made invalid, so that the chip does not decrypt with it.
        rtl8xxxu_cam_clear(key->group, key->index, writes);
        cam_apply(r, writes, entry);
    }

    trace(r, "%s key %u, CCMP, %s CAM entry %u%s; SECCFG %04X", key->group ? "group" : "pairwise", key->index,
          ok ? "in" : "not put in", entry, ok ? "" : " (the layer does its CCMP)", read_2(r, R92C_SECCFG));

    leave(r);
    return ok ? 0 : -DOS64_E_WRITE_FAULT;
}

static void wifi_delete_key(void *context, const dos64_wifi_key *key)
{
    rtl8xxxu *r = context;

    if(key->index > 3) return;

    bool held = key->group ? (r->cam_groups >> key->index) & 1 : r->cam_pairwise == key->index;

    if(!held) return;

    if(key->group)
        r->cam_groups &= (uint8_t)~(1u << key->index);
    else
        r->cam_pairwise = -1;

    if(r->dead || r->gone) return;

    r->busy++;

    rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES];
    unsigned           entry = rtl8xxxu_cam_clear(key->group, key->index, writes);

    trace(r, "%s key %u taken out of CAM entry %u%s", key->group ? "group" : "pairwise", key->index, entry,
          cam_apply(r, writes, entry) ? "" : ": failed");
    leave(r);
}

/// 802.11n and the rate adaptation (ht.c): set_peer, the firmware's commands, AMRR and get_rate.

/**
 * Sends the RTL8188C or RTL8192C's firmware a command, as rtwn_fw_cmd() does: once its mailbox is empty, the extended
 * bytes first, then the mailbox's word, which starts the firmware.
 */
static bool fw_cmd(rtl8xxxu *r, uint8_t id, const uint8_t *message, unsigned length)
{
    unsigned tries = 0;

    while(read_1(r, R92C_HMETFR) & (1u << r->fwcur))
        if(++tries >= FW_TRIES || r->failed)
        {
            trace(r, "firmware command %u not sent: mailbox %u stays busy (HMETFR %02X)", id, r->fwcur,
                  read_1(r, R92C_HMETFR));
            return false;
        }

    uint32_t box;
    uint16_t ext;

    if(rtl8xxxu_h2c(id, message, length, &box, &ext)) write_2(r, R92C_HMEBOX_EXT(r->fwcur), ext);

    write_4(r, R92C_HMEBOX(r->fwcur), box);
    r->fwcur = (r->fwcur + 1) % R92C_H2C_NBOX;
    return !r->failed;
}

/** The text of a rate index, for the log: "MCS 7", "54 Mbit/s". */
static void rate_text(char *text, size_t size, unsigned rate_index)
{
    uint32_t kbps = rtl8xxxu_rate_kbps(rate_index, false, false);

    if(rate_index >= RTL8XXXU_RATE_MCS0)
        dos64k_format(text, size, "MCS %u", rate_index - RTL8XXXU_RATE_MCS0);
    else
        dos64k_format(text, size, "%u%s Mbit/s", kbps / 1000, kbps % 1000 ? ".5" : "");
}

/** The EDCA parameters of the network's WMM, as rtwn_updateedca() sets them, and the slot, as rtwn_updateslot(). */
static void update_edca(rtl8xxxu *r, const dos64_wifi_peer *peer)
{
    static const uint16_t reg[4] = {R92C_EDCA_BE_PARAM, R92C_EDCA_BK_PARAM, R92C_EDCA_VI_PARAM, R92C_EDCA_VO_PARAM};

    write_1(r, R92C_SLOT, r->link.slot);

    if(!r->link.qos)
    {
        trace(r, "slot %u us; EDCA stays 802.11g's, without QoS", r->link.slot);
        return;
    }

    for(unsigned ac = 0; ac < 4; ac++) write_4(r, reg[ac], rtl8xxxu_edca_param(&peer->edca[ac], r->link.slot));

    write_1(r, R92C_ACMHWCTRL, rtl8xxxu_acm(peer->edca));
    trace(r, "slot %u us; EDCA of the network's WMM: BE %08X, BK %08X, VI %08X, VO %08X, ACMHWCTRL %02X", r->link.slot,
          read_4(r, R92C_EDCA_BE_PARAM), read_4(r, R92C_EDCA_BK_PARAM), read_4(r, R92C_EDCA_VI_PARAM),
          read_4(r, R92C_EDCA_VO_PARAM), read_1(r, R92C_ACMHWCTRL));
}

/**
 * The RTL8188C and RTL8192C's rate adaptation, in their firmware: FreeBSD's media status of the station joined
 * (JOINBSS_RPT), then rtwn_r92c_ra_init()'s MACID_CONFIG of the broadcast MAC ID with the basic rates and of the BSS's
 * with every rate both have, the MCS among them and the short guard interval as FreeBSD's r92c_send_ra_cmd() adds
 * them, and the first rates of each.
 */
static void ra_init_92c(rtl8xxxu *r)
{
    uint8_t status = R92C_MSTATUS_ASSOC, command[5];
    bool    joined = fw_cmd(r, R92C_CMD_JOINBSS_RPT, &status, 1);

    rtl8xxxu_macid_config(R92C_MACID_BC, rtl8xxxu_ra_mask(&r->link, true), false, command);

    bool bc = fw_cmd(r, R92C_CMD_MACID_CONFIG, command, sizeof(command));

    write_1(r, R92C_INIDATA_RATE_SEL(R92C_MACID_BC), r->link.max_basic);
    rtl8xxxu_macid_config(R92C_MACID_BSS, rtl8xxxu_ra_mask(&r->link, false), r->link.short_gi, command);

    bool bss = fw_cmd(r, R92C_CMD_MACID_CONFIG, command, sizeof(command));

    write_1(r, R92C_INIDATA_RATE_SEL(R92C_MACID_BSS), r->link.max_rate);

    if(r->link.bw40) trace(r, "on the network's 40 MHz: frames received and sent at 40 MHz");

    char fastest[16];

    rate_text(fastest, sizeof(fastest), r->link.max_rate);
    trace(r,
          "the firmware's rate adaptation: media status %s; MACID_CONFIG broadcast %08X %s, BSS %08X%s %s (mode %u, "
          "up to %s)",
          joined ? "sent" : "not sent", rtl8xxxu_ra_mask(&r->link, true), bc ? "sent" : "not sent",
          rtl8xxxu_ra_mask(&r->link, false), r->link.short_gi ? " with the short guard interval" : "",
          bss ? "sent" : "not sent", r->link.mode, fastest);
}

/**
 * The RTL8188E's, in the driver, as rtwn_r88e_ra_init() and urtwn set it up: the response rates of the rates both
 * have (the RTS rate is the protection's, D310), the chip's reports of frames sent turned on, and AMRR from the slowest
 * rate.
 */
static void ra_init_88e(rtl8xxxu *r)
{
    write_4(r, R92C_RRSR, RW(read_4(r, R92C_RRSR), R92C_RRSR_RATE_BITMAP, r->link.rates & 0xFFF));
    write_1(r, R88E_TX_RPT_CTRL, read_1(r, R88E_TX_RPT_CTRL) | R88E_TX_RPT_CTRL_EN);

    rtl8xxxu_amrr_init(&r->amrr);
    r->amrr.rate    = rtl8xxxu_amrr_start(r->link.ladder_count, r->heard, r->heard_dbm);
    r->amrr_acked   = r->stats.tx_acked;
    r->amrr_retried = r->stats.tx_retried;

    char first[16], last[16], start[16];

    rate_text(first, sizeof(first), r->link.ladder[0]);
    rate_text(last, sizeof(last), r->link.ladder[r->link.ladder_count - 1]);
    rate_text(start, sizeof(start), r->link.ladder[r->amrr.rate]);
    trace(
        r,
        "the driver's rate adaptation (AMRR): %u rates, %s to %s, from %s for a signal of %d dBm%s%s; mode %u%s; RRSR "
        "%08X, TX_RPT_CTRL %02X",
        r->link.ladder_count, first, last, start, r->heard ? r->heard_dbm : 0, r->heard ? "" : " (not heard)",
        r->link.short_gi ? ", the short guard interval" : "", r->link.mode,
        r->link.force_11b ? " (802.11b's alone)" : "", read_4(r, R92C_RRSR), read_1(r, R88E_TX_RPT_CTRL));
}

/** Undoes set_peer as rtwn_newstate() leaves its RUN state: no media status, 802.11g's EDCA, the long slot. */
static void unlink_peer(rtl8xxxu *r)
{
    r->linked = false;

    // Every Block Ack session ended with the connection.
    r->tx_ba = 0;
    r->rx_ba = 0;

    // Back to 20 MHz on the channel.
    if(r->link.bw40) set_chan(r, r->channel);

    if(r->timer >= 0)
    {
        dos64k_timer_remove(r->timer);
        r->timer = -1;
    }

    if(r->chip & RTL8XXXU_CHIP_88E)
        write_4(r, R92C_RRSR, RW(read_4(r, R92C_RRSR), R92C_RRSR_RATE_BITMAP, R92C_RRSR_RATE_CCK_ONLY_1M));
    else
    {
        uint8_t status = R92C_MSTATUS_DISASSOC;

        fw_cmd(r, R92C_CMD_JOINBSS_RPT, &status, 1);
    }

    edca_init(r);
    write_1(r, R92C_SLOT, DUR_DS_SLOT);
    write_4(r, R92C_WMAC_TRXPTCL_CTL, read_4(r, R92C_WMAC_TRXPTCL_CTL) & ~R92C_WMAC_TRXPTCL_CTL_SHORT);
    trace(r, "the access point is gone: rate adaptation stopped, EDCA 802.11g's, slot %u us", DUR_DS_SLOT);
}

/**
 * A Block Ack session of the layer's (D309). The chip receives A-MPDUs and answers them with Block Acks itself, as it
 * does for FreeBSD's rtwn, which tells it nothing of a session: one to receive in is only noted. One to send in has
 * the frames of its TID go with the descriptor's aggregation bits from then on, for the chip to put those waiting in
 * its queue in an A-MPDU.
 */
static int wifi_block_ack(void *context, const dos64_wifi_block_ack *session)
{
    rtl8xxxu *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    if(session->tid >= 8 || !r->linked || !r->link.ht) return -DOS64_E_NOT_SUPPORTED;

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
            r->tx_ba |= bit;
            r->tx_ba_max[session->tid] = (uint8_t)rtl8xxxu_tx_max_agg(session->buffer);
            trace(r,
                  "Block Ack session of TID %u: A-MPDUs sent, the access point's window %u frames, from sequence "
                  "number %u: MAX_AGG %u, least spacing %u",
                  session->tid, session->buffer, session->start, r->tx_ba_max[session->tid], r->link.density);
            return 0;
        case DOS64_WIFI_BA_TX_STOP:
            r->tx_ba &= (uint8_t)~bit;
            trace(r, "Block Ack session of TID %u, A-MPDUs sent, ended: %u frames sent for A-MPDUs so far",
                  session->tid, r->tx_aggregated);
            return 0;
        default:
            return -DOS64_E_NOT_SUPPORTED;
    }
}

static void calibrate(void *slot);

/** The preamble of the chip's own answers, as FreeBSD's rtwn_set_ack_preamble() sets it, and how frames are protected
 * (D310), from the link's protection. */
static void apply_protection(rtl8xxxu *r, bool log)
{
    uint32_t trxptcl = read_4(r, R92C_WMAC_TRXPTCL_CTL);
    unsigned rts     = rtl8xxxu_tx_rts_rate(&r->link, -1);

    write_4(r, R92C_WMAC_TRXPTCL_CTL,
            r->link.short_preamble ? trxptcl | R92C_WMAC_TRXPTCL_CTL_SHORT : trxptcl & ~R92C_WMAC_TRXPTCL_CTL_SHORT);

    // Before a frame at the firmware's rate the chip sends its RTS at INIRTS_RATE_SEL's rate, whatever the descriptor
    // says: the fastest basic CCK rate while the ERP element asks for protection, for stations of 802.11b to hear it,
    // and OFDM's 24 Mbit/s while 802.11n's protection alone is asked for: a CCK RTS reserves the primary 20 MHz alone
    // (D310).
    write_1(r, R92C_INIRTS_RATE_SEL, (uint8_t)rts);

    if(!log) return;

    char rts_text[16];

    rate_text(rts_text, sizeof(rts_text), rts);
    trace(r,
          "protection: HT protection %u, ERP protection %s, %s preamble: HT frames %s, OFDM frames %s; RTS at %s; "
          "WMAC_TRXPTCL_CTL %08X",
          r->link.ht_protection, r->link.erp_protection ? "asked for" : "not asked for",
          r->link.short_preamble ? "short" : "long",
          rtl8xxxu_tx_protection(&r->link, RTL8XXXU_RATE_MCS0) == RTL8XXXU_PROT_RTSCTS ? "after RTS and CTS"
                                                                                       : "as they are",
          rtl8xxxu_tx_protection(&r->link, RTL8XXXU_RATE_OFDM54) == RTL8XXXU_PROT_CTSONLY ? "after a CTS to itself"
                                                                                          : "as they are",
          rts_text, read_4(r, R92C_WMAC_TRXPTCL_CTL));
}

/** The network's protection changed in a later beacon (D317): the link's, and the chip's preamble, follow it. */
static int wifi_update_peer(void *context, const dos64_wifi_peer *peer)
{
    rtl8xxxu *r = context;

    if(r->dead || r->gone || !r->linked) return -DOS64_E_NOT_READY;

    r->busy++;
    rtl8xxxu_link_protection(&r->link, peer);

    // A router may turn protection on and off every second or so: the first changes, then one in a hundred.
    ++r->protection_updates;
    apply_protection(r, r->protection_updates <= 5 || r->protection_updates % 100 == 0);

    int result = r->failed ? -DOS64_E_NOT_READY : 0;

    leave(r);
    return result;
}

static int wifi_set_peer(void *context, const dos64_wifi_peer *peer)
{
    rtl8xxxu *r = context;

    if(r->dead || r->gone) return -DOS64_E_NOT_READY;

    r->busy++;

    if(!peer)
    {
        if(r->linked) unlink_peer(r);

        int result = r->failed ? -DOS64_E_NOT_READY : 0;

        leave(r);
        return result;
    }

    // Another access point without the last one's end: that one's undone first.
    if(r->linked) unlink_peer(r);

    if(!rtl8xxxu_link_init(&r->link, r->chip, peer))
    {
        trace(r, "the access point has no rate the chip sends");
        leave(r);
        return -DOS64_E_NOT_SUPPORTED;
    }

    const uint8_t *b = peer->bssid;

    trace(r,
          "the access point %02X:%02X:%02X:%02X:%02X:%02X, AID %u, channel %u: %s%s, rates %07X, basic %03X, HT "
          "capabilities %04X, MCS %02X %02X",
          b[0], b[1], b[2], b[3], b[4], b[5], peer->aid, peer->channel,
          r->link.bw40 ? "802.11n at 40 MHz"
          : r->link.ht ? "802.11n at 20 MHz"
                       : "802.11b and g",
          r->link.qos ? " with QoS" : "", r->link.rates, r->link.basic, peer->ht.capabilities, peer->ht.mcs[0],
          peer->ht.mcs[1]);

    write_2(r, R92C_BCN_INTERVAL, peer->interval);
    update_edca(r, peer);

    r->protection_updates = 0;
    apply_protection(r, true);

    if(r->chip & RTL8XXXU_CHIP_88E)
        ra_init_88e(r);
    else
        ra_init_92c(r);

    r->avg_pwdb = -1;
    r->linked   = true;

    // The network's 40 MHz, on its primary channel.
    if(r->link.bw40)
        set_chan(r, r->link.primary);
    else if(peer->flags & DOS64_WIFI_PEER_40MHZ)
        trace(r, "the network allows 40 MHz, but the station was joined on 20 MHz (its HT operation %02X)",
              peer->ht_operation[1]);

    if(r->timer < 0) r->timer = dos64k_timer_add(CALIB_MS, calibrate, r->slot);

    if(r->timer < 0) trace(r, "no timer for the rate adaptation (error %d): its rate stays the first", -r->timer);

    int result = r->failed ? -DOS64_E_NOT_READY : 0;

    leave(r);
    return result;
}

/**
 * Every 2 seconds while joined, as urtwn_calib_cb() and rtwn_calib(): the RTL8188E's AMRR chooses the rate from the
 * reports of frames sent; the RTL8188C and RTL8192C's firmware is told the average signal, for its rate adaptation.
 * Skipped while the device is busy with the layer's calls.
 */
static void calibrate(void *slot)
{
    rtl8xxxu *r = *(rtl8xxxu *volatile *)slot;

    if(!r || r->busy || r->dead || r->gone || !r->linked) return;

    r = enter(slot);

    // What was received, every 30 seconds while frames come: the transfers and frames, and what was dropped of them.
    if(++r->calibrations % STATS_EVERY == 0 && r->stats.frames != r->stats_logged)
    {
        r->stats_logged = r->stats.frames;
        trace(r,
              "received %u transfers, %u frames; dropped: FCS %u, ICV %u, short %u, cut %u, empty %u, no room %u; "
              "%u reports; sent %u, %u for A-MPDUs, %u failed",
              r->stats.transfers, r->stats.frames, r->stats.crc_errors, r->stats.icv_errors, r->stats.too_short,
              r->stats.truncated, r->stats.empty, r->rx_overruns, r->stats.reports, r->sent, r->tx_aggregated,
              r->send_failures);
    }

    if(r->chip & RTL8XXXU_CHIP_88E)
    {
        r->amrr.txcnt += r->stats.tx_acked - r->amrr_acked;
        r->amrr.retrycnt += r->stats.tx_retried - r->amrr_retried;
        r->amrr_acked   = r->stats.tx_acked;
        r->amrr_retried = r->stats.tx_retried;

        unsigned txcnt = r->amrr.txcnt, retrycnt = r->amrr.retrycnt;
        int      change = rtl8xxxu_amrr_choose(&r->amrr, r->link.ladder_count);

        if(change && (++r->rate_changes <= RATES_SHOWN || r->rate_changes % 100 == 0))
        {
            char rate[16], final[16];

            rate_text(rate, sizeof(rate), r->link.ladder[r->amrr.rate]);
            rate_text(final, sizeof(final), r->stats.tx_final_rate < RTL8XXXU_RATE_COUNT ? r->stats.tx_final_rate : 0);
            trace(r, "AMRR: %s to %s, after %u frames acknowledged, %u retried; the last report's rate %s",
                  change > 0 ? "up" : "down", rate, txcnt, retrycnt, final);
        }
    }
    else if(r->avg_pwdb >= 0)
    {
        // struct r92c_fw_cmd_rssi: the BSS's MAC ID, a reserved byte, the signal.
        uint8_t command[3] = {R92C_MACID_BSS, 0, (uint8_t)r->avg_pwdb};

        fw_cmd(r, R92C_CMD_RSSI_SETTING, command, sizeof(command));
    }

    leave(r);
}

/**
 * The rate data goes to the access point at, at 40 MHz on the network's 40: the RTL8188E's AMRR's choice; for the
 * RTL8188C and RTL8192C, whose firmware tells the host nothing of its choice, the fastest rate its rate adaptation is
 * allowed.
 */
static int wifi_get_rate(void *context, dos64_wifi_rate *rate)
{
    rtl8xxxu *r = context;

    if(!r->linked) return -DOS64_E_NOT_READY;

    unsigned index = r->chip & RTL8XXXU_CHIP_88E ? r->link.ladder[r->amrr.rate] : r->link.max_rate;
    bool     sgi   = index >= RTL8XXXU_RATE_MCS0 && r->link.short_gi;

    bool wide = index >= RTL8XXXU_RATE_MCS0 && r->link.bw40;

    rate->kbps  = rtl8xxxu_rate_kbps(index, wide, sgi);
    rate->mcs   = index >= RTL8XXXU_RATE_MCS0 ? (uint8_t)(index - RTL8XXXU_RATE_MCS0) : DOS64_WIFI_NO_MCS;
    rate->flags = (uint8_t)((sgi ? DOS64_WIFI_RATE_SHORT_GI : 0) | (wide ? DOS64_WIFI_RATE_40MHZ : 0));
    return 0;
}

/** Makes the adapter a Wi-Fi device of the kernel's, which tunes it and scans with it from then on. */
static bool start_wifi(rtl8xxxu *r)
{
    r->tx = dos64k_alloc(TX_SIZE);

    if(!r->tx)
    {
        say(r, "no memory for its transmit buffer");
        return false;
    }

    r->wifi.size          = sizeof(r->wifi);
    r->wifi.driver        = "RTL8XXXU";
    r->wifi.context       = r;
    r->wifi.channel_count = sizeof(channels) / sizeof(channels[0]);
    r->wifi.channels      = channels;
    r->wifi.set_channel   = wifi_set_channel;
    r->wifi.set_filter    = wifi_set_filter;
    r->wifi.transmit      = wifi_transmit;
    r->wifi.set_key       = wifi_set_key;
    r->wifi.delete_key    = wifi_delete_key;
    memcpy(r->wifi.mac, r->mac, 6);

    // 802.11n (D297): the rate adaptation chooses data frames' rates, QoS data frames go by their TID's queue.
    // Block Ack sessions (D309): A-MPDUs received, which the chip acknowledges, their frames left to the layer to put
    // in order; and sent, by the chip, in the sessions the layer sets up.
    r->wifi.flags       = DOS64_WIFI_DEVICE_RATE_CONTROL | DOS64_WIFI_DEVICE_QOS | DOS64_WIFI_DEVICE_AMPDU_RX |
                          DOS64_WIFI_DEVICE_AMPDU_TX;
    r->wifi.set_peer    = wifi_set_peer;
    r->wifi.get_rate    = wifi_get_rate;
    r->wifi.block_ack   = wifi_block_ack;
    r->wifi.update_peer = wifi_update_peer;
    rtl8xxxu_ht_capabilities(r->chip, &r->wifi.ht.capabilities, &r->wifi.ht.ampdu, r->wifi.ht.mcs);
    r->wifi.wide.widths = DOS64_WIFI_WIDTH_40;

    const uint8_t *m = r->wifi.ht.mcs;

    trace(r,
          "802.11n: HT capabilities %04X, A-MPDU parameters %02X, MCS %02X %02X, TX MCS set %02X; data rates by %s; "
          "QoS data frames",
          r->wifi.ht.capabilities, r->wifi.ht.ampdu, m[0], m[1], m[12],
          r->chip & RTL8XXXU_CHIP_88E ? "the driver's AMRR" : "the firmware's rate adaptation");

    // Registered before the layer's first calls, which it makes as it registers: frames go to it from then on.
    r->registered = true;

    int index = dos64k_wifi_register(&r->wifi);

    if(index < 0)
    {
        r->registered = false;
        say(r, "the kernel does not take it as a Wi-Fi device (error %d)", -index);
        return false;
    }

    say(r, "Wi-Fi device %s; %u bulk OUT endpoints, management frames by %02X", r->wifi.name, r->ntx,
        r->out[rtl8xxxu_tx_pipe(r->ntx, RTL8XXXU_AC_VO)]);
    trace(r,
          "received so far: %u transfers, %u frames; dropped %u with a bad FCS, %u with a bad ICV, %u too short, %u "
          "reports",
          r->stats.transfers, r->stats.frames, r->stats.crc_errors, r->stats.icv_errors, r->stats.too_short,
          r->stats.reports);
    return !r->failed;
}

/// The device's bring-up, in rtwn_init()'s order.

static bool bring_up(rtl8xxxu *r, void *slot)
{
    uint32_t sys_cfg  = read_4(r, R92C_SYS_CFG);
    uint32_t hpon_fsm = read_4(r, R92C_HPON_FSM);

    if(r->failed)
    {
        say(r, "its registers cannot be read");
        return false;
    }

    trace(r, "SYS_CFG %08X, HPON_FSM %08X, MCUFWDL %08X", sys_cfg, hpon_fsm, read_4(r, R92C_MCUFWDL));

    r->slot  = slot;
    r->fwcur = 0;

    if(!rtl8xxxu_identify(r->usb_chip, sys_cfg, hpon_fsm, &r->chip, &r->cut))
    {
        say(r, "a test chip, which is not supported (SYS_CFG %08X)", sys_cfg);
        return false;
    }

    r->ntxchains = rtl8xxxu_tx_chains(r->chip);
    r->nrxchains = rtl8xxxu_rx_chains(r->chip);

    if(!read_rom(r))
    {
        say(r, "its EFUSE ROM cannot be read");
        return false;
    }

    const uint8_t *m    = r->mac;
    bool           r88e = (r->chip & RTL8XXXU_CHIP_88E) != 0;

    if(r88e)
        say(r, "%s, Realtek RTL%s %uT%uR (cut %c), address %02X:%02X:%02X:%02X:%02X:%02X", r->product,
            rtl8xxxu_chip_name(r->chip, r->board_type), r->ntxchains, r->nrxchains, 'A' + r->cut, m[0], m[1], m[2],
            m[3], m[4], m[5]);
    else
        say(r, "%s, Realtek RTL%s %uT%uR (%s, cut %c), address %02X:%02X:%02X:%02X:%02X:%02X", r->product,
            rtl8xxxu_chip_name(r->chip, r->board_type), r->ntxchains, r->nrxchains,
            r->chip & RTL8XXXU_CHIP_UMC ? "UMC" : "TSMC", 'A' + r->cut, m[0], m[1], m[2], m[3], m[4], m[5]);

    // A chip left running, by another system or a driver loaded before, is powered off first, as after a replug.
    // OpenBSD powers only the RTL8188C and RTL8192C off: the RTL8188E's 8051 is reset as its firmware is loaded.
    if(read_1(r, R92C_MCUFWDL) & R92C_MCUFWDL_RDY)
    {
        if(r88e)
            trace(r, "the chip was left running (MCUFWDL %08X): its 8051 is reset with the firmware",
                  read_4(r, R92C_MCUFWDL));
        else
        {
            trace(r, "the chip was left running (MCUFWDL %08X): powered off first", read_4(r, R92C_MCUFWDL));
            power_off(r);
        }
    }

    if(!power_on(r)) return false;

    if(!dma_init(r)) return false;

    // The PHY status's size in the receive descriptor, in units of 8 bytes; the interrupts.
    write_1(r, R92C_RX_DRVINFO_SZ, 4);

    if(r88e)
    {
        // The RTL8188E's interrupts, as rtwn_enable_intr() sets them for USB, told by the bulk IN endpoint.
        write_4(r, R88E_HISR, 0xFFFFFFFF);
        write_4(r, R88E_HIMR, R88E_HIMR_CPWM | R88E_HIMR_CPWM2 | R88E_HIMR_TBDER | R88E_HIMR_PSTIMEOUT);
        write_4(r, R88E_HIMRE, R88E_HIMRE_RXFOVW | R88E_HIMRE_TXFOVW | R88E_HIMRE_RXERR | R88E_HIMRE_TXERR);
        write_1(r, R92C_USB_SPECIAL_OPTION, read_1(r, R92C_USB_SPECIAL_OPTION) | R92C_USB_SPECIAL_OPTION_INT_BULK_SEL);
        trace(r, "interrupts: HIMR %08X, HIMRE %08X, USB_SPECIAL_OPTION %02X", read_4(r, R88E_HIMR),
              read_4(r, R88E_HIMRE), read_1(r, R92C_USB_SPECIAL_OPTION));
    }
    else
    {
        write_4(r, R92C_HISR, 0xFFFFFFFF);
        write_4(r, R92C_HIMR, 0xFFFFFFFF);
    }

    // The MAC address; no link.
    for(int i = 0; i < 6; i++) write_1(r, (uint16_t)(R92C_MACID + i), m[i]);

    write_1(r, R92C_MSR, (read_1(r, R92C_MSR) & ~R92C_MSR_NETTYPE_MASK) | R92C_MSR_NETTYPE_NOLINK);

    rxfilter_init(r);

    // Response rates: CCK's 1 Mbit/s only; short and long retry limits.
    write_4(r, R92C_RRSR, RW(read_4(r, R92C_RRSR), R92C_RRSR_RATE_BITMAP, R92C_RRSR_RATE_CCK_ONLY_1M));
    write_2(r, R92C_RL, SM(R92C_RL_SRL, 0x30) | SM(R92C_RL_LRL, 0x30));

    edca_init(r);

    // Data and response automatic rate fallback retry counts, but the RTL8188E's.
    if(!r88e)
    {
        write_4(r, R92C_DARFRC + 0, 0x00000000);
        write_4(r, R92C_DARFRC + 4, 0x10080404);
        write_4(r, R92C_RARFRC + 0, 0x04030201);
        write_4(r, R92C_RARFRC + 4, 0x08070605);
    }

    write_1(r, R92C_FWHW_TXQ_CTRL, read_1(r, R92C_FWHW_TXQ_CTRL) | R92C_FWHW_TXQ_CTRL_AMPDU_RTY_NEW);
    write_1(r, R92C_ACKTO, 0x40);

    aggr_init(r);

    // Beacons' parameters.
    write_2(r, R92C_BCN_CTRL, (R92C_BCN_CTRL_DIS_TSF_UDT0 << 8) | R92C_BCN_CTRL_DIS_TSF_UDT0);
    write_2(r, R92C_TBTT_PROHIBIT, 0x6404);
    write_1(r, R92C_DRVERLYINT, R92C_DRVERLYINT_INIT_TIME);
    write_1(r, R92C_BCNDMATIM, R92C_BCNDMATIM_INIT_TIME);
    write_2(r, R92C_BCNTCFG, 0x660F);

    // AMPDU aggregation, but the RTL8188E's, whose MAC's values set it.
    if(!r88e)
    {
        write_4(r, R92C_AGGLEN_LMT, 0x99997631);
        write_1(r, R92C_AGGR_BREAK_TIME, 0x16);
        write_2(r, R92C_MAX_AGGR_NUM, 0x0708);
        write_1(r, R92C_BCN_MAX_ERR, 0xFF);
    }

    if(r->failed)
    {
        say(r, "the MAC cannot be set up");
        return false;
    }

    trace(r, "MAC set up: RCR %08X, RRSR %08X", read_4(r, R92C_RCR), read_4(r, R92C_RRSR));

    if(!load_firmware(r)) return false;

    mac_init(r);
    bb_init(r);
    rf_init(r);

    if(r->failed)
    {
        say(r, "the baseband and RF cannot be set up");
        return false;
    }

    // The RTL8188E's MAC transmits and receives from now on.
    if(r88e)
    {
        write_2(r, R92C_CR, read_2(r, R92C_CR) | R92C_CR_MACTXEN | R92C_CR_MACRXEN);
        trace(r, "MAC's transmitter and receiver on: CR %04X", read_2(r, R92C_CR));
    }

    // Turn the CCK and OFDM blocks on.
    bb_write(r, R92C_FPGA0_RFMOD, bb_read(r, R92C_FPGA0_RFMOD) | R92C_RFMOD_CCK_EN);
    bb_write(r, R92C_FPGA0_RFMOD, bb_read(r, R92C_FPGA0_RFMOD) | R92C_RFMOD_OFDM_EN);

    // Invalidate every CAM entry; decryption and encryption with the default keys, of which none is installed until the
    // layer agrees them, the chip passing protected frames as they are till then; hardware sequence numbers.
    write_4(r, R92C_CAMCMD, R92C_CAMCMD_POLLING | R92C_CAMCMD_CLR);
    write_2(r, R92C_SECCFG,
            R92C_SECCFG_TXUCKEY_DEF | R92C_SECCFG_RXUCKEY_DEF | R92C_SECCFG_TXENC_ENA | R92C_SECCFG_RXENC_ENA |
                R92C_SECCFG_TXBCKEY_DEF | R92C_SECCFG_RXBCKEY_DEF);
    write_1(r, R92C_HWSEQ_CTRL, 0xFF);

    iq_calib(r);
    lc_calib(r);

    // The USB interference fix, and the PA's bias, but the RTL8188E's.
    if(!r88e)
    {
        write_1(r, 0xFE40, 0xE0);
        write_1(r, 0xFE41, 0x8D);
        write_1(r, 0xFE42, 0x80);
        pa_bias_init(r);
    }

    // The GPIO; the fix for a lower temperature, but the RTL8188E's.
    write_1(r, R92C_GPIO_MUXCFG, read_1(r, R92C_GPIO_MUXCFG) & ~R92C_GPIO_MUXCFG_ENBT);

    if(!r88e) write_1(r, 0x15, 0xE9);

    set_chan(r, 1);

    if(r->failed)
    {
        say(r, "the chip cannot be calibrated, nor tuned");
        return false;
    }

    trace(r, "on channel 1: RF CHNLBW %05X, CR %04X", rf_read(r, 0, R92C_RF_CHNLBW), read_2(r, R92C_CR));

    return start_rx(r, slot) && start_wifi(r);
}

/// The USB driver.

static const rtl8xxxu_id *find_id(uint16_t vendor, uint16_t product)
{
    for(const rtl8xxxu_id *i = ids; i->vendor; i++)
        if(i->vendor == vendor && i->product == product) return i;

    return NULL;
}

static bool rtl8xxxu_probe(void *context, dos64_usb_device *usb, const dos64_usb_interface *interface)
{
    (void)context;

    const rtl8xxxu_id *id = find_id(interface->vendor, interface->product);

    if(!id) return false;

    // The bulk IN endpoint the frames come in by, and the bulk OUT endpoints, up to 3.
    const dos64_usb_endpoint *in                = NULL;
    unsigned                  ntx               = 0;
    uint8_t                   out[3]            = {0};
    uint16_t                  out_max_packet[3] = {0};

    for(unsigned e = 0; e < interface->endpoint_count && e < 8; e++)
    {
        const dos64_usb_endpoint *ep = &interface->endpoints[e];

        if(ep->type != 2) continue;

        if(ep->address & 0x80)
        {
            if(!in) in = ep;
        }
        else if(ntx++ < 3)
        {
            // In the device's order, which is the queues' priority's, as urtwn_open_pipes() takes them.
            out[ntx - 1]            = ep->address;
            out_max_packet[ntx - 1] = ep->max_packet;
        }
    }

    int slot = -1;

    for(int i = 0; i < DEVICES_MAX && slot < 0; i++)
        if(!devices[i]) slot = i;

    rtl8xxxu *r = slot < 0 ? NULL : dos64k_alloc(sizeof(*r));

    if(!r)
    {
        dos64k_log("rtl8xxxu: %s: %s", interface->name, slot < 0 ? "too many adapters" : "no memory");
        return false;
    }

    r->usb          = usb;
    r->product      = id->name;
    r->usb_chip     = id->chip;
    r->ntx          = ntx;
    r->cam_pairwise = -1;
    r->timer        = -1;
    memcpy(r->out, out, sizeof(out));
    memcpy(r->out_max_packet, out_max_packet, sizeof(out_max_packet));

    for(size_t i = 0; i + 1 < sizeof(r->name) && interface->name[i]; i++) r->name[i] = interface->name[i];

    trace(r, "%04X:%04X, interface %u: %u endpoints, bulk IN %02X, %u bulk OUT", interface->vendor, interface->product,
          interface->number, interface->endpoint_count, in ? in->address : 0, ntx);

    if(!in || ntx == 0 || ntx > 3)
    {
        say(r, "%s: no bulk IN endpoint, or not 1 to 3 bulk OUT endpoints", id->name);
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

    r->in         = in->address;
    devices[slot] = r;
    r->busy       = 1;

    // A device that does not come up stays the driver's, idle, until it is unplugged: its listen, which the driver
    // cannot stop, reaches it through its slot, which only its going empties.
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

static void rtl8xxxu_disconnect(void *context, dos64_usb_device *usb)
{
    (void)context;

    for(int i = 0; i < DEVICES_MAX; i++)
    {
        rtl8xxxu *r = devices[i];

        if(!r || r->usb != usb) continue;

        devices[i]   = NULL;
        r->gone      = true;
        r->listening = false;
        r->linked    = false;

        if(r->timer >= 0) dos64k_timer_remove(r->timer);

        r->timer = -1;

        // The layer calls the device no more once this returns.
        if(r->registered) dos64k_wifi_unregister(&r->wifi);

        r->registered = false;
        say(r, "unplugged; sent %u frames, %u failed; received %u frames", r->sent, r->send_failures, r->stats.frames);

        // Freed now, or when the deferred work that uses it ends.
        r->dead = true;
        r->busy++;
        leave(r);
    }
}

static const dos64_usb_driver rtl8xxxu_driver = {
    .name       = "RTL8XXXU",
    .probe      = rtl8xxxu_probe,
    .disconnect = rtl8xxxu_disconnect,
};

/** Registers with the USB core and stays loaded: adapters are taken as they are plugged in, now or later. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 15 brought the kernel's 802.11 layer.
    if(info->abi < 15)
    {
        dos64k_print("RTL8XXXU.SYS: needs a DOS64 kernel of driver ABI 15 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    int result = dos64k_usb_register(&rtl8xxxu_driver);

    if(result < 0) return result;

    if(!quiet)
        dos64k_print("RTL8XXXU.SYS: waiting for Realtek RTL8188CUS, RTL8192CU and RTL8188EUS USB Wi-Fi adapters");

    return 0;
}