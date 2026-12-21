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
 * @file rtl8xxxu.h
 * @brief RTL8XXXU.SYS's logic that needs no device, which the host's unit tests compile: the chip's identification,
 * its EFUSE ROM, its firmware's file and header, its transmit power, the frames of a bulk IN transfer, the
 * descriptor of a frame sent, and 802.11n's capabilities and rate adaptation.
 *
 * Ported from OpenBSD's rtwn.c (1.63) and if_urtwn.c (1.115), ISC license, by Damien Bergamini, Kevin Lo, Stefan
 * Sperling and Nathanial Sloss, and for 802.11n from FreeBSD's rtwn, ISC license, by Andriy Voskoboinyk, for the
 * RTL8188C, RTL8192C and RTL8188E on USB only.
 */

#ifndef RTL8XXXU_H
#define RTL8XXXU_H

#include <dos64/driver.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "regs.h"

#ifdef __cplusplus
extern "C"
{
#endif

/// The chip, as OpenBSD's RTWN_CHIP_* flags tell it.
#define RTL8XXXU_CHIP_92C       0x00000001  ///< RTL8192C: two transmit and two receive chains.
#define RTL8XXXU_CHIP_92C_1T2R  0x00000002  ///< An RTL8192C with one transmit chain.
#define RTL8XXXU_CHIP_UMC       0x00000004  ///< Made by UMC; else by TSMC.
#define RTL8XXXU_CHIP_UMC_A_CUT 0x00000008  ///< UMC's first version, the A cut.
#define RTL8XXXU_CHIP_88C       0x00000010  ///< RTL8188C: one transmit and one receive chain.
#define RTL8XXXU_CHIP_88E       0x00000020  ///< RTL8188E: one chain each, told by its USB IDs, not its registers.

/// The transmit power of each rate: CCK 1, 2, 5.5 and 11, OFDM 6 to 54, MCS 0 to 15.
#define RTL8XXXU_POWER_COUNT 28

/// The rate indexes of the receive descriptor: CCK 0-3, OFDM 4-11, MCS 0-15 from 12.
#define RTL8XXXU_RATE_CCK11  3
#define RTL8XXXU_RATE_OFDM6  4
#define RTL8XXXU_RATE_OFDM54 11
#define RTL8XXXU_RATE_MCS0   12

    /**
     * Tells the chip from its SYS_CFG and HPON_FSM registers, as rtwn_read_chipid() does: true with its
     * RTL8XXXU_CHIP_* flags in @p chip and its cut (SYS_CFG's CHIP_VER_RTL, 0 for A) in @p cut, false for a test chip,
     * which is not driven. An RTL8188E, which @p usb_chip, the flags of its USB IDs, tells, is taken as it is, as
     * OpenBSD does: its cut is only told.
     */
    bool rtl8xxxu_identify(uint32_t usb_chip, uint32_t sys_cfg, uint32_t hpon_fsm, uint32_t *chip, uint8_t *cut);

    /** The chip's transmit and receive chains: 2 and 2 for an RTL8192C, 1 and 2 for a 1T2R one, else 1 and 1. */
    unsigned rtl8xxxu_tx_chains(uint32_t chip);
    unsigned rtl8xxxu_rx_chains(uint32_t chip);

    /**
     * The chip's name, as OpenBSD tells it by chip and board: "8192CU", "8188EU", "8188RU", "8188CE-VAU" or "8188CUS".
     */
    const char *rtl8xxxu_chip_name(uint32_t chip, uint8_t board_type);

    /** Reads the EFUSE's byte at @p address: 0xFF when it cannot. */
    typedef uint8_t (*rtl8xxxu_efuse_reader)(void *context, uint16_t address);

    /// The EFUSE's bytes: the RTL8188C and RTL8192C's, and the RTL8188E's.
#define RTL8XXXU_EFUSE_92C 512
#define RTL8XXXU_EFUSE_88E 256

    /**
     * Reads the logical ROM image out of the EFUSE's @p efuse_size bytes, as rtwn_efuse_read() does: each header byte
     * tells which 8 bytes of the image follow, a bit for each pair left out, until a header of 0xFF. With @p extended,
     * the RTL8188E's, a header whose low 5 bits are 0x0F is followed by a second byte that tells the rest of the
     * block's number and the pairs. What no header gives is 0xFF. Returns the bytes of the EFUSE read.
     */
    unsigned rtl8xxxu_efuse_decode(rtl8xxxu_efuse_reader read, void *context, uint8_t *rom, size_t size,
                                   unsigned efuse_size, bool extended);

    /** The board's type (R92C_BOARD_TYPE_*) and the regulatory domain's rule, from the ROM's rf_opt1. */
    uint8_t rtl8xxxu_board_type(const struct r92c_rom *rom);
    uint8_t rtl8xxxu_regulatory(const struct r92c_rom *rom);

    /** The RTL8188E's regulatory domain's rule, from its ROM's rf_board_opt, as rtwn_r88e_read_rom() takes it. */
    uint8_t rtl8xxxu_r88e_regulatory(const struct r88e_rom *rom);

    /**
     * The firmware's file, relative to \\DOS64: the RTL8188E takes rtl8188eufw.bin; UMC's A cut of the RTL8188C takes
     * rtl8192cufw_A.bin, as OpenBSD chooses, UMC's B cut rtl8192cufw_B.bin, as linux-firmware's WHENCE describes it,
     * and every other rtl8192cufw_TMSC.bin, which is also the one an RTL8188C or RTL8192C falls back on.
     */
    const char       *rtl8xxxu_firmware_file(uint32_t chip, uint8_t cut);
    extern const char rtl8xxxu_firmware_fallback[];

    /** A firmware image: its header, when it has one, and the program the chip is given. */
    typedef struct
    {
        bool           header;
        uint16_t       signature;  ///< 0x88C1 or 0x92C1, say: the chip's number, and a nibble.
        uint16_t       version, subversion;
        uint8_t        month, date, hour, minute;
        const uint8_t *code;
        size_t         length;
    } rtl8xxxu_firmware;

    /** Finds the program in a firmware file, after its header when it has one: false when there is no program. */
    bool rtl8xxxu_firmware_parse(const uint8_t *data, size_t size, rtl8xxxu_firmware *firmware);

    /**
     * The transmit power of each rate for RF chain @p chain on 2.4 GHz channel @p channel, the center one at 40 MHz,
     * at 20 MHz or with @p bw40 at 40, as rtwn_r92c_get_txpower() reckons it from the ROM and the vendor's tables.
     */
    void rtl8xxxu_tx_power(const struct r92c_rom *rom, uint32_t chip, uint8_t board_type, uint8_t regulatory,
                           unsigned chain, unsigned channel, bool bw40, uint16_t power[RTL8XXXU_POWER_COUNT]);

    /**
     * The RTL8188E's transmit power of each rate on 2.4 GHz channel @p channel, at 20 MHz or with @p bw40 at 40, as
     * rtwn_r88e_get_txpower() reckons it from the ROM's six channel groups: CCK's 2 Mbit/s 9 less, OFDM's and the
     * MCS's from HT40's with the ROM's signed differences, HT20's at 20 MHz. MCS 8 to 15, which one stream does not
     * send, stay 0.
     */
    void rtl8xxxu_r88e_tx_power(const struct r88e_rom *rom, unsigned channel, bool bw40,
                                uint16_t power[RTL8XXXU_POWER_COUNT]);

    /** A frame received, as the receive descriptor tells it. */
    typedef struct
    {
        const uint8_t *frame;   ///< The 802.11 frame, from its frame control field, without its FCS.
        uint32_t       length;  ///< Its bytes.
        uint8_t        rate;    ///< RTL8XXXU_RATE_*: CCK, OFDM or MCS.
        bool           ht;      ///< An HT (802.11n) frame.
        bool           rssi_known;
        int8_t         rssi;   ///< dBm, when the PHY status came with the frame.
        uint32_t       rxdw0;  ///< The descriptor's first word, whose R92C_RXDW0_DECRYPTED the log shows.
    } rtl8xxxu_rx_frame;

    /** What rtl8xxxu_rx_transfer() saw. */
    typedef struct
    {
        uint32_t transfers;   ///< Bulk IN transfers.
        uint32_t frames;      ///< Frames handed on.
        uint32_t crc_errors;  ///< Frames dropped for a bad FCS.
        uint32_t icv_errors;  ///< Frames dropped for a bad ICV.
        uint32_t too_short;   ///< Frames dropped for being shorter than any 802.11 frame.
        uint32_t truncated;   ///< Transfers whose descriptors run past their end.
        uint32_t empty;       ///< Transfers whose first descriptor tells of no frame.
        uint32_t reports;     ///< The RTL8188E's reports of frames sent and of the chip's, which are not frames.
        uint32_t tx_acked;    ///< Of the RTL8188E's reports of frames sent, those acknowledged, as urtwn counts them,
        uint32_t tx_retried;  ///< and those retried.
        uint8_t  tx_final_rate;  ///< The rate index the last frame reported went at, at last.
    } rtl8xxxu_rx_stats;

    typedef void (*rtl8xxxu_rx_handler)(void *context, const rtl8xxxu_rx_frame *frame);

    /**
     * Takes the frames out of a bulk IN transfer, as urtwn_rxeof() and urtwn_rx_frame() do: the first descriptor
     * tells how many there are, each one a 24-byte descriptor, the PHY status, and the frame, the next one 128 bytes
     * aligned. Frames with a bad FCS or ICV are dropped; each other one goes to @p handler. Returns the frames handed
     * on. @p chip is the RTL8XXXU_CHIP_* flags: an RTL8188E's transfer whose first descriptor is a report of frames
     * sent is no frame, as urtwn_rxeof() skips it, and nor is a descriptor of its with any other report. @p
     * cck_high_power is the baseband's HSSI_PARAM2 CCK_HIPWR bit, for the RSSI of CCK frames.
     */
    unsigned rtl8xxxu_rx_transfer(const uint8_t *data, uint32_t length, uint32_t chip, bool cck_high_power,
                                  rtl8xxxu_rx_handler handler, void *context, rtl8xxxu_rx_stats *stats);

    /**
     * The transfers received and not yet taken apart: a ring of bytes, each transfer after its length, so that it
     * holds as many as fit, hundreds of one frame each, where a transfer's whole room for each held 64. The interrupt
     * puts, deferred work takes: one of each, without a lock.
     */
    typedef struct
    {
        uint8_t          *data;
        uint32_t          size;  ///< Its bytes, a multiple of 4.
        volatile uint32_t head;  ///< Where the next transfer is put,
        volatile uint32_t tail;  ///< and where the oldest one is: equal when it is empty.
    } rtl8xxxu_ring;

    /** Sets a ring up on the @p size bytes at @p data, cut to a multiple of 4. */
    void rtl8xxxu_ring_init(rtl8xxxu_ring *ring, uint8_t *data, uint32_t size);

    /** Puts a transfer of @p length bytes in the ring, in one piece: false when it has no room for it. */
    bool rtl8xxxu_ring_put(rtl8xxxu_ring *ring, const uint8_t *data, uint32_t length);

    /** The oldest transfer of the ring and its @p length, left in it; NULL when the ring is empty. */
    const uint8_t *rtl8xxxu_ring_peek(rtl8xxxu_ring *ring, uint32_t *length);

    /** Takes the oldest transfer, which rtl8xxxu_ring_peek() gave, out of the ring. */
    void rtl8xxxu_ring_drop(rtl8xxxu_ring *ring);

    /**
     * The signal of a frame at @p rate in dBm from its PHY status, as rtwn_get_rssi() reckons it for the RTL8192C and
     * rtwn_r88e_get_rssi() for the RTL8188E, by @p chip.
     */
    int8_t rtl8xxxu_rssi(uint32_t chip, uint8_t rate, const uint8_t *phy_status, bool cck_high_power);

/// Transmitting (tx.c): the descriptor before each frame, in the same bulk OUT transfer.
#define RTL8XXXU_TX_DESCRIPTOR 32  ///< sizeof(struct r92c_tx_desc_usb).

/// The access categories, as OpenBSD's EDCA_AC_* number them.
#define RTL8XXXU_AC_BE 0
#define RTL8XXXU_AC_BK 1
#define RTL8XXXU_AC_VI 2
#define RTL8XXXU_AC_VO 3

    /**
     * The descriptor's DATARATE index of @p rate, in 500 kbit/s: 0 to 3 for CCK's, 4 to 11 for OFDM's; with 0, CCK's
     * 1 Mbit/s. -1 for a rate the chip does not send a frame at without HT.
     */
    int rtl8xxxu_tx_rate(unsigned rate);

    /**
     * Fills the RTL8XXXU_TX_DESCRIPTOR bytes at @p descriptor for a management frame of @p length bytes, of 24 or more,
     * at the rate of index @p rate_index, as urtwn_tx_fill_desc() does for the frames that are not unicast data: the
     * management queue, the chip's sequence numbers, no acknowledgement for a group address; and its checksum, as
     * urtwn_tx() reckons it. The RTL8188C, RTL8192C and RTL8188E take the same. Returns RTL8XXXU_TX_DESCRIPTOR.
     */
    size_t rtl8xxxu_tx_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate_index);

    /** Whether a frame is unicast data, which goes by rtl8xxxu_tx_data_descriptor() when the layer gives its rate. */
    bool rtl8xxxu_tx_is_data(const uint8_t *frame, size_t length);

    /**
     * Fills the RTL8XXXU_TX_DESCRIPTOR bytes at @p descriptor for a unicast data frame of @p length bytes at the rate
     * of index @p rate_index, as urtwn_tx_fill_desc() does for one: the best effort queue, the BSS's MAC ID, the rate
     * table of 802.11b for a CCK rate and of 802.11b and g for an OFDM one, the rate fixed by the driver as urtwn's
     * RTL8188E branch fixes AMRR's, the chip's sequence numbers for a frame without QoS; and its checksum. The chip
     * retries it until acknowledged. For an RTL8188E (@p chip), the MAC ID's field is 6 bits wide and the
     * aggregation's break bit is TXDW2's, as urtwn's RTL8188E branch sets them; its report of each frame sent, which
     * only AMRR reads, is not asked for. Returns RTL8XXXU_TX_DESCRIPTOR.
     */
    size_t rtl8xxxu_tx_data_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate_index,
                                       uint32_t chip);

    /**
     * The bulk OUT endpoint, from 0 for the first, of the @p ntx the chip has, that access category @p ac goes by, as
     * urtwn_open_pipes() maps them: voice, and management frames, by the first.
     */
    unsigned rtl8xxxu_tx_pipe(unsigned ntx, unsigned ac);

    /**
     * Has the chip encrypt the frame of @p descriptor, filled by rtl8xxxu_tx_data_descriptor(), with the CCMP key of
     * the CAM, as urtwn_tx_fill_desc() does for a frame of a CCMP key: TXDW1's CIPHER of AES, and the checksum again.
     * The frame comes with its CCMP header, its packet number set, and the chip adds its MIC, which the descriptor's
     * length does not count.
     */
    void rtl8xxxu_tx_encrypt(uint8_t *descriptor);

    /**
     * The descriptor's MAX_AGG of a Block Ack session whose receiver's window holds @p buffer frames, as FreeBSD's
     * r92c_calculate_tx_agg_window() reckons it: half the window, 1 to 31.
     */
    unsigned rtl8xxxu_tx_max_agg(unsigned buffer);

    /**
     * Has the chip send the frame of @p descriptor, filled by rtl8xxxu_tx_link_descriptor(), in an A-MPDU with those
     * that wait in its queue, as FreeBSD's r92c_fill_tx_desc() does for a frame of a Block Ack session: the
     * aggregation's enable bit in place of its break bit, TXDW1's of the RTL8188C and RTL8192C and TXDW2's of the
     * RTL8188E (@p chip), the least spacing of the access point's HT capabilities, @p density, and @p max_agg; and
     * the checksum again.
     */
    void rtl8xxxu_tx_aggregate(uint8_t *descriptor, uint32_t chip, unsigned density, unsigned max_agg);

    /**
     * Whether a data frame carries EAPOL, in the clear or after a CCMP header, the chip's to encrypt: the handshakes'
     * frames, which are not sent in an A-MPDU.
     */
    bool rtl8xxxu_tx_is_eapol(const uint8_t *frame, size_t length);

    /// Keys (cam.c): the CAM's entries, as rtwn_set_key() and rtwn_delete_key() write them through CAMWRITE and
    /// CAMCMD. Group keys take entries 0 to 3 by their key ID, the pairwise key entry 4.
