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
 * @file phy.c
 * @brief RTW88.SYS: the configuration tables and their conditions, and the transmit power of each rate.
 *
 * Ported from Linux's rtw88 (phy.c's rtw_phy_setup_phy_cond(), check_positive(), rtw_parse_tbl_phy_cond(),
 * rtw_get_channel_group(), rtw_phy_get_2g_tx_power_index() and rtw_phy_get_5g_tx_power_index(); by Realtek,
 * BSD-3-Clause).
 */

#include "rtw88.h"

/// struct rtw_phy_cond, in its first word: rfe 0-7, intf 8-11, pkg 12-15, plat 16-19, cut 24-27, branch 28-29, neg
/// 30, pos 31.
#define COND_RFE(c)    ((c) & 0xFF)
#define COND_INTF(c)   (((c) >> 8) & 0x0F)
#define COND_PKG(c)    (((c) >> 12) & 0x0F)
#define COND_CUT(c)    (((c) >> 24) & 0x0F)
#define COND_BRANCH(c) (((c) >> 28) & 0x03)
#define COND_NEG       (1u << 30)
#define COND_POS       (1u << 31)

#define BRANCH_ELSE  2
#define BRANCH_ENDIF 3

#define INTF_USB 0x02
#define PLAT     0x04

uint32_t rtw88_phy_condition(uint8_t cut, uint8_t pkg_type, uint8_t rfe_option)
{
    uint32_t c = rfe_option;

    c |= (uint32_t)INTF_USB << 8;
    c |= (uint32_t)(pkg_type ? pkg_type & 0x0F : 15) << 12;
    c |= (uint32_t)PLAT << 16;
    c |= (uint32_t)(cut ? cut & 0x0F : 15) << 24;
    return c;
}

/** check_positive(), for the chips that are not the RTL8812A and RTL8821A. */
static bool matches(uint32_t table, uint32_t driver)
{
    if(COND_CUT(table) && COND_CUT(table) != COND_CUT(driver)) return false;

    if(COND_PKG(table) && COND_PKG(table) != COND_PKG(driver)) return false;

    if(COND_INTF(table) && COND_INTF(table) != COND_INTF(driver)) return false;

    return COND_RFE(table) == COND_RFE(driver);
}

unsigned rtw88_table_walk(const uint32_t *table, size_t words, uint32_t condition, rtw88_table_writer write,
                          void *context)
{
    uint32_t positive = 0;
    bool     matched = true, skipped = false;
    unsigned written = 0;

    for(size_t i = 0; i + 1 < words; i += 2)
    {
        uint32_t first = table[i];

        if(first & COND_POS)
        {
            switch(COND_BRANCH(first))
            {
                case BRANCH_ENDIF:
                    matched = true;
                    skipped = false;
                    break;
                case BRANCH_ELSE:
                    matched = !skipped;
                    break;
                default:
                    positive = first;
                    break;  // If and else-if: the condition to check.
            }
        }
        else if(first & COND_NEG)
        {
            if(!skipped)
            {
                matched = matches(positive, condition);
                skipped = matched;
            }
            else
                matched = false;
        }
        else if(matched)
        {
            write(context, first, table[i + 1]);
            written++;
        }
    }

    return written;
}

uint8_t rtw88_channel_group(uint8_t channel, uint8_t rate)
{
    if(channel <= 2) return 0;
    if(channel <= 5) return 1;
    if(channel <= 8) return 2;
    if(channel <= 11) return 3;
    if(channel <= 13) return 4;
    if(channel == 14) return rate <= RTW88_RATE_11M ? 5 : 4;
    if(channel <= 42) return 0;
    if(channel <= 50) return 1;
    if(channel <= 58) return 2;
    if(channel <= 64) return 3;
    if(channel <= 106) return 4;
    if(channel <= 114) return 5;
    if(channel <= 122) return 6;
    if(channel <= 130) return 7;
    if(channel <= 138) return 8;
    if(channel <= 144) return 9;
    if(channel <= 155) return 10;
    if(channel <= 161) return 11;
    if(channel <= 171) return 12;

    return 13;
}

uint8_t rtw88_tx_power_index(const rtw88_efuse *e, uint8_t channel, uint8_t rate)
{
    uint8_t group = rtw88_channel_group(channel, rate);
    int     power;

    if(channel <= 14)
    {
        if(rate <= RTW88_RATE_11M)
            power = e->cck_base[group];
        else
            power = e->bw40_base_2g[group < 5 ? group : 4] + e->ofdm_diff_2g;
    }
    else
        power = e->bw40_base_5g[group] + e->ofdm_diff_5g;

    // A u8, as the original reckons it, then the chip's highest.
    power &= 0xFF;
    return (uint8_t)(power > RTW88_POWER_MAX ? RTW88_POWER_MAX : power);
}