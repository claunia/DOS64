// SPDX-License-Identifier: BSD-3-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2018-2019 Realtek Corporation.
 * Copyright (c) 2026 Natalia Portillo.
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
 * @file rtw88.h
 * @brief RTW88.SYS's logic that needs no device, which the host's unit tests compile: the chip's identification, its
 * EFUSE map and what it holds, the firmware's header, the power sequences, the configuration tables and their
 * conditions, the transmit power of each rate, the queues' pages and endpoints, the frames of a bulk IN transfer and
 * their signal, the descriptors of the management and data frames sent, and port 0's settings for a scan and a station.
 *
 * Ported from Linux's rtw88 (main.c, mac.c, mac80211.c, efuse.c, fw.c, phy.c, rx.c, tx.c, usb.c and rtw8821c.c, by
 * Realtek, "GPL-2.0 OR BSD-3-Clause", taken under BSD-3-Clause), for the RTL8821C on USB only.
 */

#ifndef RTW88_H
#define RTW88_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /// The chip, from REG_SYS_CFG1 (rtw_chip_parameter_setup()).
    typedef struct
    {
        uint8_t cut;       ///< Its version: 0 for the A cut.
        bool    mp_chip;   ///< A chip made in quantity; else a test chip.
        bool    two_path;  ///< Two RF paths (2T2R): not an RTL8821C, which has one.
    } rtw88_chip;

    /** Tells the chip from its SYS_CFG1 register, as rtw_chip_parameter_setup() does. */
    void rtw88_identify(uint32_t sys_cfg1, rtw88_chip *chip);

/// The EFUSE: 512 bytes, of which the last 96 are protected, and a logical map of 512 (rtw8821c_hw_spec).
#define RTW88_EFUSE_PHYSICAL 512
#define RTW88_EFUSE_PROTECT  96
#define RTW88_EFUSE_LOGICAL  512

    /**
     * Builds the logical map out of the physical EFUSE, as rtw_dump_logical_efuse_map() does: each header of one or two
     * bytes tells which block of 8 bytes its words go to, a bit for each word left out, until a header of 0xFF. What no
     * header gives stays 0xFF. Returns the bytes of the physical map used, or -1 when a block runs past the maps' ends.
     */
    int rtw88_efuse_logical(const uint8_t *physical, uint8_t *logical);

    /// The RTL8821C's EFUSE as the driver uses it (struct rtw8821c_efuse, rtw8821c_read_efuse()).
    typedef struct
    {
        uint16_t rtl_id;
        uint8_t  rfe_option;  ///< The board's front end: 0, 2, 4 and 6 are known.
        uint8_t  rf_board_option, crystal_cap, pa_type, lna_type_2g, lna_type_5g, channel_plan;
        uint8_t  country[2];
        uint8_t  bt_setting, regd, thermal_meter, swing_2g, swing_5g;
        uint8_t  pkg_type;     ///< 1 when rfe_option's bit 5 is set.
        bool     rfe_btg;      ///< The 2.4 GHz path goes by the BT switch.
        bool     share_ant;    ///< Wi-Fi and Bluetooth share the antenna.
        bool     btcoex;       ///< The board has Bluetooth.
        uint8_t  mac[6];       ///< The USB one, at 0x107.
        uint16_t vid, pid;     ///< Its USB IDs, at 0x100.
        uint8_t  cck_base[6];  ///< 2.4 GHz CCK base power index, by channel group, of path A.
        uint8_t  bw40_base_2g[5];
        int8_t   ofdm_diff_2g;  ///< OFDM's difference to the 1SS base, signed 4 bits.
        int8_t   bw20_diff_2g;  ///< One stream's MCS at 20 MHz: their difference to the 40 MHz base.
        uint8_t  bw40_base_5g[14];
        int8_t   ofdm_diff_5g;
        int8_t   bw20_diff_5g;
        int8_t   bw80_diff_5g;  ///< One stream's VHT-MCS at 80 MHz: their difference to the mean of two 40 MHz bases.
    } rtw88_efuse;

    /**
     * Takes what the driver uses out of the logical map, as rtw8821c_read_efuse() and rtw_chip_efuse_info_setup() do,
     * with their defaults for what was never written.
     */
    void rtw88_efuse_parse(const uint8_t *logical, rtw88_efuse *efuse);

    /** True for an RFE option rtw88 knows (rtw8821c_rfe_defs): 0, 2, 4 and 6. */
    bool rtw88_rfe_supported(uint8_t rfe_option);

    /** True when the board's AGC table for the BT switch is loaded too (RTW_DEF_RFE_EXT): RFE 2 and 4. */
    bool rtw88_rfe_agc_btg(uint8_t rfe_option);

