// SPDX-License-Identifier: ISC AND BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2014, 2016 genua gmbh <info@genua.de>
 *   Author: Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2014 Fixup Software Ltd.
 * Copyright (c) 2017, 2019, 2020 Stefan Sperling <stsp@openbsd.org>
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
 *
 * Based on BSD-licensed source modules in the Linux iwlwifi driver, which were used as the reference documentation
 * for OpenBSD's implementation, under this licence:
 *
 * Copyright(c) 2017 Intel Deutschland GmbH
 * Copyright(c) 2018 - 2019 Intel Corporation
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in
 *    the documentation and/or other materials provided with the
 *    distribution.
 *  * Neither the name Intel Corporation nor the names of its
 *    contributors may be used to endorse or promote products derived
 *    from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */
/**
 * @file iwx.c
 * @brief IWX.SYS: Intel's Wi-Fi 6 AX200 and Wi-Fi 6E AX210 on PCI Express, Wi-Fi devices of the kernel's 802.11 layer.
 *
 * Ported from OpenBSD's iwx(4) (if_iwx.c 1.230, if_iwxreg.h 1.75, if_iwxvar.h, ISC licence, by Stefan Sperling, genua
 * and Fixup Software, on Intel's BSD-licensed iwlwifi modules) to DOS64's driver interface, for the discrete AX200
 * (8086:2723) and AX210 (8086:2725): the device's identification and its microcode file (fw.c), iwx_start_hw() and
 * the power-up it runs (iwx_prepare_card_hw(), iwx_apm_init(), the MSI-X causes), the rings, the context information
 * through which the device loads its microcode itself, iwx_ctxt_info_init() for the AX200 and
 * iwx_ctxt_info_gen3_init() with the image loader and the platform NVM for the AX210, the ALIVE notification, the
 * commands, iwx_run_init_mvm_ucode() and iwx_nvm_get() (nvm.c), iwx_init_hw()'s commands, and iwx_rx_pkt() for the
 * packets the firmware writes. Linux's iwlwifi, GPL-2.0 or BSD-3-Clause, was not read: iwx is the only source.
 *
 * The firmware scans for the 802.11 layer, by the layer's scan and scan_status (D345): SCAN_REQ_UMAC as
 * iwx_umac_scan_v14() sends it, with iwlwifi's 6 GHz scan, the frames it hears handed on with their band, and the
 * country it learns of the access points asked for with MCC_UPDATE as it ends. Between scans, and with /LAYERSCAN, when
 * the layer tunes the device channel by channel itself (D290), IWX.SYS makes the device a listener, as iwx does in
 * monitor mode: a PHY context on the channel, a MAC context of the listener type taking every frame, their binding,
 * the monitor's station and its queue, by which frames are sent. Tuning modifies the PHY context; changing band moves
 * the binding to the other band's LMAC when the firmware has one for each (D293).
 *
 * To join a network the layer filters its BSSID: the listener goes, as iwx_deauth() takes it away, and the device
 * becomes a station of the network, as iwx_auth() makes it, with the access point's station and the management
 * queue, by which the layer's authentication, association and data frames go, acknowledged and retried by the
 * firmware, and a session protection that keeps the firmware on the channel meanwhile. When the access point's
 * association response goes by, iwx_run() tells the firmware of the association, its AID and the beacon timing, and
 * starts the firmware's rate scaling for the data frames. What net80211's node gives iwx of the access point is read
 * from its frames as they go by: its beacons, heard while scanning too, and its association response. Every frame
 * again takes the station away, as iwx_run_stop() and iwx_deauth() do, and brings the listener back.
 *
 * CCMP (D298, D313): the keys the layer agrees go in the firmware with set_key, as iwx_add_sta_key() gives them, by
 * SEC_KEY_CMD on the microcode of API 77 and ADD_STA_KEY on one without it, and out with delete_key, as
 * iwx_delete_key(). A protected data frame of the pairwise key then goes without the layer's CCMP header, which the
 * firmware writes with its own packet number, as iwx_tx() leaves it to; a data frame received of a key in the firmware
 * comes decrypted, by the RX_MPDU status iwx_rx_hwdecrypt() reads, with its CCMP header, and is dropped otherwise;
 * the subframes of an A-MSDU the firmware took apart, each with the same packet number, are put together again for
 * the layer, whose replay check takes a packet number once. Management frames are the layer's: the keys go without
 * the management frame protection flag iwx sets. A key the firmware refuses is the layer's, as every key is with
 * /SOFTCCMP, the firmware then sending frames as they are given and handing up protected ones as they came (D293).
 *
 * 802.11n (D297): the device's HT capabilities, of the NVM's SKU and antennas, go to the layer, which advertises them,
 * with their 40 MHz bits when the network operates 40 MHz (D312); the layer then tells, with set_peer, what net80211's
 * node would give iwx of an 802.11n network with WMM: the access point's HT capabilities and protection, and the EDCA
 * parameters. iwx_run()'s HT steps follow: the PHY context's receive chains for MIMO, the access point's station as an
 * HT node, the MAC context with the EDCA parameters and HT protection, the smart FIFO's watermark, and TLC_MNG_CONFIG
 * with the MCS both have, so that the firmware's rate scaling sends at 802.11n's rates. QoS data frames go on a queue
 * of their TID, in which the firmware sets up the Block Ack sessions and sends A-MPDUs itself (D355); the access
 * point's sessions are taken (D342). The rate the firmware's notifications tell is the layer's get_rate.
 *
 * The interrupt only takes the device's causes and leaves the work to deferred work, which hands the frames received
 * to the layer; a command waits for its answer by reading the receive ring itself, so that it needs no interrupt.
 * Each step of the bring-up and of the station is logged with the registers or the statuses that tell how it went, so
 * that one run on real hardware shows where it stops.
 *
 * Left out: the AX201 and AX211 (integrated, they need their SoC's settings), the Bz devices, MSI without MSI-X (the
 * ICT table is not used: the causes are read from their registers), the firmware's debug destination and its error
 * dumps but for the error's name, the firmware's IGTK, power saving, statistics, temperature and RF kill but for
 * logging, and stopping the device.
 */

#include <dos64/driver.h>
#include <stdarg.h>
#include <string.h>

#include "iwx.h"

#define DEVICES_MAX   2
#define RX_RING       IWX_RX_MQ_RING_COUNT_DOS64
#define RBUF_SIZE     4096
#define TX_RING       IWX_DEFAULT_QUEUE_SIZE
#define AGG_QUEUE     2  ///< The first ring of the aggregation queues, one for each TID of QoS data (D355).
#define TX_QUEUES     (AGG_QUEUE + IWX_AGG_TIDS)  ///< The command queue, the station's, and those.
#define FIRMWARE_MAX  (4 * 1024 * 1024)
#define PNVM_MAX      (1024 * 1024)
#define CMD_TIMEOUT   2000  ///< Milliseconds a command's answer is waited for.
#define FRAMES_SHOWN  8     ///< The first frames received go in the log.
#define SENT_SHOWN    16    ///< And the first frames sent, and their status.
#define UNKNOWN_SHOWN 16    ///< And the first notifications not handled.
#define TX_PAYLOAD    2048  ///< A frame's body, after its header, sent from the monitor's queue.
#define LONG_CMD_SIZE 4096  ///< The command queue's buffer of a command longer than its slot, with its header.
#define TX_HIMARK     224   ///< if_iwxvar.h's IWX_TX_RING_HIMARK: frames queued before the queue counts as full.
#define HEARD_MAX     64    ///< Access points whose beacons are remembered, for the one joined.
#define STA_SHOWN     24    ///< In a network: the access point's management frames, and those sent, logged.
#define DATA_SHOWN    8     ///< And the first data frames received and their TX statuses.
#define CRYPTO_SHOWN \
    12                    ///< The first frames the firmware decrypted, those dropped for their decryption, the
                          ///< subframes of A-MSDUs and the frames it encrypts, each.
#define NOTIF_SHOWN  8    ///< And the firmware's notifications of the station: missed beacons.
#define RATES_SHOWN  32   ///< And the rate scaling's changes of rate, then every hundredth.
#define RESTARTS_MAX 8    ///< Restarts of the firmware after a fatal error, before the device is left stopped.
#define TX_IDLE_WAIT 200  ///< Milliseconds the frames queued are given to go before a station is taken away.

/// What the device is, for the 802.11 layer.
#define MODE_NONE     0  ///< Nothing: no context in the firmware.
#define MODE_LISTENER 1  ///< A listener taking every frame, for scanning.
#define MODE_STATION  2  ///< A station of a network, joining it or joined.

#define IWX_RX_MQ_RING_COUNT_DOS64 512  ///< if_iwxvar.h's IWX_RX_MQ_RING_COUNT, IWX_MQ_RX_TABLE_SIZE.

/// The driver's flags of what the firmware said it finished, if_iwxvar.h's.
#define INIT_COMPLETE 0x01
#define PNVM_COMPLETE 0x04

typedef struct
{
    void    *vaddr;
    uint64_t paddr;
    size_t   size;
} dma;

typedef struct
{
    dma      desc, cmd, bc, payload;
    unsigned cur, cur_hw, queued;
    unsigned tail, tail_hw;     ///< The first slot not yet done, of an aggregation queue, whose responses tell it.
    uint16_t fw_queue;          ///< The firmware's number of an aggregation queue enabled; 0 for none (D355).
    bool     narrow[TX_RING];   ///< A command of group 0, sent in the long group.
    uint8_t  slot_fc[TX_RING];  ///< The frame control of the frame of each slot of the queue, for its status.
    uint16_t slot_len[TX_RING];
    uint64_t slot_sent[TX_RING];  ///< When each slot's frame was queued: its TX response's latency (D342).
} tx_ring;

typedef struct
{
    char              name[24];
    uint32_t          pci;
    dos64_pci_info    info;
    volatile uint8_t *mmio;
    uint64_t          mmio_size;
    const iwx_device *dev;
    int               family;
    uint32_t          hw_rev, hw_rf_id, crf_id, cnv_id;
    uint32_t          umac_prph_offset, max_tfd_queue_size, mac_addr_from_csr;
    uint16_t          pcie_cap;
    bool              ltr_enabled;
    bool              msix;
    int               nic_locks;
    uint32_t          intmask, fh_mask, hw_mask, fh_init_mask, hw_init_mask;

    uint8_t     *fw_file;
    size_t       fw_size;
    iwx_firmware fw;
    uint8_t     *pnvm_file;
    size_t       pnvm_size;

    dma      ctxt_info, prph_scratch, prph_info, iml;
    dma      fw_dram[IWX_SECTIONS_MAX];
    unsigned fw_dram_count;
    dma      paging[IWX_SECTIONS_MAX];
    unsigned paging_count;
    dma      pnvm_dma, pnvm_seg[IWX_MAX_DRAM_ENTRY];
    unsigned pnvm_segs;
    uint32_t pnvm_total, pnvm_version;

    tx_ring  txq[TX_QUEUES];
    dma      rx_free, rx_stat, rx_used, rx_buf[RX_RING];
    unsigned rx_cur;

    // What the interrupt took, for deferred work: CSR_INT and FH_INT_STATUS, or the MSI-X causes.
    uint32_t pend_int, pend_fh;
    bool     service_queued, in_service;
    int      timer;

    // The command waited for.
    int     wait_idx;
    bool    cmd_done;
    uint8_t resp[RBUF_SIZE];
    size_t  resp_len;
    bool    resp_failed;

    bool      alive_seen;
    iwx_alive alive;
    uint32_t  init_complete;
    bool      dead, rfkill;
    unsigned  restarts;  ///< Restarts of the firmware after its fatal errors (D342).

    iwx_nvm            nvm;
    iwx_ht_caps        ht;   ///< The device's 802.11n, of its NVM.
    iwx_vht_caps       vht;  ///< Its 802.11ac.
    iwx_he_caps        he;   ///< And its 802.11ax.
    uint8_t            mac[6];
    iwx_channel        channels[IWX_CHANNELS_MAX];
    dos64_wifi_channel wifi_channels[IWX_CHANNELS_MAX];
    unsigned           channel_count;
    int                rate_n_flags_version;
    int                mode;           ///< MODE_*.
    iwx_chandef        chan;           ///< The PHY context's channel: of 0 MHz before the first.
    char               country[2];     ///< The country the 802.11 layer told, as MCC_UPDATE took it.
    uint16_t           mcc;            ///< The regulatory domain MCC_UPDATE's last answer named.
    uint32_t           mcc_status;     ///< And its status.
    uint16_t           chub_mcc;       ///< The domain the firmware found by itself, MCC_CHUB_UPDATE's (D342).
    uint8_t            chub_source;    ///< Its source.
    bool               chub_pending;   ///< It is to be asked for with MCC_UPDATE.
    unsigned           country_tries;  ///< MCC_UPDATEs sent for it.

    // The access points heard, for the one the layer joins: iwx keeps them in net80211's nodes.
    iwx_bss  heard[HEARD_MAX];
    uint64_t heard_at[HEARD_MAX];

    // The station: the access point, and what was done of iwx_auth() and iwx_run().
    iwx_bss         bss;
    bool            beacon_seen;    ///< A beacon of the access point was heard since the station was added.
    bool            te_active;      ///< The session protection is on.
    bool            assoc_pending;  ///< The access point answered the association: iwx_run() is due.
    bool            associated;     ///< iwx_run() was done.
    bool            rate_scaling;   ///< The firmware's rate scaling took the access point's rates.
    bool            peer_pending;  ///< The layer told of the access point, with set_peer: iwx_run()'s HT steps are due.
    bool            peer_known;    ///< It did, and they were done: sc->bss has its HT and QoS.
    bool            peer_copied;   ///< It told while the contexts were busy: peer_copy is to be taken (D345).
    dos64_wifi_peer peer_copy;
    bool            ops_busy;    ///< A change of the contexts is under way: the commands are not nested.
    unsigned        rx_chains;   ///< The PHY context's receive chains: 1, 2 for an 802.11n network with MIMO.
    bool            width_told;  ///< The firmware refused the wider channel: the access point is to be told of 20 MHz.
    bool            narrow_24;   ///< 2.4 GHz's secondary channel was found busy: 20 MHz there from then on (D342).
    uint8_t         narrow_bands;  ///< The bands, by IWX_PHY_BAND_*, whose stations send on 20 MHz from then on (D355).
    bool            narrow_pending;  ///< The station is to go to 20 MHz, once the contexts are free.
    bool     tx_narrow;       ///< At 5 or 6 GHz, a secondary channel busy: it sends on 20 MHz, receives on all (D355).
    uint64_t tx_since;        ///< The last TX response, or the first frame queued after none: the stall watch's.
    bool     tx_stall_shown;  ///< The stall going on was logged.
    unsigned tx_stalls;       ///< Stalls of the queue, each logged.
    iwx_rate rate;            ///< The data frames' rate, as the rate scaling last told it; kbps 0 for none yet.

    // CCMP in the firmware (D313): the keys the layer was told it took, and those it has.
    iwx_keys  keys;
    bool      fw_key[1 + 4];  ///< The firmware has the pairwise key, and the group key of each ID.
    bool      soft_ccmp;      ///< /SOFTCCMP: no key is given to the firmware.
    iwx_amsdu amsdu;          ///< The A-MSDU being put together again of the subframes the firmware gives.
    unsigned  amsdu_idle;     ///< Passes of the receive ring that brought it nothing.
    unsigned  rx_decrypted, rx_trimmed, rx_amsdus, rx_crypto_dropped[IWX_RX_MGMT_DECRYPTED + 1];
    unsigned  rx_mgmt_decrypted, mgmt_shown;  ///< Management frames the firmware decrypted, handed on (D342).
    uint8_t   baid[IWX_BA_TIDS];              ///< The BAID of each TID's Block Ack session, or IWX_NO_BAID.
    bool      no_ampdu;                       ///< /NOAMPDU: the access point's Block Ack sessions are declined.
    bool      no_ampdu_tx;                    ///< /NOAMPDUTX, or /NOAMPDU: no A-MPDU is sent (D355).
    uint8_t   tid_wanted;                     ///< TIDs whose QoS data are to have their queue, once the contexts
                                              ///< are free (D355);
    uint8_t   tid_failed;                     ///< and those whose queue the firmware did not give.
    bool      mfp;  ///< The association asked for protected management frames: the pairwise key protects them too.
    unsigned  agg_sent, ba_notifs, ba_shown;  ///< Frames queued to aggregation queues, and BA_NOTIFs.
    unsigned  ba_txed, ba_done, agg_tx_resp;  ///< Frames the BA_NOTIFs said sent and acknowledged; A-MPDU responses.
    unsigned  bars_made, bars_shown;          ///< Block Ack Requests the firmware took, told the layer.
    unsigned  tx_encrypted, crypto_shown, crypto_drop_shown, amsdu_shown;
    uint32_t  rate_n_flags;  ///< That rate, as the firmware gave it.
    unsigned  rate_changes;
    uint64_t  sta_started;
    unsigned  sta_rx_shown, sta_tx_shown, data_rx_shown, data_tx_shown, notif_shown, monitor_shown;

    // The latency diagnostics (D342): who drained the receive ring, how long TX responses took, by period.
    bool     from_tick;               ///< The 20 ms tick, not an interrupt, runs service().
    unsigned irqs, rx_irq, rx_tick;   ///< Interrupts, and receive buffers drained after one and by the tick.
    unsigned tx_done, tx_slow;        ///< TX responses, and those of 20 ms or more.
    unsigned tx_failed_period;        ///< TX responses of a frame that did not go, in the period.
    unsigned rx_data_period;          ///< Data frames handed to the layer in the period.
    uint64_t tx_latency, tx_longest;  ///< Their milliseconds in all, and the longest.
    uint64_t period_at;               ///< When the period logged last began.
    unsigned periods;                 ///< Periods logged.

    // The firmware's own scan (D345).
    bool                         fw_scan;          ///< The firmware scans for the layer: SCAN_CFG taken, no /LAYERSCAN.
    bool                         scanning;         ///< SCAN_REQ_UMAC was taken, and its end not yet notified.
    bool                         scan_listener;    ///< The listener went for it: back once it ends.
    int                          scan_result;      ///< 0, or a negated DOS64_E_* code of how it ended.
    unsigned                     scan_channels;    ///< The channels it goes through.
    unsigned                     scan_frames;      ///< Frames handed on meanwhile.
    unsigned                     scans;            ///< Scans asked for.
    bool                         scan_6ghz;        ///< It is of 6 GHz.
    uint64_t                     scan_started;     ///< When it was asked for.
    uint64_t                     fw_started;       ///< When the firmware last started.
    uint64_t                     passive_6ghz_at;  ///< When it last listened on 6 GHz, no channel being enabled there.
    struct iwx_scan_req_umac_v17 scan_cmd;

    dos64_wifi_device wifi;
    bool              registered;
    unsigned          frames, frames_shown, dropped, sent, sent_shown, tx_failed, unknown_shown;
} iwx_softc;

static iwx_softc *devices[DEVICES_MAX];
static bool       quiet;
static bool       soft_ccmp;    ///< /SOFTCCMP: CCMP is left to the 802.11 layer.
static bool       no_ampdu;     ///< /NOAMPDU: no A-MPDU is received, nor sent.
static bool       no_ampdu_tx;  ///< /NOAMPDUTX: no A-MPDU is sent (D355).
static bool       ht_only;      ///< /11N: 802.11n at most, no 802.11ac or ax (D355).
static bool       layer_scan;   ///< /LAYERSCAN: the 802.11 layer scans channel by channel, not the firmware (D345).

/// The log.

static void trace(const iwx_softc *sc, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void trace(const iwx_softc *sc, const char *format, ...)
{
    char    line[224];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);
    dos64k_log("iwx: %s: %s", sc->name, line);
}

/** A line on the console, unless /Q, and in the log. */
static void say(const iwx_softc *sc, const char *format, ...) __attribute__((format(printf, 2, 3)));

static void say(const iwx_softc *sc, const char *format, ...)
{
    char    line[200];
    va_list arguments;

    va_start(arguments, format);
    dos64k_vformat(line, sizeof(line), format, arguments);
    va_end(arguments);

    if(quiet)
        dos64k_log("iwx: %s: %s", sc->name, line);
    else
        dos64k_print("IWX.SYS: %s: %s", sc->name, line);
}

/// Registers: if_iwxreg.h's IWX_READ() and its kin, and DELAY().

static uint32_t READ(iwx_softc *sc, uint32_t reg) { return *(volatile uint32_t *)(sc->mmio + reg); }

static void WRITE(iwx_softc *sc, uint32_t reg, uint32_t value)
{
    // What was written to DMA memory is there before the device is told.
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *(volatile uint32_t *)(sc->mmio + reg) = value;
}

static void WRITE_1(iwx_softc *sc, uint32_t reg, uint8_t value)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *(volatile uint8_t *)(sc->mmio + reg) = value;
}

static void SETBITS(iwx_softc *sc, uint32_t reg, uint32_t mask) { WRITE(sc, reg, READ(sc, reg) | mask); }

