// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2014 Kevin Lo <kevlo@FreeBSD.org>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
 * Copyright (c) 2016 Nathanial Sloss <nathanialsloss@yahoo.com.au>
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
 * @file rom.c
 * @brief RTL8XXXU.SYS: the chip's identification, its EFUSE ROM, its firmware's file and header, its transmit power.
 *
 * Ported from OpenBSD's rtwn.c (1.63) and if_urtwn.c (1.115), ISC license: rtwn_read_chipid(), rtwn_efuse_read()'s
 * decoding with its extended headers, rtwn_r92c_read_rom()'s and rtwn_r88e_read_rom()'s fields,
 * urtwn_load_firmware()'s choice of file, rtwn_load_firmware()'s header, rtwn_r92c_get_txpower() and
 * rtwn_r88e_get_txpower(), for the RTL8188C, RTL8192C and RTL8188E. Nothing here touches the device, so the host's
 * unit tests compile it.
 */

#include <string.h>

#include "rtl8xxxu.h"
#include "tables.h"

bool rtl8xxxu_identify(uint32_t usb_chip, uint32_t sys_cfg, uint32_t hpon_fsm, uint32_t *chip, uint8_t *cut)
{
    // The RTL8188E is told by its USB IDs: OpenBSD reads none of its registers to tell it.
    if(usb_chip & RTL8XXXU_CHIP_88E)
    {
        *chip = RTL8XXXU_CHIP_88E;
        *cut  = (uint8_t)MS(sys_cfg, R92C_SYS_CFG_CHIP_VER_RTL);
        return true;
    }

    // A test chip is not supported.
    if(sys_cfg & R92C_SYS_CFG_TRP_VAUX_EN) return false;

    uint32_t c = 0;

    if(sys_cfg & R92C_SYS_CFG_TYPE_92C)
    {
        c = RTL8XXXU_CHIP_92C;

        // An RTL8192C bonded with one transmit chain.
        if(MS(hpon_fsm, R92C_HPON_FSM_CHIP_BONDING_ID) == R92C_HPON_FSM_CHIP_BONDING_ID_92C_1T2R)
            c |= RTL8XXXU_CHIP_92C_1T2R;
    }
    else
        c = RTL8XXXU_CHIP_88C;

    if(sys_cfg & R92C_SYS_CFG_VENDOR_UMC)
    {
        c |= RTL8XXXU_CHIP_UMC;

        if(MS(sys_cfg, R92C_SYS_CFG_CHIP_VER_RTL) == 0) c |= RTL8XXXU_CHIP_UMC_A_CUT;
    }

    *chip = c;
    *cut  = (uint8_t)MS(sys_cfg, R92C_SYS_CFG_CHIP_VER_RTL);
    return true;
}

unsigned rtl8xxxu_tx_chains(uint32_t chip)
{
    if(!(chip & RTL8XXXU_CHIP_92C)) return 1;

    return chip & RTL8XXXU_CHIP_92C_1T2R ? 1 : 2;
}

unsigned rtl8xxxu_rx_chains(uint32_t chip) { return chip & RTL8XXXU_CHIP_92C ? 2 : 1; }

const char *rtl8xxxu_chip_name(uint32_t chip, uint8_t board_type)
{
    if(chip & RTL8XXXU_CHIP_92C) return "8192CU";
    if(chip & RTL8XXXU_CHIP_88E) return "8188EU";
    if(board_type == R92C_BOARD_TYPE_HIGHPA) return "8188RU";
    if(board_type == R92C_BOARD_TYPE_MINICARD) return "8188CE-VAU";

    return "8188CUS";
}

unsigned rtl8xxxu_efuse_decode(rtl8xxxu_efuse_reader read, void *context, uint8_t *rom, size_t size,
                               unsigned efuse_size, bool extended)
{
    uint16_t address = 0;

    memset(rom, 0xFF, size);

    // The RTL8188C and RTL8192C have no extended headers; the RTL8188E has.
    while(address < efuse_size)
    {
        uint8_t header = read(context, address);

        if(header == 0xFF) break;

        address++;

        unsigned offset;

        if(extended && (header & 0x1F) == 0x0F)
        {
            // An extended header: the block's low 3 bits here, the rest and the pairs' mask in the next byte.
            unsigned low = (header & 0xE0) >> 5;

            header = read(context, address++);

            // A block of no pair.
            if((header & 0x0F) == 0x0F) continue;

            offset = ((header & 0xF0u) >> 1) | low;
        }
        else
            offset = header >> 4;

        uint8_t mask = header & 0x0F;

        for(unsigned i = 0; i < 4; i++)
        {
            if(mask & (1U << i)) continue;

            size_t at = offset * 8 + i * 2;

            uint8_t low  = read(context, address++);
            uint8_t high = read(context, address++);

            if(at + 1 < size)
            {
                rom[at]     = low;
                rom[at + 1] = high;
            }
        }
    }

    return address;
}