/// The firmware's header (struct rtw_fw_hdr): 64 bytes, and 8 of checksum after each memory's image.
#define RTW88_FW_HEADER   64
#define RTW88_FW_CHECKSUM 8

    /** A firmware image of the RTL8821C's 3081 CPU: its header, and the images of its memories. */
    typedef struct
    {
        uint16_t       signature, version;
        uint8_t        subversion, subindex;
        uint32_t       feature;
        uint8_t        month, day, hour, minute;
        uint16_t       year;
        uint8_t        mem_usage;
        uint16_t       h2c_version;
        uint32_t       dmem_address, imem_address, emem_address;  ///< Without bit 31.
        const uint8_t *dmem, *imem, *emem;                        ///< emem NULL without one.
        uint32_t       dmem_size, imem_size, emem_size;           ///< With their checksum's 8 bytes.
    } rtw88_firmware;

    /** Reads a firmware file's header, as check_firmware_size() checks it: false when its sizes do not add up. */
    bool rtw88_firmware_parse(const uint8_t *data, size_t size, rtw88_firmware *firmware);

/// The power sequences (struct rtw_pwr_seq_cmd, rtw_pwr_seq_parser()).
#define RTW88_PWR_CMD_READ    0
#define RTW88_PWR_CMD_WRITE   1
#define RTW88_PWR_CMD_POLLING 2
#define RTW88_PWR_CMD_DELAY   3
#define RTW88_PWR_CMD_END     4

#define RTW88_PWR_ADDR_MAC  0
#define RTW88_PWR_ADDR_SDIO 3

#define RTW88_PWR_INTF_SDIO 0x01
#define RTW88_PWR_INTF_USB  0x02
#define RTW88_PWR_INTF_PCI  0x04
#define RTW88_PWR_INTF_ALL  0x0F
#define RTW88_PWR_CUT_ALL   0xFF

#define RTW88_PWR_DELAY_US 0
#define RTW88_PWR_DELAY_MS 1

    typedef struct
    {
        uint16_t offset;
        uint8_t  cut_mask, intf_mask;
        uint8_t  base, cmd;
        uint8_t  mask, value;
    } rtw88_pwr_cmd;

    /** What a power sequence does to the device: registers of 8 bits, and waits. */
    typedef struct
    {
        void *context;
        uint8_t (*read8)(void *context, uint16_t address);
        void (*write8)(void *context, uint16_t address, uint8_t value);
        void (*delay_us)(void *context, uint32_t us);
        /** A poll: true once (read8(address) & mask) == value, after the tries the driver gives it. */
        bool (*poll)(void *context, uint16_t address, uint8_t mask, uint8_t value);
    } rtw88_pwr_io;

    /**
     * Runs the commands of @p sequences, NULL-terminated, that are for USB and for the chip's @p cut, as
     * rtw_pwr_seq_parser() does. Returns -1 when all went, else the index in its sequence of the poll that timed out,
     * and its sequence in @p failed_sequence.
     */
    int rtw88_pwr_run(const rtw88_pwr_cmd *const *sequences, uint8_t cut, const rtw88_pwr_io *io,
                      unsigned *failed_sequence);

    /// The configuration tables' conditions (struct rtw_phy_cond, rtw_phy_setup_phy_cond()).

    /** The driver's own condition word: its cut (15 for A), package (15 when 0), USB, and RFE option. */
    uint32_t rtw88_phy_condition(uint8_t cut, uint8_t pkg_type, uint8_t rfe_option);

    typedef void (*rtw88_table_writer)(void *context, uint32_t address, uint32_t data);

    /**
     * Walks a table of address and data pairs, as rtw_parse_tbl_phy_cond() does: pairs whose first word has bit 31 set
     * open a branch (if, else-if, else, end-if), bit 30 tells its condition was given, and the pairs between them are
     * written only for the branch whose condition matches @p condition. Returns the pairs written.
     */
    unsigned rtw88_table_walk(const uint32_t *table, size_t words, uint32_t condition, rtw88_table_writer write,
                              void *context);