static void CLRBITS(iwx_softc *sc, uint32_t reg, uint32_t mask) { WRITE(sc, reg, READ(sc, reg) & ~mask); }

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;

    __asm__ volatile("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/** Waits @p us microseconds: about one for each read of port 80h, and whole milliseconds from 1 ms. */
static void DELAY(uint32_t us)
{
    if(us >= 1000)
    {
        uint64_t until = dos64k_ticks() + (us + 999) / 1000;

        while(dos64k_ticks() < until) __asm__ volatile("pause");

        return;
    }

    for(uint32_t i = 0; i < us; i++) (void)inb(0x80);
}

/** iwx_poll_bit(): whether @p reg's @p mask bits became @p bits within @p timo microseconds. */
static bool poll_bit(iwx_softc *sc, uint32_t reg, uint32_t bits, uint32_t mask, int timo)
{
    for(;;)
    {
        if((READ(sc, reg) & mask) == (bits & mask)) return true;

        if(timo < 10) return false;

        timo -= 10;
        DELAY(10);
    }
}

/// The periphery's registers, through the HBUS: iwx_read_prph() and its kin.

static uint32_t prph_mask(iwx_softc *sc) { return sc->family >= IWX_FAMILY_AX210 ? 0x00FFFFFF : 0x000FFFFF; }

static uint32_t read_prph(iwx_softc *sc, uint32_t addr)
{
    WRITE(sc, IWX_HBUS_TARG_PRPH_RADDR, (addr & prph_mask(sc)) | 3u << 24);
    return READ(sc, IWX_HBUS_TARG_PRPH_RDAT);
}

static void write_prph(iwx_softc *sc, uint32_t addr, uint32_t value)
{
    WRITE(sc, IWX_HBUS_TARG_PRPH_WADDR, (addr & prph_mask(sc)) | 3u << 24);
    WRITE(sc, IWX_HBUS_TARG_PRPH_WDAT, value);
}

static uint32_t read_umac_prph(iwx_softc *sc, uint32_t addr) { return read_prph(sc, addr + sc->umac_prph_offset); }

static void write_umac_prph(iwx_softc *sc, uint32_t addr, uint32_t value)
{ write_prph(sc, addr + sc->umac_prph_offset, value); }

/** iwx_nic_lock(): keeps the MAC awake for the periphery's registers. */
static bool nic_lock(iwx_softc *sc)
{
    if(sc->nic_locks > 0)
    {
        sc->nic_locks++;
        return true;
    }

    SETBITS(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
    DELAY(2);

    if(poll_bit(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_VAL_MAC_ACCESS_EN,
                IWX_CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY | IWX_CSR_GP_CNTRL_REG_FLAG_GOING_TO_SLEEP, 150000))
    {
        sc->nic_locks++;
        return true;
    }

    trace(sc, "acquiring the device failed (GP_CNTRL %08X)", READ(sc, IWX_CSR_GP_CNTRL));
    return false;
}

static void nic_unlock(iwx_softc *sc)
{
    if(sc->nic_locks > 0 && --sc->nic_locks == 0)
        CLRBITS(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_MAC_ACCESS_REQ);
}

/** iwx_read_mem(): @p dwords words of the device's memory at @p addr. */
static bool read_mem(iwx_softc *sc, uint32_t addr, uint32_t *values, unsigned dwords)
{
    if(!nic_lock(sc)) return false;

    WRITE(sc, IWX_HBUS_TARG_MEM_RADDR, addr);

    for(unsigned i = 0; i < dwords; i++) values[i] = READ(sc, IWX_HBUS_TARG_MEM_RDAT);

    nic_unlock(sc);
    return true;
}

/// DMA memory: iwx_dma_contig_alloc(), page aligned, which is aligned enough for every ring.

static bool dma_alloc(dma *d, size_t size)
{
    d->vaddr = dos64k_dma_alloc(size, &d->paddr);
    d->size  = d->vaddr ? size : 0;
    return d->vaddr != NULL;
}

static void dma_free(dma *d)
{
    if(d->vaddr) dos64k_dma_free(d->vaddr, d->size);

    d->vaddr = NULL;
    d->size  = 0;
}

/// The rings: iwx_alloc_rx_ring(), iwx_update_rx_desc() and iwx_alloc_tx_ring().

static void update_rx_desc(iwx_softc *sc, unsigned idx)
{
    if(sc->family >= IWX_FAMILY_AX210)
    {
        struct iwx_rx_transfer_desc *desc = sc->rx_free.vaddr;

        desc[idx].rbid = (uint16_t)idx;
        desc[idx].addr = sc->rx_buf[idx].paddr;
    }
    else
        ((uint64_t *)sc->rx_free.vaddr)[idx] = sc->rx_buf[idx].paddr | (idx & 0x0FFF);
}

static bool alloc_rx_ring(iwx_softc *sc)
{
    bool   gen3 = sc->family >= IWX_FAMILY_AX210;
    size_t free = gen3 ? sizeof(struct iwx_rx_transfer_desc) : sizeof(uint64_t);
    size_t stat = gen3 ? sizeof(uint16_t) : sizeof(struct iwx_rb_status);
    size_t used = gen3 ? sizeof(struct iwx_rx_completion_desc) : sizeof(uint32_t);

    if(!dma_alloc(&sc->rx_free, free * RX_RING) || !dma_alloc(&sc->rx_stat, stat) ||
       !dma_alloc(&sc->rx_used, used * RX_RING))
        return false;

    for(unsigned i = 0; i < RX_RING; i++)
    {
        if(!dma_alloc(&sc->rx_buf[i], RBUF_SIZE)) return false;

        update_rx_desc(sc, i);
    }

    return true;
}

static bool alloc_tx_ring(iwx_softc *sc, unsigned qid)
{
    tx_ring *ring = &sc->txq[qid];

    // An aggregation queue's ring is made for its first session, and kept (D355).
    if(ring->desc.vaddr) return true;
    size_t bc = sc->family >= IWX_FAMILY_AX210 ? sizeof(struct iwx_gen3_bc_tbl_entry) * IWX_TFD_QUEUE_BC_SIZE_GEN3_AX210
                                               : sizeof(struct iwx_agn_scd_bc_tbl);

    return dma_alloc(&ring->desc, TX_RING * sizeof(struct iwx_tfh_tfd)) && dma_alloc(&ring->bc, bc) &&
           dma_alloc(&ring->cmd, TX_RING * sizeof(struct iwx_device_cmd)) &&
           dma_alloc(&ring->payload, qid == 0 ? LONG_CMD_SIZE : TX_RING * TX_PAYLOAD);
}

/// Interrupts: iwx_intr() and iwx_intr_msix() split in two, the causes taken in the interrupt, the work deferred.

static void service(iwx_softc *sc);

static void service_work(void *context)
{
    iwx_softc *sc = context;

    __atomic_store_n(&sc->service_queued, false, __ATOMIC_SEQ_CST);
    service(sc);
}

/** Takes the device's causes, acknowledging them, into the pending ones: false when it asks for nothing. */
static bool collect(iwx_softc *sc)
{
    uint32_t r1, r2;

    if(sc->msix)
    {
        r1 = READ(sc, IWX_CSR_MSIX_FH_INT_CAUSES_AD);
        r2 = READ(sc, IWX_CSR_MSIX_HW_INT_CAUSES_AD);

        if(r1 == 0xFFFFFFFF || (r1 == 0 && r2 == 0)) return false;

        WRITE(sc, IWX_CSR_MSIX_FH_INT_CAUSES_AD, r1);
        WRITE(sc, IWX_CSR_MSIX_HW_INT_CAUSES_AD, r2);
    }
    else
    {
        r1 = READ(sc, IWX_CSR_INT);

        if(r1 == 0xFFFFFFFF || (r1 & 0xFFFFFFF0) == 0xA5A5A5A0) return false;

        r2 = READ(sc, IWX_CSR_FH_INT_STATUS);

        if(r1 == 0 && r2 == 0) return false;

        WRITE(sc, IWX_CSR_INT, r1 | ~sc->intmask);
        WRITE(sc, IWX_CSR_FH_INT_STATUS, r2);
    }

    __atomic_fetch_or(&sc->pend_int, r1, __ATOMIC_SEQ_CST);
    __atomic_fetch_or(&sc->pend_fh, r2, __ATOMIC_SEQ_CST);
    return true;
}

static void interrupt(void *context)
{
    iwx_softc *sc = context;
    bool       got;

    sc->irqs++;

    if(sc->msix)
    {
        got = collect(sc);

        // The device masked the vector as it raised it: unmasked again, iwx_intr_msix()'s end.
        WRITE(sc, IWX_CSR_MSIX_AUTOMASK_ST_AD, 1);
    }
    else
    {
        WRITE(sc, IWX_CSR_INT_MASK, 0);
        got = collect(sc);
        WRITE(sc, IWX_CSR_INT_MASK, sc->intmask);
    }

    if(got && !__atomic_exchange_n(&sc->service_queued, true, __ATOMIC_SEQ_CST) && !dos64k_defer(service_work, sc))
        __atomic_store_n(&sc->service_queued, false, __ATOMIC_SEQ_CST);
}

static void watch_tx(iwx_softc *sc);

/** A backstop, should no interrupt come: the causes and the receive ring every 20 ms; and the stall watch. */
static void tick(void *context)
{
    iwx_softc *sc = context;

    collect(sc);
    sc->from_tick = true;
    service(sc);
    sc->from_tick = false;
    watch_tx(sc);
}

static void enable_interrupts(iwx_softc *sc)
{
    if(!sc->msix)
    {
        sc->intmask = IWX_CSR_INI_SET_MASK;
        WRITE(sc, IWX_CSR_INT_MASK, sc->intmask);
    }
    else
    {
        // In MSI-X, a cause is enabled while its mask bit is clear.
        sc->hw_mask = sc->hw_init_mask;
        sc->fh_mask = sc->fh_init_mask;
        WRITE(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, ~sc->fh_mask);
        WRITE(sc, IWX_CSR_MSIX_HW_INT_MASK_AD, ~sc->hw_mask);
    }
}

static void enable_fwload_interrupt(iwx_softc *sc)
{
    if(!sc->msix)
    {
        sc->intmask = IWX_CSR_INT_BIT_ALIVE | IWX_CSR_INT_BIT_FH_RX;
        WRITE(sc, IWX_CSR_INT_MASK, sc->intmask);
    }
    else
    {
        // The FH causes all, for the ALIVE notification.
        WRITE(sc, IWX_CSR_MSIX_HW_INT_MASK_AD, ~(uint32_t)IWX_MSIX_HW_INT_CAUSES_REG_ALIVE);
        sc->hw_mask = IWX_MSIX_HW_INT_CAUSES_REG_ALIVE;
        WRITE(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, ~sc->fh_init_mask);
        sc->fh_mask = sc->fh_init_mask;
    }
}

static void disable_interrupts(iwx_softc *sc)
{
    if(!sc->msix)
    {
        WRITE(sc, IWX_CSR_INT_MASK, 0);
        WRITE(sc, IWX_CSR_INT, ~0u);
        WRITE(sc, IWX_CSR_FH_INT_STATUS, ~0u);
    }
    else
    {
        WRITE(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, sc->fh_init_mask);
        WRITE(sc, IWX_CSR_MSIX_HW_INT_MASK_AD, sc->hw_init_mask);
    }
}

static void enable_rfkill_int(iwx_softc *sc)
{
    if(!sc->msix)
    {
        sc->intmask = IWX_CSR_INT_BIT_RF_KILL;
        WRITE(sc, IWX_CSR_INT_MASK, sc->intmask);
    }
    else
    {
        WRITE(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, sc->fh_init_mask);
        WRITE(sc, IWX_CSR_MSIX_HW_INT_MASK_AD, ~(uint32_t)IWX_MSIX_HW_INT_CAUSES_REG_RF_KILL);
        sc->hw_mask = IWX_MSIX_HW_INT_CAUSES_REG_RF_KILL;
    }

    SETBITS(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_RFKILL_WAKE_L1A_EN);
}

/** iwx_check_rfkill(): whether the radio is switched off, its bit being clear then. */
static bool check_rfkill(iwx_softc *sc)
{
    sc->rfkill = !(READ(sc, IWX_CSR_GP_CNTRL) & IWX_CSR_GP_CNTRL_REG_FLAG_HW_RF_KILL_SW);
    return sc->rfkill;
}

/** iwx_conf_msix_hw(): every cause on vector 0, the one the kernel set. */
static void conf_msix_hw(iwx_softc *sc)
{
    if(!sc->msix)
    {
        // Newer chips start in MSI-X.
        if(nic_lock(sc))
        {
            write_umac_prph(sc, IWX_UREG_CHICK, IWX_UREG_CHICK_MSI_ENABLE);
            nic_unlock(sc);
        }

        return;
    }

    if(nic_lock(sc))
    {
        write_umac_prph(sc, IWX_UREG_CHICK, IWX_UREG_CHICK_MSIX_ENABLE);
        nic_unlock(sc);
    }

    WRITE(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, ~0u);
    WRITE(sc, IWX_CSR_MSIX_HW_INT_MASK_AD, ~0u);

    // The receive queues, then the other causes.
    WRITE_1(sc, IWX_CSR_MSIX_RX_IVAR(0), IWX_MSIX_NON_AUTO_CLEAR_CAUSE);
    WRITE_1(sc, IWX_CSR_MSIX_RX_IVAR(1), IWX_MSIX_NON_AUTO_CLEAR_CAUSE);
    CLRBITS(sc, IWX_CSR_MSIX_FH_INT_MASK_AD, IWX_MSIX_FH_INT_CAUSES_Q0 | IWX_MSIX_FH_INT_CAUSES_Q1);

    static const uint8_t causes[] = {
        IWX_MSIX_IVAR_CAUSE_D2S_CH0_NUM,    IWX_MSIX_IVAR_CAUSE_D2S_CH1_NUM, IWX_MSIX_IVAR_CAUSE_S2D,
        IWX_MSIX_IVAR_CAUSE_FH_ERR,         IWX_MSIX_IVAR_CAUSE_REG_ALIVE,   IWX_MSIX_IVAR_CAUSE_REG_WAKEUP,
        IWX_MSIX_IVAR_CAUSE_REG_RESET_DONE, IWX_MSIX_IVAR_CAUSE_REG_CT_KILL, IWX_MSIX_IVAR_CAUSE_REG_RF_KILL,
        IWX_MSIX_IVAR_CAUSE_REG_PERIODIC,   IWX_MSIX_IVAR_CAUSE_REG_SW_ERR,  IWX_MSIX_IVAR_CAUSE_REG_SW_ERR_V2,
        IWX_MSIX_IVAR_CAUSE_REG_SCD,        IWX_MSIX_IVAR_CAUSE_REG_FH_TX,   IWX_MSIX_IVAR_CAUSE_REG_HW_ERR,
        IWX_MSIX_IVAR_CAUSE_REG_HAP,
    };

    for(size_t i = 0; i < sizeof(causes); i++) WRITE_1(sc, IWX_CSR_MSIX_IVAR(causes[i]), IWX_MSIX_NON_AUTO_CLEAR_CAUSE);

    CLRBITS(sc, IWX_CSR_MSIX_FH_INT_MASK_AD,
            IWX_MSIX_FH_INT_CAUSES_D2S_CH0_NUM | IWX_MSIX_FH_INT_CAUSES_D2S_CH1_NUM | IWX_MSIX_FH_INT_CAUSES_S2D |
                IWX_MSIX_FH_INT_CAUSES_FH_ERR);
    CLRBITS(sc, IWX_CSR_MSIX_HW_INT_MASK_AD,
            IWX_MSIX_HW_INT_CAUSES_REG_ALIVE | IWX_MSIX_HW_INT_CAUSES_REG_WAKEUP |
                IWX_MSIX_HW_INT_CAUSES_REG_RESET_DONE | IWX_MSIX_HW_INT_CAUSES_REG_CT_KILL |
                IWX_MSIX_HW_INT_CAUSES_REG_RF_KILL | IWX_MSIX_HW_INT_CAUSES_REG_PERIODIC |
                IWX_MSIX_HW_INT_CAUSES_REG_SW_ERR | IWX_MSIX_HW_INT_CAUSES_REG_SW_ERR_V2 |
                IWX_MSIX_HW_INT_CAUSES_REG_SCD | IWX_MSIX_HW_INT_CAUSES_REG_FH_TX | IWX_MSIX_HW_INT_CAUSES_REG_HW_ERR |
                IWX_MSIX_HW_INT_CAUSES_REG_HAP);
}

static void init_msix_hw(iwx_softc *sc)
{
    conf_msix_hw(sc);

    if(!sc->msix) return;

    sc->fh_init_mask = ~READ(sc, IWX_CSR_MSIX_FH_INT_MASK_AD);
    sc->fh_mask      = sc->fh_init_mask;
    sc->hw_init_mask = ~READ(sc, IWX_CSR_MSIX_HW_INT_MASK_AD);
    sc->hw_mask      = sc->hw_init_mask;
}

/// Powering the device up: iwx_set_hw_ready(), iwx_prepare_card_hw(), iwx_apm_init(), iwx_start_hw().

static bool set_hw_ready(iwx_softc *sc)
{
    SETBITS(sc, IWX_CSR_HW_IF_CONFIG_REG, IWX_CSR_HW_IF_CONFIG_REG_BIT_NIC_READY);

    if(!poll_bit(sc, IWX_CSR_HW_IF_CONFIG_REG, IWX_CSR_HW_IF_CONFIG_REG_BIT_NIC_READY,
                 IWX_CSR_HW_IF_CONFIG_REG_BIT_NIC_READY, 50))
        return false;

    SETBITS(sc, IWX_CSR_MBOX_SET_REG, IWX_CSR_MBOX_SET_REG_OS_ALIVE);
    return true;
}

static bool prepare_card_hw(iwx_softc *sc)
{
    if(set_hw_ready(sc)) return true;

    SETBITS(sc, IWX_CSR_DBG_LINK_PWR_MGMT_REG, IWX_CSR_RESET_LINK_PWR_MGMT_DISABLED);
    DELAY(1000);

    for(int ntries = 0; ntries < 10; ntries++)
    {
        // Not ready: the conditions to check again.
        SETBITS(sc, IWX_CSR_HW_IF_CONFIG_REG, IWX_CSR_HW_IF_CONFIG_REG_PREPARE);

        for(int t = 0; t < 150000; t += 200)
        {
            if(set_hw_ready(sc)) return true;

            DELAY(200);
        }

        DELAY(25000);
    }

    return false;
}

/** iwx_apm_config(): L0s off, and whether the PCI Express link has LTR on. */
static void apm_config(iwx_softc *sc)
{
    SETBITS(sc, IWX_CSR_GIO_REG, IWX_CSR_GIO_REG_VAL_L0S_DISABLED);

    if(sc->pcie_cap)
    {
        uint32_t lctl = dos64k_pci_read(sc->pci, (uint16_t)(sc->pcie_cap + 0x10), 2);  // PCI_PCIE_LCSR
        uint32_t cap  = dos64k_pci_read(sc->pci, (uint16_t)(sc->pcie_cap + 0x28), 4);  // PCI_PCIE_DCSR2

        sc->ltr_enabled = (cap & 0x400) != 0;  // PCI_PCIE_DCSR2_LTREN
        (void)lctl;
    }
}

static bool apm_init(iwx_softc *sc)
{
    // L0s off without touching L1; the FH wait threshold at its maximum; HAP INTA wakes the link.
    SETBITS(sc, IWX_CSR_GIO_CHICKEN_BITS, IWX_CSR_GIO_CHICKEN_BITS_REG_BIT_L1A_NO_L0S_RX);
    SETBITS(sc, IWX_CSR_DBG_HPET_MEM_REG, IWX_CSR_DBG_HPET_MEM_REG_VAL);
    SETBITS(sc, IWX_CSR_HW_IF_CONFIG_REG, IWX_CSR_HW_IF_CONFIG_REG_BIT_HAP_WAKE_L1A);
    apm_config(sc);

    // Initialisation done: D0U to D0A, and the clock stabilises.
    SETBITS(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_INIT_DONE);

    if(!poll_bit(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY,
                 IWX_CSR_GP_CNTRL_REG_FLAG_MAC_CLOCK_READY, 25000))
    {
        trace(sc, "timeout waiting for the clock to stabilise (GP_CNTRL %08X)", READ(sc, IWX_CSR_GP_CNTRL));
        return false;
    }

    return true;
}

static void apm_stop(iwx_softc *sc)
{
    SETBITS(sc, IWX_CSR_DBG_LINK_PWR_MGMT_REG, IWX_CSR_RESET_LINK_PWR_MGMT_DISABLED);
    SETBITS(sc, IWX_CSR_HW_IF_CONFIG_REG, IWX_CSR_HW_IF_CONFIG_REG_PREPARE | IWX_CSR_HW_IF_CONFIG_REG_ENABLE_PME);
    DELAY(1000);
    CLRBITS(sc, IWX_CSR_DBG_LINK_PWR_MGMT_REG, IWX_CSR_RESET_LINK_PWR_MGMT_DISABLED);
    DELAY(5000);

    // The device's bus mastering stops.
    SETBITS(sc, IWX_CSR_RESET, IWX_CSR_RESET_REG_FLAG_STOP_MASTER);

    if(!poll_bit(sc, IWX_CSR_RESET, IWX_CSR_RESET_REG_FLAG_MASTER_DISABLED, IWX_CSR_RESET_REG_FLAG_MASTER_DISABLED,
                 100))
        trace(sc, "timeout waiting for the bus master to stop");

    CLRBITS(sc, IWX_CSR_GP_CNTRL, IWX_CSR_GP_CNTRL_REG_FLAG_INIT_DONE);
}

static bool clear_persistence_bit(iwx_softc *sc)
{
    uint32_t hpm = read_prph(sc, IWX_HPM_DEBUG);

    if(hpm != 0xA5A5A5A0 && (hpm & IWX_PERSISTENCE_BIT))
    {
        if(read_prph(sc, IWX_PREG_PRPH_WPROT_22000) & IWX_PREG_WFPM_ACCESS)
        {
            trace(sc, "cannot clear the persistence bit");
            return false;
        }

        write_prph(sc, IWX_HPM_DEBUG, hpm & ~IWX_PERSISTENCE_BIT);
    }

    return true;
}

static void sw_reset(iwx_softc *sc)
{
    SETBITS(sc, IWX_CSR_RESET, IWX_CSR_RESET_REG_FLAG_SW_RESET);
    DELAY(5000);
}

static bool start_hw(iwx_softc *sc)
{
    if(!prepare_card_hw(sc))
    {
        say(sc, "it does not get ready (HW_IF_CONFIG %08X)", READ(sc, IWX_CSR_HW_IF_CONFIG_REG));
        return false;
    }

    if(sc->family == IWX_FAMILY_22000 && !clear_persistence_bit(sc)) return false;

    sw_reset(sc);

    if(!apm_init(sc)) return false;

    init_msix_hw(sc);
    enable_rfkill_int(sc);
    check_rfkill(sc);
    trace(sc, "powered up: GP_CNTRL %08X, HW_IF_CONFIG %08X, radio %s", READ(sc, IWX_CSR_GP_CNTRL),
          READ(sc, IWX_CSR_HW_IF_CONFIG_REG), sc->rfkill ? "switched off" : "on");
    return true;
}

/** iwx_get_crf_id(): the RF's and the CNVi's IDs, for the log. */
static void get_crf_id(iwx_softc *sc)
{
    uint32_t val = read_umac_prph(sc, IWX_WFPM_CTRL_REG);

    write_umac_prph(sc, IWX_WFPM_CTRL_REG, val | IWX_WFPM_AUX_CTL_AUX_IF_MAC_OWNER_MSK);
    sc->crf_id = read_prph(sc, sc->family >= IWX_FAMILY_AX210 ? IWX_SD_REG_VER_GEN2 : IWX_SD_REG_VER);
    sc->cnv_id = read_prph(sc, IWX_CNVI_AUX_MISC_CHIP);
}

/** iwx_nic_config(): the MAC's and the radio's steps, for the devices before the AX210. */
static void nic_config(iwx_softc *sc)
{
    uint32_t phy  = sc->fw.phy_config;
    uint32_t type = (phy & IWX_FW_PHY_CFG_RADIO_TYPE) >> IWX_FW_PHY_CFG_RADIO_TYPE_POS;
    uint32_t step = (phy & IWX_FW_PHY_CFG_RADIO_STEP) >> IWX_FW_PHY_CFG_RADIO_STEP_POS;
    uint32_t dash = (phy & IWX_FW_PHY_CFG_RADIO_DASH) >> IWX_FW_PHY_CFG_RADIO_DASH_POS;
    uint32_t reg  = IWX_CSR_HW_REV_STEP(sc->hw_rev) << IWX_CSR_HW_IF_CONFIG_REG_POS_MAC_STEP |
                    IWX_CSR_HW_REV_DASH(sc->hw_rev) << IWX_CSR_HW_IF_CONFIG_REG_POS_MAC_DASH |
                    type << IWX_CSR_HW_IF_CONFIG_REG_POS_PHY_TYPE | step << IWX_CSR_HW_IF_CONFIG_REG_POS_PHY_STEP |
                    dash << IWX_CSR_HW_IF_CONFIG_REG_POS_PHY_DASH;
    uint32_t mask = IWX_CSR_HW_IF_CONFIG_REG_MSK_MAC_DASH | IWX_CSR_HW_IF_CONFIG_REG_MSK_MAC_STEP |
                    IWX_CSR_HW_IF_CONFIG_REG_MSK_PHY_STEP | IWX_CSR_HW_IF_CONFIG_REG_MSK_PHY_DASH |
                    IWX_CSR_HW_IF_CONFIG_REG_MSK_PHY_TYPE | IWX_CSR_HW_IF_CONFIG_REG_BIT_RADIO_SI |
                    IWX_CSR_HW_IF_CONFIG_REG_BIT_MAC_SI;

    WRITE(sc, IWX_CSR_HW_IF_CONFIG_REG, (READ(sc, IWX_CSR_HW_IF_CONFIG_REG) & ~mask) | reg);
}

/** iwx_set_ltr(): about 250 microseconds until the firmware sets it, a discrete device's. */
static void set_ltr(iwx_softc *sc)
{
    uint32_t ltr = IWX_CSR_LTR_LONG_VAL_AD_NO_SNOOP_REQ |
                   ((IWX_CSR_LTR_LONG_VAL_AD_SCALE_USEC << IWX_CSR_LTR_LONG_VAL_AD_NO_SNOOP_SCALE_SHIFT) &
                    IWX_CSR_LTR_LONG_VAL_AD_NO_SNOOP_SCALE_MASK) |
                   ((250 << IWX_CSR_LTR_LONG_VAL_AD_NO_SNOOP_VAL_SHIFT) & IWX_CSR_LTR_LONG_VAL_AD_NO_SNOOP_VAL_MASK) |
                   IWX_CSR_LTR_LONG_VAL_AD_SNOOP_REQ |
                   ((IWX_CSR_LTR_LONG_VAL_AD_SCALE_USEC << IWX_CSR_LTR_LONG_VAL_AD_SNOOP_SCALE_SHIFT) &
                    IWX_CSR_LTR_LONG_VAL_AD_SNOOP_SCALE_MASK) |
                   (250 & IWX_CSR_LTR_LONG_VAL_AD_SNOOP_VAL);

    WRITE(sc, IWX_CSR_LTR_LONG_VAL_AD, ltr);
}

/// The microcode: iwx_init_fw_sec(), iwx_ctxt_info_init(), iwx_ctxt_info_gen3_init() and iwx_load_firmware().

static void free_fw_image(iwx_softc *sc)
{
    for(unsigned i = 0; i < sc->fw_dram_count; i++) dma_free(&sc->fw_dram[i]);

    sc->fw_dram_count = 0;
    dma_free(&sc->iml);
}

static bool copy_section(dma *d, const iwx_section *s)
{
    if(!dma_alloc(d, s->length)) return false;

    memcpy(d->vaddr, s->data, s->length);
    return true;
}

/** Each section in DMA memory, its address in the context information's table. */
static bool init_fw_sec(iwx_softc *sc, struct iwx_context_info_dram *dram)
{
    const iwx_firmware *fw = &sc->fw;
    unsigned            n  = 0;

    if(fw->lmac_count + fw->umac_count > IWX_MAX_DRAM_ENTRY || fw->paging_count > IWX_MAX_DRAM_ENTRY) return false;

    for(unsigned i = 0; i < fw->lmac_count; i++, n++)
    {
        if(!copy_section(&sc->fw_dram[n], &fw->sections[i])) return false;

        sc->fw_dram_count = n + 1;
        dram->lmac_img[i] = sc->fw_dram[n].paddr;
    }

    // After the LMAC's separator.
    for(unsigned i = 0; i < fw->umac_count; i++, n++)
    {
        if(!copy_section(&sc->fw_dram[n], &fw->sections[n + 1])) return false;

        sc->fw_dram_count = n + 1;
        dram->umac_img[i] = sc->fw_dram[n].paddr;
    }

    // After both separators; the paging stays as long as the firmware runs.
    for(unsigned i = 0; i < fw->paging_count; i++)
    {
        if(!copy_section(&sc->paging[i], &fw->sections[n + i + 2])) return false;

        sc->paging_count     = i + 1;
        dram->virtual_img[i] = sc->paging[i].paddr;
    }

    trace(sc, "microcode in DMA memory: %u LMAC sections, %u UMAC sections, %u paging sections", fw->lmac_count,
          fw->umac_count, fw->paging_count);
    return true;
}

static bool ctxt_info_init(iwx_softc *sc)
{
    struct iwx_context_info *ci = sc->ctxt_info.vaddr;

    memset(ci, 0, sizeof(*ci));
    ci->version.version       = 0;
    ci->version.mac_id        = (uint16_t)READ(sc, IWX_CSR_HW_REV);
    ci->version.size          = sizeof(*ci) / 4;
    ci->control.control_flags = IWX_CTXT_INFO_TFD_FORMAT_LONG |
                                IWX_RX_QUEUE_CB_SIZE(IWX_MQ_RX_TABLE_SIZE) << IWX_CTXT_INFO_RB_CB_SIZE_POS |
                                IWX_CTXT_INFO_RB_SIZE_4K << IWX_CTXT_INFO_RB_SIZE_POS;

    // The default receive queue, and the command queue.
    ci->rbd_cfg.free_rbd_addr   = sc->rx_free.paddr;
    ci->rbd_cfg.used_rbd_addr   = sc->rx_used.paddr;
    ci->rbd_cfg.status_wr_ptr   = sc->rx_stat.paddr;
    ci->hcmd_cfg.cmd_queue_addr = sc->txq[0].desc.paddr;
    ci->hcmd_cfg.cmd_queue_size = (uint8_t)IWX_TFD_QUEUE_CB_SIZE(TX_RING);

    if(!init_fw_sec(sc, &ci->dram)) return false;

    // Two halves: a 64-bit write does not reach some devices, as the AX201.
    WRITE(sc, IWX_CSR_CTXT_INFO_BA, (uint32_t)sc->ctxt_info.paddr);
    WRITE(sc, IWX_CSR_CTXT_INFO_BA + 4, (uint32_t)(sc->ctxt_info.paddr >> 32));

    // The firmware loads itself.
    if(!nic_lock(sc)) return false;

    set_ltr(sc);
    write_prph(sc, IWX_UREG_CPU_INIT_RUN, 1);
    nic_unlock(sc);
    return true;
}

static bool ctxt_info_gen3_init(iwx_softc *sc)
{
    if(!sc->fw.iml || !sc->fw.iml_length)
    {
        say(sc, "its microcode has no image loader");
        return false;
    }

    if(!dma_alloc(&sc->iml, sc->fw.iml_length)) return false;

    struct iwx_prph_scratch          *ps   = sc->prph_scratch.vaddr;
    struct iwx_prph_scratch_ctrl_cfg *ctrl = &ps->ctrl_cfg;

    memset(ps, 0, sizeof(*ps));
    ctrl->version.version       = 0;
    ctrl->version.mac_id        = (uint16_t)READ(sc, IWX_CSR_HW_REV);
    ctrl->version.size          = sizeof(*ps) / 4;
    ctrl->control.control_flags = IWX_PRPH_SCRATCH_RB_SIZE_4K | IWX_PRPH_SCRATCH_MTR_MODE |
                                  (IWX_PRPH_MTR_FORMAT_256B & IWX_PRPH_SCRATCH_MTR_FORMAT);
    ctrl->rbd_cfg.free_rbd_addr = sc->rx_free.paddr;

    if(!init_fw_sec(sc, &ps->dram)) return false;

    struct iwx_context_info_gen3 *ci = sc->ctxt_info.vaddr;

    // The second half of the periphery information's page holds tail pointers the device writes, though unused.
    memset(ci, 0, sizeof(*ci));
    ci->prph_info_base_addr       = sc->prph_info.paddr;
    ci->prph_scratch_base_addr    = sc->prph_scratch.paddr;
    ci->prph_scratch_size         = sizeof(*ps);
    ci->cr_head_idx_arr_base_addr = sc->rx_stat.paddr;
    ci->tr_tail_idx_arr_base_addr = sc->prph_info.paddr + 4096 / 2;
    ci->cr_tail_idx_arr_base_addr = sc->prph_info.paddr + 3 * 4096 / 4;
    ci->mtr_base_addr             = sc->txq[0].desc.paddr;
    ci->mcr_base_addr             = sc->rx_used.paddr;
    ci->mtr_size                  = (uint16_t)IWX_TFD_QUEUE_CB_SIZE(TX_RING);
    ci->mcr_size                  = (uint16_t)IWX_RX_QUEUE_CB_SIZE(IWX_MQ_RX_TABLE_SIZE);
    memcpy(sc->iml.vaddr, sc->fw.iml, sc->fw.iml_length);

    WRITE(sc, IWX_CSR_CTXT_INFO_ADDR, (uint32_t)sc->ctxt_info.paddr);
    WRITE(sc, IWX_CSR_CTXT_INFO_ADDR + 4, (uint32_t)(sc->ctxt_info.paddr >> 32));
    WRITE(sc, IWX_CSR_IML_DATA_ADDR, (uint32_t)sc->iml.paddr);
    WRITE(sc, IWX_CSR_IML_DATA_ADDR + 4, (uint32_t)(sc->iml.paddr >> 32));
    WRITE(sc, IWX_CSR_IML_SIZE_ADDR, sc->fw.iml_length);
    SETBITS(sc, IWX_CSR_CTXT_INFO_BOOT_CTRL, IWX_CSR_AUTO_FUNC_BOOT_ENA);

    if(!nic_lock(sc)) return false;

    set_ltr(sc);
    write_umac_prph(sc, IWX_UREG_CPU_INIT_RUN, 1);
    nic_unlock(sc);
    return true;
}

/** Runs the causes and the receive ring until @p done says so, or @p ms milliseconds go: whether it did. */
static bool wait_for(iwx_softc *sc, bool (*done)(iwx_softc *sc), unsigned ms)
{
    uint64_t until = dos64k_ticks() + ms;

    for(unsigned spins = 0;; spins++)
    {
        collect(sc);
        service(sc);

        if(done(sc)) return true;

        if(sc->dead || dos64k_ticks() > until) return false;

        // Most answers come within microseconds: short waits first.
        if(spins < 20)
            DELAY(50);
        else
            dos64k_sleep(1);
    }
}

static bool alive_done(iwx_softc *sc) { return sc->alive_seen; }

static bool init_done(iwx_softc *sc) { return (sc->init_complete & INIT_COMPLETE) != 0; }

static bool pnvm_done(iwx_softc *sc) { return (sc->init_complete & PNVM_COMPLETE) != 0; }

static bool cmd_done(iwx_softc *sc) { return sc->cmd_done; }

/** iwx_start_fw() and iwx_load_firmware(): the microcode loaded and started, until its ALIVE notification. */
static bool start_fw(iwx_softc *sc)
{
    WRITE(sc, IWX_CSR_INT, ~0u);
    disable_interrupts(sc);

    // The RF kill handshake's bits clear, the interrupts again.
    WRITE(sc, IWX_CSR_UCODE_DRV_GP1_CLR, IWX_CSR_UCODE_SW_BIT_RFKILL);
    WRITE(sc, IWX_CSR_UCODE_DRV_GP1_CLR, IWX_CSR_UCODE_DRV_GP1_BIT_CMD_BLOCKED);
    WRITE(sc, IWX_CSR_INT, ~0u);

    // iwx_nic_init(): the receive side is the firmware's to set up.
    if(!apm_init(sc)) return false;

    if(sc->family < IWX_FAMILY_AX210) nic_config(sc);

    WRITE_1(sc, IWX_CSR_INT_COALESCING, IWX_HOST_INT_TIMEOUT_DEF);
    SETBITS(sc, IWX_CSR_MAC_SHADOW_REG_CTRL, 0x800FFFFF);
    enable_fwload_interrupt(sc);

    sc->alive_seen = false;

    bool ok = sc->family >= IWX_FAMILY_AX210 ? ctxt_info_gen3_init(sc) : ctxt_info_init(sc);

    if(!ok)
    {
        say(sc, "its microcode cannot be put in DMA memory");
        free_fw_image(sc);
        return false;
    }

    trace(sc, "microcode handed to the device: context information at %llX", (unsigned long long)sc->ctxt_info.paddr);

    ok = wait_for(sc, alive_done, 1000);

    // The image is the device's now, but for the paging.
    free_fw_image(sc);

    if(!ok)
    {
        uint32_t init_run = 0xFFFFFFFF;

        if(nic_lock(sc))
        {
            init_run = read_umac_prph(sc, IWX_UREG_CPU_INIT_RUN);
            nic_unlock(sc);
        }

        say(sc,
            "its microcode does not start: no ALIVE notification in a second (GP_CNTRL %08X, INT %08X, "
            "UREG_CPU_INIT_RUN %08X)",
            READ(sc, IWX_CSR_GP_CNTRL), READ(sc, IWX_CSR_INT), init_run);
        return false;
    }

    trace(sc, "ALIVE, version %d: status %s, LMAC error log at %08X, UMAC error log at %08X, SKU %08X %08X %08X",
          sc->alive.version, sc->alive.ok ? "OK" : "not OK", sc->alive.lmac_error_table, sc->alive.umac_error_table,
          sc->alive.sku_id[0], sc->alive.sku_id[1], sc->alive.sku_id[2]);

    if(!sc->alive.ok)
    {
        say(sc, "its microcode says it did not start well");
        return false;
    }

    return true;
}

/// The platform NVM of AX210 devices: iwx_load_pnvm(), iwx_pnvm_setup() and iwx_ctxt_info_gen3_set_pnvm().

static bool pnvm_setup(iwx_softc *sc, const iwx_pnvm *p)
{
    struct iwx_prph_scratch *ps = sc->prph_scratch.vaddr;

    if(iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_FRAGMENTED_PNVM_IMG))
    {
        if(!dma_alloc(&sc->pnvm_dma, sizeof(struct iwx_pnvm_info_dram))) return false;

        struct iwx_pnvm_info_dram *info = sc->pnvm_dma.vaddr;

        for(unsigned i = 0; i < p->count; i++)
        {
            if(!dma_alloc(&sc->pnvm_seg[i], p->length[i])) return false;

            memcpy(sc->pnvm_seg[i].vaddr, p->data[i], p->length[i]);
            info->pnvm_img[i] = sc->pnvm_seg[i].paddr;
            sc->pnvm_segs     = i + 1;
        }
    }
    else
    {
        if(!dma_alloc(&sc->pnvm_dma, p->total)) return false;

        uint8_t *to = sc->pnvm_dma.vaddr;

        for(unsigned i = 0; i < p->count; i++)
        {
            memcpy(to, p->data[i], p->length[i]);
            to += p->length[i];
        }
    }

    sc->pnvm_total                       = p->total;
    sc->pnvm_version                     = p->version;
    ps->ctrl_cfg.pnvm_cfg.pnvm_base_addr = sc->pnvm_dma.paddr;
    ps->ctrl_cfg.pnvm_cfg.pnvm_size      = p->total;
    return true;
}

static bool load_pnvm(iwx_softc *sc)
{
    const uint32_t *sku = sc->alive.sku_id;

    if(sku[0] == 0 && sku[1] == 0 && sku[2] == 0)
    {
        trace(sc, "no SKU in the ALIVE notification: no platform NVM");
        return true;
    }

    if(sc->dev->pnvm && !sc->pnvm_dma.vaddr)
    {
        iwx_pnvm       p;
        const uint8_t *data = sc->fw.pnvm;
        size_t         size = sc->fw.pnvm_length;
        const char    *from = "the microcode file";

        // The platform NVM in the microcode file is preferred to its own file.
        if(!data)
        {
            int error = 0;

            if(!sc->pnvm_file) sc->pnvm_file = dos64k_read_file(sc->dev->pnvm, PNVM_MAX, &sc->pnvm_size, &error);

            if(!sc->pnvm_file)
            {
                say(sc, "its platform NVM, \\DOS64\\%s, cannot be read (error %d)", sc->dev->pnvm, -error);
                return false;
            }

            data = sc->pnvm_file;
            size = sc->pnvm_size;
            from = sc->dev->pnvm;
        }

        if(iwx_parse_pnvm(data, size, sku, sc->hw_rev, sc->hw_rf_id, &p))
        {
            if(!pnvm_setup(sc, &p))
            {
                say(sc, "no DMA memory for its platform NVM");
                return false;
            }

            trace(sc, "platform NVM from %s: version %08X, %u sections, %u bytes%s", from, p.version, p.count, p.total,
                  sc->pnvm_segs ? ", fragmented" : "");
        }
        else
            trace(sc,
                  "platform NVM: %s has no part for SKU %08X %08X %08X, MAC %03X, RF %03X: the firmware goes on "
                  "without",
                  from, sku[0], sku[1], sku[2], IWX_CSR_HW_REV_TYPE(sc->hw_rev), IWX_CSR_HW_RFID_TYPE(sc->hw_rf_id));
    }
    else if(sc->pnvm_dma.vaddr)
    {
        // Started again (D342): the periphery scratch was written anew, without the platform NVM kept.
        struct iwx_prph_scratch *ps = sc->prph_scratch.vaddr;

        ps->ctrl_cfg.pnvm_cfg.pnvm_base_addr = sc->pnvm_dma.paddr;
        ps->ctrl_cfg.pnvm_cfg.pnvm_size      = sc->pnvm_total;
    }

    if(!nic_lock(sc)) return false;

    // Without a platform NVM, the firmware is asked to go on all the same.
    write_umac_prph(sc, IWX_UREG_DOORBELL_TO_ISR6, IWX_UREG_DOORBELL_TO_ISR6_PNVM);

    bool ok = wait_for(sc, pnvm_done, 2000);

    nic_unlock(sc);

    if(!ok) say(sc, "the firmware does not take its platform NVM: no PNVM_INIT_COMPLETE in 2 seconds");

    return ok;
}

/// Commands: iwx_send_cmd() and iwx_cmd_done(), waited for.

/**
 * Sends @p c and waits for its answer, which is then in sc->resp: 0, or a negated DOS64_E_* code. A command longer
 * than a slot of the command queue, as SCAN_REQ_UMAC, goes from the queue's buffer of long commands, as iwx_send_cmd()
 * sends it from an mbuf of its own: one at a time, as each is waited for.
 */
static int send_cmd(iwx_softc *sc, uint32_t id, const void *data, size_t paylen)
{
    tx_ring               *ring  = &sc->txq[0];
    unsigned               idx   = ring->cur;
    struct iwx_device_cmd *cmd   = (struct iwx_device_cmd *)ring->cmd.vaddr + idx;
    struct iwx_tfh_tfd    *desc  = (struct iwx_tfh_tfd *)ring->desc.vaddr + idx;
    uint64_t               paddr = ring->cmd.paddr + idx * sizeof(struct iwx_device_cmd);
    uint32_t               code  = id;

    if(sc->dead) return -DOS64_E_NOT_READY;

    if(paylen > sizeof(cmd->data_wide))
    {
        if(paylen > LONG_CMD_SIZE - sizeof(cmd->hdr_wide))
        {
            trace(sc, "command %X too long: %zu bytes", id, paylen);
            return -DOS64_E_INVALID_PARAMETER;
        }

        cmd   = ring->payload.vaddr;
        paddr = ring->payload.paddr;
    }

    // The firmware of API 50 and later refuses commands of group 0: they go in the long group.
    ring->narrow[idx] = iwx_cmd_groupid(code) == 0;

    if(ring->narrow[idx]) code = IWX_WIDE_ID(IWX_LONG_GROUP, code);

    size_t hdrlen = sizeof(cmd->hdr_wide);

    memset(cmd, 0, sizeof(cmd->hdr_wide) + (paylen > sizeof(cmd->data_wide) ? paylen : sizeof(cmd->data_wide)));
    cmd->hdr_wide.opcode   = iwx_cmd_opcode(code);
    cmd->hdr_wide.group_id = iwx_cmd_groupid(code);
    cmd->hdr_wide.qid      = 0;
    cmd->hdr_wide.idx      = (uint8_t)idx;
    cmd->hdr_wide.length   = (uint16_t)paylen;
    cmd->hdr_wide.version  = iwx_cmd_version(code);
    memcpy((uint8_t *)cmd + sizeof(cmd->hdr_wide), data, paylen);

    memset(desc, 0, sizeof(*desc));
    desc->tbs[0].tb_len = (uint16_t)(hdrlen + paylen < IWX_FIRST_TB_SIZE ? hdrlen + paylen : IWX_FIRST_TB_SIZE);
    desc->tbs[0].addr   = paddr;

    if(hdrlen + paylen > IWX_FIRST_TB_SIZE)
    {
        desc->tbs[1].tb_len = (uint16_t)(hdrlen + paylen - IWX_FIRST_TB_SIZE);
        desc->tbs[1].addr   = paddr + IWX_FIRST_TB_SIZE;
        desc->num_tbs       = 2;
    }
    else
        desc->num_tbs = 1;

    sc->wait_idx    = (int)idx;
    sc->cmd_done    = false;
    sc->resp_len    = 0;
    sc->resp_failed = false;
    ring->cur       = (ring->cur + 1) % TX_RING;
    ring->cur_hw    = (ring->cur_hw + 1) % sc->max_tfd_queue_size;
    WRITE(sc, IWX_HBUS_TARG_WRPTR, 0u << 16 | ring->cur_hw);

    bool ok = wait_for(sc, cmd_done, CMD_TIMEOUT);

    sc->wait_idx = -1;

    if(!ok)
    {
        trace(sc, "command %X: no answer in %u ms%s", id, CMD_TIMEOUT, sc->dead ? ", the firmware failed" : "");
        return -DOS64_E_TIMED_OUT;
    }

    if(sc->resp_failed)
    {
        trace(sc, "command %X failed", id);
        return -DOS64_E_GENERAL_FAILURE;
    }

    return 0;
}

/** The answer's payload, after its packet header, and its length. */
static const uint8_t *resp_payload(iwx_softc *sc, size_t *length)
{
    const struct iwx_rx_packet *pkt = (const void *)sc->resp;

    if(sc->resp_len < sizeof(*pkt))
    {
        *length = 0;
        return NULL;
    }

    *length = iwx_rx_packet_payload_len(pkt);
    return pkt->data;
}

/** iwx_send_cmd_status(): the status word some commands answer with, -1 when it has none. */
static int64_t resp_status(iwx_softc *sc)
{
    size_t         length;
    const uint8_t *p = resp_payload(sc, &length);
    uint32_t       status;

    if(!p || length != sizeof(struct iwx_cmd_response)) return -1;

    memcpy(&status, p, sizeof(status));
    return status;
}

static int send(iwx_softc *sc, const iwx_command *c) { return send_cmd(sc, c->id, c->data, c->length); }

/// The receive ring: iwx_notif_intr() and iwx_rx_pkt().

static void run_work(void *context);
static int  wifi_transmit(void *context, const void *frame, size_t length, unsigned rate);

static bool same_address(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, 6) == 0; }