#define RTL8XXXU_CAM_PAIRWISE 4
#define RTL8XXXU_CAM_WRITES   12  ///< Six words of an entry, each a CAMWRITE and a CAMCMD.

    /** A register write: its address and its 32-bit value. */
    typedef struct
    {
        uint16_t address;
        uint32_t value;
    } rtl8xxxu_reg_write;

    /** CAMCMD's command that writes CAMWRITE's word to CAM address @p address, polling till done. */
    uint32_t rtl8xxxu_cam_command(uint32_t address);

    /** The CAM entry of a key: its key ID for a group key, RTL8XXXU_CAM_PAIRWISE for the pairwise key. */
    unsigned rtl8xxxu_cam_entry(bool group, uint8_t index);

    /**
     * The register writes that install the CCMP key @p key of key ID @p index, a group key or the pairwise key of the
     * access point @p peer, as rtwn_set_key() makes them: the four words of the key, CTL1 with the address's last four
     * bytes, and CTL0 last, which makes the entry valid, with AES, the key ID and the address's first two bytes; a
     * group key's address is zeros. Returns the entry.
     */
    unsigned rtl8xxxu_cam_set(bool group, uint8_t index, const uint8_t peer[6], const uint8_t key[16],
                              rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES]);

    /** The register writes that take a key out, as rtwn_delete_key() makes them: CTL0, CTL1, the key, all zeros. */
    unsigned rtl8xxxu_cam_clear(bool group, uint8_t index, rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES]);