/// The rates of the descriptors (enum rtw_rate_index).
#define RTW88_RATE_1M          0x00
#define RTW88_RATE_11M         0x03
#define RTW88_RATE_6M          0x04
#define RTW88_RATE_54M         0x0B
#define RTW88_RATE_MCS0        0x0C
#define RTW88_RATE_MCS7        0x13
#define RTW88_RATE_VHT1SS_MCS0 0x2C
#define RTW88_RATE_VHT1SS_MCS9 0x35
#define RTW88_RATE_MAX         0x54  ///< DESC_RATE_MAX.

/// The channel's widths (enum rtw_bandwidth).
#define RTW88_BW_20 0
#define RTW88_BW_40 1
#define RTW88_BW_80 2

/// The highest transmit power index (rtw8821c_hw_spec.max_power_index).
#define RTW88_POWER_MAX 0x3F

    /** The channel group of the EFUSE's power for @p channel and @p rate (rtw_get_channel_group()). */
    uint8_t rtw88_channel_group(uint8_t channel, uint8_t rate);

    /**
     * The transmit power index of path A for @p rate on @p channel, a CCK or OFDM rate, at 20 MHz: the EFUSE's base
     * for its group, with OFDM's difference, as rtw_phy_get_2g_tx_power_index() and rtw_phy_get_5g_tx_power_index()
     * reckon it, at most RTW88_POWER_MAX. The power by rate and the regulatory limits are not added: they only lower
     * it or raise the lower rates.
     */
    uint8_t rtw88_tx_power_index(const rtw88_efuse *efuse, uint8_t channel, uint8_t rate);

    /**
     * The same for any rate of one stream, CCK, OFDM, HT MCS 0 to 7 and VHT-MCS 0 to 9 of one stream, at the width
     * @p bw (RTW88_BW_*) of the channel centred on @p channel: an MCS has the 20 MHz difference at 20 MHz, the 40 MHz
     * base at 40, and at 80 the mean of the 40 MHz bases of its group and the next, with the 80 MHz difference.
     */
    uint8_t rtw88_tx_power_index_bw(const rtw88_efuse *efuse, uint8_t channel, uint8_t rate, unsigned bw);

    /** The settings of a channel's width, as rtw8821c_set_channel() and rtw_set_channel_mac() write them. */
    typedef struct
    {
        uint8_t  primary_index;  ///< Where the primary 20 MHz is (RTW_SC_*): 0 at 20 MHz, 1 upper, 2 lower, 3, 4.
        uint8_t  data_sc;        ///< REG_DATA_SC: the 20 and 40 MHz sub-channels of the frames sent.
        uint32_t rfmod;          ///< REG_WMAC_TRXPTCL_CTL's BIT_RFMOD bits.
        uint32_t adcclk_keep;    ///< REG_ADCCLK's bits kept,
        uint32_t adcclk_set;     ///< and those set.
        int8_t   rxsb;           ///< REG_RXSB's bit 4: 1 set, 0 cleared, -1 left (40 MHz only).
        uint32_t rf18_bw;        ///< RF 18's width bits.
        uint8_t  acbbrxfir, txdfir,
            chfir;  ///< The RX DFIR: REG_ACBBRXFIR's bits 28-29, REG_TXDFIR's 31, REG_CHFIR's 31.
    } rtw88_channel_width;

    /**
     * The settings of the channel of primary channel @p primary centred on @p center at width @p bw, as rtw88's
     * rtw_update_channel() finds the primary's place and rtw8821c's set_channel_bb(), set_channel_rf() and
     * set_channel_rxdfir() and rtw_set_channel_mac() write them.
     */
    void rtw88_channel_width_settings(uint8_t primary, uint8_t center, unsigned bw, rtw88_channel_width *w);