/** Remembers what a beacon or probe response tells of its access point; the one joined's goes in sc->bss too. */
static void remember(iwx_softc *sc, const iwx_rx_frame *f)
{
    iwx_bss  b;
    unsigned slot = 0;

    memset(&b, 0, sizeof(b));

    if(!iwx_parse_beacon(f->frame, f->length, f->rx_time, &b)) return;

    // Its place, or the oldest's.
    for(unsigned i = 0; i < HEARD_MAX; i++)
    {
        if(sc->heard_at[i] && same_address(sc->heard[i].bssid, b.bssid))
        {
            slot = i;
            break;
        }

        if(sc->heard_at[i] < sc->heard_at[slot]) slot = i;
    }

    iwx_bss *h = &sc->heard[slot];

    if(!sc->heard_at[slot] || !same_address(h->bssid, b.bssid)) memset(h, 0, sizeof(*h));

    // A probe response has no TIM: the DTIM a beacon told stays.
    uint8_t period = b.dtim_period ? b.dtim_period : h->dtim_period;
    uint8_t count  = b.dtim_period ? b.dtim_count : h->dtim_count;

    if(!b.rate_count)
    {
        memcpy(b.rates, h->rates, sizeof(b.rates));
        b.rate_count = h->rate_count;
    }

    *h                 = b;
    h->dtim_period     = period;
    h->dtim_count      = count;
    sc->heard_at[slot] = dos64k_ticks();

    if(sc->mode != MODE_STATION || !same_address(b.bssid, sc->bss.bssid)) return;

    // The access point joined: its timing, and its rates unless the association response gave them.
    sc->bss.interval     = b.interval;
    sc->bss.capabilities = b.capabilities;
    sc->bss.tsf          = b.tsf;
    sc->bss.rx_time      = b.rx_time;
    sc->bss.protection   = b.protection;

    if(period)
    {
        sc->bss.dtim_period = period;
        sc->bss.dtim_count  = count;
    }

    if(!sc->bss.aid && b.rate_count)
    {
        memcpy(sc->bss.rates, b.rates, sizeof(b.rates));
        sc->bss.rate_count = b.rate_count;
    }

    if(!sc->beacon_seen && (f->frame[0] >> 4) == 8)
    {
        sc->beacon_seen = true;
        trace(sc,
              "station: first beacon of the access point, %llu ms after joining: interval %u TU, DTIM %u of %u, "
              "capabilities %04X, %u rates%s",
              (unsigned long long)(dos64k_ticks() - sc->sta_started), b.interval, count, period, b.capabilities,
              b.rate_count, b.protection ? ", protection" : "");
    }
}

/** The station's view of a frame of its network: the association, and the first frames logged. */
static void station_frame(iwx_softc *sc, const iwx_rx_frame *f)
{
    const uint8_t *p    = f->frame;
    unsigned       type = (p[0] >> 2) & 3, subtype = p[0] >> 4;

    if(f->length < 24) return;

    bool from_ap = same_address(p + 10, sc->bss.bssid);
    bool to_us   = same_address(p + 4, sc->mac);

    if(type == 0 && from_ap && to_us)
    {
        uint16_t status = 0xFFFF;
        iwx_bss  b      = sc->bss;

        if(iwx_parse_assoc_response(p, f->length, &status, &b))
        {
            trace(sc, "station: association response, status %u%s, AID %u, %u rates", status,
                  status == 0 ? "" : " (refused)", status == 0 ? b.aid : 0, status == 0 ? b.rate_count : 0);

            if(status == 0 && !sc->associated)
            {
                sc->bss           = b;
                sc->assoc_pending = true;

                // iwx_run() sends commands, which wait: not from here, where the receive ring is read.
                if(!dos64k_defer(run_work, sc)) trace(sc, "station: iwx_run() not queued: done at the next frame sent");
            }
        }
        else if(sc->sta_rx_shown < STA_SHOWN)
        {
            sc->sta_rx_shown++;
            trace(sc,
                  "station: management frame of subtype %u from the access point, %u bytes, %d dBm, %llu ms after "
                  "joining%s",
                  subtype, f->length, f->signal, (unsigned long long)(dos64k_ticks() - sc->sta_started),
                  subtype == 11   ? " (authentication)"
                  : subtype == 12 ? " (deauthentication)"
                  : subtype == 10 ? " (disassociation)"
                                  : "");
        }
    }
    else if(type == 2 && from_ap && sc->data_rx_shown < DATA_SHOWN)
    {
        // What the device tells of the first data frames: left as they came for the layer, or decrypted (D313).
        sc->data_rx_shown++;
        trace(sc,
              "station: data frame %u received: subtype %u, %u bytes, to %02X:%02X:%02X:%02X:%02X:%02X, %s, RX_MPDU "
              "status %08X (security %u%s%s), rate %08X, %d dBm",
              sc->data_rx_shown, subtype, f->length, p[4], p[5], p[6], p[7], p[8], p[9],
              p[1] & 0x40 ? "protected" : "in the clear", f->status,
              (f->status & IWX_RX_MPDU_RES_STATUS_SEC_ENC_MSK) >> 8,
              f->status & IWX_RX_MPDU_RES_STATUS_DEC_DONE ? ", decrypted" : "",
              f->status & IWX_RX_MPDU_RES_STATUS_MIC_OK ? ", MIC OK" : "", f->rate_n_flags, f->signal);
    }
}

/** Hands the 802.11 layer a frame, heard on the channel numbered @p channel of the band tuned. */
static void hand_on(iwx_softc *sc, const uint8_t *frame, size_t length, int signal, unsigned channel, uint8_t band)
{
    if(length >= 2 && ((frame[0] >> 2) & 3) == 2) sc->rx_data_period++;

    // The frame's channel is a number of its band, which the AX210's descriptor tells, as a scan of the firmware's
    // hears every band (D345); else of the band tuned, which tells 6 GHz's from 2.4 GHz's.
    unsigned mhz = band != IWX_BAND_UNKNOWN ? iwx_mhz(band, channel)
                   : sc->chan.mhz           ? iwx_mhz(iwx_mhz_band(sc->chan.mhz), channel)
                                            : iwx_channel_mhz(channel);

    if(sc->scanning) sc->scan_frames++;

    if(sc->registered) dos64k_wifi_receive(&sc->wifi, frame, length, signal, mhz);
}

/** The A-MSDU put together of the firmware's subframes goes to the layer, whole. */
static void amsdu_flush(iwx_softc *sc)
{
    iwx_amsdu *a = &sc->amsdu;

    if(!a->length) return;

    sc->rx_amsdus++;

    if(sc->amsdu_shown < CRYPTO_SHOWN)
    {
        sc->amsdu_shown++;
        trace(sc,
              "CCMP: A-MSDU of %u subframes the firmware took apart handed on whole, %zu bytes; %u came with their "
              "subframe header",
              a->subframes, a->length, a->whole);
    }

    size_t length = a->length;

    a->length      = 0;
    sc->amsdu_idle = 0;
    hand_on(sc, a->frame, length, a->signal, a->channel, a->band);
}

static const char *crypto_drop_name(int how)
{
    switch(how)
    {
        case IWX_RX_NOT_DECRYPTED:
            return "of a key in the firmware, which did not decrypt it";
        case IWX_RX_BAD_MIC:
            return "its MIC wrong";
        case IWX_RX_UNEXPECTED:
            return "decrypted with a key the layer was not told the firmware has";
        case IWX_RX_OTHER_KEY:
            return "to the station, of another key ID than the pairwise key's";
        default:
            return "unknown";
    }
}

static void deliver(iwx_softc *sc, uint8_t *payload, size_t maxlen)
{
    iwx_rx_frame f;

    if(!iwx_parse_mpdu(payload, maxlen, sc->family >= IWX_FAMILY_AX210, &f))
    {
        sc->dropped++;
        return;
    }

    sc->frames++;

    if(sc->frames_shown < FRAMES_SHOWN && f.length >= 16)
    {
        const uint8_t *p = f.frame;

        sc->frames_shown++;
        trace(sc,
              "frame %u on channel %u%s: %u bytes, type %u subtype %u, rate %08X, %d dBm, from %02X:%02X:%02X:%02X:"
              "%02X:%02X",
              sc->frames_shown, f.channel,
              f.band == IWX_PHY_BAND_24  ? " of 2.4 GHz"
              : f.band == IWX_PHY_BAND_5 ? " of 5 GHz"
              : f.band == IWX_PHY_BAND_6 ? " of 6 GHz"
                                         : "",
              f.length, (p[0] >> 2) & 3, p[0] >> 4, f.rate_n_flags, f.signal, p[10], p[11], p[12], p[13], p[14], p[15]);
    }

    remember(sc, &f);

    if(sc->mode == MODE_STATION) station_frame(sc, &f);

    // The frames of a key in the firmware (D298, D313): decrypted, or dropped; every other as it came.
    uint8_t *frame  = payload + (f.frame - payload);
    size_t   length = f.length;
    int      how    = sc->mode == MODE_STATION ? iwx_rx_crypto(&f, &sc->keys, sc->bss.bssid) : IWX_RX_AS_IS;
    bool     sub    = (f.mac_flags2 & IWX_RX_MPDU_MFLG2_AMSDU) != 0;

    if(how == IWX_RX_MGMT_DECRYPTED)
    {
        // A protected management frame decrypted by the firmware, as the layer was told with
        // DOS64_WIFI_DEVICE_MGMT_DECRYPT (D342): its MIC, which the firmware leaves, taken off. Its category and action
        // are logged, for what an access point asks of the station: Block Ack sessions, SA Queries.
        size_t trim = iwx_mgmt_mic_left(&f);
        size_t body = iwx_header_length(frame) + IWX_CCMP_HEADER;

        sc->rx_mgmt_decrypted++;

        if(sc->mgmt_shown < CRYPTO_SHOWN || sc->rx_mgmt_decrypted % 100 == 0)
        {
            sc->mgmt_shown++;
            trace(sc,
                  "CCMP: management frame %u decrypted by the firmware, handed on: subtype %u, %zu bytes, %zu of MIC "
                  "taken off; category %u, action %u%s",
                  sc->rx_mgmt_decrypted, frame[0] >> 4, length, trim, length > body ? frame[body] : 0u,
                  length > body + 1 ? frame[body + 1] : 0u,
                  length > body + 1 && frame[body] == 3 ? (frame[body + 1] == 0   ? " (ADDBA request)"
                                                           : frame[body + 1] == 2 ? " (DELBA)"
                                                                                  : " (Block Ack)")
                  : length > body && frame[body] == 8   ? " (SA Query)"
                                                        : "");
        }

        amsdu_flush(sc);
        hand_on(sc, frame, length - trim, f.signal, f.channel, f.band);
        return;
    }

    if(how != IWX_RX_AS_IS && how != IWX_RX_DECRYPTED)
    {
        sc->rx_crypto_dropped[how]++;

        if(sc->crypto_drop_shown < CRYPTO_SHOWN)
        {
            sc->crypto_drop_shown++;
            trace(sc,
                  "CCMP: frame dropped, %s: type %u subtype %u, %zu bytes, to %02X:%02X:%02X:%02X:%02X:%02X, key ID "
                  "%u, RX_MPDU status %08X (security %u%s%s), flags %02X %02X",
                  crypto_drop_name(how), (frame[0] >> 2) & 3, frame[0] >> 4, length, frame[4], frame[5], frame[6],
                  frame[7], frame[8], frame[9],
                  length >= iwx_header_length(frame) + IWX_CCMP_HEADER ? frame[iwx_header_length(frame) + 3] >> 6 : 0u,
                  f.status, (f.status & IWX_RX_MPDU_RES_STATUS_SEC_ENC_MSK) >> 8,
                  f.status & IWX_RX_MPDU_RES_STATUS_DEC_DONE ? ", decrypted" : "",
                  f.status & IWX_RX_MPDU_RES_STATUS_MIC_OK ? ", MIC OK" : "", f.mac_flags1, f.mac_flags2);
        }

        return;
    }

    if(how == IWX_RX_DECRYPTED)
    {
        // The MIC, when the firmware left it, is taken off: only when the MSDU's own length shows 8 bytes after it.
        size_t body = iwx_header_length(frame) + IWX_CCMP_HEADER;
        size_t trim = iwx_mic_left(frame + body, length - body);

        sc->rx_decrypted++;

        if(trim) sc->rx_trimmed++;

        if(sc->crypto_shown < CRYPTO_SHOWN)
        {
            sc->crypto_shown++;
            trace(sc,
                  "CCMP: frame %u decrypted by the firmware: %zu bytes, to %02X:%02X:%02X:%02X:%02X:%02X, key ID %u, "
                  "RX_MPDU status %08X, flags %02X %02X (MIC and CRC of %u bytes told), A-MSDU information %02X%s; its "
                  "MSDU of %zu bytes says it is of %zu: %s",
                  sc->rx_decrypted, length, frame[4], frame[5], frame[6], frame[7], frame[8], frame[9],
                  frame[body - 5] >> 6, f.status, f.mac_flags1, f.mac_flags2,
                  (f.mac_flags1 & IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_MASK) >> IWX_RX_MPDU_MFLG1_MIC_CRC_LEN_SHIFT,
                  f.amsdu_info, sub ? " (a subframe of an A-MSDU)" : "", length - body,
                  iwx_msdu_length(frame + body, length - body),
                  trim ? "8 bytes of MIC left by the firmware taken off" : "nothing taken off");
        }

        // A subframe of an A-MSDU the firmware took apart, of the same packet number as the others: the A-MSDU is
        // handed on whole, once its last subframe came, or what follows is not of it.
        if(sub)
        {
            if(sc->amsdu.length && !iwx_amsdu_continues(&sc->amsdu, frame, length)) amsdu_flush(sc);

            bool first = !sc->amsdu.length;

            if(!iwx_amsdu_add(&sc->amsdu, frame, length, trim))
            {
                // No room in it: what there is goes, and this one starts another, which the layer takes for a replay.
                amsdu_flush(sc);
                first = true;

                if(!iwx_amsdu_add(&sc->amsdu, frame, length, trim))
                {
                    hand_on(sc, frame, length - trim, f.signal, f.channel, f.band);
                    return;
                }
            }

            if(first)
            {
                sc->amsdu.signal  = f.signal;
                sc->amsdu.channel = f.channel;
                sc->amsdu.band    = f.band;
            }

            sc->amsdu_idle = 0;

            if(sc->amsdu_shown < CRYPTO_SHOWN)
            {
                sc->amsdu_shown++;
                trace(sc, "CCMP: subframe %u of an A-MSDU%s, %zu bytes, %s: %u put together, %zu bytes",
                      f.amsdu_info & IWX_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK,
                      f.amsdu_info & IWX_RX_MPDU_AMSDU_LAST_SUBFRAME ? ", the last" : "", length - body - trim,
                      iwx_subframe_shape(frame + body, length - body - trim) == IWX_SUBFRAME_MSDU ? "an MSDU"
                      : iwx_subframe_shape(frame + body, length - body - trim) == IWX_SUBFRAME_WHOLE
                          ? "with its subframe header"
                          : "neither an MSDU nor a subframe",
                      sc->amsdu.subframes, sc->amsdu.length);
            }

            if(f.amsdu_info & IWX_RX_MPDU_AMSDU_LAST_SUBFRAME) amsdu_flush(sc);

            return;
        }

        length -= trim;
    }
    else if(sub && sc->mode == MODE_STATION && !(frame[1] & 0x40) && ((frame[0] >> 2) & 3) == 2 &&
            (frame[0] & 0xC0) == 0x80 && (frame[1] & 3) != 3 && length > 26)
    {
        // iwx_rx_mpdu_mq(): the firmware takes apart an A-MSDU that was not encrypted too, and may leave A-MSDU Present
        // in the header it copies before each subframe, which is cleared before an MSDU; a subframe left whole is an
        // A-MSDU of one.
        int shape = iwx_subframe_shape(frame + 26, length - 26);

        if(shape == IWX_SUBFRAME_MSDU)
            frame[24] &= (uint8_t)~0x80;
        else if(shape == IWX_SUBFRAME_WHOLE)
            frame[24] |= 0x80;

        if(sc->amsdu_shown < CRYPTO_SHOWN)
        {
            sc->amsdu_shown++;
            trace(sc, "subframe %u of an A-MSDU in the clear the firmware took apart, %zu bytes: %s",
                  f.amsdu_info & IWX_RX_MPDU_AMSDU_SUBFRAME_IDX_MASK, length,
                  shape == IWX_SUBFRAME_MSDU    ? "an MSDU, handed on as a frame"
                  : shape == IWX_SUBFRAME_WHOLE ? "with its subframe header, handed on as an A-MSDU of one"
                                                : "neither an MSDU nor a subframe, handed on as it came");
        }
    }

    // Frames go to the layer in the order they came.
    amsdu_flush(sc);
    hand_on(sc, frame, length, f.signal, f.channel, f.band);
}

/**
 * iwx_rs_update(): the rate the firmware's rate scaling sends data at, of its notification's version, kept for
 * get_rate and logged as it changes.
 */
static void tlc_update(iwx_softc *sc, const struct iwx_tlc_update_notif *n)
{
    int  version = iwx_lookup_notif_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_TLC_MNG_UPDATE_NOTIF);
    bool v2      = version != IWX_FW_CMD_VER_UNKNOWN && version >= 3;

    if(n->sta_id != IWX_STATION_ID || !(n->flags & IWX_TLC_NOTIF_FLAG_RATE))
    {
        if(sc->notif_shown < NOTIF_SHOWN)
        {
            sc->notif_shown++;
            trace(sc, "station: the firmware's rate scaling: station %u, flags %X, A-MSDU size %u, A-MSDU TIDs %X",
                  n->sta_id, n->flags, n->amsdu_size, n->amsdu_enabled);
        }

        return;
    }

    if(n->rate == sc->rate_n_flags && sc->rate.kbps) return;

    iwx_rate rate;

    iwx_rate_info(n->rate, v2, &rate);
    sc->rate_n_flags = n->rate;
    sc->rate         = rate;

    if(sc->rate_changes++ < RATES_SHOWN || sc->rate_changes % 100 == 0)
    {
        char mcs[48] = "";

        if(rate.he)
            dos64k_format(mcs, sizeof(mcs), "HE-MCS %u, %u stream%s, %s us GI, %ux HE-LTF, ", rate.mcs, rate.nss,
                          rate.nss == 1 ? "" : "s",
                          rate.gi == 2   ? "3.2"
                          : rate.gi == 1 ? "1.6"
                                         : "0.8",
                          rate.ltf);
        else if(rate.vht)
            dos64k_format(mcs, sizeof(mcs), "VHT-MCS %u, %u stream%s, ", rate.mcs, rate.nss, rate.nss == 1 ? "" : "s");
        else if(rate.mcs != 0xFF)
            dos64k_format(mcs, sizeof(mcs), "MCS %u, ", rate.mcs);

        trace(sc, "station: rate %u: %s%u.%u Mbit/s%s, %u MHz (rate_n_flags %08X, version %d)", sc->rate_changes, mcs,
              (rate.kbps + 50) / 1000, (rate.kbps + 50) % 1000 / 100, rate.short_gi && !rate.he ? ", short GI" : "",
              rate.width, n->rate, v2 ? 2 : 1);
    }
}

/** The frames queued on every queue of the station: the stall watch's. */
static unsigned queued_all(const iwx_softc *sc)
{
    unsigned n = 0;

    for(unsigned q = 1; q < TX_QUEUES; q++) n += sc->txq[q].queued;

    return n;
}

/** A frame's TX response or Block Ack came at @p now, @p waited after it was queued: for the stall watch and log. */
static void tx_answered(iwx_softc *sc, uint64_t now, uint64_t waited)
{
    if(sc->tx_stall_shown)
        trace(sc, "TX going again: a TX response after %llu ms, %u frames still queued",
              (unsigned long long)(now - sc->tx_since), queued_all(sc));

    sc->tx_stall_shown = false;
    sc->tx_since       = now;
    sc->tx_done++;
    sc->tx_latency += waited;

    if(waited > sc->tx_longest) sc->tx_longest = waited;

    if(waited >= 20) sc->tx_slow++;
}

/** The ring of the aggregation queue the firmware numbers @p queue, its TID in @p tid; NULL for none (D355). */
static tx_ring *agg_ring(iwx_softc *sc, unsigned queue, unsigned *tid)
{
    for(unsigned t = 0; t < IWX_AGG_TIDS; t++)
        if(queue && sc->txq[AGG_QUEUE + t].fw_queue == queue)
        {
            *tid = t;
            return &sc->txq[AGG_QUEUE + t];
        }

    return NULL;
}

/**
 * The frames of an aggregation queue done up to its hardware index @p to, not included, as iwx_txq_advance() frees
 * them: by a TX response's SSN or a BA_NOTIF, the firmware sending the frames of a session in A-MPDUs of its own.
 */
static void agg_advance(iwx_softc *sc, tx_ring *ring, unsigned to)
{
    unsigned from = ring->tail;
    unsigned n    = iwx_ring_advance(&ring->tail, &ring->tail_hw, to, ring->queued, TX_RING, sc->max_tfd_queue_size);
    uint64_t now  = dos64k_ticks();

    for(unsigned i = 0; i < n; i++)
    {
        unsigned slot = (from + i) % TX_RING;

        tx_answered(sc, now, now >= ring->slot_sent[slot] ? now - ring->slot_sent[slot] : 0);
    }

    ring->queued -= n;
}

/** A TX response of an aggregation queue: a frame sent alone, whose SSN frees the queue, or an A-MPDU's, the BA's. */
static void agg_tx_response(iwx_softc *sc, tx_ring *ring, unsigned tid, const void *payload, size_t length)
{
    struct iwx_tx_resp r;
    unsigned           frames;
    uint32_t           ssn;

    if(!iwx_tx_resp_ssn(payload, length, &frames, &ssn)) return;

    memcpy(&r, payload, sizeof(r));

    // iwx_rx_tx_cmd(): an A-MPDU's frames are freed by the BA_NOTIF that follows.
    if(frames > 1)
    {
        sc->agg_tx_resp++;
        return;
    }

    unsigned status = r.status.status & IWX_TX_STATUS_MSK;
    bool     failed = status != IWX_TX_STATUS_SUCCESS && status != IWX_TX_STATUS_DIRECT_DONE;

    if(failed)
    {
        sc->tx_failed++;
        sc->tx_failed_period++;

        if(sc->tx_failed % 100 == 1)
            trace(sc, "frame of TID %u's aggregation queue %u not sent: status %X, %u tries, rate %08X", tid,
                  ring->fw_queue, status, r.failure_frame + 1u, r.initial_rate);
    }

    if(ssn < sc->max_tfd_queue_size) agg_advance(sc, ring, ssn);
}

