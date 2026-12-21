// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2006, 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015-2016 Andriy Voskoboinyk <avos@FreeBSD.org>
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
 * @file ht.c
 * @brief RTL8XXXU.SYS: 802.11n and the rate adaptation, the parts that touch no device.
 *
 * Ported from OpenBSD's rtwn.c (1.63) and net80211's ieee80211_amrr.c (1.12), ISC license, and, for what OpenBSD's
 * rtwn does not do of 802.11n, from FreeBSD's rtwn (r92c_fw.c's r92c_send_ra_cmd() and r92c_init_ra(), if_rtwn.c's HT
 * capabilities), ISC license, by Damien Bergamini, Kevin Lo and Andriy Voskoboinyk: the device's HT capabilities, the
 * rate masks and the rate adaptation's mode that rtwn_ra_init() reckons from the access point's rates, with the MCS
 * both have after them as FreeBSD adds them, the firmware's commands as rtwn_fw_cmd() lays them out in its mailboxes,
 * MACID_CONFIG's, the average signal rtwn_update_avgrssi() keeps for the firmware, the EDCA registers'
 * rtwn_updateedca() values, and AMRR, which urtwn runs for the RTL8188E. Nothing here touches the device, so the
 * host's unit tests compile it.
 */

#include <string.h>

#include "rtl8xxxu.h"

/// 802.11n's rates of one stream in kbit/s, at 20 and 40 MHz, of the long and the short guard interval.
// clang-format off
static const uint32_t ht_kbps[2][2][8] = {
    {{ 6500, 13000, 19500, 26000, 39000,  52000,  58500,  65000},
     { 7200, 14400, 21700, 28900, 43300,  57800,  65000,  72200}},
    {{13500, 27000, 40500, 54000, 81000, 108000, 121500, 135000},
     {15000, 30000, 45000, 60000, 90000, 120000, 135000, 150000}},
};
// clang-format on

/// The legacy rates of the rate indexes 0 to 11, in kbit/s: CCK's, then OFDM's.
static const uint32_t legacy_kbps[12] = {1000, 2000, 5500, 11000, 6000, 9000, 12000, 18000, 24000, 36000, 48000, 54000};

uint32_t rtl8xxxu_rate_kbps(unsigned rate_index, bool bw40, bool short_gi)
{
    if(rate_index < RTL8XXXU_RATE_MCS0) return legacy_kbps[rate_index];

    unsigned mcs = rate_index - RTL8XXXU_RATE_MCS0;

    if(mcs > 15) return 0;

    return ht_kbps[bw40][short_gi][mcs % 8] * (mcs / 8 + 1);
}

void rtl8xxxu_ht_capabilities(uint32_t chip, uint16_t *capabilities, uint8_t *ampdu, uint8_t mcs[16])
{
    unsigned tx = rtl8xxxu_tx_chains(chip), rx = rtl8xxxu_rx_chains(chip);

    // FreeBSD's rtwn: every chain listens (SM power save off), the short guard interval at 20 and 40 MHz; 40 MHz, as
    // OpenBSD's rtwn declares it, with DSSS and CCK there (its IEEE80211_HTCAP_DSSSCCK40, 0x1000).
    *capabilities =
        DOS64_WIFI_HT_SMPS_OFF | DOS64_WIFI_HT_SHORT_GI_20 | DOS64_WIFI_HT_40MHZ | DOS64_WIFI_HT_SHORT_GI_40 | 0x1000;

    // A-MPDUs of 64 KiB with 16 microseconds between MPDUs, as FreeBSD's rtwn takes them: the chip hands each MPDU
    // on with a descriptor of its own, as urtwn_rxeof() walks them, and answers them with Block Acks itself.
    *ampdu = 0x03 | 0x07 << 2;

    // MCS 0 to 7 for each chain that receives; the streams it sends when they are fewer.
    memset(mcs, 0, 16);

    for(unsigned i = 0; i < rx && i < 2; i++) mcs[i] = 0xFF;

    mcs[12] = 0x01;

    if(tx != rx) mcs[12] |= (uint8_t)(0x02 | (tx - 1) << 2);
}

/** Inserts @p rate in @p ladder, kept from the slowest to the fastest at 20 MHz. */
static void ladder_add(rtl8xxxu_link *link, uint8_t rate)
{
    unsigned at = link->ladder_count;

    while(at > 0 && rtl8xxxu_rate_kbps(link->ladder[at - 1], false, false) > rtl8xxxu_rate_kbps(rate, false, false))
    {
        link->ladder[at] = link->ladder[at - 1];
        at--;
    }

    link->ladder[at] = rate;
    link->ladder_count++;
}