/// The queues' DMA mappings (enum rtw_dma_mapping), and the descriptors' queue selection (TX_DESC_QSEL_*).
#define RTW88_DMA_EXTRA  0
#define RTW88_DMA_LOW    1
#define RTW88_DMA_NORMAL 2
#define RTW88_DMA_HIGH   3

#define RTW88_QSEL_BEACON 16
#define RTW88_QSEL_HIGH   17
#define RTW88_QSEL_MGMT   18
#define RTW88_QSEL_H2C    19

    /** The DMA mapping of each queue for a device of @p bulk_out endpoints (struct rtw_rqpn, rqpn_table_8821c). */
    typedef struct
    {
        uint8_t vo, vi, be, bk, mg, hi;
    } rtw88_rqpn;

    /** The TX pages of each queue (struct rtw_page_table, page_table_8821c). */
    typedef struct
    {
        uint16_t hq, nq, lq, exq, gapq;
    } rtw88_page_table;

    /** The tables' entries for @p bulk_out endpoints, 2 to 4 on USB: false for another number. */
    bool rtw88_queues(unsigned bulk_out, rtw88_rqpn *rqpn, rtw88_page_table *pages);

    /** The bulk OUT endpoint's index, from 0, of queue selection @p qsel (rtw_usb_parse()): -1 for none. */
    int rtw88_qsel_endpoint(const rtw88_rqpn *rqpn, unsigned qsel);

    /** The TX FIFO's pages (rtw_set_trx_fifo_info()), for the 3081 CPU's chips. */
    typedef struct
    {
        uint16_t txff_pages, reserved_pages, acq_pages, boundary;
        uint16_t h2c_info, h2c_static, h2cq, cpu_instruction, fw_txbuf, csi_buf, driver;
    } rtw88_fifo;

    /** Lays the RTL8821C's TX FIFO out: false when the reserved pages do not fit. */
    bool rtw88_fifo_layout(rtw88_fifo *fifo);

    /// Receiving (rx.c): the descriptor before each frame of a bulk IN transfer, and the PHY status after it.