static void notification(iwx_softc *sc, struct iwx_rx_packet *pkt, uint32_t code, size_t maxlen)
{
    size_t length = iwx_rx_packet_payload_len(pkt);

    switch(code)
    {
        case IWX_REPLY_RX_MPDU_CMD:
            deliver(sc, pkt->data, maxlen);
            break;
        case IWX_TX_CMD:
        {
            struct iwx_tx_resp r;
            unsigned           tid;
            tx_ring           *agg = agg_ring(sc, pkt->hdr.qid & 0x7F, &tid);

            if(length < sizeof(r)) break;

            if(agg)
            {
                agg_tx_response(sc, agg, tid, pkt->data, length);
                break;
            }

            memcpy(&r, pkt->data, sizeof(r));

            tx_ring *ring   = &sc->txq[1];
            unsigned status = r.status.status & IWX_TX_STATUS_MSK;
            bool     failed = status != IWX_TX_STATUS_SUCCESS && status != IWX_TX_STATUS_DIRECT_DONE;
            unsigned idx    = pkt->hdr.idx % TX_RING;
            uint8_t  fc     = ring->slot_fc[idx];
            bool     data   = ((fc >> 2) & 3) == 2;

            if(failed)
            {
                sc->tx_failed++;
                sc->tx_failed_period++;
            }

            if(ring->queued) ring->queued--;

            // The queue goes: a stall logged ends; how long the frame waited, for the latency diagnostics.
            uint64_t now = dos64k_ticks();

            tx_answered(sc, now, now >= ring->slot_sent[idx] ? now - ring->slot_sent[idx] : 0);

            bool shown = sc->mode == MODE_STATION
                             ? (data ? sc->data_tx_shown++ < DATA_SHOWN : sc->sta_tx_shown++ < STA_SHOWN)
                             : sc->sent_shown < SENT_SHOWN;

            if(shown || (failed && sc->tx_failed % 100 == 1))
            {
                if(sc->mode != MODE_STATION) sc->sent_shown++;

                trace(sc, "frame sent: type %u subtype %u, %u bytes: status %X%s, %u tries, rate %08X", (fc >> 2) & 3,
                      fc >> 4, ring->slot_len[idx], status, failed ? " (failed)" : "", r.failure_frame + 1u,
                      r.initial_rate);
            }

            break;
        }
        case IWX_WIDE_ID(IWX_MAC_CONF_GROUP, IWX_SESSION_PROTECTION_NOTIF):
        {
            struct iwx_session_prot_notif n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            trace(sc, "station: session protection %s, status %u (%s), configuration %u", n.start ? "started" : "ended",
                  n.status, n.status == 1 ? "done" : "failed", n.conf_id);

            if(n.status == 1 && n.start == 0 && n.conf_id == IWX_SESSION_PROTECT_CONF_ASSOC) sc->te_active = false;

            break;
        }
        case IWX_MISSED_BEACONS_NOTIFICATION:
        case IWX_WIDE_ID(IWX_MAC_CONF_GROUP, IWX_MISSED_BEACONS_NOTIF):
        {
            struct iwx_missed_beacons_notif n;

            if(length < sizeof(n) || sc->notif_shown >= NOTIF_SHOWN) break;

            // The 802.11 layer tells a lost access point by itself: only logged.
            memcpy(&n, pkt->data, sizeof(n));
            sc->notif_shown++;
            trace(sc, "station: %u beacons missed in a row, %u since the last frame; %u received of %u expected",
                  n.consec_missed_beacons, n.consec_missed_beacons_since_last_rx, n.num_recvd_beacons,
                  n.num_expected_beacons);
            break;
        }
        case IWX_BA_NOTIF:
        {
            // iwx_rx_compressed_ba(): the access point's Block Ack of an A-MPDU the firmware sent, and the queues it
            // frees, up to the index each tells (D355).
            iwx_ba_notif n;

            if(!iwx_parse_compressed_ba(pkt->data, length, IWX_STATION_ID, &n)) break;

            sc->ba_notifs++;
            sc->ba_txed += n.txed;
            sc->ba_done += n.done;

            if(sc->ba_shown < CRYPTO_SHOWN)
            {
                sc->ba_shown++;
                trace(sc,
                      "Block Ack of an A-MPDU sent: flags %X, %u frames sent and %u acknowledged, rate %08X; TID %u's "
                      "queue %u done up to %u",
                      n.flags, n.txed, n.done, n.rate, n.tfd[0].tid, n.tfd[0].queue, n.tfd[0].index);
            }

            for(unsigned i = 0; i < n.count; i++)
            {
                unsigned tid;
                tx_ring *ring = agg_ring(sc, n.tfd[i].queue, &tid);

                if(ring && tid == n.tfd[i].tid) agg_advance(sc, ring, n.tfd[i].index);
            }

            break;
        }
        case IWX_BAR_FRAME_RELEASE:
        {
            // The firmware answered the access point's Block Ack Request itself: the layer, which keeps the session's
            // window, is given it, as iwx_rx_bar_frame_release() releases its frames (D342).
            unsigned sta, tid, baid;
            uint16_t nssn;

            if(!iwx_parse_bar_release(pkt->data, length, &sta, &tid, &baid, &nssn) || sta != IWX_STATION_ID ||
               tid >= IWX_BA_TIDS || sc->baid[tid] != baid || sc->mode != MODE_STATION)
                break;

            uint8_t bar[IWX_BAR_LENGTH];

            iwx_build_bar(bar, sc->mac, sc->bss.bssid, tid, nssn);
            sc->bars_made++;

            if(sc->bars_shown < NOTIF_SHOWN)
            {
                sc->bars_shown++;
                trace(sc, "Block Ack Request of TID %u taken by the firmware: the window from sequence number %u", tid,
                      nssn);
            }

            amsdu_flush(sc);
            hand_on(sc, bar, sizeof(bar), DOS64_WIFI_NO_SIGNAL, iwx_mhz_number(sc->chan.mhz),
                    iwx_mhz_band(sc->chan.mhz));
            break;
        }
        case IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_MONITOR_NOTIF):
        {
            // The extension channel's CCA: at 2.4 GHz, the station goes to its 20 MHz, which takes commands, deferred.
            uint32_t type   = 0;
            bool     sta    = sc->mode == MODE_STATION && sc->associated;
            int      action = iwx_monitor_action(pkt->data, length, sc->chan.mhz, sta ? sc->chan.width : 20, &type);

            if(action < 0) break;

            if(sc->monitor_shown++ < NOTIF_SHOWN)
                trace(sc, "the firmware's data path monitor: type %u%s, on %u MHz, %u MHz wide%s", type,
                      type == IWX_DP_MON_NOTIF_TYPE_EXT_CCA
                          ? " (the extension channel's clear channel assessment: the secondary channel is busy)"
                          : "",
                      sc->chan.mhz, sc->chan.width,
                      action == IWX_MONITOR_NARROW      ? ": the station goes to 20 MHz"
                      : action == IWX_MONITOR_NARROW_TX ? ": the station sends on 20 MHz"
                                                        : "");

            if((action == IWX_MONITOR_NARROW || (action == IWX_MONITOR_NARROW_TX && !sc->tx_narrow)) && sta)
            {
                if(action == IWX_MONITOR_NARROW) sc->narrow_24 = true;

                sc->narrow_pending = true;

                if(!dos64k_defer(run_work, sc)) trace(sc, "station: not queued: done at the next frame sent");
            }

            break;
        }
        case IWX_SCAN_COMPLETE_UMAC:
        case IWX_WIDE_ID(IWX_LONG_GROUP, IWX_SCAN_COMPLETE_UMAC):
        {
            // The scan's end, iwx_endscan() (D345).
            struct iwx_umac_scan_complete n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            trace(sc,
                  "the firmware's scan %u ends after %llu ms: status %u (%s), EBS status %u, last iteration %u; %u "
                  "frames handed on",
                  sc->scans, (unsigned long long)(dos64k_ticks() - sc->scan_started), n.status,
                  n.status == IWX_SCAN_OFFLOAD_COMPLETED ? "completed"
                  : n.status == IWX_SCAN_OFFLOAD_ABORTED ? "aborted"
                                                         : "other",
                  n.ebs_status, n.last_iter, sc->scan_frames);
            sc->scanning    = false;
            sc->scan_result = n.status == IWX_SCAN_OFFLOAD_COMPLETED ? 0 : -DOS64_E_GENERAL_FAILURE;
            break;
        }
        case IWX_SCAN_ITERATION_COMPLETE_UMAC:
        case IWX_WIDE_ID(IWX_LONG_GROUP, IWX_SCAN_ITERATION_COMPLETE_UMAC):
        {
            struct iwx_umac_scan_iter_complete_notif n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            trace(sc, "the firmware's scan %u: an iteration of %u channels ends, status %u, last channel %u", sc->scans,
                  n.scanned_channels, n.status, n.last_channel);
            break;
        }
        case IWX_MCC_CHUB_UPDATE_CMD:
        {
            // The firmware found a country, as from the access points' Country elements: asked for with MCC_UPDATE
            // of that source once the device is free and not on a network (D342).
            struct iwx_mcc_chub_notif n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            trace(sc, "the firmware finds the regulatory domain %c%c, source %u%s", n.mcc >> 8, n.mcc & 0xFF,
                  n.source_id, n.mcc == sc->mcc ? ", the one it has" : ": asked for at the next channel");

            if(n.mcc != sc->mcc)
            {
                sc->chub_mcc     = n.mcc;
                sc->chub_source  = n.source_id;
                sc->chub_pending = true;
            }

            break;
        }
        case IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_TLC_MNG_UPDATE_NOTIF):
        {
            struct iwx_tlc_update_notif n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            tlc_update(sc, &n);
            break;
        }
        case IWX_ALIVE:
        {
            int version = iwx_lookup_notif_ver(&sc->fw, IWX_LEGACY_GROUP, IWX_ALIVE);

            if(!iwx_parse_alive(pkt->data, length, version, &sc->alive))
                trace(sc, "ALIVE notification of version %d with %zu bytes, not understood", version, length);

            sc->alive_seen = true;
            break;
        }
        case IWX_INIT_COMPLETE_NOTIF:
            sc->init_complete |= INIT_COMPLETE;
            break;
        case IWX_WIDE_ID(IWX_REGULATORY_AND_NVM_GROUP, IWX_PNVM_INIT_COMPLETE):
            sc->init_complete |= PNVM_COMPLETE;
            break;
        case IWX_REPLY_ERROR:
        {
            struct iwx_error_resp r;

            if(length < sizeof(r)) break;

            memcpy(&r, pkt->data, sizeof(r));
            trace(sc, "firmware error %X, command %X, sequence %X", r.error_type, r.cmd_id, r.bad_cmd_seq_num);
            break;
        }
        case IWX_WIDE_ID(IWX_PHY_OPS_GROUP, IWX_CT_KILL_NOTIFICATION):
        {
            struct iwx_ct_kill_notif n;

            if(length < sizeof(n)) break;

            memcpy(&n, pkt->data, sizeof(n));
            say(sc, "critical temperature, %u degrees C: the device stops", n.temperature);
            sc->dead     = true;
            sc->restarts = RESTARTS_MAX;
            break;
        }
        // Those iwx takes and has nothing to do with here: data of a network, statistics, debug messages.
        case IWX_REPLY_RX_PHY_CMD:
        case IWX_MFUART_LOAD_NOTIFICATION:
        case IWX_STATISTICS_NOTIFICATION:
        case IWX_DTS_MEASUREMENT_NOTIFICATION:
        case IWX_DEBUG_LOG_MSG:
        case IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_RX_NO_DATA_NOTIF):
        case IWX_WIDE_ID(IWX_DATA_PATH_GROUP, 0xF8):
        case IWX_WIDE_ID(IWX_SYSTEM_GROUP, IWX_FSEQ_VER_MISMATCH_NOTIFICATION):
        case IWX_WIDE_ID(IWX_PHY_OPS_GROUP, IWX_DTS_MEASUREMENT_NOTIF_WIDE):
        case IWX_WIDE_ID(IWX_DATA_PATH_GROUP, IWX_THERMAL_DUAL_CHAIN_REQUEST):
        case IWX_WIDE_ID(IWX_BT_COEX_GROUP, IWX_PROFILE_NOTIF):
            break;
        default:
            // An answer to a command is the command's; a notification nobody asked for is logged.
            if((pkt->hdr.qid & 0x80) && sc->unknown_shown < UNKNOWN_SHOWN)
            {
                sc->unknown_shown++;
                trace(sc, "notification %X not handled, %zu bytes", code, length);
            }

            break;
    }
}

/** The packets of receive buffer @p index: one only on the AX210. */
static void rx_buffer(iwx_softc *sc, unsigned index)
{
    uint8_t     *buf    = sc->rx_buf[index].vaddr;
    const size_t minsz  = sizeof(uint32_t) + sizeof(struct iwx_cmd_header);
    uint32_t     offset = 0;

    while(offset + minsz < RBUF_SIZE)
    {
        struct iwx_rx_packet *pkt = (void *)(buf + offset);

        if(!iwx_packet_valid(pkt)) break;

        uint32_t code = iwx_packet_code(pkt);
        int      qid  = pkt->hdr.qid;
        int      idx  = pkt->hdr.idx;

        // A command sent in the long group answers in it: back to group 0.
        if(iwx_cmd_groupid(code) == IWX_LONG_GROUP && (qid & 0x7F) == 0 && sc->txq[0].narrow[idx])
            code = iwx_cmd_opcode(code);

        uint32_t len = (uint32_t)sizeof(pkt->len_n_flags) + iwx_rx_packet_len(pkt);

        if(len < minsz || len > RBUF_SIZE - offset) break;

        notification(sc, pkt, code, RBUF_SIZE - offset - minsz);

        // Not of the firmware's own: an answer to a command of the command queue.
        if(!(qid & 0x80) && qid == 0 && idx == sc->wait_idx && !sc->cmd_done)
        {
            sc->resp_failed = (pkt->hdr.flags & IWX_CMD_FAILED_MSK) != 0;
            sc->resp_len    = len <= sizeof(sc->resp) ? len : 0;

            if(sc->resp_len) memcpy(sc->resp, pkt, len);

            sc->cmd_done = true;
        }

        if(sc->family >= IWX_FAMILY_AX210) break;

        offset += (len + IWX_FH_RSCSR_FRAME_ALIGN - 1) & ~(uint32_t)(IWX_FH_RSCSR_FRAME_ALIGN - 1);
    }
}

static void notif_intr(iwx_softc *sc)
{
    uint16_t hw;

    if(sc->family >= IWX_FAMILY_AX210)
        hw = *(volatile uint16_t *)sc->rx_stat.vaddr & 0xFFF;
    else
        hw = ((volatile struct iwx_rb_status *)sc->rx_stat.vaddr)->closed_rb_num & 0xFFF;

    hw &= RX_RING - 1;

    if(sc->rx_cur == hw)
    {
        // An A-MSDU whose last subframe did not come is not kept past two passes without a frame.
        if(sc->amsdu.length && ++sc->amsdu_idle >= 2) amsdu_flush(sc);

        return;
    }

    while(sc->rx_cur != hw)
    {
        rx_buffer(sc, sc->rx_cur);
        sc->rx_cur = (sc->rx_cur + 1) % RX_RING;

        if(sc->from_tick)
            sc->rx_tick++;
        else
            sc->rx_irq++;
    }

    // The buffers go back to the device, by eights.
    hw = hw == 0 ? RX_RING - 1 : hw - 1;
    WRITE(sc, IWX_RFH_Q0_FRBDCB_WIDX_TRG, hw & ~7u);
}

/** The firmware's error log, iwx_nic_error() and iwx_nic_umac_error() in short. */
static void dump_error(iwx_softc *sc)
{
    uint32_t lmac  = sc->alive.lmac_error_table ? sc->alive.lmac_error_table : sc->fw.lmac_error_table;
    uint32_t umac  = sc->alive.umac_error_table ? sc->alive.umac_error_table : sc->fw.umac_error_table;
    uint32_t t[16] = {0};

    if(lmac >= 0x400000 && read_mem(sc, lmac, t, 16))
        trace(sc, "LMAC error log: valid %u, %08X %s, data %08X %08X %08X, branch link %08X, interrupt link %08X %08X",
              t[0], t[1], iwx_error_name(t[1]), t[7], t[8], t[9], t[4], t[5], t[6]);

    if(umac >= 0x400000 && read_mem(sc, umac, t, 16))
        trace(sc, "UMAC error log: valid %u, %08X %s, branch link %08X %08X, data %08X %08X %08X, last command %08X",
              t[0], t[1], iwx_error_name(t[1]), t[2], t[3], t[6], t[7], t[8], t[13]);
}

static void fatal(iwx_softc *sc, const char *what)
{
    if(sc->dead) return;

    sc->dead = true;
    say(sc, "%s: the device stops", what);
    dump_error(sc);
}

static void service(iwx_softc *sc)
{
    if(sc->in_service) return;

    sc->in_service = true;

    uint32_t r1 = __atomic_exchange_n(&sc->pend_int, 0, __ATOMIC_SEQ_CST);
    uint32_t r2 = __atomic_exchange_n(&sc->pend_fh, 0, __ATOMIC_SEQ_CST);
    bool     alive, rfkill;

    if(sc->msix)
    {
        // r1 has the FH causes, r2 the HW ones.
        alive  = r2 & IWX_MSIX_HW_INT_CAUSES_REG_ALIVE;
        rfkill = r2 & IWX_MSIX_HW_INT_CAUSES_REG_RF_KILL;

        if(r2 & IWX_MSIX_HW_INT_CAUSES_REG_TOP_FATAL_ERR) fatal(sc, "fatal hardware error");

        if((r1 & IWX_MSIX_FH_INT_CAUSES_FH_ERR) ||
           (r2 & (IWX_MSIX_HW_INT_CAUSES_REG_SW_ERR | IWX_MSIX_HW_INT_CAUSES_REG_SW_ERR_V2)))
            fatal(sc, "fatal firmware error");

        if(r2 & IWX_MSIX_HW_INT_CAUSES_REG_HW_ERR) fatal(sc, "hardware error");
    }
    else
    {
        alive  = r1 & IWX_CSR_INT_BIT_ALIVE;
        rfkill = r1 & IWX_CSR_INT_BIT_RF_KILL;

        if(r1 & IWX_CSR_INT_BIT_SW_ERR) fatal(sc, "fatal firmware error");

        if(r1 & IWX_CSR_INT_BIT_HW_ERR) fatal(sc, "hardware error");
    }

    if(alive)
    {
        // The firmware has set up the receive side: the buffers are its.
        for(unsigned i = 0; i < RX_RING; i++) update_rx_desc(sc, i);

        WRITE(sc, IWX_RFH_Q0_FRBDCB_WIDX_TRG, 8);
    }

    if(rfkill) trace(sc, "the radio switch changed: radio %s", check_rfkill(sc) ? "off" : "on");

    if(!sc->dead) notif_intr(sc);

    sc->in_service = false;
}

/// iwx_init_hw() and iwx_run_init_mvm_ucode().

static int send_simple(iwx_softc *sc, uint32_t id, const void *data, size_t length, const char *what)
{
    int r = send_cmd(sc, id, data, length);

    if(r < 0) say(sc, "%s: the firmware does not take it (error %d)", what, -r);

    return r;
}

/** Whether the firmware takes the ultra high band's channels, 6 GHz's. */
static bool uhb(iwx_softc *sc) { return iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS); }

/** A 20 MHz channel of frequency @p mhz. */
static iwx_chandef narrow(unsigned mhz) { return (iwx_chandef){(uint16_t)mhz, 20, (uint16_t)mhz}; }

static const char *band_name(unsigned mhz)
{
    uint8_t band = iwx_mhz_band(mhz);

    return band == IWX_PHY_BAND_24 ? "2.4 GHz" : band == IWX_PHY_BAND_5 ? "5 GHz" : "6 GHz";
}

/** NVM_GET_INFO, iwx_nvm_get(): the device's address, bands and channels. */
static bool nvm_get(iwx_softc *sc)
{
    struct iwx_nvm_get_info cmd = {0};
    bool                    v4  = iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_REGULATORY_NVM_INFO);

    if(send_simple(sc, IWX_WIDE_ID(IWX_REGULATORY_AND_NVM_GROUP, IWX_NVM_GET_INFO), &cmd, sizeof(cmd), "NVM_GET_INFO"))
        return false;

    size_t         length;
    const uint8_t *rsp = resp_payload(sc, &length);

    if(!rsp || !iwx_parse_nvm(rsp, length, v4, iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_LAR_SUPPORT), &sc->nvm))
    {
        say(sc, "its NVM's answer has %zu bytes, not those of version %d", length, v4 ? 4 : 3);
        return false;
    }

    // The address: the OEM's straps, else the OTP's.
    if(!nic_lock(sc)) return false;

    iwx_flip_hw_address(READ(sc, IWX_CSR_MAC_ADDR0_STRAP(sc)), READ(sc, IWX_CSR_MAC_ADDR1_STRAP(sc)), sc->mac);

    if(!iwx_valid_mac_address(sc->mac))
        iwx_flip_hw_address(READ(sc, IWX_CSR_MAC_ADDR0_OTP(sc)), READ(sc, IWX_CSR_MAC_ADDR1_OTP(sc)), sc->mac);

    nic_unlock(sc);

    if(!iwx_valid_mac_address(sc->mac))
    {
        say(sc, "no valid MAC address was found");
        return false;
    }

    sc->channel_count = iwx_nvm_channels(rsp, v4, sc->dev->uhb, sc->nvm.band_5, sc->channels);

    const iwx_nvm *n = &sc->nvm;

    trace(sc,
          "NVM version %X, %u addresses, address %02X:%02X:%02X:%02X:%02X:%02X, MAC SKU %08X: 2.4 GHz %s, 5 GHz "
          "%s, 802.11n %s, ac %s, ax %s, MIMO %s; TX antennas %X, RX antennas %X, LAR %s",
          n->version, n->addresses, sc->mac[0], sc->mac[1], sc->mac[2], sc->mac[3], sc->mac[4], sc->mac[5],
          n->mac_sku_flags, n->band_24 ? "yes" : "no", n->band_5 ? "yes" : "no", n->ht ? "yes" : "no",
          n->vht ? "yes" : "no", n->he ? "yes" : "no", n->mimo_disabled ? "off" : "on", n->valid_tx_ant,
          n->valid_rx_ant, n->lar ? "on" : "off");
    return true;
}

/**
 * The channels, a line for each band: their numbers, "p" for passive ones, and the widest channel each may be in,
 * "/40", "/80", none for 160 MHz and "/20" for 20 MHz alone.
 */
static void log_channels(iwx_softc *sc, const char *from)
{
    static const uint8_t bands[3] = {IWX_PHY_BAND_24, IWX_PHY_BAND_5, IWX_PHY_BAND_6};

    trace(sc, "%u channels from %s", sc->channel_count, from);

    for(unsigned b = 0; b < 3; b++)
    {
        char     line[200];
        size_t   at    = 0;
        unsigned count = 0, passive = 0;

        line[0] = 0;

        for(unsigned i = 0; i < sc->channel_count; i++)
        {
            const iwx_channel *ch = &sc->channels[i];

            if(iwx_mhz_band(ch->mhz) != bands[b]) continue;

            count++;

            if(ch->flags & IWX_CHANNEL_PASSIVE) passive++;

            const char *w = ch->flags & IWX_CHANNEL_NO_40MHZ    ? "/20"
                            : ch->flags & IWX_CHANNEL_NO_80MHZ  ? "/40"
                            : ch->flags & IWX_CHANNEL_NO_160MHZ ? "/80"
                                                                : "";

            if(at + 12 < sizeof(line))
                at += (size_t)dos64k_format(line + at, sizeof(line) - at, "%s%u%s%s", count > 1 ? " " : "", ch->number,
                                            ch->flags & IWX_CHANNEL_PASSIVE ? "p" : "", w);
        }

        if(count)
            trace(sc, "  %s: %u channels, %u passive (p), widest past 20 MHz unless /20, /40 or /80: %s",
                  band_name(bands[b] == IWX_PHY_BAND_24  ? 2412
                            : bands[b] == IWX_PHY_BAND_5 ? 5180
                                                         : 5955),
                  count, passive, line);
        else if(bands[b] == IWX_PHY_BAND_6)
            trace(sc, "  6 GHz: no channel%s", sc->dev->uhb ? "" : " (the device has no 6 GHz)");
    }
}

static uint8_t valid_tx_ant(iwx_softc *sc)
{
    uint8_t ant = (uint8_t)((sc->fw.phy_config & IWX_FW_PHY_CFG_TX_CHAIN) >> IWX_FW_PHY_CFG_TX_CHAIN_POS);

    return sc->nvm.valid_tx_ant ? ant & sc->nvm.valid_tx_ant : ant;
}

static uint8_t valid_rx_ant(iwx_softc *sc)
{
    uint8_t ant = (uint8_t)((sc->fw.phy_config & IWX_FW_PHY_CFG_RX_CHAIN) >> IWX_FW_PHY_CFG_RX_CHAIN_POS);

    return sc->nvm.valid_rx_ant ? ant & sc->nvm.valid_rx_ant : ant;
}

/** The device's 802.11n, iwx_setup_ht_rates(), once the NVM and the firmware tell its antennas; logged. */
static void setup_ht(iwx_softc *sc)
{
    const iwx_ht_caps *h = &sc->ht;

    if(!iwx_ht_capabilities(&sc->nvm, valid_tx_ant(sc), valid_rx_ant(sc), &sc->ht))
    {
        trace(sc, "802.11n: not enabled in the NVM's SKU: legacy rates");
        return;
    }

    trace(sc,
          "802.11n: HT capabilities %04X (40 MHz, short GI at 20 and 40 MHz, SM power save off, RX STBC%s), A-MPDU "
          "parameters %02X, "
          "MCS %02X %02X: %s, on 20 and 40 MHz; TX antennas %X, RX antennas %X",
          h->capabilities, h->tx_stbc ? ", TX STBC" : "", h->ampdu, h->mcs[0], h->mcs[1],
          h->mimo ? "MCS 0 to 15, two streams" : "MCS 0 to 7, one stream", valid_tx_ant(sc), valid_rx_ant(sc));
}

/** The device's 802.11ac, iwx_setup_vht_rates(), of its NVM and its antennas; logged. */
static void setup_vht(iwx_softc *sc)
{
    if(!iwx_vht_capabilities(&sc->nvm, &sc->ht, valid_tx_ant(sc), &sc->vht))
    {
        trace(sc, "802.11ac: %s", sc->nvm.vht ? "not without 802.11n" : "not enabled in the NVM's SKU");
        return;
    }

    trace(sc, "802.11ac: VHT capabilities %08X, VHT-MCS %04X (%s), up to 80 MHz", (unsigned)sc->vht.capabilities,
          sc->vht.mcs, sc->ht.mimo ? "0 to 9, two streams" : "0 to 9, one stream");
}

/** The device's 802.11ax, of its NVM, its antennas and its channels; logged. */
static void setup_he(iwx_softc *sc)
{
    const iwx_he_caps *h = &sc->he;

    if(!iwx_he_capabilities(&sc->nvm, &sc->ht, valid_tx_ant(sc), sc->dev->uhb && uhb(sc), sc->channels,
                            sc->channel_count, &sc->he))
    {
        trace(sc, "802.11ax: %s", sc->nvm.he ? "not without 802.11n" : "not enabled in the NVM's SKU");
        return;
    }

    trace(
        sc,
        "802.11ax: HE PHY capabilities %02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X (40 MHz at 2.4 GHz, 40 and 80 at 5 "
        "and 6 GHz%s, LDPC, STBC), HE-MCS %04X, at 160 MHz %04X: %s; 6 GHz band capabilities %04X",
        h->phy[0], h->phy[1], h->phy[2], h->phy[3], h->phy[4], h->phy[5], h->phy[6], h->phy[7], h->phy[8], h->phy[9],
        h->phy[10], h->phy[0] & 0x08 ? ", 160" : "", h->mcs[0], h->mcs[2],
        h->mimo ? "HE-MCS 0 to 11, two streams" : "HE-MCS 0 to 11, one stream", h->band_6ghz);
}

/**
 * MCC_UPDATE, iwx_send_update_mcc_cmd(): "ZZ", the NVM's own domain, as iwx sends it while the device starts, or the
 * 802.11 layer's country; the channels the firmware allows then, its answer's status, country and source logged.
 */
static bool update_mcc(iwx_softc *sc, const char alpha2[2], int source)
{
    iwx_command c;
    bool        zz      = alpha2[0] == 'Z' && alpha2[1] == 'Z';
    bool        current = iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_WIFI_MCC_UPDATE) ||
                          iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_LAR_MULTI_MCC);

    if(iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_MCC_UPDATE_CMD) >= 8 &&
       iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_MCC_UPDATE_CMD) != IWX_FW_CMD_VER_UNKNOWN)
    {
        say(sc, "its MCC_UPDATE answer is of a version IWX.SYS does not know");
        return false;
    }

    // "ZZ" as iwx: the current domain asked for. A country as the host's MCC API gives it, which OpenBSD does not do.
    iwx_build_mcc(&c, alpha2,
                  source >= 0 ? (uint8_t)source
                  : zz        ? (current ? IWX_MCC_SOURCE_GET_CURRENT : IWX_MCC_SOURCE_OLD_FW)
                              : (current ? IWX_MCC_SOURCE_MCC_API : IWX_MCC_SOURCE_OLD_FW));

    if(send(sc, &c) < 0)
    {
        say(sc, "MCC_UPDATE of \"%c%c\": the firmware does not take it", alpha2[0], alpha2[1]);
        return false;
    }

    size_t         length;
    const uint8_t *rsp = resp_payload(sc, &length);
    iwx_channel    channels[IWX_CHANNELS_MAX];
    uint16_t       mcc = 0;
    int            n   = rsp ? iwx_mcc_channels(rsp, length, sc->dev->uhb, sc->nvm.band_5, channels, &mcc) : -1;

    if(n < 0)
    {
        say(sc, "its MCC_UPDATE answer of %zu bytes is not understood", length);
        return false;
    }

    struct iwx_mcc_update_resp_v4 head;

    memcpy(&head, rsp, sizeof(head));
    trace(sc,
          "MCC_UPDATE of \"%c%c\" (source %u): regulatory domain %c%c, status %u (%s), capabilities %04X, source %u, "
          "%u channels",
          alpha2[0], alpha2[1], c.data[2], mcc >> 8, mcc & 0xFF, head.status,
          head.status == IWX_MCC_RESP_NEW_CHAN_PROFILE    ? "new channel profile"
          : head.status == IWX_MCC_RESP_SAME_CHAN_PROFILE ? "same channel profile"
          : head.status == IWX_MCC_RESP_INVALID           ? "invalid"
          : head.status == IWX_MCC_RESP_NVM_DISABLED      ? "NVM disabled"
          : head.status == IWX_MCC_RESP_ILLEGAL           ? "illegal"
          : head.status == IWX_MCC_RESP_LOW_PRIORITY      ? "low priority"
                                                          : "other",
          head.cap, head.source_id, head.n_channels);

    if(!zz && ((mcc >> 8) != (uint8_t)alpha2[0] || (mcc & 0xFF) != (uint8_t)alpha2[1]))
        say(sc, "the firmware keeps the regulatory domain %c%c rather than \"%c%c\"", mcc >> 8, mcc & 0xFF, alpha2[0],
            alpha2[1]);

    sc->mcc        = mcc;
    sc->mcc_status = head.status;

    if(n > 0)
    {
        memcpy(sc->channels, channels, (size_t)n * sizeof(channels[0]));
        sc->channel_count = (unsigned)n;
    }

    return true;
}