/// What becomes of a frame received with keys in the CAM (rtl8xxxu_rx_security()).
#define RTL8XXXU_RX_AS_IS     0  ///< Handed on as received: in the clear, or for the 802.11 layer to decrypt.
#define RTL8XXXU_RX_DECRYPTED 1  ///< Decrypted by the chip: handed on without its MIC, its CCMP header kept.
#define RTL8XXXU_RX_DROP      2  ///< Of a key the chip has, but not one it could have decrypted.

    /**
     * Tells what becomes of a frame received, as urtwn_rx_frame() and urtwn_ccmp_decap() tell a frame the chip
     * decrypted: a protected data frame of a key in the CAM, the pairwise key's ID @p pairwise_index (-1 for none)
     * for a frame to the station, @p group_keys's bit of its key ID for one to a group, and its CCMP header's Extended
     * IV set. The chip drops one whose MIC is wrong, and keeps the MIC's 8 bytes of the others, which the driver takes
     * off. A unicast frame of another key ID is dropped, so that a group key cannot pass for the pairwise key.
     * Management frames, which the chip is not given to decrypt, go as they came: the layer protects and checks them.
     */
    unsigned rtl8xxxu_rx_security(const uint8_t *frame, uint32_t length, int pairwise_index, uint8_t group_keys);