void rtl8xxxu_link_protection(rtl8xxxu_link *link, const dos64_wifi_peer *peer)
{
    bool    has_erp = peer->size >= offsetof(dos64_wifi_peer, erp) + sizeof(peer->erp);
    uint8_t erp     = has_erp && (peer->flags & DOS64_WIFI_PEER_ERP) ? peer->erp : 0;

    link->ht_protection  = link->ht ? peer->ht_operation[2] & 3 : 0;
    link->erp_protection = (erp & DOS64_WIFI_ERP_USE_PROTECTION) != 0;
    link->short_preamble = (peer->capabilities & 0x0020) && !(erp & DOS64_WIFI_ERP_BARKER);
}

bool rtl8xxxu_link_init(rtl8xxxu_link *link, uint32_t chip, const dos64_wifi_peer *peer)
{
    memset(link, 0, sizeof(*link));

    // rtwn_ra_init(): the legacy rates both have and the basic ones, by their rate index.
    for(unsigned i = 0; i < peer->rate_count && i < 16; i++)
    {
        int index = rtl8xxxu_tx_rate(peer->rates[i] & 0x7F);

        if((peer->rates[i] & 0x7F) == 0 || index < 0) continue;

        link->rates |= 1u << index;

        if(peer->rates[i] & 0x80) link->basic |= 1u << index;
    }

    // The MCS both have, after them, as FreeBSD's r92c_init_ra() adds them: those the access point receives of the
    // streams the chip sends.
    if(peer->flags & DOS64_WIFI_PEER_HT)
    {
        uint32_t mcs = (uint32_t)peer->ht.mcs[0] | (uint32_t)peer->ht.mcs[1] << 8;

        mcs &= rtl8xxxu_tx_chains(chip) > 1 ? 0xFFFFu : 0xFFu;
        link->rates |= mcs << RTL8XXXU_RATE_MCS0;
        link->ht = mcs != 0;

        // The least spacing of the frames of an A-MPDU sent to it: the A-MPDU Parameters' bits 2 to 4.
        link->density = (peer->ht.ampdu >> 2) & 7;
    }

    if(!link->rates) return false;

    for(unsigned i = 0; i < 32; i++)
    {
        if(link->rates & 1u << i) link->max_rate = (uint8_t)i;

        if(link->basic & 1u << i) link->max_basic = (uint8_t)i;
    }

    // The mode, by the fastest rate, as r92c_send_ra_cmd() chooses it.
    link->mode = link->ht ? R92C_RAID_11BGN : link->max_rate >= RTL8XXXU_RATE_OFDM6 ? R92C_RAID_11BG : R92C_RAID_11B;

    // rtwn_r88e_ra_init()'s workaround: with an access point of 802.11b's rates alone, 802.11b's mode.
    if((chip & RTL8XXXU_CHIP_88E) && link->mode != R92C_RAID_11B && link->max_rate <= RTL8XXXU_RATE_CCK11)
    {
        link->mode      = R92C_RAID_11B;
        link->force_11b = true;
    }

    // 40 MHz, when the layer joined on it (the peer's wide.width, when the kernel's peer has it): the secondary channel
    // above or below, the radio on the channel between.
    unsigned offset = peer->ht_operation[1] & 3;
    bool     wide   = peer->size >= offsetof(dos64_wifi_peer, wide) + sizeof(peer->wide) && peer->wide.width == 40;

    if(link->ht && wide && (offset == 1 || offset == 3))
    {
        link->bw40 = true;
        link->sco  = offset == 1 ? R92C_TXDW4_SCO_SCA : R92C_TXDW4_SCO_SCB;
    }

    // The short guard interval of the width used, when the access point takes it, as FreeBSD's r92c_init_ra().
    link->short_gi =
        link->ht && (peer->ht.capabilities & (link->bw40 ? DOS64_WIFI_HT_SHORT_GI_40 : DOS64_WIFI_HT_SHORT_GI_20));

    // Protection (D310): the HT Operation's HT Protection, the first two bits of its third byte, and the ERP
    // element's Use_Protection, when the kernel's peer has it. The short preamble when the access point has it in its
    // capabilities and the ERP element's Barker_Preamble_Mode does not tell of a station without it.
    rtl8xxxu_link_protection(link, peer);
    link->qos     = (peer->flags & DOS64_WIFI_PEER_QOS) != 0;
    link->slot    = peer->capabilities & 0x0400 ? 9 : 20;
    link->primary = peer->channel;
    link->center  = (uint8_t)(link->bw40 ? (link->sco == R92C_TXDW4_SCO_SCA ? peer->channel + 2 : peer->channel - 2)
                                         : peer->channel);

    // AMRR's rates: the MCS on an HT network, as FreeBSD's rate control takes them, else the legacy ones.
    uint32_t ladder = link->ht ? link->rates & ~0xFFFu : link->rates;

    for(unsigned i = 0; i < RTL8XXXU_RATE_COUNT; i++)
        if(ladder & 1u << i) ladder_add(link, (uint8_t)i);

    return true;
}