static bool init_hw(iwx_softc *sc)
{
    // iwx_run_init_mvm_ucode(): the microcode, the platform NVM, iwx_post_alive().
    sc->init_complete = 0;

    if(!start_fw(sc)) return false;

    if(sc->family >= IWX_FAMILY_AX210 && !load_pnvm(sc)) return false;

    enable_interrupts(sc);
    sc->rate_n_flags_version = iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_TX_CMD) != IWX_FW_CMD_VER_UNKNOWN &&
                                       iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_TX_CMD) > 6
                                   ? 2
                                   : 1;

    struct iwx_init_extended_cfg_cmd   init_cfg     = {.init_flags = IWX_INIT_NVM};
    struct iwx_nvm_access_complete_cmd nvm_complete = {0};

    if(send_simple(sc, IWX_WIDE_ID(IWX_SYSTEM_GROUP, IWX_INIT_EXTENDED_CFG_CMD), &init_cfg, sizeof(init_cfg),
                   "INIT_EXTENDED_CFG") ||
       send_simple(sc, IWX_WIDE_ID(IWX_REGULATORY_AND_NVM_GROUP, IWX_NVM_ACCESS_COMPLETE), &nvm_complete,
                   sizeof(nvm_complete), "NVM_ACCESS_COMPLETE"))
        return false;

    if(!wait_for(sc, init_done, 2000))
    {
        say(sc, "the firmware does not finish its initialisation: no INIT_COMPLETE in 2 seconds");
        return false;
    }

    trace(sc, "INIT_COMPLETE");

    if(!nvm_get(sc)) return false;

    log_channels(sc, "the NVM");
    setup_ht(sc);
    setup_vht(sc);
    setup_he(sc);

    // /11N: 802.11n at most, for trying the card at an 802.11n network with an access point of 802.11ac or ax (D355).
    if(ht_only && (sc->vht.vht || sc->he.he))
    {
        memset(&sc->vht, 0, sizeof(sc->vht));
        memset(&sc->he, 0, sizeof(sc->he));
        trace(sc, "/11N: neither 802.11ac nor 802.11ax: 802.11n at most");
    }

    if(sc->rfkill)
    {
        say(sc, "its radio is switched off by the hardware switch");
        return false;
    }

    // The rest of iwx_init_hw(), the device kept awake.
    if(!nic_lock(sc)) return false;

    bool ok = false;

    do
    {
        struct iwx_tx_ant_cfg_cmd ant = {.valid = valid_tx_ant(sc)};

        if(send_simple(sc, IWX_TX_ANT_CONFIGURATION_CMD, &ant, sizeof(ant), "TX_ANT_CONFIGURATION")) break;

        struct iwx_bt_coex_cmd bt = {.mode = IWX_BT_COEX_WIFI};

        if(send_simple(sc, IWX_BT_CONFIG, &bt, sizeof(bt), "BT_CONFIG")) break;

        // A discrete device: SOC_CONFIGURATION's version 1, of no latency.
        struct iwx_soc_configuration_cmd soc = {.flags = IWX_SOC_CONFIG_CMD_FLAGS_DISCRETE, .latency = 0};

        if(send_simple(sc, iwx_cmd_id(IWX_SOC_CONFIGURATION_CMD, IWX_SYSTEM_GROUP, 0), &soc, sizeof(soc),
                       "SOC_CONFIGURATION"))
            break;

        if(iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_DQA_SUPPORT))
        {
            struct iwx_dqa_enable_cmd dqa = {.cmd_queue = IWX_DQA_CMD_QUEUE};

            if(send_simple(sc, iwx_cmd_id(IWX_DQA_ENABLE_CMD, IWX_DATA_PATH_GROUP, 0), &dqa, sizeof(dqa), "DQA_ENABLE"))
                break;
        }

        if(sc->ltr_enabled)
        {
            struct iwx_ltr_config_cmd ltr = {.flags = IWX_LTR_CFG_FLAG_FEATURE_ENABLE};

            // As iwx, a failure is only logged.
            send_simple(sc, IWX_LTR_CONFIG, &ltr, sizeof(ltr), "LTR_CONFIG");
        }

        if(iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_CT_KILL_BY_FW))
        {
            struct iwx_temp_report_ths_cmd ths;

            memset(&ths, 0, sizeof(ths));

            if(send_simple(sc, IWX_WIDE_ID(IWX_PHY_OPS_GROUP, IWX_TEMP_REPORTING_THRESHOLDS_CMD), &ths, sizeof(ths),
                           "TEMP_REPORTING_THRESHOLDS"))
                break;
        }

        // A listener has no power saving to set: iwx_set_pslevel() does nothing in monitor mode.
        if(sc->nvm.lar)
        {
            if(!update_mcc(sc, "ZZ", -1)) break;

            log_channels(sc, "the regulatory domain");
        }

        // iwx_config_umac_scan_reduced(): the firmware's scan, of the valid antennas (D345). A firmware that does not
        // take it leaves the scans to the 802.11 layer.
        sc->fw_scan = false;

        if(!layer_scan && iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_REDUCED_SCAN_CONFIG))
        {
            struct iwx_scan_config scfg;
            int                    v = iwx_lookup_cmd_ver(&sc->fw, IWX_LONG_GROUP, IWX_SCAN_CFG_CMD);

            memset(&scfg, 0, sizeof(scfg));

            // From version 5 the broadcast station is no longer named.
            if(v == IWX_FW_CMD_VER_UNKNOWN || v < 5) scfg.bcast_sta_id = 0xFF;

            scfg.tx_chains = valid_tx_ant(sc);
            scfg.rx_chains = valid_rx_ant(sc);
            sc->fw_scan =
                send_simple(sc, iwx_cmd_id(IWX_SCAN_CFG_CMD, IWX_LONG_GROUP, 0), &scfg, sizeof(scfg), "SCAN_CFG") == 0;
        }

        sc->fw_started = dos64k_ticks();

        struct iwx_beacon_filter_cmd bf;

        memset(&bf, 0, sizeof(bf));

        if(send_simple(sc, IWX_REPLY_BEACON_FILTERING_CMD, &bf, sizeof(bf), "BEACON_FILTERING")) break;

        ok = true;
    } while(false);

    nic_unlock(sc);
    return ok;
}

static bool update_mcc(iwx_softc *sc, const char alpha2[2], int source);
static void wifi_channels(iwx_softc *sc);

/**
 * The firmware started again after a fatal error (D342), as iwx_nic_error()'s task does with iwx_stop() and
 * iwx_init(): the device stopped and reset, its rings emptied, the microcode loaded again with its platform NVM, the
 * init sequence run again, and the country given back; every context of the firmware is gone, so the device is
 * nothing, and the next channel the layer sets makes it a listener again. Run by the layer's calls, with the contexts
 * the caller's (ops_busy), never from the receive ring. Whether the device works again.
 */
static bool restart(iwx_softc *sc)
{
    if(!sc->dead || sc->in_service || sc->restarts >= RESTARTS_MAX || sc->rfkill) return false;

    sc->restarts++;
    say(sc, "the firmware is started again after its error (restart %u of at most %u)", sc->restarts, RESTARTS_MAX);

    // iwx_stop_device(): no interrupt, no DMA, the processor reset.
    disable_interrupts(sc);
    apm_stop(sc);
    sw_reset(sc);

    // iwx_reset_tx_ring() and iwx_reset_rx_ring(): the rings start again at 0.
    for(unsigned q = 0; q < TX_QUEUES; q++)
    {
        tx_ring *ring = &sc->txq[q];

        if(!ring->desc.vaddr) continue;

        memset(ring->desc.vaddr, 0, ring->desc.size);
        memset(ring->bc.vaddr, 0, ring->bc.size);
        ring->cur = ring->cur_hw = ring->queued = ring->tail = ring->tail_hw = ring->fw_queue = 0;
    }

    sc->tid_wanted = sc->tid_failed = 0;

    memset(sc->rx_stat.vaddr, 0, sc->rx_stat.size);
    memset(sc->rx_used.vaddr, 0, sc->rx_used.size);

    if(sc->prph_info.vaddr) memset(sc->prph_info.vaddr, 0, sc->prph_info.size);

    sc->rx_cur = 0;

    for(unsigned i = 0; i < sc->paging_count; i++) dma_free(&sc->paging[i]);

    sc->paging_count = 0;

    // What the driver kept of the firmware's contexts and of the network.
    sc->pend_int = sc->pend_fh = 0;
    sc->nic_locks              = 0;
    sc->wait_idx               = -1;
    sc->cmd_done               = false;
    sc->mode                   = MODE_NONE;
    sc->assoc_pending = sc->associated = sc->rate_scaling = sc->peer_pending = sc->peer_known = false;
    sc->te_active = sc->width_told = sc->narrow_pending = sc->tx_stall_shown = sc->tx_narrow = false;
    sc->scanning = sc->scan_listener = false;
    sc->rx_chains                    = 1;
    sc->amsdu.length                 = 0;
    memset(&sc->keys, 0, sizeof(sc->keys));
    memset(sc->fw_key, 0, sizeof(sc->fw_key));
    memset(sc->baid, IWX_NO_BAID, sizeof(sc->baid));
    memset(&sc->rate, 0, sizeof(sc->rate));

    if(sc->chan.mhz) sc->chan = narrow(sc->chan.mhz);

    sc->dead = false;

    if(!start_hw(sc) || !init_hw(sc))
    {
        sc->dead = true;
        say(sc, "the firmware does not start again: the device stops");
        return false;
    }

    // The country the layer told, which the firmware forgot.
    if(sc->nvm.lar && sc->country[0] && !(sc->country[0] == 'Z' && sc->country[1] == 'Z') && nic_lock(sc))
    {
        update_mcc(sc, sc->country, -1);
        nic_unlock(sc);
    }

    wifi_channels(sc);
    say(sc, "the firmware works again: %u channels; the network is joined again by the layer", sc->channel_count);
    return true;
}

/** Restarts a firmware that failed, when the caller may change the contexts: whether the device works. */
static bool alive_again(iwx_softc *sc)
{
    if(!sc->dead) return true;

    if(sc->ops_busy) return false;

    sc->ops_busy = true;

    bool ok = restart(sc);

    sc->ops_busy = false;
    return ok;
}

/// The 802.11 layer's device: a listener, as iwx_auth() and iwx_run() set up in monitor mode, for scanning; a station
/// of the network joined, as they set up in station mode.

/** Whether each band has its LMAC, which the PHY context and the binding name, as iwx tells it. */
static bool cdb(iwx_softc *sc) { return iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_CDB_SUPPORT); }

/** Whether a PHY context must be added again to change band, iwx_phy_ctxt_update()'s test. */
static bool binding_cdb(iwx_softc *sc) { return iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_BINDING_CDB_SUPPORT); }

static bool rlc_v2(iwx_softc *sc) { return iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_RLC_CONFIG_CMD) == 2; }

static int phy_context(iwx_softc *sc, uint32_t action, const iwx_chandef *def)
{
    iwx_command c;
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_LONG_GROUP, IWX_PHY_CONTEXT_CMD);

    if(!sc->rx_chains) sc->rx_chains = 1;

    if(!iwx_build_phy_context(&c, action, def, valid_rx_ant(sc), uhb(sc), cdb(sc), version, rlc_v2(sc), sc->rx_chains))
    {
        trace(sc, "PHY_CONTEXT of version %d%s, which IWX.SYS does not know", version,
              iwx_mhz_band(def->mhz) == IWX_PHY_BAND_6 && !uhb(sc) ? " without the ultra high band, at 6 GHz" : "");
        return -DOS64_E_NOT_SUPPORTED;
    }

    // Wider channels, and 6 GHz's, are logged with the command's channel information.
    if(action != IWX_FW_CTXT_ACTION_REMOVE && (def->width > 20 || iwx_mhz_band(def->mhz) == IWX_PHY_BAND_6))
    {
        uint8_t width, ctrl_pos;

        iwx_chandef_info(def, &width, &ctrl_pos);
        trace(sc,
              "PHY_CONTEXT %s: band %u (%s), channel %u (%u MHz), %u MHz wide centred on %u MHz: width %u, control "
              "position %u, %u receive chains, %s",
              action == IWX_FW_CTXT_ACTION_ADD ? "added" : "modified", iwx_mhz_band(def->mhz), band_name(def->mhz),
              iwx_mhz_number(def->mhz), def->mhz, def->width, def->center_mhz, width, ctrl_pos, sc->rx_chains,
              uhb(sc) ? "the ultra high band's channel information" : "the channel information of version 1");
    }

    int r = send(sc, &c);

    if(r == 0 && action != IWX_FW_CTXT_ACTION_REMOVE && rlc_v2(sc))
    {
        iwx_build_rlc(&c, valid_rx_ant(sc), sc->rx_chains);
        r = send(sc, &c);
    }

    return r;
}

static int binding(iwx_softc *sc, uint32_t action, unsigned mhz)
{
    iwx_command c;

    iwx_build_binding(&c, action, mhz, cdb(sc));

    int r = send(sc, &c);

    if(r == 0 && resp_status(sc) != 0)
    {
        trace(sc, "BINDING_CONTEXT: status %lld", (long long)resp_status(sc));
        r = -DOS64_E_GENERAL_FAILURE;
    }

    return r;
}

/** Sends @p c, naming it @p what in the log when the firmware does not take it: 0, or a negated DOS64_E_* code. */
static int send_logged(iwx_softc *sc, const iwx_command *c, const char *what)
{
    int r = send(sc, c);

    if(r < 0) trace(sc, "%s: not taken (error %d)", what, -r);

    return r;
}

/** An ADD_STA command, its status checked as iwx_send_cmd_pdu_status() does. */
static int send_add_sta(iwx_softc *sc, const iwx_command *c, const char *what)
{
    int r = send_logged(sc, c, what);

    if(r == 0 && (resp_status(sc) & IWX_ADD_STA_STATUS_MASK) != IWX_ADD_STA_SUCCESS)
    {
        trace(sc, "%s: status %lld", what, (long long)resp_status(sc));
        r = -DOS64_E_GENERAL_FAILURE;
    }

    return r;
}

/** iwx_enable_txq(): queue 1 for station @p sta_id's TID 15, the management TID, which non-QoS data frames use too. */
static int enable_queue(iwx_softc *sc, uint8_t sta_id)
{
    tx_ring    *ring    = &sc->txq[1];
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD);
    iwx_command c;
    int         r;

    // iwx_reset_tx_ring(): the queue starts again at 0, as the firmware wants it.
    memset(ring->desc.vaddr, 0, ring->desc.size);
    memset(ring->bc.vaddr, 0, ring->bc.size);
    ring->cur = ring->cur_hw = ring->queued = 0;

    if(!iwx_build_queue(&c, version, sta_id, IWX_MGMT_TID, TX_RING, ring->desc.paddr, ring->bc.paddr))
    {
        trace(sc, "SCD_QUEUE_CONFIG of version %d, which IWX.SYS does not know", version);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if((r = send_logged(sc, &c, "SCD_QUEUE_CONFIG")) < 0) return r;

    size_t                      length;
    const uint8_t              *rsp = resp_payload(sc, &length);
    struct iwx_tx_queue_cfg_rsp q;

    if(!rsp || length != sizeof(q))
    {
        trace(sc, "the queue's answer has %zu bytes", length);
        return -DOS64_E_GENERAL_FAILURE;
    }

    memcpy(&q, rsp, sizeof(q));

    // iwx does not take another queue than the one it asks for.
    if(q.queue_number != IWX_DQA_MGMT_QUEUE || q.write_pointer != 0)
    {
        trace(sc, "the firmware gave queue %u at %u, not queue %u at 0", q.queue_number, q.write_pointer,
              IWX_DQA_MGMT_QUEUE);
        return -DOS64_E_GENERAL_FAILURE;
    }

    trace(sc, "queue %u of station %u, TID %u, enabled (SCD_QUEUE_CONFIG version %d)", IWX_DQA_MGMT_QUEUE, sta_id,
          IWX_MGMT_TID, version);
    return 0;
}

/** iwx_disable_txq(), as iwx_rm_sta() does: only the third version of SCD_QUEUE_CONFIG needs it. */
static int disable_queue(iwx_softc *sc, uint8_t sta_id)
{
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD);
    iwx_command c;

    if(version == 0 || version == IWX_FW_CMD_VER_UNKNOWN) return 0;

    if(!iwx_build_queue_remove(&c, version, sta_id, IWX_MGMT_TID)) return -DOS64_E_NOT_SUPPORTED;

    int r = send_logged(sc, &c, "SCD_QUEUE_CONFIG removing the queue");

    if(r == 0)
    {
        sc->txq[1].queued = 0;
        trace(sc, "queue %u of station %u removed", IWX_DQA_MGMT_QUEUE, sta_id);
    }

    return r;
}

/**
 * The queue of @p tid, iwx_enable_txq() of iwx_sta_tx_agg_start()'s: enabled for the station's TID, unless it already
 * is, its ring made the first time and kept. The firmware gives the queue its number, and, managing the aggregation
 * itself as its rate scaling (TLC) does, asks the access point for the TID's Block Ack session and sends A-MPDUs of the
 * queue's frames (D355). 0, or a negated DOS64_E_* code.
 */
static int enable_agg_queue(iwx_softc *sc, unsigned tid)
{
    tx_ring    *ring    = &sc->txq[AGG_QUEUE + tid];
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD);
    iwx_command c;
    int         r;

    if(ring->fw_queue) return 0;

    if(!alloc_tx_ring(sc, AGG_QUEUE + tid))
    {
        trace(sc, "TID %u's aggregation queue: no DMA memory for its ring", tid);
        return -DOS64_E_NO_MEMORY;
    }

    // iwx_reset_tx_ring(): a queue starts at 0.
    memset(ring->desc.vaddr, 0, ring->desc.size);
    memset(ring->bc.vaddr, 0, ring->bc.size);
    ring->cur = ring->cur_hw = ring->queued = ring->tail = ring->tail_hw = 0;

    if(!iwx_build_queue(&c, version, IWX_STATION_ID, (uint8_t)tid, TX_RING, ring->desc.paddr, ring->bc.paddr))
        return -DOS64_E_NOT_SUPPORTED;

    if((r = send_logged(sc, &c, "SCD_QUEUE_CONFIG of an aggregation queue")) < 0) return r;

    size_t                      length;
    const uint8_t              *rsp = resp_payload(sc, &length);
    struct iwx_tx_queue_cfg_rsp q;

    if(!rsp || length != sizeof(q))
    {
        trace(sc, "TID %u's aggregation queue: an answer of %zu bytes", tid, length);
        return -DOS64_E_GENERAL_FAILURE;
    }

    memcpy(&q, rsp, sizeof(q));

    // The firmware picks the queue's number, the next one unused, as iwx expects; its write pointer is the ring's.
    if(q.queue_number < IWX_FIRST_AGG_TX_QUEUE || q.queue_number >= 0x80 || q.write_pointer != 0)
    {
        trace(sc, "TID %u's aggregation queue: the firmware gave queue %u at %u", tid, q.queue_number, q.write_pointer);
        return -DOS64_E_GENERAL_FAILURE;
    }

    ring->fw_queue = q.queue_number;
    trace(sc,
          "queue %u of station %u, TID %u, enabled (SCD_QUEUE_CONFIG version %d): the TID's QoS data go there, the "
          "firmware asking for its Block Ack session and sending A-MPDUs itself",
          q.queue_number, IWX_STATION_ID, tid, version);
    return 0;
}

/** The aggregation queues taken away before the station, as iwx_deauth() disables them after the flush. */
static void disable_agg_queues(iwx_softc *sc)
{
    int version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD);

    sc->tid_wanted = sc->tid_failed = 0;

    for(unsigned tid = 0; tid < IWX_AGG_TIDS; tid++)
    {
        tx_ring    *ring = &sc->txq[AGG_QUEUE + tid];
        iwx_command c;

        if(!ring->fw_queue) continue;

        if(version != 0 && version != IWX_FW_CMD_VER_UNKNOWN &&
           iwx_build_queue_remove(&c, version, IWX_STATION_ID, (uint8_t)tid))
        {
            int r = send_logged(sc, &c, "SCD_QUEUE_CONFIG removing an aggregation queue");

            trace(sc, "TID %u's aggregation queue %u removed%s", tid, ring->fw_queue, r < 0 ? ": not taken" : "");
        }

        ring->fw_queue = 0;
        ring->cur = ring->cur_hw = ring->queued = ring->tail = ring->tail_hw = 0;
    }

    if(sc->agg_sent || sc->ba_notifs)
        trace(sc,
              "A-MPDUs sent: %u frames queued for them, %u Block Acks, %u frames sent in them and %u acknowledged, %u "
              "TX responses of A-MPDUs",
              sc->agg_sent, sc->ba_notifs, sc->ba_txed, sc->ba_done, sc->agg_tx_resp);

    sc->agg_sent = sc->ba_notifs = sc->ba_shown = sc->ba_txed = sc->ba_done = sc->agg_tx_resp = 0;
}

/** Gives the frames queued a moment to go, as a deauthentication the layer sent before leaving. */
static void wait_tx_idle(iwx_softc *sc)
{
    uint64_t until = dos64k_ticks() + TX_IDLE_WAIT;

    while(queued_all(sc) && !sc->dead && dos64k_ticks() < until)
    {
        collect(sc);
        service(sc);
        dos64k_sleep(1);
    }

    if(queued_all(sc)) trace(sc, "%u frames still queued after %u ms: flushed", queued_all(sc), TX_IDLE_WAIT);
}

/** iwx_flush_sta(): station @p sta_id drained, its queued frames dropped, and undrained. */
static int flush_station(iwx_softc *sc, uint8_t sta_id)
{
    iwx_command c;
    int         r;

    iwx_build_drain(&c, sta_id, true);

    if((r = send_add_sta(sc, &c, "ADD_STA draining the station")) < 0) return r;

    iwx_build_flush(&c, sta_id, 0xFFFF);

    if((r = send_logged(sc, &c, "TXPATH_FLUSH")) == 0)
    {
        size_t                           length;
        const uint8_t                   *rsp = resp_payload(sc, &length);
        struct iwx_tx_path_flush_cmd_rsp f;

        if(rsp && length == sizeof(f))
        {
            memcpy(&f, rsp, sizeof(f));
            trace(sc, "station %u flushed: %u queues", f.sta_id, f.num_flushed_queues);
        }
        else
            trace(sc, "station %u flushed: an answer of %zu bytes", sta_id, length);

        sc->txq[1].queued = 0;

        // The aggregation queues' frames are dropped too: the firmware's read pointer is at their write pointer.
        for(unsigned t = 0; t < IWX_AGG_TIDS; t++)
        {
            tx_ring *ring = &sc->txq[AGG_QUEUE + t];

            ring->tail    = ring->cur;
            ring->tail_hw = ring->cur_hw;
            ring->queued  = 0;
        }
    }

    iwx_build_drain(&c, sta_id, false);

    int u = send_add_sta(sc, &c, "ADD_STA undraining the station");

    return r < 0 ? r : u;
}

/** The listener on @p mhz: PHY context, MAC context, binding, station, queue and smart FIFO. */
static int start_listening(iwx_softc *sc, unsigned mhz)
{
    iwx_command c;
    int         r;
    iwx_chandef def = narrow(mhz);

    if((r = phy_context(sc, IWX_FW_CTXT_ACTION_ADD, &def)) < 0)
    {
        trace(sc, "the PHY context cannot be added (error %d)", -r);
        return r;
    }

    iwx_build_listener_mac(&c, IWX_FW_CTXT_ACTION_ADD, sc->mac, false);

    if((r = send(sc, &c)) < 0)
    {
        trace(sc, "the MAC context cannot be added (error %d)", -r);
        return r;
    }

    if((r = binding(sc, IWX_FW_CTXT_ACTION_ADD, mhz)) < 0)
    {
        trace(sc, "the binding cannot be added (error %d)", -r);
        return r;
    }

    iwx_build_monitor_station(&c);

    if((r = send_add_sta(sc, &c, "ADD_STA of the monitor")) < 0)
    {
        trace(sc, "the monitor's station cannot be added (error %d)", -r);
        return r;
    }

    // iwx_enable_txq(): the monitor's queue, IWX_DQA_INJECT_MONITOR_QUEUE, which is the management queue's number.
    if((r = enable_queue(sc, IWX_MONITOR_STA_ID)) < 0)
    {
        trace(sc, "the monitor's queue cannot be added (error %d)", -r);
        return r;
    }

    // iwx_run() in monitor mode: the MAC context as if joined, the smart FIFO full on.
    iwx_build_listener_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, sc->mac, true);

    if((r = send(sc, &c)) < 0) trace(sc, "the MAC context cannot be modified (error %d)", -r);

    if(!iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_SMART_FIFO_OFFLOAD))
    {
        iwx_build_sf(&c, IWX_SF_FULL_ON, false, 0);

        if((r = send(sc, &c)) < 0) trace(sc, "the smart FIFO cannot be set (error %d)", -r);
    }

    sc->mode = MODE_LISTENER;
    sc->chan = def;
    trace(sc,
          "listening on channel %u of %s (%u MHz): PHY context, listener MAC context, binding, station %u and queue %u "
          "added",
          iwx_mhz_number(mhz), band_name(mhz), mhz, IWX_MONITOR_STA_ID, IWX_DQA_INJECT_MONITOR_QUEUE);
    return 0;
}

/** iwx_deauth() in monitor mode: the listener's queue, station, binding, MAC and PHY contexts taken away. */
static int stop_listening(iwx_softc *sc)
{
    iwx_command c;
    int         r;

    sc->mode = MODE_NONE;
    wait_tx_idle(sc);

    // A failed flush is only logged: the station goes anyway.
    flush_station(sc, IWX_MONITOR_STA_ID);

    if((r = disable_queue(sc, IWX_MONITOR_STA_ID)) < 0) return r;

    iwx_build_remove_station(&c, IWX_MONITOR_STA_ID);

    if((r = send_logged(sc, &c, "REMOVE_STA of the monitor")) < 0) return r;

    if((r = binding(sc, IWX_FW_CTXT_ACTION_REMOVE, sc->chan.mhz)) < 0)
    {
        trace(sc, "the binding cannot be removed (error %d)", -r);
        return r;
    }

    iwx_build_listener_mac(&c, IWX_FW_CTXT_ACTION_REMOVE, sc->mac, false);

    if((r = send_logged(sc, &c, "MAC_CONTEXT removing the listener")) < 0) return r;

    if((r = phy_context(sc, IWX_FW_CTXT_ACTION_REMOVE, &sc->chan)) < 0)
    {
        trace(sc, "the PHY context cannot be removed (error %d)", -r);
        return r;
    }

    trace(sc, "the listener is taken away: queue, station %u, binding, MAC and PHY contexts removed",
          IWX_MONITOR_STA_ID);
    return 0;
}

/** What the access point @p bssid told in the beacons heard, as net80211's node: its interval, DTIM and rates. */
static void find_heard(iwx_softc *sc, const uint8_t bssid[6])
{
    memset(&sc->bss, 0, sizeof(sc->bss));

    for(unsigned i = 0; i < HEARD_MAX; i++)
        if(sc->heard_at[i] && same_address(sc->heard[i].bssid, bssid))
        {
            sc->bss     = sc->heard[i];
            sc->bss.aid = 0;
            trace(sc,
                  "station: the access point was heard %llu ms ago: interval %u TU, DTIM period %u, capabilities "
                  "%04X, %u rates",
                  (unsigned long long)(dos64k_ticks() - sc->heard_at[i]), sc->bss.interval, sc->bss.dtim_period,
                  sc->bss.capabilities, sc->bss.rate_count);
            break;
        }

    memcpy(sc->bss.bssid, bssid, 6);
}

/**
 * iwx_auth() of a station: a PHY context on the channel, the MAC context of a station of the network, the binding, the
 * access point's station, the management queue, and the session protection that keeps the firmware on the channel
 * while the layer authenticates and associates.
 */
static int start_station(iwx_softc *sc, const uint8_t bssid[6])
{
    iwx_command c;
    int         r;
    unsigned    channel = sc->chan.mhz;

    // Authenticated and associated on the primary channel's 20 MHz: the width follows once the layer tells of it.
    sc->chan = narrow(channel);
    find_heard(sc, bssid);
    sc->beacon_seen    = false;
    sc->te_active      = false;
    sc->assoc_pending  = false;
    sc->associated     = false;
    sc->rate_scaling   = false;
    sc->peer_pending   = false;
    sc->peer_known     = false;
    sc->rx_chains      = 1;
    sc->rate_changes   = 0;
    sc->narrow_pending = false;
    sc->tx_stall_shown = false;
    sc->monitor_shown  = 0;
    sc->rate_n_flags   = 0;
    memset(&sc->rate, 0, sizeof(sc->rate));
    sc->sta_started  = dos64k_ticks();
    sc->sta_rx_shown = sc->sta_tx_shown = sc->data_rx_shown = sc->data_tx_shown = sc->notif_shown = 0;
    sc->sent                                                                                      = 0;

    trace(sc, "station: joining %02X:%02X:%02X:%02X:%02X:%02X on channel %u of %s (%u MHz)", bssid[0], bssid[1],
          bssid[2], bssid[3], bssid[4], bssid[5], iwx_mhz_number(channel), band_name(channel), channel);

    if((r = phy_context(sc, IWX_FW_CTXT_ACTION_ADD, &sc->chan)) < 0)
    {
        trace(sc, "station: the PHY context cannot be added (error %d)", -r);
        return r;
    }

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_ADD, sc->mac, &sc->bss, channel, false);

    if((r = send_logged(sc, &c, "MAC_CONTEXT adding the station")) < 0) goto rm_phy;

    struct iwx_mac_ctx_cmd m;

    memcpy(&m, c.data, sizeof(m));
    trace(sc,
          "station: MAC context added: type %u, ack rates CCK %X OFDM %X, short preamble %X, short slot %X, "
          "protection %X, filter %X",
          m.mac_type, m.cck_rates, m.ofdm_rates, m.cck_short_preamble, m.short_slot, m.protection_flags,
          m.filter_flags);

    if((r = binding(sc, IWX_FW_CTXT_ACTION_ADD, channel)) < 0)
    {
        trace(sc, "station: the binding cannot be added (error %d)", -r);
        goto rm_mac;
    }

    iwx_build_ap_station(&c, bssid, false, NULL, NULL);

    if((r = send_add_sta(sc, &c, "ADD_STA of the access point")) < 0) goto rm_binding;

    trace(sc, "station: station %u of the access point added", IWX_STATION_ID);

    // iwx_enable_mgmt_queue(): the queue of the management TID, which takes the frames that are not QoS ones.
    if((r = enable_queue(sc, IWX_STATION_ID)) < 0) goto rm_sta;

    // Nine beacon intervals, as iwx asks for.
    uint32_t duration = sc->bss.interval ? sc->bss.interval * 9u : 900;

    iwx_build_session_protection(&c, IWX_FW_CTXT_ACTION_ADD, duration);

    if((r = send_logged(sc, &c, "SESSION_PROTECTION")) < 0) goto rm_queue;

    sc->te_active = true;
    sc->mode      = MODE_STATION;
    trace(sc, "station: session protection of %u TU asked for; authenticating", duration);
    return 0;