/// 802.11n and the rate adaptation (ht.c).
#define RTL8XXXU_RATE_COUNT 28  ///< The rate indexes: CCK 0-3, OFDM 4-11, MCS 0-15 12-27.

    /** The rate of rate index @p rate_index in kbit/s: 802.11n's at 20 or 40 MHz, with either guard interval. */
    uint32_t rtl8xxxu_rate_kbps(unsigned rate_index, bool bw40, bool short_gi);

    /**
     * The chip's HT capabilities, as dos64_wifi_ht takes them: every chain listening, 40 MHz, the short guard interval
     * at 20 and 40 MHz, A-MPDUs of 64 KiB with 16 microseconds between their frames, MCS 0 to 7 for each receive chain,
     * and the streams sent when they are fewer.
     */
    void rtl8xxxu_ht_capabilities(uint32_t chip, uint16_t *capabilities, uint8_t *ampdu, uint8_t mcs[16]);

    /** The connection to the access point, as set_peer tells it: what the rate adaptation and the descriptors take. */
    typedef struct
    {
        bool     ht;         ///< HT: MCS in the rates.
        bool     qos;        ///< QoS data frames, and the network's EDCA parameters.
        bool     short_gi;   ///< The short guard interval, which both take at the width used.
        bool     force_11b;  ///< The RTL8188E's 802.11b mode with an access point of 802.11b's rates alone.
        bool     bw40;       ///< On the network's 40 MHz.
        uint8_t  sco;        ///< At 40 MHz, the secondary channel: R92C_TXDW4_SCO_SCA above, R92C_TXDW4_SCO_SCB below.
        uint8_t  mode;       ///< The rate adaptation's mode, R92C_RAID_*.
        uint8_t  slot;       ///< The slot time in microseconds: 9 when the access point uses the short slot, else 20.
        uint8_t  primary;    ///< The channel.
        uint8_t  center;     ///< The channel the radio is tuned to: at 40 MHz, the one between both.
        uint32_t rates;      ///< The rates both have, by rate index: bits 0-11 legacy, 12-27 MCS 0-15.
        uint32_t basic;      ///< The basic rates.
        uint8_t  density;    ///< The least spacing of the frames of an A-MPDU the access point takes, as its HT
                             ///< capabilities tell it: 0 for none, 7 for 16 microseconds.
        uint8_t  ht_protection;   ///< The HT Operation's HT Protection: 0 none, 1 nonmember, 2 20 MHz, 3 mixed.
        bool     erp_protection;  ///< The ERP element asks for protection: stations of 802.11b are about.
        bool     short_preamble;  ///< Both have the short preamble, and the ERP element does not forbid it.
        uint8_t  max_rate;        ///< The fastest rate index of the rates, and of the basic ones.
        uint8_t  max_basic;
        uint8_t  ladder[RTL8XXXU_RATE_COUNT];  ///< AMRR's rates from the slowest: the MCS on an HT network.
        unsigned ladder_count;
    } rtl8xxxu_link;

    /**
     * The link's protection and short preamble (D310), from the HT Operation's HT Protection, the ERP element's
     * Use_Protection and Barker_Preamble_Mode, and the access point's capabilities: at join, and as later beacons
     * change them (D317).
     */
    void rtl8xxxu_link_protection(rtl8xxxu_link *link, const dos64_wifi_peer *peer);

    /**
     * The connection to the access point @p peer, as rtwn_ra_init() reckons its rates and FreeBSD's r92c_init_ra()
     * adds the MCS both have, those of the streams the chip sends: false when they have no rate in common.
     */
    bool rtl8xxxu_link_init(rtl8xxxu_link *link, uint32_t chip, const dos64_wifi_peer *peer);

    /** MACID_CONFIG's mask: the mode in its top 4 bits, then the rates, or only the basic ones for group frames. */
    uint32_t rtl8xxxu_ra_mask(const rtl8xxxu_link *link, bool broadcast);

    /** The bytes of R92C_CMD_MACID_CONFIG (struct r92c_fw_cmd_macid_cfg) for MAC ID @p macid. */
    void rtl8xxxu_macid_config(uint8_t macid, uint32_t mask, bool short_gi, uint8_t command[5]);

    /**
     * Lays out the firmware's command @p id with its @p length bytes, up to 5, as rtwn_fw_cmd() writes it for the
     * RTL8188C and RTL8192C: @p box goes in HMEBOX, written last as it starts the firmware, and @p ext before it in
     * HMEBOX_EXT, for a command longer than 3 bytes, which is then extended. Returns whether it is.
     */
    bool rtl8xxxu_h2c(uint8_t id, const uint8_t *message, unsigned length, uint32_t *box, uint16_t *ext);

    /**
     * The average signal the firmware's rate adaptation is told, as rtwn_update_avgrssi() keeps it: a frame's
     * signal @p rssi in dBm at rate index @p rate taken into @p average, -1 for none yet.
     */
    int rtl8xxxu_avg_pwdb(uint32_t chip, unsigned rate, int rssi, int average);

    /** An EDCA_*_PARAM register's value for the access category @p edca, with a slot of @p slot microseconds. */
    uint32_t rtl8xxxu_edca_param(const dos64_wifi_edca *edca, unsigned slot);

    /** ACMHWCTRL's value: hardware admission control, with the queues it is mandatory for. */
    uint8_t rtl8xxxu_acm(const dos64_wifi_edca edca[4]);

    /** AMRR's state for the access point (struct ieee80211_amrr_node), and the rate it chose, in the link's ladder. */
    typedef struct
    {
        unsigned success, success_threshold;
        bool     recovery;
        unsigned txcnt, retrycnt;  ///< Frames acknowledged, and frames retried, since the last choice.
        unsigned rate;
    } rtl8xxxu_amrr;

    void rtl8xxxu_amrr_init(rtl8xxxu_amrr *amrr);

    /**
     * The rate AMRR starts from, of the @p count of the ladder, by the access point's signal in dBm: the fastest from
     * -60 dBm, the middle one from -70 dBm, the slowest below or when the signal is not @p known. net80211's AMRR
     * starts at the slowest and goes one rate up each period, 14 seconds to the eighth: the chip falls back to slower
     * rates by itself as it sends a frame again, so a start too fast costs retries, not the connection.
     */
    unsigned rtl8xxxu_amrr_start(unsigned count, bool known, int dbm);

    /**
     * ieee80211_amrr_choose(): one rate up after enough frames with few retries, one down with many, among the @p
     * count rates. Returns 1, -1, or 0 for no change.
     */
    int rtl8xxxu_amrr_choose(rtl8xxxu_amrr *amrr, unsigned count);

    /** The registers rtwn_set_chan() changes for the width: their values read, then those to write. */
    typedef struct
    {
        uint8_t  bwopmode;    ///< R92C_BWOPMODE.
        uint8_t  rrsr2;       ///< R92C_RRSR's third byte, its subchannel of responses.
        uint32_t rfmod[2];    ///< R92C_FPGA0_RFMOD and R92C_FPGA1_RFMOD.
        uint32_t cck0;        ///< R92C_CCK0_SYSTEM, CCK's side band.
        uint32_t lstf;        ///< R92C_OFDM1_LSTF.
        uint32_t anaparam2;   ///< R92C_FPGA0_ANAPARAM2, but the RTL8188E's.
        uint32_t power_save;  ///< R92C_FPGA0_POWER_SAVE (0x818).
        uint32_t
            chnlbw[R92C_MAX_CHAINS];  ///< R92C_RF_CHNLBW of each receive chain: as read at start-up, then to write.
    } rtl8xxxu_bw_regs;

    /**
     * Sets @p regs for channel @p channel, as rtwn_set_chan() does: at 20 MHz, BWOPMODE's 20 MHz, the baseband's
     * 40 MHz off, the analog's 20 MHz but on the RTL8188E, and the RF's channel of 20 MHz; with @p bw40, at 40 MHz
     * on the channel between the primary and the secondary channel, above the primary with @p above: BWOPMODE's
     * 20 MHz off, the responses' subchannel, the baseband's 40 MHz, CCK's side band, the OFDM's, the analog's 20 MHz
     * off but on the RTL8188E, and the RF's channel without its 20 MHz bits. FreeBSD's rtwn tunes the RF to the channel
     * between, where OpenBSD's leaves an "XXX center freq!".
     */
    void rtl8xxxu_bw_set(rtl8xxxu_bw_regs *regs, uint32_t chip, unsigned chains, unsigned channel, bool bw40,
                         bool above);

    /** The TID of a QoS data frame, 0 for any other frame. */
    unsigned rtl8xxxu_tx_tid(const uint8_t *frame, size_t length);

    /** The access category of TID @p tid, RTL8XXXU_AC_*, as 802.11's user priorities map to them. */
    unsigned rtl8xxxu_tid_ac(unsigned tid);

    /**
     * Fills the RTL8XXXU_TX_DESCRIPTOR bytes at @p descriptor for a unicast data frame to the access point of @p link,
     * as urtwn_tx_fill_desc() and FreeBSD's r92c_fill_tx_desc() do: the BSS's MAC ID, the queue of its TID, the link's
     * rate adaptation mode, and its QoS or the chip's sequence numbers. With @p rate_index -1, the firmware's rate
     * adaptation chooses its rate (the RTL8188C and RTL8192C); else the frame goes at that rate, the short guard
     * interval for an MCS when the link has it, at 40 MHz on a link of 40 MHz, with the RTL8188E's report of it sent
     * when @p report. Returns RTL8XXXU_TX_DESCRIPTOR.
     */
    size_t rtl8xxxu_tx_link_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, uint32_t chip,
                                       const rtl8xxxu_link *link, int rate_index, bool report);