uint32_t rtl8xxxu_ra_mask(const rtl8xxxu_link *link, bool broadcast)
{
    // rtwn_r92c_ra_init(): the mode in the top 4 bits; the basic rates for group addressed frames.
    return (uint32_t)link->mode << 28 | (broadcast ? link->basic : link->rates);
}

void rtl8xxxu_macid_config(uint8_t macid, uint32_t mask, bool short_gi, uint8_t command[5])
{
    // struct r92c_fw_cmd_macid_cfg: the mask, little endian, then the MAC ID.
    command[0] = (uint8_t)mask;
    command[1] = (uint8_t)(mask >> 8);
    command[2] = (uint8_t)(mask >> 16);
    command[3] = (uint8_t)(mask >> 24);
    command[4] = (uint8_t)(macid | R92C_MACID_VALID | (short_gi ? R92C_MACID_SHORTGI : 0));
}

bool rtl8xxxu_h2c(uint8_t id, const uint8_t *message, unsigned length, uint32_t *box, uint16_t *ext)
{
    uint8_t cmd[6]   = {id, 0, 0, 0, 0, 0};
    bool    extended = length > 3;

    if(extended)
    {
        // The firmware takes an extended command as [id, byte 2, byte 3, byte 4] [byte 0, byte 1].
        cmd[0] |= R92C_CMD_FLAG_EXT;
        memcpy(cmd + 1, message + 2, length - 2);
        memcpy(cmd + 4, message, 2);
    }
    else
        memcpy(cmd + 1, message, length);

    *box = (uint32_t)cmd[0] | (uint32_t)cmd[1] << 8 | (uint32_t)cmd[2] << 16 | (uint32_t)cmd[3] << 24;
    *ext = (uint16_t)(cmd[4] | cmd[5] << 8);
    return extended;
}

int rtl8xxxu_avg_pwdb(uint32_t chip, unsigned rate, int rssi, int average)
{
    int pwdb;

    // The signal as a percentage.
    if(rssi <= -100 || rssi >= 20)
        pwdb = 0;
    else if(rssi >= 0)
        pwdb = 100;
    else
        pwdb = 100 + rssi;

    // CCK's gain is smaller than OFDM's and HT's.
    if(!(chip & RTL8XXXU_CHIP_88E) && rate <= RTL8XXXU_RATE_CCK11)
    {
        pwdb += 6;

        if(pwdb > 100) pwdb = 100;

        if(pwdb <= 14)
            pwdb -= 4;
        else if(pwdb <= 26)
            pwdb -= 8;
        else if(pwdb <= 34)
            pwdb -= 6;
        else if(pwdb <= 42)
            pwdb -= 2;
    }

    if(average < 0) return pwdb;

    return average < pwdb ? (average * 19 + pwdb) / 20 + 1 : (average * 19 + pwdb) / 20;
}

uint32_t rtl8xxxu_edca_param(const dos64_wifi_edca *edca, unsigned slot)
{
    // AIFS[AC] = AIFSN[AC] * aSlotTime + aSIFSTime.
    return SM(R92C_EDCA_PARAM_TXOP, (uint32_t)edca->txop) | SM(R92C_EDCA_PARAM_ECWMIN, (uint32_t)edca->ecw_min) |
           SM(R92C_EDCA_PARAM_ECWMAX, (uint32_t)edca->ecw_max) |
           SM(R92C_EDCA_PARAM_AIFS, (uint32_t)edca->aifsn * slot + 10);
}

