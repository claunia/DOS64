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
 * @file chip.c
 * @brief RTW88.SYS: the chip's identification, its EFUSE map and what it holds, the firmware's header, the power
 * sequences, and the TX FIFO's pages and queues.
 *
 * Ported from Linux's rtw88 (main.c's rtw_chip_parameter_setup() and rtw_chip_efuse_info_setup(), efuse.c's
 * rtw_dump_logical_efuse_map(), rtw8821c.c's rtw8821c_read_efuse() and its tables of queues, mac.c's
 * check_firmware_size(), rtw_pwr_seq_parser() and rtw_set_trx_fifo_info(), usb.c's rtw_usb_parse(); by Realtek,
 * BSD-3-Clause).
 */

#include <string.h>

#include "rtw88.h"

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/** A signed nibble. */
static int8_t nibble(uint8_t value) { return (int8_t)(value & 0x08 ? (int)(value & 0x0F) - 16 : (int)(value & 0x0F)); }

void rtw88_identify(uint32_t sys_cfg1, rtw88_chip *chip)
{
    chip->cut      = (uint8_t)((sys_cfg1 >> 12) & 0x0F);  // BIT_GET_CHIP_VER
    chip->mp_chip  = !(sys_cfg1 & (1u << 23));            // BIT_RTL_ID
    chip->two_path = (sys_cfg1 & (1u << 27)) != 0;        // BIT_RF_TYPE_ID
}

int rtw88_efuse_logical(const uint8_t *physical, uint8_t *logical)
{
    const unsigned end = RTW88_EFUSE_PHYSICAL - RTW88_EFUSE_PROTECT;
    unsigned       at  = 0;

    memset(logical, 0xFF, RTW88_EFUSE_LOGICAL);

    while(at + 1 < end)
    {
        uint8_t hdr1 = physical[at], hdr2 = physical[at + 1];
        uint8_t block, word_enable;

        if(hdr1 == 0xFF || ((hdr1 & 0x1F) == 0x0F && hdr2 == 0xFF)) break;

        if((hdr1 & 0x1F) == 0x0F)
        {
            // Two bytes: block[2:0] above 0x0F, then block[6:3] and the words.
            block       = (uint8_t)(((hdr2 & 0xF0) >> 1) | ((hdr1 >> 5) & 0x07));
            word_enable = hdr2 & 0x0F;
            at += 2;
        }
        else
        {
            block       = (hdr1 & 0xF0) >> 4;
            word_enable = hdr1 & 0x0F;
            at += 1;
        }

        for(unsigned i = 0; i < 4; i++)
        {
            // A clear bit means the word is there.
            if(word_enable & (1u << i)) continue;

            unsigned l = ((unsigned)block << 3) + (i << 1);

            if(at + 1 > end || l + 1 > RTW88_EFUSE_LOGICAL) return -1;

            logical[l]     = physical[at];
            logical[l + 1] = physical[at + 1];
            at += 2;
        }
    }

    return (int)at;
}

void rtw88_efuse_parse(const uint8_t *map, rtw88_efuse *e)
{
    memset(e, 0, sizeof(*e));

    e->rtl_id          = le16(map + 0x00);
    e->rfe_option      = map[0xCA] & 0x1F;
    e->rf_board_option = map[0xC1];
    e->crystal_cap     = map[0xB9];
    e->pa_type         = map[0xBC];
    e->lna_type_2g     = map[0xBD];
    e->lna_type_5g     = map[0xBF];
    e->channel_plan    = map[0xB8];
    e->country[0]      = map[0xCB];
    e->country[1]      = map[0xCC];
    e->bt_setting      = map[0xC3];
    e->regd            = map[0xC1] & 0x07;
    e->thermal_meter   = map[0xBA];
    e->swing_2g        = map[0xC6];
    e->swing_5g        = map[0xC7];
    e->pkg_type        = map[0xCA] & 0x20 ? 1 : 0;

    switch(e->rfe_option)
    {
        case 0x2:
        case 0x4:
        case 0x7:
        case 0xA:
        case 0xC:
        case 0xF:
            e->rfe_btg = true;
            break;
        default:
            break;
    }

    // Path A's power, from 0x10: the 2.4 GHz part (18 bytes) of the first of four 42-byte tables. RFE 2 and 4 take
    // the 2.4 GHz part of the second.
    const uint8_t *g = map + 0x10 + (e->rfe_option == 2 || e->rfe_option == 4 ? 42 : 0);
    const uint8_t *a = map + 0x10 + 18;

    memcpy(e->cck_base, g, 6);
    memcpy(e->bw40_base_2g, g + 6, 5);
    e->ofdm_diff_2g = nibble(g[11]);
    e->bw20_diff_2g = nibble(g[11] >> 4);
    memcpy(e->bw40_base_5g, a, 14);
    e->ofdm_diff_5g = nibble(a[14]);
    e->bw20_diff_5g = nibble(a[14] >> 4);

    // struct rtw_5g_txpwr_idx: after the 1SS difference, those of 2 to 4 streams (3 bytes) and OFDM's (2), then
    // vht_1s_diff, whose upper nibble is 80 MHz's.
    e->bw80_diff_5g = nibble(a[20] >> 4);

    // The USB part, from 0xD0.
    e->vid = le16(map + 0x100);
    e->pid = le16(map + 0x102);
    memcpy(e->mac, map + 0x107, 6);

    // rtw_chip_efuse_info_setup()'s defaults for what was never written.
    if(e->crystal_cap == 0xFF) e->crystal_cap = 0;
    if(e->pa_type == 0xFF) e->pa_type = 0;
    if(e->lna_type_2g == 0xFF) e->lna_type_2g = 0;
    if(e->lna_type_5g == 0xFF) e->lna_type_5g = 0;
    if(e->channel_plan == 0xFF) e->channel_plan = 0x7F;
    if(e->rf_board_option == 0xFF) e->rf_board_option = 0;
    if(e->bt_setting & 0x01) e->share_ant = true;
    if(e->regd == 0xFF) e->regd = 0;
    if(e->swing_2g == 0xFF) e->swing_2g = 0;
    if(e->swing_5g == 0xFF) e->swing_5g = 0;

    e->btcoex = (e->rf_board_option & 0xE0) == 0x20;
}