rm_queue:
    disable_queue(sc, IWX_STATION_ID);
rm_sta:
    iwx_build_remove_station(&c, IWX_STATION_ID);
    send_logged(sc, &c, "REMOVE_STA of the access point");
rm_binding:
    binding(sc, IWX_FW_CTXT_ACTION_REMOVE, channel);
rm_mac:
    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_REMOVE, sc->mac, &sc->bss, channel, false);
    send_logged(sc, &c, "MAC_CONTEXT removing the station");
rm_phy:
    phy_context(sc, IWX_FW_CTXT_ACTION_REMOVE, &sc->chan);
    trace(sc, "station: not added (error %d)", -r);
    return r;
}

/** The streams of the connection: 0 for a legacy one, 2 for an 802.11n one where both have two, else 1. */
static unsigned streams(const iwx_softc *sc)
{
    if(sc->bss.he && sc->he.he) return sc->he.mimo && (sc->bss.he_mcs[0] >> 2 & 3) != 3 ? 2 : 1;

    if(!sc->bss.ht || !sc->ht.ht) return 0;

    return sc->ht.mimo && sc->bss.rx_mcs[1] ? 2 : 1;
}

/**
 * iwx_run()'s steps that the access point's capabilities shape, from the PHY context's chains to TLC_MNG_CONFIG: once
 * associated, and again once the layer told of an 802.11n or QoS network. The first error, or 0.
 */
static int configure_link(iwx_softc *sc)
{
    iwx_command c;
    int         r, first = 0;
    unsigned    chains = (sc->bss.ht && sc->ht.mimo) || (sc->bss.he && sc->he.mimo) ? 2 : 1;

    // 2.4 GHz's secondary channel, once found busy, is not taken again: 20 MHz, the access point told (D342).
    if(sc->narrow_24 && iwx_mhz_band(sc->chan.mhz) == IWX_PHY_BAND_24 && sc->bss.width > 20)
    {
        trace(sc,
              "station: 20 MHz at 2.4 GHz rather than %u: its secondary channel was found busy before; the access "
              "point is told",
              sc->bss.width);
        iwx_bss_narrow(&sc->bss, sc->chan.mhz);
        sc->width_told = true;
    }

    iwx_chandef wide = {sc->chan.mhz, sc->bss.width ? sc->bss.width : 20,
                        sc->bss.center_mhz ? sc->bss.center_mhz : sc->chan.mhz};

    // iwx_run(): an HT or HE node's PHY context receives on two chains with MIMO, on the channel's width the layer
    // chose, as iwx_phy_ctxt_update() changes it for 40, 80 and 160 MHz.
    if(chains != sc->rx_chains || wide.width != sc->chan.width || wide.center_mhz != sc->chan.center_mhz)
    {
        unsigned before = sc->rx_chains;

        sc->rx_chains = chains;
        r             = phy_context(sc, IWX_FW_CTXT_ACTION_MODIFY, &wide);

        // A wider channel the firmware refuses does not lose the join: the station stays on the primary channel's 20
        // MHz, its ADD_STA, MAC context and TLC_MNG_CONFIG of 20 MHz too, and the access point, which the association
        // request told of 40 MHz, is told to send on 20.
        if(r < 0 && wide.width > 20)
        {
            trace(sc,
                  "station: the firmware refuses the PHY context %u MHz wide centred on %u MHz (error %d): the station "
                  "stays on the 20 MHz of %u MHz",
                  wide.width, wide.center_mhz, -r, sc->chan.mhz);
            iwx_bss_narrow(&sc->bss, sc->chan.mhz);
            wide           = narrow(sc->chan.mhz);
            sc->width_told = true;
            r              = 0;

            if(chains != before || sc->chan.width != 20) r = phy_context(sc, IWX_FW_CTXT_ACTION_MODIFY, &wide);
        }

        if(r < 0)
        {
            sc->rx_chains = before;
            trace(sc, "station: the PHY context cannot take %u receive chains on %u MHz (error %d)", chains, wide.width,
                  -r);
            first = r;
        }
        else
        {
            sc->chan = wide;
            trace(sc, "station: PHY context of %u receive chains%s, %u MHz wide centred on %u MHz", chains,
                  rlc_v2(sc) ? ", by RLC_CONFIG" : "", wide.width, wide.center_mhz);
        }
    }

    // What the station sends to: at 5 and 6 GHz, on the primary 20 MHz alone once a secondary channel was found busy,
    // on this connection or an earlier one of the band.
    iwx_bss to = sc->bss;

    if(!sc->tx_narrow && sc->bss.width > 20 && iwx_mhz_band(sc->chan.mhz) != IWX_PHY_BAND_24 &&
       (sc->narrow_bands & 1u << iwx_mhz_band(sc->chan.mhz)))
    {
        sc->tx_narrow = true;
        trace(sc, "station: sends on 20 MHz at %s, where a secondary channel was found busy before",
              band_name(sc->chan.mhz));
    }

    if(sc->tx_narrow) iwx_bss_narrow(&to, sc->chan.mhz);

    iwx_build_ap_station(&c, sc->bss.bssid, true, &to, &sc->ht);

    struct iwx_add_sta_cmd a;

    memcpy(&a, c.data, sizeof(a));

    if((r = send_add_sta(sc, &c, "ADD_STA modifying the access point")) < 0 && !first) first = r;

    if(r == 0)
        trace(sc, "station: station %u modified: %s, flags %08X of mask %08X (FAT_EN %u: %u MHz)", IWX_STATION_ID,
              sc->bss.he && sc->he.he      ? "an HE node"
              : sc->bss.vht && sc->vht.vht ? "a VHT node"
              : sc->bss.ht && sc->ht.ht    ? "an HT node"
                                           : "a legacy node",
              a.station_flags, a.station_flags_msk, (a.station_flags & IWX_STA_FLG_FAT_EN_MSK) >> 26,
              20u << ((a.station_flags & IWX_STA_FLG_FAT_EN_MSK) >> 26));

    // The HE station context, after ADD_STA and before TLC_MNG_CONFIG: the access point's BSS color, PE and RTS
    // threshold, its packet extension and the trigger-based queues' parameters.
    if(sc->bss.he && sc->he.he)
    {
        int he_version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_STA_HE_CTXT_CMD);

        if(!iwx_build_he_sta(&c, he_version, &sc->bss))
            trace(sc, "station: STA_HE_CTXT_CMD of version %d, which IWX.SYS does not know: not sent", he_version);
        else
        {
            struct iwx_he_sta_context_cmd_v1 h;

            memcpy(&h, c.data, sizeof(h));

            int hr = send_logged(sc, &c, "STA_HE_CTXT_CMD");

            if(hr < 0 && !first) first = hr;

            const uint8_t *q = &h.pkt_ext.pkt_ext_qam_th[0][0][0];

            trace(sc,
                  "station: STA_HE_CTXT_CMD version %d (%u bytes): %s; station %u, TID limit %u, flags %08X, BSS color "
                  "%u, "
                  "PE %u x 4 us, RTS threshold %u x 32 us, HTC flags %X, PPE thresholds %u/%u at 20 MHz, %u/%u at 160 "
                  "MHz",
                  he_version, c.length, hr < 0 ? "not taken" : "taken", h.sta_id, h.tid_limit, h.flags, h.bss_color,
                  h.htc_trig_based_pkt_ext, h.frame_time_rts_th, h.htc_flags, q[0], q[1], q[6], q[7]);

            for(int i = 0; i < 4; i++)
                trace(sc, "station: STA_HE_CTXT_CMD trigger-based queue %d: CW %u to %u, AIFSN %u, MU time %u", i,
                      h.trig_based_txf[i].cwmin, h.trig_based_txf[i].cwmax, h.trig_based_txf[i].aifsn,
                      h.trig_based_txf[i].mu_time);
        }
    }

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, sc->mac, &sc->bss, sc->chan.mhz, true);

    struct iwx_mac_ctx_cmd m;

    memcpy(&m, c.data, sizeof(m));

    if((r = send_logged(sc, &c, "MAC_CONTEXT associating the station")) < 0 && !first) first = r;

    if(r == 0)
    {
        trace(sc,
              "station: MAC context associated: AID %u, beacon interval %u TU, DTIM period %u, DTIM time %u; QoS flags "
              "%X, protection %X",
              sc->bss.aid, sc->bss.interval, sc->bss.dtim_period,
              sc->bss.rx_time + (uint32_t)sc->bss.dtim_count * sc->bss.interval * 1024, m.qos_flags,
              m.protection_flags);

        // The EDCA FIFOs, 1 to 4: background, best effort, video, voice.
        for(int i = IWX_GEN2_EDCA_TX_FIFO_BK; i <= IWX_GEN2_EDCA_TX_FIFO_VO; i++)
            trace(sc, "station: EDCA FIFO %d: CW %u to %u, AIFSN %u, TXOP %u us", i, m.ac[i].cw_min, m.ac[i].cw_max,
                  m.ac[i].aifsn, m.ac[i].edca_txop);
    }

    if(!iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_SMART_FIFO_OFFLOAD))
    {
        iwx_build_sf(&c, IWX_SF_FULL_ON, true, streams(sc));

        if((r = send_logged(sc, &c, "SF_CFG full on")) < 0 && !first) first = r;
    }

    // iwx_rs_init(): the firmware chooses the data frames' rate among the access point's, and its MCS. Without it,
    // they go at the best of its legacy rates up to 24 Mbit/s.
    int version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD);

    if(!iwx_build_tlc(&c, version, &to, &sc->ht, &sc->vht, &sc->he))
        trace(sc, "station: no rate of the access point known: data frames at a legacy rate");
    else if((r = send_logged(sc, &c, "TLC_MNG_CONFIG")) == 0)
    {
        sc->rate_scaling = true;

        if(version == 4)
        {
            struct iwx_tlc_config_cmd_v4 t;

            memcpy(&t, c.data, sizeof(t));
            trace(sc,
                  "station: the firmware's rate scaling set (TLC_MNG_CONFIG version 4): mode %u (%s), width %u, chains "
                  "%X, rates %04X, MCS up to 80 MHz %04X %04X, at 160 MHz %04X %04X, short GI %X, flags %X, longest "
                  "MPDU %u",
                  t.mode,
                  t.mode == IWX_TLC_MNG_MODE_HE    ? "HE"
                  : t.mode == IWX_TLC_MNG_MODE_VHT ? "VHT"
                  : t.mode == IWX_TLC_MNG_MODE_HT  ? "HT"
                                                   : "legacy",
                  t.max_ch_width, t.chains, t.non_ht_rates, t.ht_rates[IWX_TLC_NSS_1][0], t.ht_rates[IWX_TLC_NSS_2][0],
                  t.ht_rates[IWX_TLC_NSS_1][1], t.ht_rates[IWX_TLC_NSS_2][1], t.sgi_ch_width_supp, t.flags,
                  t.max_mpdu_len);
        }
        else
        {
            struct iwx_tlc_config_cmd_v3 t;

            memcpy(&t, c.data, sizeof(t));
            trace(
                sc,
                "station: the firmware's rate scaling set (TLC_MNG_CONFIG version %d): mode %u (%s), width %u, chains "
                "%X, rates %04X, MCS up to 80 MHz %04X %04X, at 160 MHz %04X %04X, short GI %X, flags %X, longest "
                "MPDU %u",
                version, t.mode,
                t.mode == IWX_TLC_MNG_MODE_HE    ? "HE"
                : t.mode == IWX_TLC_MNG_MODE_VHT ? "VHT"
                : t.mode == IWX_TLC_MNG_MODE_HT  ? "HT"
                                                 : "legacy",
                t.max_ch_width, t.chains, t.non_ht_rates, t.ht_rates[IWX_TLC_NSS_1][0], t.ht_rates[IWX_TLC_NSS_2][0],
                t.ht_rates[IWX_TLC_NSS_1][1], t.ht_rates[IWX_TLC_NSS_2][1], t.sgi_ch_width_supp, t.flags,
                t.max_mpdu_len);
        }
    }
    else
    {
        sc->rate_scaling = false;
        trace(sc, "station: data frames at a legacy rate");

        if(!first) first = r;
    }

    // The access point of a refused wider channel is told the station receives on 20 MHz alone.
    if(sc->width_told)
    {
        uint8_t frame[IWX_NOTIFY_WIDTH_LENGTH];

        sc->width_told = false;
        iwx_build_notify_width(frame, sc->mac, sc->bss.bssid, false);
        r = wifi_transmit(sc, frame, sizeof(frame), 0);
        trace(sc, "station: Notify Channel Width of 20 MHz to the access point: %s (error %d)",
              r < 0 ? "not sent" : "sent", -r);
    }

    return first;
}

/**
 * iwx_run() once the access point answered the association: the station and the MAC context told of it, with the
 * AID and the beacon timing, the smart FIFO, every group frame, no power saving, and the firmware's rate scaling; with
 * what the layer told of an 802.11n or QoS network when it already did.
 */
static int run_station(iwx_softc *sc)
{
    iwx_command c, d;
    int         r, first;

    sc->assoc_pending = false;
    sc->associated    = true;

    // What the firmware is told when no beacon was heard: net80211's node has them from the scan.
    if(!sc->bss.interval)
    {
        sc->bss.interval = 100;
        trace(sc, "station: no beacon interval heard: 100 TU taken");
    }

    if(!sc->bss.dtim_period)
    {
        sc->bss.dtim_period = 1;
        trace(sc, "station: no DTIM period heard: 1 taken");
    }

    if(sc->peer_pending)
    {
        sc->peer_pending = false;
        sc->peer_known   = true;
    }

    first = configure_link(sc);

    iwx_build_mcast_filter(&c, sc->bss.bssid);

    if((r = send_logged(sc, &c, "MCAST_FILTER")) < 0 && !first) first = r;

    iwx_build_power(&d, &c, &sc->bss);

    if((r = send_logged(sc, &d, "POWER_TABLE")) < 0 && !first) first = r;

    if((r = send_logged(sc, &c, "MAC_PM_POWER_TABLE")) < 0 && !first) first = r;

    trace(sc, "station: associated %llu ms after joining%s%s", (unsigned long long)(dos64k_ticks() - sc->sta_started),
          !sc->peer_known ? ", before the layer told of the network"
          : sc->bss.he    ? ", 802.11ax"
          : sc->bss.ht    ? ", 802.11n"
                          : ", legacy",
          first ? ", with errors" : "");
    return first;
}

/**
 * At 5 and 6 GHz a station whose frames stopped going, the firmware finding a secondary channel busy, sends on its
 * primary channel's 20 MHz from then on, as ADD_STA and TLC_MNG_CONFIG of 20 MHz tell the firmware, and still receives
 * on the whole channel, its PHY context left as it is: the access point needs not be told, and keeps sending as wide
 * as it can. At 6 GHz on 160 MHz, in runs on the card, the 4-way handshake's message 2 never went, the firmware telling
 * the extension channel's CCA busy, and the access point deauthenticated the station (D355). The frames queued are
 * kept, to go on 20 MHz: message 2 flushed was not asked for again before the access point gave the station up. Later
 * joins in that band send on 20 MHz from the start, until the driver is loaded again.
 */
static void narrow_tx(iwx_softc *sc)
{
    if(sc->tx_narrow) return;

    sc->tx_narrow = true;
    sc->narrow_bands |= (uint8_t)(1u << iwx_mhz_band(sc->chan.mhz));

    iwx_bss     to = sc->bss;
    iwx_command c;
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD);
    int         r;

    iwx_bss_narrow(&to, sc->chan.mhz);
    iwx_build_ap_station(&c, sc->bss.bssid, true, &to, &sc->ht);
    r = send_add_sta(sc, &c, "ADD_STA narrowing what the station sends");

    if(sc->rate_scaling && iwx_build_tlc(&c, version, &to, &sc->ht, &sc->vht, &sc->he))
        r |= send_logged(sc, &c, "TLC_MNG_CONFIG narrowing the rates");

    trace(sc,
          "station: sends on the 20 MHz of %u MHz at %s from now on, its %u MHz channel's secondary busy, and receives "
          "on all of it; %u frames queued kept, to go on 20 MHz%s",
          sc->chan.mhz, band_name(sc->chan.mhz), sc->chan.width, queued_all(sc), r ? ", with errors" : "");
}

/**
 * The station of 40 MHz at 2.4 GHz goes to its primary channel's 20 MHz, where the firmware found the secondary channel
 * busy or the frames stopped going (D342): the frames stuck in the queue flushed, which the layer sends again as it
 * must, then the PHY context, ADD_STA, the MAC context and TLC_MNG_CONFIG of 20 MHz, and the access point told by a
 * Notify Channel Width frame.
 */
static void narrow_station(iwx_softc *sc)
{
    sc->narrow_pending = false;

    if(sc->mode != MODE_STATION || !sc->associated || sc->chan.width <= 20) return;

    if(iwx_mhz_band(sc->chan.mhz) != IWX_PHY_BAND_24)
    {
        narrow_tx(sc);
        return;
    }

    // The frames still going are given their moment first: the stall may have ended before this ran, and a frame
    // queued since, the 4-way handshake's message 4 in a run on the card, was flushed, which the access point answered
    // by disassociating the station (D355). Only the frames still stuck are flushed.
    wait_tx_idle(sc);

    unsigned queued = queued_all(sc), width = sc->chan.width;

    if(queued) flush_station(sc, IWX_STATION_ID);

    iwx_bss_narrow(&sc->bss, sc->chan.mhz);
    sc->width_told = true;

    // The station and the rate scaling narrowed before the PHY context, as mac80211 narrows a station's bandwidth
    // before its channel: the AX210's firmware asserted (20101A28) at a PHY context of 20 MHz under a station of 40.
    iwx_command c;
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_TLC_MNG_CONFIG_CMD);

    iwx_build_ap_station(&c, sc->bss.bssid, true, &sc->bss, &sc->ht);
    send_add_sta(sc, &c, "ADD_STA narrowing the access point");

    if(sc->rate_scaling && iwx_build_tlc(&c, version, &sc->bss, &sc->ht, &sc->vht, &sc->he))
        send_logged(sc, &c, "TLC_MNG_CONFIG narrowing the rates");

    int r = configure_link(sc);

    trace(sc, "station: from %u MHz to 20 MHz at 2.4 GHz, %u frames stuck flushed%s; 20 MHz there from now on", width,
          queued, r ? ", with errors" : "");
}

#define PERIOD_MS     10000  ///< The latency diagnostics' period, on a network.
#define PERIODS_SHOWN 60     ///< Ten minutes of them.

/**
 * The latency diagnostics of a period (D342): the interrupts, the receive buffers drained after one and by the 20 ms
 * tick, which would drain all were interrupts lost, and the TX responses' latency. Logged every PERIOD_MS on a
 * network with traffic, for the next run on the card to tell where the 100 ms of its pings went.
 */
static void log_period(iwx_softc *sc, uint64_t now)
{
    if(!sc->period_at || sc->mode != MODE_STATION) sc->period_at = now;

    if(now - sc->period_at < PERIOD_MS) return;

    if(sc->periods < PERIODS_SHOWN && (sc->rx_irq || sc->rx_tick || sc->tx_done))
    {
        sc->periods++;
        trace(sc,
              "latency over %llu ms: %u interrupts; receive buffers %u after an interrupt, %u by the 20 ms tick; %u TX "
              "responses, %llu ms on average, the longest %llu ms, %u of 20 ms or more, %u failed; %u frames queued; "
              "%u data frames received",
              (unsigned long long)(now - sc->period_at), sc->irqs, sc->rx_irq, sc->rx_tick, sc->tx_done,
              (unsigned long long)(sc->tx_done ? sc->tx_latency / sc->tx_done : 0), (unsigned long long)sc->tx_longest,
              sc->tx_slow, sc->tx_failed_period, queued_all(sc), sc->rx_data_period);
    }

    sc->period_at = now;
    sc->irqs = sc->rx_irq = sc->rx_tick = sc->tx_done = sc->tx_slow = sc->tx_failed_period = sc->rx_data_period = 0;
    sc->tx_latency = sc->tx_longest = 0;
}

/** The queue's frames without a TX response for IWX_TX_STALL_MS: logged once a stall, and 40 MHz at 2.4 GHz left. */
static void watch_tx(iwx_softc *sc)
{
    uint64_t now = dos64k_ticks();

    log_period(sc, now);

    if(sc->mode != MODE_STATION || sc->dead || sc->tx_stall_shown || !iwx_tx_stalled(queued_all(sc), sc->tx_since, now))
        return;

    bool narrow =
        sc->associated && sc->chan.width > 20 && (iwx_mhz_band(sc->chan.mhz) == IWX_PHY_BAND_24 || !sc->tx_narrow);
    bool both = iwx_mhz_band(sc->chan.mhz) == IWX_PHY_BAND_24;

    sc->tx_stall_shown = true;
    sc->tx_stalls++;
    trace(sc, "TX stalled: %u frames queued, no TX response for %llu ms, on %u MHz (%s), %u MHz wide; stall %u%s",
          queued_all(sc), (unsigned long long)(now - sc->tx_since), sc->chan.mhz, band_name(sc->chan.mhz),
          sc->chan.width, sc->tx_stalls,
          !narrow ? ""
          : both  ? ": the station goes to 20 MHz"
                  : ": the station sends on 20 MHz");

    if(narrow)
    {
        if(both) sc->narrow_24 = true;

        sc->narrow_pending = true;

        if(!dos64k_defer(run_work, sc)) trace(sc, "station: not queued: done at the next frame sent");
    }
}

/** The layer told of the access point after iwx_run(): the steps it shapes again. */
static void apply_peer(iwx_softc *sc)
{
    sc->peer_pending = false;
    sc->peer_known   = true;

    int r = configure_link(sc);

    trace(sc, "station: %s settings applied on %u MHz%s",
          sc->bss.he    ? "802.11ax"
          : sc->bss.ht  ? "802.11n"
          : sc->bss.qos ? "QoS"
                        : "legacy",
          sc->chan.width, r ? ", with errors" : "");
}

static void take_peer(iwx_softc *sc, const dos64_wifi_peer *peer);

/** What the layer told of the access point while the contexts were busy, taken now that the caller has them. */
static void take_copied(iwx_softc *sc)
{
    if(!sc->peer_copied) return;

    sc->peer_copied = false;
    take_peer(sc, &sc->peer_copy);
}

/** The queues the TIDs of the QoS data sent asked for, made (D355); one the firmware does not give is not asked again.
 */
static void make_tid_queues(iwx_softc *sc)
{
    for(unsigned tid = 0; tid < IWX_AGG_TIDS && sc->associated && !sc->dead; tid++)
    {
        if(!(sc->tid_wanted & 1u << tid)) continue;

        sc->tid_wanted &= (uint8_t)~(1u << tid);

        if(enable_agg_queue(sc, tid) < 0) sc->tid_failed |= (uint8_t)(1u << tid);
    }
}

static void run_work(void *context)
{
    iwx_softc *sc = context;

    if(sc->dead || sc->mode != MODE_STATION ||
       (!sc->assoc_pending && !sc->peer_pending && !sc->narrow_pending && !sc->peer_copied && !sc->tid_wanted) ||
       sc->ops_busy)
        return;

    sc->ops_busy = true;

    take_copied(sc);

    if(sc->assoc_pending)
        run_station(sc);
    else if(sc->associated && sc->peer_pending)
        apply_peer(sc);

    if(sc->narrow_pending && sc->associated) narrow_station(sc);

    if(sc->tid_wanted && sc->associated) make_tid_queues(sc);

    sc->ops_busy = false;
}

/** The station's Block Ack sessions ended in the firmware, each logged: iwx_run_stop()'s calls of iwx_sta_rx_agg(). */
static void end_rx_ba(iwx_softc *sc)
{
    iwx_command ends[IWX_BA_TIDS];
    uint8_t     tids[IWX_BA_TIDS];
    bool        baid_cmd = iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_BAID_ML_SUPPORT);
    int         version  = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_RX_BAID_ALLOCATION_CONFIG_CMD);
    unsigned    n        = iwx_rx_ba_ends(sc->baid, baid_cmd, version, ends, tids);

    for(unsigned i = 0; i < n; i++)
    {
        int r =
            send_logged(sc, &ends[i],
                        baid_cmd ? "RX_BAID_ALLOCATION_CONFIG removing a BAID" : "ADD_STA ending a Block Ack session");

        trace(sc, "Block Ack session of TID %u, BAID %u, ended before the station goes: %s", tids[i], sc->baid[tids[i]],
              r < 0 ? "not taken" : "taken");
        sc->baid[tids[i]] = IWX_NO_BAID;
    }
}

/** iwx_run_stop() and iwx_deauth() of a station: every context of the network taken away. */
static int stop_station(iwx_softc *sc)
{
    iwx_command c;
    int         r;
    unsigned    channel = sc->chan.mhz;

    sc->mode          = MODE_NONE;
    sc->assoc_pending = false;
    wait_tx_idle(sc);

    if(sc->associated)
    {
        // iwx_run_stop(): the station disassociated in the firmware, its Block Ack sessions ended first, as the
        // firmware asserts at a REMOVE_STA of a station with BAIDs (D342).
        flush_station(sc, IWX_STATION_ID);
        end_rx_ba(sc);
        disable_agg_queues(sc);

        if(!iwx_fw_has_api(&sc->fw, IWX_UCODE_TLV_API_SMART_FIFO_OFFLOAD))
        {
            iwx_build_sf(&c, IWX_SF_INIT_OFF, false, 0);
            send_logged(sc, &c, "SF_CFG off");
        }

        struct iwx_beacon_filter_cmd bf;

        memset(&bf, 0, sizeof(bf));
        send_simple(sc, IWX_REPLY_BEACON_FILTERING_CMD, &bf, sizeof(bf), "BEACON_FILTERING");

        iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_MODIFY, sc->mac, &sc->bss, channel, false);
        send_logged(sc, &c, "MAC_CONTEXT disassociating the station");
        sc->associated   = false;
        sc->rate_scaling = false;
    }

    sc->peer_pending = false;
    sc->peer_known   = false;
    sc->width_told   = false;
    sc->tx_narrow    = false;
    sc->rx_chains    = 1;

    // The station's keys go with it: REMOVE_STA takes them out of the firmware.
    if(sc->rx_decrypted || sc->tx_encrypted)
        trace(sc,
              "CCMP: by the firmware, %u frames encrypted and %u decrypted (%u with a MIC left, %u A-MSDUs put "
              "together), %u management frames decrypted and handed on; dropped: %u not decrypted, %u of a wrong "
              "MIC, %u decrypted unexpectedly, %u of another key ID",
              sc->tx_encrypted, sc->rx_decrypted, sc->rx_trimmed, sc->rx_amsdus, sc->rx_mgmt_decrypted,
              sc->rx_crypto_dropped[IWX_RX_NOT_DECRYPTED], sc->rx_crypto_dropped[IWX_RX_BAD_MIC],
              sc->rx_crypto_dropped[IWX_RX_UNEXPECTED], sc->rx_crypto_dropped[IWX_RX_OTHER_KEY]);

    memset(&sc->keys, 0, sizeof(sc->keys));
    memset(sc->fw_key, 0, sizeof(sc->fw_key));
    sc->mfp = false;
    memset(sc->rx_crypto_dropped, 0, sizeof(sc->rx_crypto_dropped));
    sc->amsdu.length = 0;
    sc->rx_decrypted = sc->rx_trimmed = sc->rx_amsdus = sc->tx_encrypted = 0;
    sc->rx_mgmt_decrypted = sc->mgmt_shown = 0;

    // The firmware's sessions go with the station.
    if(sc->bars_made) trace(sc, "%u Block Ack Requests the firmware took told the layer", sc->bars_made);

    memset(sc->baid, IWX_NO_BAID, sizeof(sc->baid));
    sc->bars_made = sc->bars_shown = 0;
    sc->crypto_shown = sc->crypto_drop_shown = sc->amsdu_shown = 0;
    memset(&sc->rate, 0, sizeof(sc->rate));

    // iwx_deauth().
    if(sc->te_active)
    {
        iwx_build_session_protection(&c, IWX_FW_CTXT_ACTION_REMOVE, 0);

        if(send_logged(sc, &c, "SESSION_PROTECTION removing it") == 0) sc->te_active = false;
    }

    flush_station(sc, IWX_STATION_ID);

    if((r = disable_queue(sc, IWX_STATION_ID)) < 0) return r;

    iwx_build_remove_station(&c, IWX_STATION_ID);

    if((r = send_logged(sc, &c, "REMOVE_STA of the access point")) < 0) return r;

    if((r = binding(sc, IWX_FW_CTXT_ACTION_REMOVE, channel)) < 0)
    {
        trace(sc, "station: the binding cannot be removed (error %d)", -r);
        return r;
    }

    iwx_build_station_mac(&c, IWX_FW_CTXT_ACTION_REMOVE, sc->mac, &sc->bss, channel, false);

    if((r = send_logged(sc, &c, "MAC_CONTEXT removing the station")) < 0) return r;

    if((r = phy_context(sc, IWX_FW_CTXT_ACTION_REMOVE, &sc->chan)) < 0)
    {
        trace(sc, "station: the PHY context cannot be removed (error %d)", -r);
        return r;
    }

    // The listener that follows is on the primary channel's 20 MHz.
    sc->chan = narrow(channel);

    trace(sc,
          "station: left %02X:%02X:%02X:%02X:%02X:%02X after %llu ms: queue, station %u, binding, MAC and PHY "
          "contexts removed",
          sc->bss.bssid[0], sc->bss.bssid[1], sc->bss.bssid[2], sc->bss.bssid[3], sc->bss.bssid[4], sc->bss.bssid[5],
          (unsigned long long)(dos64k_ticks() - sc->sta_started), IWX_STATION_ID);
    return 0;
}