uint8_t rtl8xxxu_board_type(const struct r92c_rom *rom) { return (uint8_t)MS(rom->rf_opt1, R92C_ROM_RF1_BOARD_TYPE); }

uint8_t rtl8xxxu_regulatory(const struct r92c_rom *rom) { return (uint8_t)MS(rom->rf_opt1, R92C_ROM_RF1_REGULATORY); }

uint8_t rtl8xxxu_r88e_regulatory(const struct r88e_rom *rom)
{ return (uint8_t)MS(rom->rf_board_opt, R92C_ROM_RF1_REGULATORY); }

const char rtl8xxxu_firmware_fallback[] = "FIRMWARE\\rtlwifi\\rtl8192cufw_TMSC.bin";

const char *rtl8xxxu_firmware_file(uint32_t chip, uint8_t cut)
{
    // The RTL8188E's, for each of its cuts.
    if(chip & RTL8XXXU_CHIP_88E) return "FIRMWARE\\rtlwifi\\rtl8188eufw.bin";

    // OpenBSD gives UMC's A cut of the RTL8188C its own firmware, and every other chip TSMC's.
    if((chip & (RTL8XXXU_CHIP_UMC_A_CUT | RTL8XXXU_CHIP_92C)) == RTL8XXXU_CHIP_UMC_A_CUT)
        return "FIRMWARE\\rtlwifi\\rtl8192cufw_A.bin";

    // linux-firmware's WHENCE has a file for UMC's B cut too.
    if(chip & RTL8XXXU_CHIP_UMC && cut == 1) return "FIRMWARE\\rtlwifi\\rtl8192cufw_B.bin";

    return rtl8xxxu_firmware_fallback;
}

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

bool rtl8xxxu_firmware_parse(const uint8_t *data, size_t size, rtl8xxxu_firmware *firmware)
{
    memset(firmware, 0, sizeof(*firmware));

    if(size < sizeof(struct r92c_fw_hdr)) return false;

    uint16_t signature = le16(data) >> 4;

    firmware->code   = data;
    firmware->length = size;

    // A valid header is skipped: the signatures OpenBSD knows, of the RTL8723A, 8188C, 8188E, 8188F, 8192C and 8192E.
    if(signature == 0x230 || signature == 0x88C || signature == 0x88E || signature == 0x88F || signature == 0x92C ||
       signature == 0x92E)
    {
        firmware->header     = true;
        firmware->signature  = le16(data);
        firmware->version    = le16(data + 4);
        firmware->subversion = le16(data + 6);
        firmware->month      = data[8];
        firmware->date       = data[9];
        firmware->hour       = data[10];
        firmware->minute     = data[11];
        firmware->code       = data + sizeof(struct r92c_fw_hdr);
        firmware->length     = size - sizeof(struct r92c_fw_hdr);
    }

    return firmware->length > 0;
}