bool rtw88_rfe_supported(uint8_t rfe_option)
{ return rfe_option == 0 || rfe_option == 2 || rfe_option == 4 || rfe_option == 6; }

bool rtw88_rfe_agc_btg(uint8_t rfe_option) { return rfe_option == 2 || rfe_option == 4; }

bool rtw88_firmware_parse(const uint8_t *data, size_t size, rtw88_firmware *fw)
{
    memset(fw, 0, sizeof(*fw));

    if(size < RTW88_FW_HEADER) return false;

    fw->signature    = le16(data + 0x00);
    fw->version      = le16(data + 0x04);
    fw->subversion   = data[0x06];
    fw->subindex     = data[0x07];
    fw->feature      = le32(data + 0x0C);
    fw->month        = data[0x10];
    fw->day          = data[0x11];
    fw->hour         = data[0x12];
    fw->minute       = data[0x13];
    fw->year         = le16(data + 0x14);
    fw->mem_usage    = data[0x18];
    fw->h2c_version  = le16(data + 0x1C);
    fw->dmem_address = le32(data + 0x20) & ~(1u << 31);
    fw->dmem_size    = le32(data + 0x24);
    fw->imem_size    = le32(data + 0x30);
    fw->emem_size    = fw->mem_usage & 0x10 ? le32(data + 0x34) : 0;
    fw->emem_address = le32(data + 0x38) & ~(1u << 31);
    fw->imem_address = le32(data + 0x3C) & ~(1u << 31);

    // Each memory's image is followed by its checksum.
    uint64_t dmem = (uint64_t)fw->dmem_size + RTW88_FW_CHECKSUM;
    uint64_t imem = (uint64_t)fw->imem_size + RTW88_FW_CHECKSUM;
    uint64_t emem = fw->emem_size ? (uint64_t)fw->emem_size + RTW88_FW_CHECKSUM : 0;

    if(RTW88_FW_HEADER + dmem + imem + emem != size) return false;

    fw->dmem_size = (uint32_t)dmem;
    fw->imem_size = (uint32_t)imem;
    fw->emem_size = (uint32_t)emem;
    fw->dmem      = data + RTW88_FW_HEADER;
    fw->imem      = fw->dmem + dmem;
    fw->emem      = emem ? fw->imem + imem : NULL;
    return true;
}

int rtw88_pwr_run(const rtw88_pwr_cmd *const *sequences, uint8_t cut, const rtw88_pwr_io *io, unsigned *failed_sequence)
{
    // cut_version_to_mask().
    uint8_t cut_mask = (uint8_t)(1u << (cut + 1));

    for(unsigned s = 0; sequences[s]; s++)
    {
        for(int i = 0; sequences[s][i].cmd != RTW88_PWR_CMD_END; i++)
        {
            const rtw88_pwr_cmd *c = &sequences[s][i];

            // SDIO's own registers are of no USB device.
            if(!(c->intf_mask & RTW88_PWR_INTF_USB) || !(c->cut_mask & cut_mask) || c->base == RTW88_PWR_ADDR_SDIO)
                continue;

            switch(c->cmd)
            {
                case RTW88_PWR_CMD_WRITE:
                {
                    uint8_t value = io->read8(io->context, c->offset);

                    value = (uint8_t)((value & ~c->mask) | (c->value & c->mask));
                    io->write8(io->context, c->offset, value);
                    break;
                }
                case RTW88_PWR_CMD_POLLING:
                    if(!io->poll(io->context, c->offset, c->mask, (uint8_t)(c->value & c->mask)))
                    {
                        if(failed_sequence) *failed_sequence = s;

                        return i;
                    }

                    break;
                case RTW88_PWR_CMD_DELAY:
                    io->delay_us(io->context, c->value == RTW88_PWR_DELAY_US ? c->offset : c->offset * 1000u);
                    break;
                default:
                    break;
            }
        }
    }

    return -1;
}