/**
 * The domain the firmware found by itself asked for with MCC_UPDATE of its source, as Linux's iwlwifi does with the
 * MCC_CHUB_UPDATE notification, and the channels it allows given to the layer (D342).
 */
static void chub_update(iwx_softc *sc)
{
    char alpha2[2] = {(char)(sc->chub_mcc >> 8), (char)(sc->chub_mcc & 0xFF)};

    sc->chub_pending = false;

    if(!nic_lock(sc)) return;

    bool ok = update_mcc(sc, alpha2, sc->chub_source);

    nic_unlock(sc);

    if(!ok) return;

    log_channels(sc, "the regulatory domain the firmware found");
    wifi_channels(sc);
}

static int wifi_set_channel(void *context, const dos64_wifi_channel *channel)
{
    iwx_softc  *sc = context;
    unsigned    n  = channel->mhz;
    iwx_chandef to = narrow(n);
    int         r;

    if(!alive_again(sc)) return -DOS64_E_NOT_READY;

    if(!iwx_mhz_number(n) || iwx_mhz(iwx_mhz_band(n), iwx_mhz_number(n)) != n) return -DOS64_E_INVALID_PARAMETER;

    if(sc->ops_busy || sc->scanning || sc->scan_listener) return -DOS64_E_NOT_READY;

    sc->ops_busy = true;

    if(sc->chub_pending && sc->mode != MODE_STATION) chub_update(sc);

    // A station's PHY context is its network's: modifying it under the station made the firmware assert (20101A28,
    // D342, D345). The layer takes the station away first; until it has, the channel stays.
    if(sc->mode == MODE_STATION)
    {
        sc->ops_busy = false;

        if(n == sc->chan.mhz) return 0;

        trace(sc, "%u MHz: not tuned, the device being a station of the network on %u MHz", n, sc->chan.mhz);
        return -DOS64_E_NOT_READY;
    }

    if(sc->mode == MODE_NONE)
    {
        r            = start_listening(sc, n);
        sc->ops_busy = false;
        return r;
    }

    if(n == sc->chan.mhz && sc->chan.width == 20)
    {
        sc->ops_busy = false;
        return 0;
    }

    bool band_change = iwx_mhz_band(n) != iwx_mhz_band(sc->chan.mhz);

    if(band_change && binding_cdb(sc))
    {
        // The PHY context is added again on the other band, as iwx_phy_ctxt_update() does; the binding, which names
        // it and its band's LMAC, goes first and comes back after. 5 and 6 GHz are bands of their own to the PHY
        // context, though of one LMAC.
        if((r = binding(sc, IWX_FW_CTXT_ACTION_REMOVE, sc->chan.mhz)) == 0 &&
           (r = phy_context(sc, IWX_FW_CTXT_ACTION_REMOVE, &sc->chan)) == 0 &&
           (r = phy_context(sc, IWX_FW_CTXT_ACTION_ADD, &to)) == 0)
            r = binding(sc, IWX_FW_CTXT_ACTION_ADD, n);

        if(r < 0) trace(sc, "%u MHz: the band cannot be changed (error %d)", n, -r);
    }
    else if((r = phy_context(sc, IWX_FW_CTXT_ACTION_MODIFY, &to)) < 0)
        trace(sc, "%u MHz: the PHY context cannot be modified (error %d)", n, -r);

    if(r == 0) sc->chan = to;

    sc->ops_busy = false;
    return r;
}

/**
 * Every frame: the listener, as for scanning. A network's: a station of it. Each change takes away what the device
 * was, as iwx_deauth() does, and sets up what it becomes, as iwx_auth() does.
 */
static int wifi_set_filter(void *context, unsigned filter, const uint8_t bssid[6])
{
    iwx_softc *sc = context;
    int        r  = 0;

    if(!alive_again(sc) || sc->ops_busy || sc->scanning || sc->scan_listener) return -DOS64_E_NOT_READY;

    if(filter == DOS64_WIFI_FILTER_BSSID && !bssid) return -DOS64_E_INVALID_PARAMETER;

    if(filter != DOS64_WIFI_FILTER_ALL && filter != DOS64_WIFI_FILTER_BSSID) return -DOS64_E_NOT_SUPPORTED;

    sc->ops_busy = true;

    if(filter == DOS64_WIFI_FILTER_ALL)
    {
        if(sc->mode == MODE_STATION && (r = stop_station(sc)) < 0)
            trace(sc, "the station cannot be taken away (error %d)", -r);

        // The firmware that failed taking it away is started again, without the station (D342).
        if(r < 0 && restart(sc)) r = 0;

        // Before the first channel is set, the listener waits for it.
        if(r == 0 && sc->mode == MODE_NONE && sc->chan.mhz) r = start_listening(sc, sc->chan.mhz);
    }
    else if(sc->mode == MODE_STATION && same_address(sc->bss.bssid, bssid))
        r = 0;
    else if(!sc->chan.mhz)
        r = -DOS64_E_NOT_READY;
    else
    {
        if(sc->mode == MODE_STATION)
            r = stop_station(sc);
        else if(sc->mode == MODE_LISTENER)
            r = stop_listening(sc);

        if(r < 0 && restart(sc)) r = 0;

        if(r < 0)
            trace(sc, "the device cannot leave what it was (error %d)", -r);
        else
            r = start_station(sc, bssid);
    }

    sc->ops_busy = false;
    return r;
}

/** The rate of data frames without the rate scaling: the access point's best up to 24 Mbit/s, else @p basic. */
static unsigned fallback_rate(const iwx_softc *sc, unsigned basic)
{
    unsigned best = 0;

    for(unsigned i = 0; i < sc->bss.rate_count; i++)
    {
        unsigned r = sc->bss.rates[i] & 0x7Fu;

        if(r <= 48 && r > best && (iwx_mhz_band(sc->chan.mhz) == IWX_PHY_BAND_24 || r >= 12)) best = r;
    }

    return best ? best : basic;
}

/**
 * The layer tells of the access point once associated, or that it is gone: its 802.11n and QoS go in sc->bss, as
 * net80211's node gives them, and iwx_run()'s steps they shape are done again, now or as soon as the contexts are free.
 */
static int wifi_set_peer(void *context, const dos64_wifi_peer *peer)
{
    iwx_softc *sc = context;

    if(!peer)
    {
        sc->peer_pending = false;
        sc->peer_known   = false;
        sc->peer_copied  = false;
        sc->tid_wanted = sc->tid_failed = 0;
        trace(sc, "station: the layer says the access point is gone");
        return 0;
    }

    if(sc->dead) return -DOS64_E_NOT_READY;

    if(sc->mode != MODE_STATION || !same_address(peer->bssid, sc->bss.bssid) ||
       peer->size < offsetof(dos64_wifi_peer, edca) + sizeof(peer->edca))
    {
        trace(sc, "station: told of %02X:%02X:%02X:%02X:%02X:%02X, which is not the access point joined",
              peer->bssid[0], peer->bssid[1], peer->bssid[2], peer->bssid[3], peer->bssid[4], peer->bssid[5]);
        return -DOS64_E_INVALID_PARAMETER;
    }

    // While the contexts are busy, as run_station() waits for a command's answer, what the layer tells waits too:
    // taken into sc->bss then, it would change the width under the commands being built, and TLC_MNG_CONFIG of 160 MHz
    // went to a PHY context of 20 at 6 GHz, which made the firmware assert (D345).
    if(sc->ops_busy)
    {
        size_t n = peer->size < sizeof(sc->peer_copy) ? peer->size : sizeof(sc->peer_copy);

        memset(&sc->peer_copy, 0, sizeof(sc->peer_copy));
        memcpy(&sc->peer_copy, peer, n);
        sc->peer_copy.size = (uint32_t)n;
        sc->peer_copied    = true;
        trace(sc, "station: the layer tells of the access point while the contexts are busy: taken once they are free");

        if(!dos64k_defer(run_work, sc)) trace(sc, "station: not queued: done at the next frame sent");

        return 0;
    }

    sc->ops_busy = true;
    take_peer(sc, peer);

    int r = 0;

    if(sc->assoc_pending)
        r = run_station(sc);
    else if(sc->associated)
        apply_peer(sc);
    else
        trace(sc, "station: the association response was not seen yet: the settings wait for it");

    sc->ops_busy = false;
    return r;
}

/** What the layer told of the access point, in sc->bss, logged: its 802.11n, 802.11ac and 802.11ax, its channel. */
static void take_peer(iwx_softc *sc, const dos64_wifi_peer *peer)
{
    iwx_bss *b = &sc->bss;

    b->ht            = (peer->flags & DOS64_WIFI_PEER_HT) && sc->ht.ht;
    b->qos           = (peer->flags & DOS64_WIFI_PEER_QOS) != 0;
    b->ht_caps       = b->ht ? peer->ht.capabilities : 0;
    b->ampdu         = b->ht ? peer->ht.ampdu : 0;
    b->rx_mcs[0]     = b->ht ? peer->ht.mcs[0] : 0;
    b->rx_mcs[1]     = b->ht ? peer->ht.mcs[1] : 0;
    b->ht_protection = b->ht ? peer->ht_operation[2] & 3 : 0;

    for(int i = 0; i < 4; i++)
        b->edca[i] = (iwx_edca){peer->edca[i].ecw_min, peer->edca[i].ecw_max, peer->edca[i].aifsn, peer->edca[i].txop};

    // A kernel before wider channels gives a smaller peer: 20 MHz; before 6 GHz and 802.11ax, no HE and no band.
    bool wide  = peer->size >= offsetof(dos64_wifi_peer, wide) + sizeof(peer->wide);
    bool grown = peer->size >= offsetof(dos64_wifi_peer, he) + sizeof(peer->he);

    b->vht        = wide && (peer->wide.flags & DOS64_WIFI_WIDE_VHT) && sc->vht.vht;
    b->vht_caps   = b->vht ? peer->wide.vht.capabilities : 0;
    b->vht_rx_mcs = b->vht ? peer->wide.vht.rx_mcs : 0xFFFF;
    b->he         = grown && (peer->flags & DOS64_WIFI_PEER_HE) && sc->he.he;

    // The centre: its frequency of a kernel that gives it, else its channel's number in the band tuned. The width
    // the PHY context takes: 40 MHz of 802.11n, 80 of 802.11ac, 160 of 802.11ax.
    unsigned center;

    if(grown && peer->he.center_mhz)
        center = peer->he.center_mhz;
    else
        center = wide ? iwx_mhz(iwx_mhz_band(sc->chan.mhz), peer->wide.center) : sc->chan.mhz;

    iwx_bss_set_width(b, sc->chan.mhz, wide && peer->wide.width ? peer->wide.width : 20, center);

    if(b->he)
    {
        const uint8_t *op = peer->he.he_operation;

        memcpy(b->he_phy, peer->he.he.phy, sizeof(b->he_phy));
        memcpy(b->he_mcs, peer->he.he.mcs, sizeof(b->he_mcs));

        // The HE Operation's parameters (3 bytes) and BSS Color Information.
        b->he_params =
            peer->he.he_operation_length >= 4 ? (uint32_t)op[0] | (uint32_t)op[1] << 8 | (uint32_t)op[2] << 16 : 0;
        b->he_color = peer->he.he_operation_length >= 4 ? op[3] : 0x80;
    }
    else
    {
        memset(b->he_phy, 0, sizeof(b->he_phy));
        memset(b->he_mcs, 0, sizeof(b->he_mcs));
    }

    if(!b->aid) b->aid = peer->aid;

    if(!b->dtim_period) b->dtim_period = peer->dtim_period;

    trace(sc,
          "station: the layer tells of the access point: AID %u, %s%s, its HT capabilities %04X, A-MPDU parameters "
          "%02X, MCS %02X %02X, HT protection %u, secondary channel %u, DTIM period %u",
          peer->aid,
          b->he    ? "802.11ax"
          : b->vht ? "802.11ac"
          : b->ht  ? "802.11n"
                   : "legacy",
          b->qos ? " with QoS" : "", peer->ht.capabilities, peer->ht.ampdu, peer->ht.mcs[0], peer->ht.mcs[1],
          b->ht_protection, peer->ht_operation[1] & 3u, peer->dtim_period);
    trace(sc,
          "station: the channel: %u MHz, %u MHz wide centred on %u MHz; VHT capabilities %08X, VHT-MCS RX %04X; HE PHY "
          "%02X%02X%02X%02X, HE-MCS RX %04X TX %04X, at 160 MHz RX %04X TX %04X",
          sc->chan.mhz, b->width, b->center_mhz, (unsigned)b->vht_caps, b->vht_rx_mcs, b->he_phy[0], b->he_phy[1],
          b->he_phy[2], b->he_phy[3], b->he_mcs[0], b->he_mcs[1], b->he_mcs[2], b->he_mcs[3]);

    if(b->qos)
        trace(sc,
              "station: WMM: BE AIFSN %u ECW %u-%u, BK AIFSN %u ECW %u-%u, VI AIFSN %u ECW %u-%u TXOP %u, VO AIFSN %u "
              "ECW %u-%u TXOP %u",
              b->edca[0].aifsn, b->edca[0].ecwmin, b->edca[0].ecwmax, b->edca[1].aifsn, b->edca[1].ecwmin,
              b->edca[1].ecwmax, b->edca[2].aifsn, b->edca[2].ecwmin, b->edca[2].ecwmax, b->edca[2].txop,
              b->edca[3].aifsn, b->edca[3].ecwmin, b->edca[3].ecwmax, b->edca[3].txop);

    // Before iwx_run(), it takes them; after it, its steps are done again.
    sc->peer_pending = true;
}

/** The rate the firmware's rate scaling last told. */
static int wifi_get_rate(void *context, dos64_wifi_rate *rate)
{
    iwx_softc *sc = context;

    if(sc->mode != MODE_STATION || !sc->rate.kbps) return -DOS64_E_NOT_READY;

    rate->kbps  = sc->rate.kbps;
    rate->mcs   = sc->rate.mcs;
    rate->flags = (uint8_t)((sc->rate.short_gi ? DOS64_WIFI_RATE_SHORT_GI : 0) |
                            (sc->rate.width == 40 ? DOS64_WIFI_RATE_40MHZ : 0) |
                            (sc->rate.width == 80 ? DOS64_WIFI_RATE_80MHZ : 0) |
                            (sc->rate.width >= 160 ? DOS64_WIFI_RATE_160MHZ : 0) |
                            (sc->rate.vht ? DOS64_WIFI_RATE_VHT : 0) | (sc->rate.he ? DOS64_WIFI_RATE_HE : 0));

    // nss and gi are bytes every kernel's structure has, reserved before them.
    rate->nss = sc->rate.he || sc->rate.vht ? sc->rate.nss : 0;
    rate->gi  = sc->rate.he ? sc->rate.gi : 0;
    return 0;
}

/** iwx_tx(): the TX command with the frame's header, the body after it, on the queue of the management TID. */
static int wifi_transmit(void *context, const void *frame, size_t length, unsigned rate)
{
    iwx_softc     *sc   = context;
    tx_ring       *ring = &sc->txq[1];
    const uint8_t *f    = frame;
    uint16_t       qid  = IWX_DQA_MGMT_QUEUE;

    if(sc->dead || sc->mode == MODE_NONE) return -DOS64_E_NOT_READY;

    if(length < 24) return -DOS64_E_INVALID_PARAMETER;

    // The QoS data of a TID go to its own queue, as iwlwifi's queue for each TID of a station, where the firmware,
    // which manages the aggregation itself, sets up the TID's Block Ack session and sends A-MPDUs (D355). A TID's
    // first frames go to the station's queue while its queue is made, once the contexts are free.
    int tid = sc->mode == MODE_STATION && sc->associated ? iwx_agg_tid(f, length) : -1;

    if(tid >= 0 && sc->txq[AGG_QUEUE + tid].fw_queue)
    {
        ring = &sc->txq[AGG_QUEUE + tid];
        qid  = ring->fw_queue;
    }
    else if(tid >= 0 && !sc->no_ampdu_tx && !(sc->tid_failed & 1u << tid) && !(sc->tid_wanted & 1u << tid))
    {
        sc->tid_wanted |= (uint8_t)(1u << tid);

        if(!dos64k_defer(run_work, sc)) trace(sc, "TID %u's queue: not queued: made at the next frame sent", tid);
    }

    // The association asks for protected management frames when its RSN element's capabilities say MFPC, which the
    // layer says only when the connection protects them: the firmware is to protect its own then, its Block Ack
    // sessions' among them, with the pairwise key.
    if(sc->mode == MODE_STATION && ((f[0] >> 2) & 3) == 0 && ((f[0] >> 4) == 0 || (f[0] >> 4) == 2))
        sc->mfp = iwx_assoc_mfp(f, length);

    size_t header = iwx_header_length(f);

    if(length < header || length - header > TX_PAYLOAD) return -DOS64_E_INVALID_PARAMETER;

    if(ring->queued >= TX_HIMARK) return -DOS64_E_NOT_READY;

    // The firmware is told of the association, and of the network the layer told of, before the first frame after
    // them, should the deferred work not have run.
    if(sc->mode == MODE_STATION &&
       (sc->assoc_pending || sc->peer_copied ||
        ((sc->peer_pending || sc->narrow_pending || sc->tid_wanted) && sc->associated)) &&
       !sc->ops_busy)
    {
        sc->ops_busy = true;
        take_copied(sc);

        if(sc->assoc_pending)
            run_station(sc);
        else if(sc->peer_pending)
            apply_peer(sc);

        if(sc->narrow_pending && sc->associated) narrow_station(sc);

        if(sc->tid_wanted && sc->associated) make_tid_queues(sc);

        sc->ops_busy = false;

        if(sc->dead || sc->mode != MODE_STATION) return -DOS64_E_NOT_READY;
    }

    // The lowest basic rate unless told: 1 Mbit/s at 2.4 GHz, 6 Mbit/s at 5 GHz, where CCK is not sent. A data frame
    // the layer leaves to the firmware's rate scaling goes, without it, at the access point's best up to 24 Mbit/s.
    unsigned basic = iwx_mhz_band(sc->chan.mhz) == IWX_PHY_BAND_24 ? 2 : 12;
    unsigned data  = rate ? rate : fallback_rate(sc, basic);
    uint32_t rate_n_flags;
    uint32_t flags = iwx_tx_flags(f, length, sc->mode == MODE_STATION && sc->rate_scaling, rate ? rate : basic, data,
                                  sc->rate_n_flags_version, &rate_n_flags);

    // A protected data frame of the pairwise key the firmware has goes without the layer's CCMP header: the firmware
    // writes its own, with its packet number, encrypts and adds the MIC, as iwx_tx() leaves it to.
    size_t skip = sc->mode == MODE_STATION ? iwx_tx_crypto(f, length, &sc->keys) : 0;
    size_t sent = length - skip;

    unsigned               idx   = ring->cur;
    struct iwx_device_cmd *cmd   = (struct iwx_device_cmd *)ring->cmd.vaddr + idx;
    struct iwx_tfh_tfd    *desc  = (struct iwx_tfh_tfd *)ring->desc.vaddr + idx;
    uint64_t               paddr = ring->cmd.paddr + idx * sizeof(struct iwx_device_cmd);
    uint8_t               *body  = (uint8_t *)ring->payload.vaddr + idx * TX_PAYLOAD;
    size_t                 pad   = header & 3 ? 4 - (header & 3) : 0;
    size_t                 size;

    memset(cmd, 0, sizeof(*cmd));
    cmd->hdr.code = IWX_TX_CMD;
    cmd->hdr.qid  = (uint8_t)qid;
    cmd->hdr.idx  = (uint8_t)idx;
    size = iwx_build_tx(cmd->data, sc->family >= IWX_FAMILY_AX210, f, header, sent, rate_n_flags, flags, skip != 0);
    memcpy(body, f + header + skip, sent - header);

    // The first 20 bytes, the rest of the command with the header and its padding, and the body.
    unsigned num_tbs = sent > header ? 3 : 2;

    memset(desc, 0, sizeof(*desc));
    desc->num_tbs       = (uint16_t)num_tbs;
    desc->tbs[0].tb_len = IWX_FIRST_TB_SIZE;
    desc->tbs[0].addr   = paddr;
    desc->tbs[1].tb_len = (uint16_t)(sizeof(struct iwx_cmd_header) + size + header + pad - IWX_FIRST_TB_SIZE);
    desc->tbs[1].addr   = paddr + IWX_FIRST_TB_SIZE;

    if(num_tbs == 3)
    {
        desc->tbs[2].tb_len = (uint16_t)(sent - header);
        desc->tbs[2].addr   = ring->payload.paddr + idx * TX_PAYLOAD;
    }

    // iwx_tx_update_byte_tbl(): the frame's length, and the 64-byte chunks of the TFD the device fetches.
    uint16_t filled = (uint16_t)(offsetof(struct iwx_tfh_tfd, tbs) + num_tbs * sizeof(struct iwx_tfh_tb));
    uint16_t chunks = (uint16_t)((filled + 63) / 64 - 1);

    if(sc->family >= IWX_FAMILY_AX210)
        ((struct iwx_gen3_bc_tbl_entry *)ring->bc.vaddr)[idx].tfd_offset = (uint16_t)(sent | chunks << 14);
    else
        ((struct iwx_agn_scd_bc_tbl *)ring->bc.vaddr)->tfd_offset[idx] = (uint16_t)((sent + 3) / 4 | chunks << 12);

    // The stall watch counts from the first frame of empty queues.
    if(!queued_all(sc)) sc->tx_since = dos64k_ticks();

    ring->slot_fc[idx]   = f[0];
    ring->slot_len[idx]  = (uint16_t)length;
    ring->slot_sent[idx] = dos64k_ticks();
    ring->cur            = (ring->cur + 1) % TX_RING;
    ring->cur_hw         = (ring->cur_hw + 1) % sc->max_tfd_queue_size;
    ring->queued++;
    WRITE(sc, IWX_HBUS_TARG_WRPTR, (uint32_t)qid << 16 | ring->cur_hw);

    if(qid != IWX_DQA_MGMT_QUEUE) sc->agg_sent++;

    if(sc->sent++ < SENT_SHOWN)
        trace(sc,
              "sending a frame of type %u subtype %u%s, %zu bytes, to %02X:%02X:%02X:%02X:%02X:%02X on %u MHz, "
              "rate %u, TX flags %X, rate_n_flags %08X",
              (f[0] >> 2) & 3, f[0] >> 4, f[1] & 0x40 ? " (protected)" : "", length, f[4], f[5], f[6], f[7], f[8], f[9],
              sc->chan.mhz, rate, flags | (skip ? 0 : IWX_TX_FLAGS_ENCRYPT_DIS), rate_n_flags);

    if(skip && sc->tx_encrypted++ < CRYPTO_SHOWN)
        trace(sc,
              "CCMP: data frame %u for the firmware to encrypt: %zu bytes without the layer's CCMP header (its packet "
              "number %u, key ID %u), TX flags %X",
              sc->tx_encrypted, sent, (unsigned)f[header] | (unsigned)f[header + 1] << 8, f[header + 3] >> 6, flags);

    return 0;
}

/**
 * A Block Ack session of the access point's A-MPDUs, iwx_sta_rx_agg() (D342): the firmware acknowledges them with Block
 * Acks, and hands their frames on as they come, the layer putting them in order. 0 accepts a session, which the layer
 * then answers; an error declines it.
 */
static int wifi_block_ack(void *context, const dos64_wifi_block_ack *b)
{
    iwx_softc *sc    = context;
    bool       start = b->action == DOS64_WIFI_BA_RX_START;

    if(b->action != DOS64_WIFI_BA_RX_START && b->action != DOS64_WIFI_BA_RX_STOP) return -DOS64_E_NOT_SUPPORTED;

    if(b->tid >= IWX_BA_TIDS) return -DOS64_E_INVALID_PARAMETER;

    if(start && sc->no_ampdu) return -DOS64_E_NOT_SUPPORTED;

    // Its end needs nothing once the station is gone, which takes its sessions with it.
    if(sc->dead || sc->mode != MODE_STATION || !sc->associated || sc->ops_busy) return start ? -DOS64_E_NOT_READY : 0;

    if(!start && sc->baid[b->tid] == IWX_NO_BAID) return 0;

    bool        baid_cmd = iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_BAID_ML_SUPPORT);
    int         version  = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_RX_BAID_ALLOCATION_CONFIG_CMD);
    const char *what     = baid_cmd ? "RX_BAID_ALLOCATION_CONFIG" : "ADD_STA of a Block Ack session";
    iwx_command c;

    sc->ops_busy = true;

    // A session asked for again replaces the one the TID has: its BAID goes first, as mac80211 stops a session before
    // it starts the one an access point asks for again; the firmware asserts at a second BAID of a TID (D342).
    if(start && sc->baid[b->tid] != IWX_NO_BAID)
    {
        iwx_build_rx_ba(&c, baid_cmd, version, false, b->tid, 0, 0, sc->baid[b->tid]);

        int e = send_logged(sc, &c, what);

        trace(sc, "Block Ack session of TID %u asked for again: BAID %u removed first (%s)", b->tid, sc->baid[b->tid],
              e < 0 ? "not taken" : "taken");
        sc->baid[b->tid] = IWX_NO_BAID;
    }

    iwx_build_rx_ba(&c, baid_cmd, version, start, b->tid, b->start, b->buffer, sc->baid[b->tid]);

    int     r      = send_logged(sc, &c, what);
    int64_t status = r == 0 ? resp_status(sc) : -1;

    sc->ops_busy = false;

    if(!start)
    {
        trace(sc, "Block Ack session of TID %u, BAID %u, ended: %s (status %lld)", b->tid, sc->baid[b->tid], what,
              (long long)status);
        sc->baid[b->tid] = IWX_NO_BAID;
        return 0;
    }

    int baid = status < 0 ? -1 : iwx_rx_ba_baid(baid_cmd, (uint32_t)status);

    trace(
        sc,
        "Block Ack session of TID %u asked for: %u frames, from sequence number %u, A-MSDUs %s, timeout %u TU; %s: %s "
        "(status %llX)",
        b->tid, b->buffer, b->start, b->amsdu ? "in it" : "not in it", b->timeout, what,
        baid < 0 ? "refused, declined" : "taken", (unsigned long long)status);

    if(baid < 0) return r < 0 ? r : -DOS64_E_GENERAL_FAILURE;

    sc->baid[b->tid] = (uint8_t)baid;
    trace(sc, "Block Ack session of TID %u: BAID %d, A-MPDUs acknowledged by the firmware, put in order by the layer",
          b->tid, baid);
    return 0;
}

/// CCMP in the firmware (D298, D313): iwx_add_sta_key() and iwx_delete_key().

/**
 * Gives the firmware the key of a slot, or takes it out, with SEC_KEY_CMD or ADD_STA_KEY as the firmware has them;
 * logged with its fields and the firmware's answer, never its bytes. 0, or a negated DOS64_E_* code.
 */
static int key_command(iwx_softc *sc, bool group, uint8_t index, const uint8_t *key, bool remove)
{
    iwx_command c;
    int         version = iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SEC_KEY_CMD);
    bool        sec     = iwx_has_sec_key(version);

    iwx_build_key(&c, version, IWX_STATION_ID, group, index, key, sc->mfp, remove);

    // The key flags, which are not the key: SEC_KEY_CMD's after its action, station mask and key ID, ADD_STA_KEY's
    // after its station and offset.
    uint32_t flags = 0;

    memcpy(&flags,
           c.data + (sec ? offsetof(struct iwx_sec_key_cmd, u.add.key_flags)
                         : offsetof(struct iwx_add_sta_key_cmd, common.key_flags)),
           sec ? sizeof(uint32_t) : sizeof(uint16_t));

    int     r      = send(sc, &c);
    int64_t status = r == 0 && !sec ? resp_status(sc) : -1;

    memset(&c, 0, sizeof(c));

    // iwx_add_sta_key_cmd() reads ADD_STA_KEY's status; SEC_KEY_CMD answers with none.
    if(r == 0 && !sec && !remove && status >= 0 && (status & IWX_ADD_STA_STATUS_MASK) != IWX_ADD_STA_SUCCESS)
        r = -DOS64_E_GENERAL_FAILURE;

    if(sec)
        trace(sc,
              "CCMP: SEC_KEY_CMD version %d %s the %s key %u: station mask %X, key flags %02X (CCMP%s, %s MFP), "
              "TX sequence 0, %zu bytes: %s (error %d)",
              version, remove ? "removing" : "adding", group ? "group" : "pairwise", index, 1u << IWX_STATION_ID, flags,
              group ? ", multicast" : "", flags & IWX_SEC_KEY_FLAG_MFP ? "with" : "without",
              sizeof(struct iwx_sec_key_cmd), r < 0 ? "not taken" : "taken", -r);
    else
        trace(sc,
              "CCMP: ADD_STA_KEY (SEC_KEY_CMD version %d) %s the %s key %u: station %u, key offset %u, key flags %04X, "
              "TX sequence 0, %zu bytes: %s (error %d, status %lld)",
              version, remove ? "removing" : "adding", group ? "group" : "pairwise", index, IWX_STATION_ID,
              group ? 1u : 0u, flags, sizeof(struct iwx_add_sta_key_cmd), r < 0 ? "not taken" : "taken", -r,
              (long long)status);

    return r;
}

