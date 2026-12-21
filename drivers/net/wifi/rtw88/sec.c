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
 * @file sec.c
 * @brief RTW88.SYS: the security engine's CAM and configuration, for the CCMP keys the chip encrypts and decrypts with.
 *
 * Ported from Linux's rtw88 (sec.c's rtw_sec_get_free_cam(), rtw_sec_write_cam(), rtw_sec_clear_cam() and
 * rtw_sec_enable_sec_engine(), mac80211.c's rtw_ops_set_key(); by Realtek, BSD-3-Clause), for CCMP only, with the
 * default key search rtw88 uses: group keys in the CAM's entries 0 to 3 by their key ID, the pairwise key in the first
 * free one from 4. Nothing here touches the device, so the host's unit tests compile it.
 */

#include "rtw88.h"

/// The security engine's registers and bits (sec.h).
#define SEC_CMD_REG         0x0670
#define SEC_WRITE_REG       0x0674
#define SEC_CAM_ENTRY_SHIFT 3
#define SEC_CMD_WRITE       (1u << 16)
#define SEC_CMD_POLLING     (1u << 31)
#define SEC_TX_UNI_USE_DK   (1u << 0)
#define SEC_RX_UNI_USE_DK   (1u << 1)
#define SEC_TX_DEC_EN       (1u << 2)
#define SEC_RX_DEC_EN       (1u << 3)
#define SEC_TX_BC_USE_DK    (1u << 6)
#define SEC_RX_BC_USE_DK    (1u << 7)
#define CAM_AES             4  ///< enum rtw_sec_hw_key_type's RTW_CAM_AES.

int rtw88_sec_cam_entry(bool group, uint8_t index, int pairwise_entry, uint32_t cam_map)
{
    // The default key search maps the first four entries to the group keys by their key ID.
    if(group) return index < RTW88_SEC_DEFAULT_KEYS ? index : -1;

    // The pairwise key again takes its entry; else the first free one after the group keys'.
    if(pairwise_entry >= 0) return pairwise_entry;

    for(int i = RTW88_SEC_DEFAULT_KEYS; i < RTW88_SEC_CAM_ENTRIES; i++)
        if(!(cam_map & (1u << i))) return i;

    return -1;
}

unsigned rtw88_sec_cam_write(unsigned entry, bool group, uint8_t index, const uint8_t address[6], const uint8_t key[16],
                             rtw88_reg_write writes[RTW88_SEC_CAM_WRITES])
{
    uint32_t base = entry << SEC_CAM_ENTRY_SHIFT;
    unsigned n    = 0;

    // From the last word to the first, which makes the entry valid.
    for(int i = 7; i >= 0; i--)
    {
        uint32_t content;

        switch(i)
        {
            case 0:
                content = (uint32_t)(index & 0x3) | (uint32_t)CAM_AES << 2 | (uint32_t)group << 6 | 1u << 15 |
                          (uint32_t)address[0] << 16 | (uint32_t)address[1] << 24;
                break;
            case 1:
                content = (uint32_t)address[2] | (uint32_t)address[3] << 8 | (uint32_t)address[4] << 16 |
                          (uint32_t)address[5] << 24;
                break;
            case 6:
            case 7:
                content = 0;
                break;
            default:
            {
                const uint8_t *k = key + 4 * (i - 2);

                content = (uint32_t)k[0] | (uint32_t)k[1] << 8 | (uint32_t)k[2] << 16 | (uint32_t)k[3] << 24;
                break;
            }
        }

        writes[n++] = (rtw88_reg_write){SEC_WRITE_REG, content};
        writes[n++] = (rtw88_reg_write){SEC_CMD_REG, SEC_CMD_WRITE | SEC_CMD_POLLING | (base + (uint32_t)i)};
    }

    return n;
}

unsigned rtw88_sec_cam_clear(unsigned entry, rtw88_reg_write writes[2])
{
    writes[0] = (rtw88_reg_write){SEC_WRITE_REG, 0};
    writes[1] = (rtw88_reg_write){SEC_CMD_REG, SEC_CMD_WRITE | SEC_CMD_POLLING | entry << SEC_CAM_ENTRY_SHIFT};
    return 2;
}

uint16_t rtw88_sec_config(uint16_t config)
{
    return (uint16_t)(config | SEC_TX_DEC_EN | SEC_RX_DEC_EN | SEC_TX_UNI_USE_DK | SEC_RX_UNI_USE_DK |
                      SEC_TX_BC_USE_DK | SEC_RX_BC_USE_DK);
}