/// How a frame is protected (rtl8xxxu_tx_protection()), as net80211's IEEE80211_PROT_*.
#define RTL8XXXU_PROT_NONE    0
#define RTL8XXXU_PROT_CTSONLY 1  ///< A CTS to the station itself before the frame.
#define RTL8XXXU_PROT_RTSCTS  2  ///< An RTS, answered by the access point's CTS.

    /**
     * The protection of a data frame to the access point of @p link at rate index @p rate_index, -1 for the
     * firmware's rate, as FreeBSD's r92c_tx_get_protmode() chooses it, but by what the network tells where net80211
     * has a setting: an HT frame by RTS and CTS when the HT Operation's protection is nonmember or mixed, at 20 MHz
     * protection when the frame is of 40 MHz, and when the ERP element asks for protection; an OFDM frame by a CTS to
     * itself when the ERP element asks; a CCK frame never.
     */
    unsigned rtl8xxxu_tx_protection(const rtl8xxxu_link *link, int rate_index);

    /**
     * The rate index of the RTS or CTS that protects a frame at @p rate_index, as FreeBSD's r92c_tx_protection()
     * takes it: OFDM's 24 Mbit/s before the firmware's rate; before an MCS or an OFDM rate, the fastest of OFDM's 6,
     * 12 and 24 that is no faster, as net80211's control rates are. When the ERP element asks for protection, the
     * fastest basic CCK rate instead, which stations of 802.11b hear and FreeBSD does not send.
     */
    unsigned rtl8xxxu_tx_rts_rate(const rtl8xxxu_link *link, int rate_index);

    /**
     * Sets the protection of the frame of @p descriptor, filled by rtl8xxxu_tx_link_descriptor() for @p rate_index, as
     * FreeBSD's r92c_tx_protection() and r92c_fill_tx_desc_shpreamble() do: TXDW4's CTS2SELF or RTSEN, its RTS rate,
     * with the short preamble at a CCK rate but 1 Mbit/s when the link has it; the short preamble of a frame at such
     * a CCK rate of the driver's; and the checksum again.
     */
    void rtl8xxxu_tx_protect(uint8_t *descriptor, const rtl8xxxu_link *link, int rate_index);

#ifdef __cplusplus
}
#endif

#endif  // RTL8XXXU_H