#define RTW88_RX_DESCRIPTOR 24
#define RTW88_FCS           4

    /** A frame received, as its descriptor and PHY status tell it. */
    typedef struct
    {
        const uint8_t *frame;   ///< The 802.11 frame, from its frame control field, without its FCS.
        uint32_t       length;  ///< Its bytes.
        uint8_t        rate;    ///< RTW88_RATE_*.
        uint8_t        bw;      ///< RTW88_BW_*: the width of the frame received.
        bool           signal_known;
        int8_t         signal;     ///< dBm, when the PHY status came with the frame.
        uint8_t        enc_type;   ///< The security engine's cipher for the frame: 0 for none.
        bool           swdec;      ///< Left for the host to decrypt.
        bool           decrypted;  ///< Decrypted by the chip, as rtw_rx_query_rx_desc() tells: never with no key.
        bool           icv_error;  ///< The chip found its ICV wrong, which it can only do with a key.
    } rtw88_rx_frame;

    /** What rtw88_rx_transfer() saw. */
    typedef struct
    {
        uint32_t transfers;   ///< Bulk IN transfers.
        uint32_t frames;      ///< Frames handed on.
        uint32_t c2h;         ///< The firmware's reports, which are not frames.
        uint32_t crc_errors;  ///< Frames dropped for a bad FCS.
        uint32_t icv_errors;  ///< Frames with a bad ICV, handed on as rtw88 does.
        uint32_t decrypted;   ///< Frames the chip decrypted.
        uint32_t invalid;     ///< Descriptors rtw_rx_query_rx_desc() would refuse.
        uint32_t truncated;   ///< Frames running past their transfer's end.
    } rtw88_rx_stats;

    typedef void (*rtw88_rx_handler)(void *context, const rtw88_rx_frame *frame);

    /** The firmware's report @p c2h, of @p length bytes: its ID, its sequence number, and its payload. */
    typedef void (*rtw88_c2h_handler)(void *context, const uint8_t *c2h, uint32_t length);

    /**
     * Takes the frames out of a bulk IN transfer, as rtw_usb_rx_handler() and rtw_rx_query_rx_desc() do: each a
     * 24-byte descriptor, the PHY status of 32 bytes when there is one, a shift, and the frame with its FCS, the next
     * one 8 bytes aligned. Frames with a bad FCS are dropped; each other one goes to @p handler without its FCS, as it
     * was received, protected frames with their security header and MIC: rtw88 drops none for its ICV either.
     * @p rfe_option chooses the CCK frames' LNA table. Returns the frames handed on.
     */
    unsigned rtw88_rx_transfer(const uint8_t *data, uint32_t length, uint8_t rfe_option, rtw88_rx_handler handler,
                               void *context, rtw88_rx_stats *stats);

    /** The same, with the firmware's reports to @p c2h, as rtw_usb_rx_handler() gives them to
     * rtw_fw_c2h_cmd_rx_irqsafe(). */
    unsigned rtw88_rx_transfer_c2h(const uint8_t *data, uint32_t length, uint8_t rfe_option, rtw88_rx_handler handler,
                                   rtw88_c2h_handler c2h, void *context, rtw88_rx_stats *stats);

    /**
     * The signal of a frame in dBm from its PHY status, as the RTL8821C's query_phy_status() reckons it: page 0 for
     * CCK, from the LNA and VGA's gains, page 1 for OFDM, from its power. false for another page.
     */
    bool rtw88_rx_signal(const uint8_t *phy_status, uint8_t rfe_option, int8_t *signal);

    /**
     * The transfers received and not yet taken apart: a ring of bytes, each transfer after its length, so that it
     * holds as many as fit, hundreds of one frame each, where a transfer's whole room for each held 8. The interrupt
     * puts, deferred work takes: one of each, without a lock. DOS64's, as RTL8XXXU.SYS's (D309).
     */
    typedef struct
    {
        uint8_t          *data;
        uint32_t          size;  ///< Its bytes, a multiple of 4.
        volatile uint32_t head;  ///< Where the next transfer is put,
        volatile uint32_t tail;  ///< and where the oldest one is: equal when it is empty.
    } rtw88_ring;

    /** Sets a ring up on the @p size bytes at @p data, cut to a multiple of 4. */
    void rtw88_ring_init(rtw88_ring *ring, uint8_t *data, uint32_t size);

    /** Puts a transfer of @p length bytes in the ring, in one piece: false when it has no room for it. */
    bool rtw88_ring_put(rtw88_ring *ring, const uint8_t *data, uint32_t length);

    /** The oldest transfer of the ring and its @p length, left in it; NULL when the ring is empty. */
    const uint8_t *rtw88_ring_peek(rtw88_ring *ring, uint32_t *length);

    /** Takes the oldest transfer, which rtw88_ring_peek() gave, out of the ring. */
    void rtw88_ring_drop(rtw88_ring *ring);