uint8_t rtl8xxxu_acm(const dos64_wifi_edca edca[4])
{
    uint8_t acm = R92C_ACMHW_HWEN;

    if(edca[DOS64_WIFI_AC_BE].acm) acm |= R92C_ACMHW_BEQEN;

    if(edca[DOS64_WIFI_AC_VI].acm) acm |= R92C_ACMHW_VIQEN;

    if(edca[DOS64_WIFI_AC_VO].acm) acm |= R92C_ACMHW_VOQEN;

    return acm;
}

/// AMRR (ieee80211_amrr.c), with urtwn's thresholds.
#define AMRR_MIN_SUCCESS_THRESHOLD 1
#define AMRR_MAX_SUCCESS_THRESHOLD 10

void rtl8xxxu_amrr_init(rtl8xxxu_amrr *amrr)
{
    memset(amrr, 0, sizeof(*amrr));
    amrr->success_threshold = AMRR_MIN_SUCCESS_THRESHOLD;
}

unsigned rtl8xxxu_amrr_start(unsigned count, bool known, int dbm)
{
    if(!known || count == 0 || dbm < -70) return 0;

    return dbm >= -60 ? count - 1 : count / 2;
}

int rtl8xxxu_amrr_choose(rtl8xxxu_amrr *amrr, unsigned count)
{
    bool success = amrr->retrycnt < amrr->txcnt / 10;
    bool failure = amrr->retrycnt > amrr->txcnt / 3;
    bool enough  = amrr->txcnt > 10;
    int  change  = 0;

    if(success && enough)
    {
        amrr->success++;

        if(amrr->success >= amrr->success_threshold && amrr->rate + 1 < count)
        {
            amrr->recovery = true;
            amrr->success  = 0;
            amrr->rate++;
            change = 1;
        }
        else
            amrr->recovery = false;
    }
    else if(failure)
    {
        amrr->success = 0;

        if(amrr->rate > 0)
        {
            if(amrr->recovery)
            {
                amrr->success_threshold *= 2;

                if(amrr->success_threshold > AMRR_MAX_SUCCESS_THRESHOLD)
                    amrr->success_threshold = AMRR_MAX_SUCCESS_THRESHOLD;
            }
            else
                amrr->success_threshold = AMRR_MIN_SUCCESS_THRESHOLD;

            amrr->rate--;
            change = -1;
        }

        amrr->recovery = false;
    }

    if(enough || change) amrr->txcnt = amrr->retrycnt = 0;

    return change;
}

void rtl8xxxu_bw_set(rtl8xxxu_bw_regs *regs, uint32_t chip, unsigned chains, unsigned channel, bool bw40, bool above)
{
    bool r88e = (chip & RTL8XXXU_CHIP_88E) != 0;

    if(!bw40)
    {
        regs->bwopmode |= R92C_BWOPMODE_20MHZ;
        regs->rfmod[0] &= ~R92C_RFMOD_40MHZ;
        regs->rfmod[1] &= ~R92C_RFMOD_40MHZ;

        if(!r88e) regs->anaparam2 |= R92C_FPGA0_ANAPARAM2_CBW20;

        for(unsigned i = 0; i < chains && i < R92C_MAX_CHAINS; i++)
            regs->chnlbw[i] =
                (regs->chnlbw[i] & ~0xFFFu) | channel | (r88e ? R88E_RF_CHNLBW_BW20 : R92C_RF_CHNLBW_BW20);

        return;
    }

    regs->bwopmode &= (uint8_t)~R92C_BWOPMODE_20MHZ;
    regs->rrsr2 = (uint8_t)((regs->rrsr2 & ~0x6F) | (above ? 1 : 2) << 5);
    regs->rfmod[0] |= R92C_RFMOD_40MHZ;
    regs->rfmod[1] |= R92C_RFMOD_40MHZ;

    // CCK's side band, and the OFDM's.
    regs->cck0 = (regs->cck0 & ~0x00000010u) | (uint32_t)(above ? 0 : 1) << 4;
    regs->lstf = (regs->lstf & ~0x00000C00u) | (uint32_t)(above ? 1 : 2) << 10;

    if(!r88e) regs->anaparam2 &= ~R92C_FPGA0_ANAPARAM2_CBW20;

    regs->power_save = (regs->power_save & ~0x0C000000u) | (uint32_t)(above ? 2 : 1) << 26;

    for(unsigned i = 0; i < chains && i < R92C_MAX_CHAINS; i++) regs->chnlbw[i] = (regs->chnlbw[i] & ~0xFFFu) | channel;
}