static int wifi_set_key(void *context, const dos64_wifi_key *key)
{
    iwx_softc *sc = context;

    if(sc->dead || sc->mode != MODE_STATION) return -DOS64_E_NOT_READY;

    if(key->cipher != DOS64_WIFI_CIPHER_CCMP || key->length != 16 || key->index > 3) return -DOS64_E_NOT_SUPPORTED;

    if(!key->group && !same_address(key->peer, sc->bss.bssid)) return -DOS64_E_INVALID_PARAMETER;

    unsigned slot = key->group ? 1u + key->index : 0;

    // Whatever comes of it, the layer takes this key as its own until the firmware has it.
    if(key->group)
        sc->keys.group[key->index] = false;
    else
        sc->keys.pairwise = false;

    if(sc->soft_ccmp)
    {
        trace(sc, "CCMP: %s key %u not given to the firmware, as /SOFTCCMP asks: the layer's CCMP",
              key->group ? "group" : "pairwise", key->index);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if(sc->ops_busy)
    {
        trace(sc, "CCMP: %s key %u not given to the firmware, whose contexts are busy: the layer's CCMP",
              key->group ? "group" : "pairwise", key->index);
        return -DOS64_E_NOT_READY;
    }

    sc->ops_busy = true;

    // The firmware is told of the association, and of the network the layer told of, before its keys, should the
    // deferred work not have run.
    take_copied(sc);

    if(sc->assoc_pending)
        run_station(sc);
    else if(sc->peer_pending && sc->associated)
        apply_peer(sc);

    bool sec = iwx_has_sec_key(iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SEC_KEY_CMD));
    int  r   = sc->dead || sc->mode != MODE_STATION || !sc->associated ? -DOS64_E_NOT_READY : 0;

    // A key of the same ID the firmware has goes out first, of SEC_KEY_CMD's keys, which are added and removed;
    // ADD_STA_KEY writes over the key of its offset, as iwx leaves it to.
    if(r == 0 && sc->fw_key[slot] && sec)
    {
        key_command(sc, key->group, key->index, NULL, true);
        sc->fw_key[slot] = false;
    }

    if(r == 0) r = key_command(sc, key->group, key->index, key->key, false);

    if(r == 0)
    {
        // ADD_STA_KEY keeps one group key, at offset 1: the one of another ID is no longer the firmware's, and its
        // frames, which the layer still takes for decrypted, are dropped as they come not decrypted.
        if(!sec && key->group) memset(sc->fw_key + 1, 0, 4);

        sc->fw_key[slot] = true;

        if(key->group)
            sc->keys.group[key->index] = true;
        else
        {
            sc->keys.pairwise       = true;
            sc->keys.pairwise_index = key->index;
        }

        trace(sc,
              "CCMP: the firmware has the %s key %u: it %s the data frames of that key; management frames stay the "
              "layer's",
              key->group ? "group" : "pairwise", key->index, key->group ? "decrypts" : "encrypts and decrypts");
    }
    else
    {
        // A key ADD_STA_KEY refused may have left the offset's old one: not the firmware's for the driver either way.
        sc->fw_key[slot] = false;
        trace(sc, "CCMP: the firmware does not take the %s key %u (error %d): the layer's CCMP goes on",
              key->group ? "group" : "pairwise", key->index, -r);
    }

    sc->ops_busy = false;
    return r;
}

static void wifi_delete_key(void *context, const dos64_wifi_key *key)
{
    iwx_softc *sc = context;

    if(key->index > 3) return;

    unsigned slot = key->group ? 1u + key->index : 0;

    if(key->group)
        sc->keys.group[key->index] = false;
    else
        sc->keys.pairwise = false;

    if(!sc->fw_key[slot]) return;

    sc->fw_key[slot] = false;

    // A station that is gone took its keys with it; while the contexts are busy, REMOVE_STA will.
    if(sc->dead || sc->mode != MODE_STATION || sc->ops_busy) return;

    sc->ops_busy = true;
    key_command(sc, key->group, key->index, NULL, true);
    sc->ops_busy = false;
}

/// The firmware's own scan (D345): iwx_scan() and iwx_umac_scan_v14(), for the 802.11 layer's scans.

#define SCAN_TIMEOUT          12000    ///< Milliseconds a scan is given before it is aborted.
#define PASSIVE_6GHZ_AFTER    60000    ///< iwlwifi's: the firmware's passive scan of 6 GHz within a minute of its
#define PASSIVE_6GHZ_INTERVAL 3000000  ///< start, and fifty minutes after the last one otherwise.

/** Whether the firmware's channels, of the country it has, have none at 6 GHz. */
static bool no_6ghz(const iwx_softc *sc)
{
    for(unsigned i = 0; i < sc->channel_count; i++)
        if(sc->channels[i].mhz >= IWX_MHZ_6GHZ) return false;

    return true;
}

/**
 * Whether the scan of 2.4 and 5 GHz is to listen on 6 GHz's preferred scanning channels too, as iwlwifi asks the
 * firmware when no 6 GHz channel is enabled, so that it hears the access points there, and the country they tell: an
 * AX210, of a firmware that does it, within a minute of its start or fifty minutes after the last time.
 */
static bool passive_6ghz(const iwx_softc *sc, uint64_t now)
{
    if(!sc->dev->uhb || !uhb((iwx_softc *)sc) || !iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_PASSIVE_6GHZ_SCAN) ||
       !no_6ghz(sc))
        return false;

    return now - sc->fw_started < PASSIVE_6GHZ_AFTER || !sc->passive_6ghz_at ||
           now - sc->passive_6ghz_at > PASSIVE_6GHZ_INTERVAL;
}

/** The listener taken away for a scan comes back on its channel, once the scan ended. */
static void scan_restore(iwx_softc *sc)
{
    if(!sc->scan_listener) return;

    sc->scan_listener = false;

    if(sc->mode == MODE_NONE && sc->chan.mhz)
    {
        int r = start_listening(sc, sc->chan.mhz);

        if(r < 0) trace(sc, "the listener does not come back after the scan (error %d)", -r);
    }
}

/**
 * The layer's scan: SCAN_REQ_UMAC of the channels it asks for, of 2.4 and 5 GHz, or of 6 GHz with the access points
 * reported there. The listener goes first, as iwx scans without a context; the scan ends with its notification.
 */
static int wifi_scan(void *context, const dos64_wifi_scan *request)
{
    iwx_softc *sc = context;

    if(!alive_again(sc)) return -DOS64_E_NOT_READY;

    if(!sc->fw_scan) return -DOS64_E_NOT_SUPPORTED;

    if(!request || request->size < sizeof(*request) || !request->channel_count || !request->channels ||
       request->ssid_length > 32)
        return -DOS64_E_INVALID_PARAMETER;

    if(sc->ops_busy || sc->scanning || sc->scan_listener || sc->mode == MODE_STATION) return -DOS64_E_NOT_READY;

    int version = iwx_lookup_cmd_ver(&sc->fw, IWX_LONG_GROUP, IWX_SCAN_REQ_UMAC);

    if(version < 14 || version > 17)
    {
        trace(sc, "SCAN_REQ_UMAC of version %d, which IWX.SYS does not know: the layer scans", version);
        sc->fw_scan = false;
        return -DOS64_E_NOT_SUPPORTED;
    }

    static uint16_t    mhz[IWX_CHANNELS_MAX];
    static iwx_scan_ap aps[IWX_SCAN_BSSID_MAX_SIZE * 2];
    unsigned           count = 0, ap_count = 0;
    uint64_t           now = dos64k_ticks();

    for(unsigned i = 0; i < request->channel_count && count < IWX_CHANNELS_MAX; i++)
    {
        unsigned m = request->channels[i].mhz;

        if(iwx_mhz_number(m) && iwx_mhz(iwx_mhz_band(m), iwx_mhz_number(m)) == m) mhz[count++] = (uint16_t)m;
    }

    for(unsigned i = 0; request->reported && i < request->reported_count && ap_count < sizeof(aps) / sizeof(aps[0]);
        i++)
    {
        const dos64_wifi_reported *r = &request->reported[i];

        memcpy(aps[ap_count].bssid, r->bssid, 6);
        aps[ap_count].mhz        = r->mhz;
        aps[ap_count].short_ssid = r->short_ssid;
        aps[ap_count].flags      = r->flags & DOS64_WIFI_REPORTED_SHORT_SSID ? IWX_SCAN_AP_SHORT_SSID : 0;
        ap_count++;
    }

    iwx_scan_params p = {
        .mhz          = mhz,
        .count        = count,
        .max_channels = sc->fw.n_scan_channels,
        .ssid         = request->ssid_length ? request->ssid : NULL,
        .ssid_length  = request->ssid_length,
        .aps          = aps,
        .ap_count     = ap_count,
        .passive_6ghz = passive_6ghz(sc, now),
        .hidden_6ghz  = iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_HIDDEN_6GHZ_SCAN),
        .ds_param     = iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_DS_PARAM_SET_IE_SUPPORT),
        .mac          = sc->mac,
        .ht           = &sc->ht,
        .vht          = &sc->vht,
        .he           = &sc->he,
    };
    unsigned channels = 0;
    size_t   size     = count ? iwx_build_scan(&sc->scan_cmd, version, &p, &channels) : 0;

    if(!size) return -DOS64_E_INVALID_PARAMETER;

    sc->ops_busy = true;

    // The country the firmware found before, asked for before the scan.
    if(sc->chub_pending) chub_update(sc);

    int r = 0;

    if(sc->mode == MODE_LISTENER)
    {
        if((r = stop_listening(sc)) < 0)
        {
            trace(sc, "the listener cannot go for the scan (error %d)", -r);
            sc->ops_busy = false;
            return r;
        }

        sc->scan_listener = true;
    }

    sc->scans++;
    sc->scanning      = true;
    sc->scan_result   = 0;
    sc->scan_frames   = 0;
    sc->scan_channels = channels;
    sc->scan_6ghz     = mhz[0] >= IWX_MHZ_6GHZ;
    sc->scan_started  = now;

    if(p.passive_6ghz && !sc->scan_6ghz) sc->passive_6ghz_at = now;

    r = send_cmd(sc, iwx_cmd_id(IWX_SCAN_REQ_UMAC, IWX_LONG_GROUP, 0), &sc->scan_cmd, size);

    if(r < 0)
    {
        sc->scanning = false;
        trace(sc, "SCAN_REQ_UMAC of version %d is not taken (error %d)", version, -r);
        scan_restore(sc);
        sc->ops_busy = false;
        return r;
    }

    trace(sc,
          "the firmware's scan %u: SCAN_REQ_UMAC of version %d, %zu bytes, %u channels of %s%s%s, %u access points "
          "reported, %u BSSIDs and %u short SSIDs probed for%s",
          sc->scans, version, size, channels, sc->scan_6ghz ? "6 GHz" : "2.4 and 5 GHz",
          p.passive_6ghz && !sc->scan_6ghz ? " with 6 GHz's 15 preferred scanning channels listened to, none being "
                                             "enabled"
                                           : "",
          request->ssid_length ? ", the network joined by name" : "", ap_count,
          sc->scan_cmd.scan_params.probe_params.bssid_num, sc->scan_cmd.scan_params.probe_params.short_ssid_num,
          sc->scan_listener ? "; the listener taken away meanwhile" : "");
    sc->ops_busy = false;
    return 0;
}

/**
 * Whether the scan goes on: 1 while it does; once it ended, the country the firmware found meanwhile asked for, its
 * channels given to the layer, and the listener back, 0 or how it failed. A scan past SCAN_TIMEOUT is aborted.
 */
static int wifi_scan_status(void *context)
{
    iwx_softc *sc = context;

    if(sc->dead)
    {
        sc->scanning = sc->scan_listener = false;
        return -DOS64_E_GENERAL_FAILURE;
    }

    if(sc->ops_busy) return 1;

    if(sc->scanning)
    {
        if(dos64k_ticks() - sc->scan_started < SCAN_TIMEOUT) return 1;

        // iwx_umac_scan_abort(): no end was notified.
        struct iwx_umac_scan_abort abort = {0};

        sc->ops_busy = true;
        trace(sc, "the firmware's scan %u: no end notified in %u ms: aborted", sc->scans, SCAN_TIMEOUT);
        send_simple(sc, IWX_WIDE_ID(IWX_LONG_GROUP, IWX_SCAN_ABORT_UMAC), &abort, sizeof(abort), "SCAN_ABORT_UMAC");
        sc->scanning    = false;
        sc->scan_result = -DOS64_E_TIMED_OUT;
        sc->ops_busy    = false;
    }

    sc->ops_busy = true;

    if(sc->chub_pending) chub_update(sc);

    scan_restore(sc);
    sc->ops_busy = false;
    return sc->scan_result;
}

/** The layer's channels of the firmware's: passive ones, and the widths each allows. */
static void wifi_channels(iwx_softc *sc)
{
    for(unsigned i = 0; i < sc->channel_count; i++)
    {
        uint8_t f = sc->channels[i].flags;

        sc->wifi_channels[i] =
            (dos64_wifi_channel){sc->channels[i].mhz, sc->channels[i].number,
                                 (uint8_t)((f & IWX_CHANNEL_PASSIVE ? DOS64_WIFI_CHANNEL_PASSIVE : 0) |
                                           (f & IWX_CHANNEL_NO_40MHZ ? DOS64_WIFI_CHANNEL_NO_40MHZ : 0) |
                                           (f & IWX_CHANNEL_NO_80MHZ ? DOS64_WIFI_CHANNEL_NO_80MHZ : 0) |
                                           (f & IWX_CHANNEL_NO_160MHZ ? DOS64_WIFI_CHANNEL_NO_160MHZ : 0))};
    }

    sc->wifi.channel_count = (uint16_t)sc->channel_count;
    sc->wifi.channels      = sc->wifi_channels;
}

/**
 * The 802.11 layer's country: MCC_UPDATE with it, on firmware of location aware regulatory, and the channels the
 * firmware then allows given to the layer, 6 GHz's among them where the country has them. Logged.
 */
static int wifi_set_country(void *context, const char country[2])
{
    iwx_softc *sc = context;

    if(!alive_again(sc)) return -DOS64_E_NOT_READY;

    // "00", the world's, is the NVM's own domain to the firmware, "ZZ".
    char alpha2[2] = {country[0], country[1]};

    if(alpha2[0] == '0' && alpha2[1] == '0') alpha2[0] = alpha2[1] = 'Z';

    sc->country[0] = alpha2[0];
    sc->country[1] = alpha2[1];

    if(!sc->nvm.lar)
    {
        trace(sc, "country \"%c%c\": the NVM's location aware regulatory is off, its channels stay", country[0],
              country[1]);
        return 0;
    }

    if(sc->ops_busy) return -DOS64_E_NOT_READY;

    sc->ops_busy = true;

    int r = nic_lock(sc) ? 0 : -DOS64_E_NOT_READY;

    if(r == 0)
    {
        sc->country_tries++;

        if(!update_mcc(sc, alpha2, -1)) r = -DOS64_E_GENERAL_FAILURE;

        nic_unlock(sc);
    }

    sc->ops_busy = false;

    if(r < 0)
    {
        trace(sc, "country \"%c%c\": MCC_UPDATE failed (error %d): the channels stay", country[0], country[1], -r);
        return r;
    }

    log_channels(sc, "the country's regulatory domain");
    wifi_channels(sc);
    return 0;
}

static bool start_wifi(iwx_softc *sc)
{
    wifi_channels(sc);

    if(sc->channel_count == 0)
    {
        say(sc, "the firmware allows no channel");
        return false;
    }

    sc->wifi.size        = sizeof(sc->wifi);
    sc->wifi.driver      = "IWX";
    sc->wifi.context     = sc;
    sc->wifi.set_channel = wifi_set_channel;
    sc->wifi.set_filter  = wifi_set_filter;
    sc->wifi.transmit    = wifi_transmit;

    // CCMP by the firmware, of the keys the layer gives (D298, D313).
    sc->wifi.set_key    = wifi_set_key;
    sc->wifi.delete_key = wifi_delete_key;
    memcpy(sc->wifi.mac, sc->mac, 6);

    // The firmware's rate scaling chooses the data frames' rate; QoS data frames go as the others do; 802.11n as the
    // NVM allows it.
    sc->wifi.flags = DOS64_WIFI_DEVICE_RATE_CONTROL | DOS64_WIFI_DEVICE_QOS;

    // The firmware decrypts the protected management frames of the pairwise key it has, whatever the key's flags:
    // handed on decrypted (D342).
    if(!sc->soft_ccmp) sc->wifi.flags |= DOS64_WIFI_DEVICE_MGMT_DECRYPT;

    // The access point's A-MPDUs, acknowledged by the firmware and put in order by the layer (D342), unless /NOAMPDU.
    sc->wifi.block_ack = wifi_block_ack;

    if(!sc->no_ampdu) sc->wifi.flags |= DOS64_WIFI_DEVICE_AMPDU_RX;

    // The station's A-MPDUs are the firmware's, which asks the access point for their sessions itself (D355): the
    // layer is not to ask, so DOS64_WIFI_DEVICE_AMPDU_TX stays clear.
    sc->wifi.set_peer = wifi_set_peer;
    sc->wifi.get_rate = wifi_get_rate;

    // The firmware scans for the layer, as iwx scans, unless /LAYERSCAN (D345).
    if(sc->fw_scan)
    {
        sc->wifi.scan        = wifi_scan;
        sc->wifi.scan_status = wifi_scan_status;
    }

    // The firmware keeps the regulatory rules: its channels are those of the NVM, or of the country MCC_UPDATE gave.
    sc->wifi.flags |= DOS64_WIFI_DEVICE_REGULATORY;
    sc->wifi.set_country = wifi_set_country;

    // The widths the firmware tunes itself as set_peer tells, 40 MHz of 802.11n, 80 MHz of 802.11ac, and 160 MHz of
    // 802.11ax where a channel allows it; 802.11ac's VHT capabilities, as the NVM allows it.
    if(sc->ht.ht)
    {
        sc->wifi.wide.widths = DOS64_WIFI_WIDTH_40 | (sc->vht.vht || sc->he.he ? DOS64_WIFI_WIDTH_80 : 0) |
                               (sc->he.he && (sc->he.phy[0] & 0x08) ? DOS64_WIFI_WIDTH_160 : 0);
    }

    if(sc->vht.vht)
    {
        sc->wifi.wide.vht.capabilities = sc->vht.capabilities;
        sc->wifi.wide.vht.rx_mcs       = sc->vht.mcs;
        sc->wifi.wide.vht.tx_mcs       = sc->vht.mcs;
    }

    // 802.11ax, as the NVM allows it: the HE capabilities, and at 6 GHz the band's.
    if(sc->he.he)
    {
        sc->wifi.flags |= DOS64_WIFI_DEVICE_HE;
        memcpy(sc->wifi.he.mac, sc->he.mac, sizeof(sc->wifi.he.mac));
        memcpy(sc->wifi.he.phy, sc->he.phy, sizeof(sc->wifi.he.phy));
        memcpy(sc->wifi.he.mcs, sc->he.mcs, sizeof(sc->wifi.he.mcs));
        sc->wifi.he.band_6ghz = sc->he.band_6ghz;
    }

    if(sc->ht.ht)
    {
        sc->wifi.ht.capabilities = sc->ht.capabilities;
        sc->wifi.ht.ampdu        = sc->ht.ampdu;
        memcpy(sc->wifi.ht.mcs, sc->ht.mcs, sizeof(sc->wifi.ht.mcs));
    }

    sc->registered = true;

    int index = dos64k_wifi_register(&sc->wifi);

    if(index < 0)
    {
        sc->registered = false;
        say(sc, "the kernel does not take it as a Wi-Fi device (error %d)", -index);
        return false;
    }

    say(sc, "Wi-Fi device %s, %02X:%02X:%02X:%02X:%02X:%02X, %u channels", sc->wifi.name, sc->mac[0], sc->mac[1],
        sc->mac[2], sc->mac[3], sc->mac[4], sc->mac[5], sc->channel_count);
    return true;
}

/// The PCI device: iwx_attach().

static uint16_t find_pcie_cap(uint32_t pci)
{
    if(!(dos64k_pci_read(pci, 0x06, 2) & 0x10)) return 0;

    uint16_t at = (uint16_t)(dos64k_pci_read(pci, 0x34, 1) & 0xFC);

    for(int n = 0; at && n < 48; n++)
    {
        if(dos64k_pci_read(pci, at, 1) == 0x10) return at;

        at = (uint16_t)(dos64k_pci_read(pci, (uint16_t)(at + 1), 1) & 0xFC);
    }

    return 0;
}

static bool load_firmware_file(iwx_softc *sc)
{
    int error = 0;

    sc->fw_file = dos64k_read_file(sc->dev->firmware, FIRMWARE_MAX, &sc->fw_size, &error);

    if(!sc->fw_file)
    {
        say(sc, "its microcode, \\DOS64\\%s, cannot be read (error %d)", sc->dev->firmware, -error);
        return false;
    }

    int r = iwx_parse_firmware(sc->fw_file, sc->fw_size, &sc->fw);

    if(r != IWX_FW_OK)
    {
        say(sc, "its microcode, \\DOS64\\%s, is not valid (%d, TLV %X)", sc->dev->firmware, r, sc->fw.bad_tlv);
        return false;
    }

    char version[32];

    iwx_fw_version_text(&sc->fw, version, sizeof(version));
    trace(sc,
          "microcode %s, %zu bytes: version %s, %u TLVs (%u skipped), %u sections (LMAC %u, UMAC %u, paging %u), "
          "image loader %u bytes, platform NVM %u bytes",
          sc->dev->firmware, sc->fw_size, version, sc->fw.tlvs, sc->fw.ignored, sc->fw.section_count, sc->fw.lmac_count,
          sc->fw.umac_count, sc->fw.paging_count, sc->fw.iml_length, sc->fw.pnvm_length);

    const uint32_t *a = (const uint32_t *)(const void *)sc->fw.api_bits;
    const uint32_t *c = (const uint32_t *)(const void *)sc->fw.capa_bits;

    trace(sc, "API %08X %08X %08X %08X; capabilities %08X %08X %08X %08X %08X; PHY SKU %08X; %u command versions", a[0],
          a[1], a[2], a[3], c[0], c[1], c[2], c[3], c[4], sc->fw.phy_config, sc->fw.cmd_version_count);
    trace(sc,
          "command versions: PHY_CONTEXT %u, RLC_CONFIG %u, SCD_QUEUE_CONFIG %u, ALIVE %u, TX %u, NVM_GET_INFO %u, "
          "MCC_UPDATE %u; CDB %s, binding CDB %s, ultra high band %s, LAR %s",
          iwx_lookup_cmd_ver(&sc->fw, IWX_LONG_GROUP, IWX_PHY_CONTEXT_CMD),
          iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_RLC_CONFIG_CMD),
          iwx_lookup_cmd_ver(&sc->fw, IWX_DATA_PATH_GROUP, IWX_SCD_QUEUE_CONFIG_CMD),
          iwx_lookup_notif_ver(&sc->fw, IWX_LEGACY_GROUP, IWX_ALIVE),
          iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_TX_CMD),
          iwx_lookup_cmd_ver(&sc->fw, IWX_REGULATORY_AND_NVM_GROUP, IWX_NVM_GET_INFO),
          iwx_lookup_notif_ver(&sc->fw, IWX_LONG_GROUP, IWX_MCC_UPDATE_CMD), cdb(sc) ? "yes" : "no",
          binding_cdb(sc) ? "yes" : "no", iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_ULTRA_HB_CHANNELS) ? "yes" : "no",
          iwx_fw_has_capa(&sc->fw, IWX_UCODE_TLV_CAPA_LAR_SUPPORT) ? "yes" : "no");
    return true;
}

static bool attach(iwx_softc *sc)
{
    uint64_t address, size;
    bool     io;

    if(!dos64k_pci_bar(sc->pci, 0, &address, &size, &io) || io || !(sc->mmio = dos64k_map_device(address, size)))
    {
        say(sc, "its registers cannot be mapped");
        return false;
    }

    sc->mmio_size = size;
    sc->pcie_cap  = find_pcie_cap(sc->pci);
    dos64k_pci_enable(sc->pci);

    // PCI retries kept from the processor's C3 state: RETRY_TIMEOUT (41h) off.
    dos64k_pci_write(sc->pci, 0x40, 4, dos64k_pci_read(sc->pci, 0x40, 4) & ~0xFF00u);

    // In the 8000 family's format, the step in bits 2-3 as before.
    uint32_t raw = READ(sc, IWX_CSR_HW_REV);

    sc->hw_rev   = (raw & 0xFFF0) | IWX_CSR_HW_REV_STEP(raw << 2) << 2;
    sc->hw_rf_id = READ(sc, IWX_CSR_HW_RF_ID);
    sc->dev      = iwx_find_device(sc->info.device_id, sc->info.subsystem_id, sc->hw_rev, sc->hw_rf_id);

    if(!sc->dev)
    {
        say(sc, "8086:%04X is not a device IWX.SYS takes", sc->info.device_id);
        return false;
    }

    sc->family             = sc->dev->family;
    sc->mac_addr_from_csr  = 0x380;
    sc->umac_prph_offset   = sc->family >= IWX_FAMILY_AX210 ? 0x300000 : 0;
    sc->max_tfd_queue_size = sc->family >= IWX_FAMILY_AX210 ? IWX_TFD_QUEUE_SIZE_MAX_GEN3 : IWX_TFD_QUEUE_SIZE_MAX;
    sc->wait_idx           = -1;

    // Its interrupts off and acknowledged before the handler comes.
    WRITE(sc, IWX_CSR_INT_MASK, 0);
    WRITE(sc, IWX_CSR_INT, ~0u);
    WRITE(sc, IWX_CSR_FH_INT_STATUS, ~0u);

    if(apm_init(sc) && nic_lock(sc))
    {
        get_crf_id(sc);
        nic_unlock(sc);
        apm_stop(sc);
    }

    say(sc,
        "Intel %s (8086:%04X, subsystem %04X:%04X), hardware revision %X (MAC type %03X, step %u), RF %08X "
        "(type %03X), CRF %08X, CNV %08X",
        sc->dev->name, sc->info.device_id, sc->info.subsystem_vendor_id, sc->info.subsystem_id, raw,
        IWX_CSR_HW_REV_TYPE(sc->hw_rev), IWX_CSR_HW_REV_STEP(sc->hw_rev), sc->hw_rf_id,
        IWX_CSR_HW_RFID_TYPE(sc->hw_rf_id), sc->crf_id, sc->cnv_id);
    trace(sc, "PCI %02X:%02X.%u, registers at %llX, %llu bytes, PCI Express capability at %02X", sc->info.bus,
          sc->info.device, sc->info.function, (unsigned long long)address, (unsigned long long)size, sc->pcie_cap);

    if(!load_firmware_file(sc)) return false;

    // The DMA memory: the context information, the AX210's periphery scratch and information, the rings.
    bool ok = dma_alloc(&sc->ctxt_info, sc->family >= IWX_FAMILY_AX210 ? sizeof(struct iwx_context_info_gen3)
                                                                       : sizeof(struct iwx_context_info));

    if(ok && sc->family >= IWX_FAMILY_AX210)
        ok = dma_alloc(&sc->prph_scratch, sizeof(struct iwx_prph_scratch)) && dma_alloc(&sc->prph_info, 4096);

    for(unsigned q = 0; ok && q < AGG_QUEUE; q++) ok = alloc_tx_ring(sc, q);

    if(!ok || !alloc_rx_ring(sc))
    {
        say(sc, "no DMA memory for its rings");
        return false;
    }

    int mode = dos64k_pci_interrupt(sc->pci, interrupt, sc);

    if(mode < 0)
    {
        say(sc, "its interrupt cannot be had (error %d)", -mode);
        return false;
    }

    static const char *const modes[] = {"polled", "MSI", "MSI-X", "INTx"};

    sc->msix  = mode == 2;
    sc->timer = dos64k_timer_add(20, tick, sc);
    trace(sc, "interrupts: %s%s", modes[mode], sc->msix ? "" : ", its causes read from the registers, without the ICT");

    if(!start_hw(sc) || !init_hw(sc)) return false;

    trace(sc, "firmware up: %u frames received while starting, %u dropped", sc->frames, sc->dropped);
    return start_wifi(sc);
}

/** The discrete AX200 and AX210, which iwx_find_device() tells apart. */
static const dos64_pci_match ids[] = {
    {0x8086, 0x2723, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0},
    {0x8086, 0x2725, DOS64_HWIDS_ANY, DOS64_HWIDS_ANY, 0, 0},
};

/// The IDs go in the .SYS for INSTALLHW (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_PCI, ids);

/** Whether the driver's arguments have the switch @p name, in upper case, whatever its case. */
static bool has_switch(const char *arguments, const char *name)
{
    for(const char *a = arguments; a && *a; a++)
    {
        if(a[0] != '/' && a[0] != '-') continue;

        size_t n = 0;

        while(name[n] && (a[1 + n] == name[n] || a[1 + n] == name[n] + ('a' - 'A'))) n++;

        char end = a[1 + n];

        if(!name[n] && (end == 0 || end == ' ' || end == '\t' || end == '/')) return true;
    }

    return false;
}

/** Takes each AX200 and AX210 there is: loaded when one at least becomes a Wi-Fi device. */
int DriverEntry(const dos64_driver_info *info)
{
    // ABI 15 brought the kernel's 802.11 layer.
    if(info->abi < 15)
    {
        dos64k_print("IWX.SYS: needs a DOS64 kernel of driver ABI 15 or later; this one is of ABI %u", info->abi);
        return -DOS64_E_NOT_SUPPORTED;
    }

    quiet       = has_switch(info->arguments, "Q");
    soft_ccmp   = has_switch(info->arguments, "SOFTCCMP");
    no_ampdu    = has_switch(info->arguments, "NOAMPDU");
    ht_only     = has_switch(info->arguments, "11N");
    no_ampdu_tx = no_ampdu || has_switch(info->arguments, "NOAMPDUTX");
    layer_scan  = has_switch(info->arguments, "LAYERSCAN");

    unsigned       count = 0, found = 0;
    dos64_pci_info pci;

    for(uint32_t i = 0; count < DEVICES_MAX && dos64k_pci_get(i, &pci) == 0; i++)
    {
        if(pci.vendor_id != 0x8086 || (pci.device_id != 0x2723 && pci.device_id != 0x2725) || pci.claimed ||
           !dos64k_pci_claim(i))
            continue;

        iwx_softc *sc = dos64k_alloc(sizeof(*sc));

        found++;

        if(!sc)
        {
            dos64k_print("IWX.SYS: no memory");
            break;
        }

        sc->pci         = i;
        sc->info        = pci;
        sc->timer       = -1;
        sc->soft_ccmp   = soft_ccmp;
        sc->no_ampdu    = no_ampdu;
        sc->no_ampdu_tx = no_ampdu_tx;
        memset(sc->baid, IWX_NO_BAID, sizeof(sc->baid));
        dos64k_format(sc->name, sizeof(sc->name), "iwx%u (%02X:%02X.%u)", count, pci.bus, pci.device, pci.function);

        // A device that does not come up keeps its memory, which its DMA and interrupt may still reach: the log
        // tells where it stopped.
        if(attach(sc))
            devices[count++] = sc;
        else
        {
            if(sc->timer >= 0) dos64k_timer_remove(sc->timer);

            sc->timer = -1;
            dos64k_pci_interrupt_free(i);

            // iwx_stop_device() in short: no interrupt, no more DMA, the processor reset.
            if(sc->mmio)
            {
                disable_interrupts(sc);
                apm_stop(sc);
                sw_reset(sc);
            }

            say(sc, "not started");
        }
    }

    if(!found && !quiet) dos64k_print("IWX.SYS: no Intel Wi-Fi 6 AX200 or AX210 was found");

    return count ? 0 : -DOS64_E_FILE_NOT_FOUND;
}