/// Transmitting (tx.c): the descriptor before each frame, in the same bulk OUT transfer.
#define RTW88_TX_DESCRIPTOR 48  ///< rtw8821c_hw_spec.tx_pkt_desc_sz.

    /**
     * The descriptor's rate for @p rate in 500 kbit/s: 0 leaves it to the band, CCK's 1 Mbit/s at 2.4 GHz and OFDM's
     * 6 Mbit/s at 5 GHz, as rtw_tx_pkt_info_update_rate() chooses. -1 for a rate the chip does not send a management
     * frame at, CCK's at 5 GHz among them.
     */
    int rtw88_tx_rate(unsigned rate, bool five_ghz);

    /**
     * Fills the RTW88_TX_DESCRIPTOR bytes at @p descriptor for a management frame of @p length bytes at the
     * descriptor's rate @p rate, as rtw_tx_mgmt_pkt_info_update() and rtw_tx_fill_tx_desc() do: the management queue,
     * the band's rate table, the rate used as given and not lowered, the chip's sequence numbers, and the descriptor's
     * checksum, the transfer holding one frame. Returns RTW88_TX_DESCRIPTOR.
     */
    size_t rtw88_tx_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate, bool five_ghz);

    /** True for a data frame, which rtw88_tx_data_descriptor() describes; any other goes as a management frame. */
    bool rtw88_tx_is_data(const uint8_t *frame, size_t length);

    /**
     * The queue selection of a data frame, its TID (TX_DESC_QSEL_TID0 to 7), as rtw_usb_tx_queue_mapping_to_qsel()
     * takes it from the frame's priority: the QoS Control field's TID, 0 for a frame without one, of best effort.
     */
    unsigned rtw88_tx_data_qsel(const uint8_t *frame, size_t length);

    /**
     * Fills the RTW88_TX_DESCRIPTOR bytes at @p descriptor for a data frame of @p length bytes at the descriptor's
     * rate @p rate, as rtw_tx_data_pkt_info_update() with a fixed rate and rtw_tx_fill_tx_desc() do: the queue of its
     * TID, MAC ID 0, 802.11b and g's rate table at 2.4 GHz and g's at 5 GHz, the rate used as given, without falling
     * back, no security type, which rtw88_tx_encrypt() sets for a frame the chip encrypts, the chip's sequence
     * numbers, or the layer's for a QoS data frame, the transfer holding one frame. Returns RTW88_TX_DESCRIPTOR.
     */
    size_t rtw88_tx_data_descriptor(uint8_t *descriptor, const uint8_t *frame, size_t length, unsigned rate,
                                    bool five_ghz);

    /** How a data frame goes by the firmware's rate adaptation (rtw_tx_data_pkt_info_update() for a station). */
    typedef struct
    {
        uint8_t mac_id;   ///< The access point's MAC ID, 0.
        uint8_t rate_id;  ///< The RA's rate table (RTW_RATEID_*).
        uint8_t rate;     ///< The rate it starts from, the highest both have (RTW88_RATE_*).
        uint8_t bw;       ///< RTW88_BW_*.
        bool    stbc, ldpc;
    } rtw88_tx_rc;

    /**
     * Fills the RTW88_TX_DESCRIPTOR bytes at @p descriptor for a data frame to the access point at the firmware's
     * rate adaptation, as rtw_tx_data_pkt_info_update() and rtw_tx_fill_tx_desc() do for a station: the queue of its
     * TID, the MAC ID and rate table of the RA, the highest rate as the one to start from, without USE_RATE, falling
     * back as the RA does, the channel's width, and the sequence number: the layer's for a QoS data frame, its TID's,
     * as rtw88 sends mac80211's, the chip's for one without QoS. Returns RTW88_TX_DESCRIPTOR.
     */
    size_t rtw88_tx_data_descriptor_rc(uint8_t *descriptor, const uint8_t *frame, size_t length, const rtw88_tx_rc *rc);

    /**
     * The descriptor's MAX_AGG_NUM, in units of two frames, for an access point of A-MPDU parameters @p ampdu (its HT
     * capabilities') in a Block Ack session of @p window frames: get_tx_ampdu_factor()'s, 3, 7, 15 or 31 by the
     * exponent of its longest A-MPDU, and half the window at most.
     */
    unsigned rtw88_tx_max_agg(uint8_t ampdu, unsigned window);

    /**
     * Has the chip send the QoS data frame of @p descriptor, already filled, in an A-MPDU with those waiting in its
     * queue, as rtw_tx_data_pkt_info_update() does a frame mac80211 marks IEEE80211_TX_CTL_AMPDU: AGG_EN, the least
     * spacing of the access point's A-MPDU parameters @p ampdu, and @p max_agg.
     */
    void rtw88_tx_aggregate(uint8_t *descriptor, uint8_t ampdu, unsigned max_agg);

    /** Whether a data frame carries EAPOL, a handshake's, which goes outside A-MPDUs. */
    bool rtw88_tx_is_eapol(const uint8_t *frame, size_t length);

    /**
     * Fills the descriptor of an H2C packet of @p size bytes, as rtw_usb_write_data_h2c() does: the H2C queue, no
     * offset, and the checksum. Returns RTW88_TX_DESCRIPTOR.
     */
    size_t rtw88_tx_h2c_descriptor(uint8_t *descriptor, size_t size);

    /**
     * Fills the descriptor of @p size bytes for the reserved pages, as rtw_usb_write_data_rsvd_page() does: the
     * beacon queue, the last segment, and the checksum. Returns RTW88_TX_DESCRIPTOR.
     */
    size_t rtw88_tx_reserved_descriptor(uint8_t *descriptor, size_t size);

    /** Reckons the descriptor's checksum, as fill_txdesc_checksum_common() does over its first 32 bytes. */
    void rtw88_tx_checksum(uint8_t *descriptor);

    /**
     * Has the chip encrypt the frame of @p descriptor, filled by rtw88_tx_data_descriptor(), with the CCMP key of the
     * CAM, as rtw_tx_pkt_info_update_sec() does for a frame of a CCMP key the chip has: the security type 3 in the
     * descriptor's second word, and the checksum again. The frame comes with its CCMP header, its packet number set,
     * and the chip adds its MIC, which the descriptor's size does not count.
     */
    void rtw88_tx_encrypt(uint8_t *descriptor);

    /// The security engine (sec.c): the CAM's entries and its configuration, as rtw88's sec.c writes them, with the
    /// default key search: group keys in entries 0 to 3 by their key ID, the pairwise key in the first free from 4.