void rtl8xxxu_tx_power(const struct r92c_rom *rom, uint32_t chip, uint8_t board_type, uint8_t regulatory,
                       unsigned chain, unsigned channel, bool bw40, uint16_t power[RTL8XXXU_POWER_COUNT])
{
    const rtl8xxxu_txpwr *base;
    unsigned              group;
    uint16_t              cckpow, ofdmpow, htpow, diff;

    // The channel's group.
    if(channel <= 3)
        group = 0;
    else if(channel <= 9)
        group = 1;
    else
        group = 2;

    // The original transmit power, by the board's type and the RF chain.
    if(!(chip & RTL8XXXU_CHIP_92C) && board_type == R92C_BOARD_TYPE_HIGHPA)
        base = &rtl8188ru_txagc[0];
    else
        base = &rtl8192cu_txagc[chain < 2 ? chain : 0];

    memset(power, 0, RTL8XXXU_POWER_COUNT * sizeof(power[0]));

    if(regulatory == 0)
        for(unsigned ridx = 0; ridx <= RTL8XXXU_RATE_CCK11; ridx++) power[ridx] = base->pwr[0][ridx];

    for(unsigned ridx = RTL8XXXU_RATE_OFDM6; ridx < RTL8XXXU_POWER_COUNT; ridx++)
    {
        if(regulatory == 3)
        {
            power[ridx] = base->pwr[0][ridx];

            // The vendor's limits, at 20 or 40 MHz.
            uint16_t max = ((bw40 ? rom->ht40_max_pwr[group] : rom->ht20_max_pwr[group]) >> (chain * 4)) & 0x0F;

            if(power[ridx] > max) power[ridx] = max;
        }
        else if(regulatory == 1)
        {
            // The channel group's, at 20 MHz alone.
            if(!bw40) power[ridx] = base->pwr[group][ridx];
        }
        else if(regulatory != 2)
            power[ridx] = base->pwr[0][ridx];
    }

    // Each CCK rate's power.
    cckpow = rom->cck_tx_pwr[chain][group];

    for(unsigned ridx = 0; ridx <= RTL8XXXU_RATE_CCK11; ridx++)
    {
        power[ridx] += cckpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }

    htpow = rom->ht40_1s_tx_pwr[chain][group];

    if(rtl8xxxu_tx_chains(chip) > 1)
    {
        // Less for two spatial streams.
        diff  = (rom->ht40_2s_tx_pwr_diff[group] >> (chain * 4)) & 0x0F;
        htpow = htpow > diff ? htpow - diff : 0;
    }

    // Each OFDM rate's power: HT's, corrected for OFDM.
    diff    = (rom->ofdm_tx_pwr_diff[group] >> (chain * 4)) & 0x0F;
    ofdmpow = htpow + diff;

    for(unsigned ridx = RTL8XXXU_RATE_OFDM6; ridx <= RTL8XXXU_RATE_OFDM54; ridx++)
    {
        power[ridx] += ofdmpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }

    // Each MCS's power: HT40's, corrected for HT20 at 20 MHz.
    if(!bw40)
    {
        diff = (rom->ht20_tx_pwr_diff[group] >> (chain * 4)) & 0x0F;
        htpow += diff;
    }

    for(unsigned ridx = RTL8XXXU_RATE_MCS0; ridx < RTL8XXXU_POWER_COUNT; ridx++)
    {
        power[ridx] += htpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }
}

/** RTWN_SIGN4TO8(): a signed 4-bit difference, to 8 bits. */
static int8_t sign4to8(unsigned value) { return (int8_t)(value & 0x08 ? value | 0xF0 : value); }

void rtl8xxxu_r88e_tx_power(const struct r88e_rom *rom, unsigned channel, bool bw40,
                            uint16_t power[RTL8XXXU_POWER_COUNT])
{
    unsigned group;
    uint8_t  cckpow, htpow, ofdmpow;
    int8_t   diff;

    // The channel's group.
    if(channel <= 2)
        group = 0;
    else if(channel <= 5)
        group = 1;
    else if(channel <= 8)
        group = 2;
    else if(channel <= 11)
        group = 3;
    else if(channel <= 13)
        group = 4;
    else
        group = 5;

    memset(power, 0, RTL8XXXU_POWER_COUNT * sizeof(power[0]));

    // Each CCK rate's power: 2 Mbit/s's is 9 less, which below 0 is the most, as rtwn's arithmetic makes it.
    cckpow = rom->txpwr.cck_tx_pwr[group];

    for(unsigned ridx = 0; ridx <= RTL8XXXU_RATE_CCK11; ridx++)
    {
        power[ridx] = ridx == 1 ? (uint16_t)(cckpow - 9) : cckpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }

    // HT40's power, the last group's that of the one before.
    htpow = group == 5 ? rom->txpwr.ht40_tx_pwr[group - 1] : rom->txpwr.ht40_tx_pwr[group];

    // Each OFDM rate's power: HT40's, and the ROM's difference.
    diff    = sign4to8(MS(rom->txpwr.ht20_ofdm_tx_pwr_diff, R88E_ROM_TXPWR_OFDM_DIFF));
    ofdmpow = (uint8_t)(htpow + diff);

    for(unsigned ridx = RTL8XXXU_RATE_OFDM6; ridx <= RTL8XXXU_RATE_OFDM54; ridx++)
    {
        power[ridx] = ofdmpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }

    // Each MCS's power, of one stream: HT40's, and HT20's difference at 20 MHz.
    if(!bw40)
    {
        diff  = sign4to8(MS(rom->txpwr.ht20_ofdm_tx_pwr_diff, R88E_ROM_TXPWR_HT20_DIFF));
        htpow = (uint8_t)(htpow + diff);
    }

    for(unsigned ridx = RTL8XXXU_RATE_MCS0; ridx < RTL8XXXU_RATE_MCS0 + 8; ridx++)
    {
        power[ridx] = htpow;

        if(power[ridx] > R92C_MAX_TX_PWR) power[ridx] = R92C_MAX_TX_PWR;
    }
}