/// rqpn_table_8821c and page_table_8821c, by the number of bulk OUT endpoints.
static const rtw88_rqpn rqpn_table[5] = {
    {RTW88_DMA_NORMAL, RTW88_DMA_NORMAL,    RTW88_DMA_LOW,  RTW88_DMA_LOW, RTW88_DMA_EXTRA, RTW88_DMA_HIGH},
    {RTW88_DMA_NORMAL, RTW88_DMA_NORMAL,    RTW88_DMA_LOW,  RTW88_DMA_LOW, RTW88_DMA_EXTRA, RTW88_DMA_HIGH},
    {RTW88_DMA_NORMAL, RTW88_DMA_NORMAL, RTW88_DMA_NORMAL, RTW88_DMA_HIGH,  RTW88_DMA_HIGH, RTW88_DMA_HIGH},
    {RTW88_DMA_NORMAL, RTW88_DMA_NORMAL,    RTW88_DMA_LOW,  RTW88_DMA_LOW,  RTW88_DMA_HIGH, RTW88_DMA_HIGH},
    {RTW88_DMA_NORMAL, RTW88_DMA_NORMAL,    RTW88_DMA_LOW,  RTW88_DMA_LOW, RTW88_DMA_EXTRA, RTW88_DMA_HIGH},
};

static const rtw88_page_table page_table[5] = {
    {16, 16, 16, 14, 1},
    {16, 16, 16, 14, 1},
    {16, 16,  0,  0, 1},
    {16, 16, 16,  0, 1},
    {16, 16, 16, 14, 1},
};

bool rtw88_queues(unsigned bulk_out, rtw88_rqpn *rqpn, rtw88_page_table *pages)
{
    if(bulk_out < 2 || bulk_out > 4) return false;

    *rqpn  = rqpn_table[bulk_out];
    *pages = page_table[bulk_out];
    return true;
}

/** dma_mapping_to_ep(). */
static int mapping_endpoint(uint8_t mapping)
{
    switch(mapping)
    {
        case RTW88_DMA_HIGH:
            return 0;
        case RTW88_DMA_NORMAL:
            return 1;
        case RTW88_DMA_LOW:
            return 2;
        case RTW88_DMA_EXTRA:
            return 3;
        default:
            return -1;
    }
}

int rtw88_qsel_endpoint(const rtw88_rqpn *rqpn, unsigned qsel)
{
    switch(qsel)
    {
        case 0:
        case 3:
            return mapping_endpoint(rqpn->be);
        case 1:
        case 2:
            return mapping_endpoint(rqpn->bk);
        case 4:
        case 5:
            return mapping_endpoint(rqpn->vi);
        case 6:
        case 7:
            return mapping_endpoint(rqpn->vo);
        case RTW88_QSEL_BEACON:
        case RTW88_QSEL_HIGH:
        case RTW88_QSEL_H2C:
            return mapping_endpoint(rqpn->hi);
        case RTW88_QSEL_MGMT:
            return mapping_endpoint(rqpn->mg);
        default:
            return -1;
    }
}

/// The RTL8821C's TX FIFO (rtw8821c_hw_spec), its pages of 128 bytes, and those reserved (mac.h).
#define TXFF_SIZE       65536
#define PAGE_SIZE       128
#define RSVD_DRV        8
#define RSVD_H2C_EXTRA  24
#define RSVD_H2C_STATIC 8
#define RSVD_H2CQ       8
#define RSVD_CPU_INSTR  0
#define RSVD_FW_TXBUF   4
#define RSVD_CSI_BUF    0

bool rtw88_fifo_layout(rtw88_fifo *f)
{
    memset(f, 0, sizeof(*f));

    f->txff_pages = TXFF_SIZE / PAGE_SIZE;
    f->reserved_pages =
        RSVD_DRV + RSVD_H2C_EXTRA + RSVD_H2C_STATIC + RSVD_H2CQ + RSVD_CPU_INSTR + RSVD_FW_TXBUF + RSVD_CSI_BUF;

    if(f->reserved_pages > f->txff_pages) return false;

    f->acq_pages = f->txff_pages - f->reserved_pages;
    f->boundary  = f->txff_pages - f->reserved_pages;

    // From the top of the FIFO down.
    uint16_t at = f->txff_pages;

    at -= RSVD_CSI_BUF;
    f->csi_buf = at;
    at -= RSVD_FW_TXBUF;
    f->fw_txbuf = at;
    at -= RSVD_CPU_INSTR;
    f->cpu_instruction = at;
    at -= RSVD_H2CQ;
    f->h2cq = at;
    at -= RSVD_H2C_STATIC;
    f->h2c_static = at;
    at -= RSVD_H2C_EXTRA;
    f->h2c_info = at;
    at -= RSVD_DRV;
    f->driver = at;

    return f->driver == f->boundary;
}