#define RTW88_SEC_CAM_ENTRIES  32  ///< rtwdev->sec.total_cam_num.
#define RTW88_SEC_DEFAULT_KEYS 4   ///< RTW_SEC_DEFAULT_KEY_NUM.
#define RTW88_SEC_CAM_WRITES   16  ///< The eight words of an entry, each a write of the content and one of the command.

    /** A register write: its address and its 32-bit value. */
    typedef struct
    {
        uint16_t address;
        uint32_t value;
    } rtw88_reg_write;

    /**
     * The CAM entry of a key, as rtw_ops_set_key() chooses it: a group key's ID, 0 to 3; for the pairwise key, the
     * entry it has, @p pairwise_entry, else the first after the group keys' free in @p cam_map, as
     * rtw_sec_get_free_cam() finds it. -1 for none.
     */
    int rtw88_sec_cam_entry(bool group, uint8_t index, int pairwise_entry, uint32_t cam_map);

    /**
     * The register writes of rtw_sec_write_cam() for the CCMP key @p key of key ID @p index in CAM entry @p entry: for
     * each of its eight words, from the last to the first, which makes the entry valid, the content in
     * RTW_SEC_WRITE_REG and the write's command in RTW_SEC_CMD_REG, polling. The first word has the key ID, AES (4),
     * the group bit, the valid bit and @p address's first two bytes, the access point's for the pairwise key and all
     * 0xFF for a group key; the second its last four; then the key's four words. Returns RTW88_SEC_CAM_WRITES.
     */
    unsigned rtw88_sec_cam_write(unsigned entry, bool group, uint8_t index, const uint8_t address[6],
                                 const uint8_t key[16], rtw88_reg_write writes[RTW88_SEC_CAM_WRITES]);

    /** The register writes of rtw_sec_clear_cam(): entry @p entry's first word, 0, which makes it invalid. */
    unsigned rtw88_sec_cam_clear(unsigned entry, rtw88_reg_write writes[2]);

    /**
     * RTW_SEC_CONFIG as rtw_sec_enable_sec_engine() sets it from @p config: encryption and decryption, and the default
     * keys for unicast and group frames both ways. The engine's own bit is REG_CR's BIT_MAC_SEC_EN.
     */
    uint16_t rtw88_sec_config(uint16_t config);

/// What becomes of a frame received with keys in the CAM (rtw88_rx_security()).
#define RTW88_RX_AS_IS     0  ///< Handed on as received: in the clear, or for the 802.11 layer to decrypt.
#define RTW88_RX_DECRYPTED 1  ///< Decrypted by the chip: handed on without its MIC, its CCMP header kept.
#define RTW88_RX_DROP      2  ///< Of a key the chip has, which it did not decrypt, or whose MIC was wrong.

    /**
     * Tells what becomes of a frame received, by its descriptor's flags as rtw_rx_query_rx_desc() reads them and by
     * the keys in the CAM: the pairwise key's ID @p pairwise_index (-1 for none) for a frame to the station, @p
     * group_keys's bit of its key ID for one to a group. A protected data frame of a key the chip has, its Extended IV
     * set, is the chip's: decrypted, it goes without the MIC's 8 bytes the receive configuration's APP_MIC keeps;
     * with SWDEC, or a wrong ICV, it is dropped; a unicast one of another key ID too, so that a group key cannot pass
     * for the pairwise key. Other frames go as they came, management frames for the layer's CCMP, but for one the chip
     * decrypted all the same, which the layer could not tell from one it did not: dropped.
     */
    unsigned rtw88_rx_security(const rtw88_rx_frame *frame, int pairwise_index, uint8_t group_keys);

    /// Port 0's settings (port.c): for a scan, and for a station of the network joined.
    typedef struct
    {
        uint32_t rcr;                              ///< REG_RCR.
        uint16_t rxfltmap0, rxfltmap1, rxfltmap2;  ///< Management, control and data frames' subtypes taken.
        uint8_t  net_type;                         ///< In REG_CR's bits 16 and 17: 0 without a link, 2 a station's.
        uint8_t  bcn_ctrl;                         ///< REG_BCN_CTRL.
    } rtw88_port;

    /**
     * A scan's settings from the receive configuration @p rcr, as rtw_ops_configure_filter() makes them with
     * FIF_OTHER_BSS, FIF_BCN_PRBRESP_PROMISC and FIF_CONTROL: every frame of any network, and no link.
     */
    void rtw88_port_scan(uint32_t rcr, rtw88_port *port);

    /**
     * A station's settings from the receive configuration @p rcr, as rtw_ops_configure_filter() makes them without
     * those flags, and rtw_vif_assoc_changed() and rtw_ops_add_interface() for a station linked: the beacons and data
     * frames of the BSSID only, every management and data subtype, the control frames rtw8821c_mac_init() takes, an
     * infrastructure network, and the TSF following the access point's beacons.
     */
    void rtw88_port_station(uint32_t rcr, rtw88_port *port);

    /**
     * The EDCA parameters of each access category for a station of a network without QoS, as __rtw_conf_tx() writes
     * mac80211's defaults: AIFSN 2 in microseconds with the short slot, CWmin 15, CWmax 1023, no TXOP limit.
     */
    uint32_t rtw88_edca_noqos(bool five_ghz);

    /**
     * An access category's EDCA register, as __rtw_conf_tx() writes the network's parameters: the TXOP limit in units
     * of 32 microseconds, ECWmax and ECWmin, and AIFS, @p aifsn slots of 9 microseconds, or 20 without the short slot,
     * after SIFS, 16 microseconds at 5 GHz and 10 at 2.4.
     */
    uint32_t rtw88_edca(uint8_t aifsn, uint8_t ecw_min, uint8_t ecw_max, uint16_t txop, bool five_ghz, bool short_slot);

#ifdef __cplusplus
}
#endif

#endif  // RTW88_H