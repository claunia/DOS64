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
 * @file fw.c
 * @brief IWX.SYS: the devices it takes and their microcode, the microcode file's TLVs, and the platform NVM file.
 *
 * Ported from OpenBSD's if_iwx.c 1.230: iwx_find_device_cfg() and iwx_attach()'s table for the AX200 and the AX210,
 * iwx_read_firmware() and iwx_firmware_store_section(), iwx_get_num_sections(), iwx_lookup_cmd_ver() and
 * iwx_lookup_notif_ver(), iwx_fw_version_str(), iwx_pnvm_parse() and iwx_pnvm_handle_section(), and iwx_desc_lookup().
 * The file is read whole into memory, and the sections point into it rather than being copied.
 */

#include <string.h>

#include "iwx.h"

/// iwx_attach()'s and iwx_find_device_cfg()'s.

#define IWX_CFG_MAC_TYPE_SO 0x37
#define IWX_CFG_MAC_TYPE_TY 0x42  ///< iwx's IWX_CFG_MAC_TYPE_SNJ, which iwlwifi-ty-a0-gf-a0.pnvm is for.

#define FIRMWARE_DIR "FIRMWARE\\iwlwifi\\"

static const iwx_device ax200 = {
    .name     = "Wi-Fi 6 AX200",
    .firmware = FIRMWARE_DIR "iwlwifi-cc-a0-77.ucode",
    .family   = IWX_FAMILY_22000,
};

static const iwx_device ax210_ty = {
    .name     = "Wi-Fi 6E AX210",
    .firmware = FIRMWARE_DIR "iwlwifi-ty-a0-gf-a0-77.ucode",
    .pnvm     = FIRMWARE_DIR "iwlwifi-ty-a0-gf-a0.pnvm",
    .family   = IWX_FAMILY_AX210,
    .uhb      = true,  // iwx's sc_uhb_supported of the discrete AX210: its NVM has 6 GHz's channels.
};

/** The AX210s of the So MAC, whose microcode DOS64 does not bundle: the driver says which file they need. */
static const iwx_device ax210_so = {
    .name     = "Wi-Fi 6E AX210 (So MAC)",
    .firmware = FIRMWARE_DIR "iwlwifi-so-a0-gf-a0-77.ucode",
    .pnvm     = FIRMWARE_DIR "iwlwifi-so-a0-gf-a0.pnvm",
    .family   = IWX_FAMILY_AX210,
    .uhb      = true,
};

/** iwx_dev_info_table's 0x2725 entries of the Ty MAC, by subsystem; its 0x0090 is of the So MAC. */
static const uint16_t ty_subsystems[] = {0x0020, 0x2020, 0x0024, 0x0310, 0x0510, 0x0A10, 0xE020,
                                         0xE024, 0x4020, 0x6020, 0x6024, 0x1673, 0x1674};

const iwx_device *iwx_find_device(uint16_t device_id, uint16_t subsystem_id, uint32_t hw_rev, uint32_t rf_id)
{
    (void)rf_id;

    if(device_id == 0x2723) return &ax200;

    if(device_id != 0x2725) return NULL;

    // iwx goes by the subsystem, and falls back to So's microcode for one it does not list; the MAC type the chip
    // tells is asked first, so that an AX210 of a subsystem not listed gets the Ty microcode it needs.
    if(IWX_CSR_HW_REV_TYPE(hw_rev) == IWX_CFG_MAC_TYPE_TY) return &ax210_ty;

    for(size_t i = 0; i < sizeof(ty_subsystems) / sizeof(ty_subsystems[0]); i++)
        if(ty_subsystems[i] == subsystem_id) return &ax210_ty;

    return &ax210_so;
}

/// iwx_read_firmware().

static uint32_t read32(const uint8_t *p)
{
    uint32_t v;

    memcpy(&v, p, sizeof(v));
    return v;
}

static void set_bit(uint8_t *bits, unsigned bit) { bits[bit / 8] |= (uint8_t)(1u << (bit % 8)); }

static bool is_set(const uint8_t *bits, unsigned bit) { return (bits[bit / 8] >> (bit % 8)) & 1; }

bool iwx_fw_has_api(const iwx_firmware *fw, unsigned api)
{ return api < IWX_NUM_UCODE_TLV_API && is_set(fw->api_bits, api); }

bool iwx_fw_has_capa(const iwx_firmware *fw, unsigned capa)
{ return capa < IWX_NUM_UCODE_TLV_CAPA && is_set(fw->capa_bits, capa); }

/** iwx_get_num_sections(): the sections from @p start to the next separator. */
static unsigned count_sections(const iwx_firmware *fw, unsigned start)
{
    unsigned n = 0;

    while(start < fw->section_count && fw->sections[start].offset != IWX_CPU1_CPU2_SEPARATOR_SECTION &&
          fw->sections[start].offset != IWX_PAGING_SEPARATOR_SECTION)
    {
        start++;
        n++;
    }

    return n;
}

int iwx_parse_firmware(const uint8_t *data, size_t size, iwx_firmware *fw)
{
    memset(fw, 0, sizeof(*fw));
    fw->n_scan_channels = 40;  // IWX_DEFAULT_SCAN_CHANNELS

    if(size < sizeof(struct iwx_tlv_ucode_header) || read32(data) != 0 || read32(data + 4) != IWX_TLV_UCODE_MAGIC)
        return IWX_FW_BAD_MAGIC;

    uint32_t version = read32(data + offsetof(struct iwx_tlv_ucode_header, ver));

    fw->major = IWX_UCODE_MAJOR(version);
    fw->minor = IWX_UCODE_MINOR(version);
    fw->api   = IWX_UCODE_API(version);

    const uint8_t *p   = data + sizeof(struct iwx_tlv_ucode_header);
    size_t         len = size - sizeof(struct iwx_tlv_ucode_header);

    while(len >= sizeof(struct iwx_ucode_tlv))
    {
        uint32_t       type       = read32(p);
        size_t         tlv_length = read32(p + 4);
        const uint8_t *tlv        = p + sizeof(struct iwx_ucode_tlv);
        bool           bad        = false;

        len -= sizeof(struct iwx_ucode_tlv);
        p += sizeof(struct iwx_ucode_tlv);

        if(len < tlv_length)
        {
            fw->bad_tlv = type;
            return IWX_FW_SHORT;
        }

        fw->tlvs++;

        switch(type)
        {
            case IWX_UCODE_TLV_PROBE_MAX_LEN:
                bad = tlv_length < 4 || (fw->max_probe_length = read32(tlv)) > IWX_SCAN_OFFLOAD_PROBE_REQ_SIZE;
                break;
            case IWX_UCODE_TLV_PAN:
                bad = tlv_length != 0;
                fw->capa_flags |= IWX_UCODE_TLV_FLAGS_PAN;
                break;
            case IWX_UCODE_TLV_FLAGS:
                // As Linux, only the first word.
                bad = tlv_length < 4;

                if(!bad) fw->capa_flags = read32(tlv);

                break;
            case IWX_UCODE_TLV_CSCHEME:
                bad = tlv_length < 1 || tlv_length < 1 + tlv[0] * sizeof(struct iwx_fw_cipher_scheme);
                break;
            case IWX_UCODE_TLV_NUM_OF_CPU:
            {
                uint32_t cpus = tlv_length == 4 ? read32(tlv) : 0;

                bad = cpus < 1 || cpus > 2;
                break;
            }
            case IWX_UCODE_TLV_SEC_RT:
                // The regular image, the only one these devices run; the others are skipped.
                if(tlv_length < 4 || fw->section_count >= IWX_SECTIONS_MAX)
                    bad = true;
                else
                {
                    iwx_section *s = &fw->sections[fw->section_count++];

                    s->offset = read32(tlv);
                    s->data   = tlv + 4;
                    s->length = (uint32_t)tlv_length - 4;
                }

                break;
            case IWX_UCODE_TLV_SEC_INIT:
            case IWX_UCODE_TLV_SEC_WOWLAN:
            case IWX_UCODE_TLV_SEC_RT_USNIFFER:
                bad = tlv_length < 4;
                fw->ignored++;
                break;
            case IWX_UCODE_TLV_DEF_CALIB:
                if(tlv_length != 12 || read32(tlv) >= IWX_UCODE_TYPES)
                    bad = true;
                else
                {
                    uint32_t which = read32(tlv);

                    fw->default_calib_flow[which]  = (uint8_t)read32(tlv + 4);
                    fw->default_calib_event[which] = (uint8_t)read32(tlv + 8);
                }

                break;
            case IWX_UCODE_TLV_PHY_SKU:
                bad = tlv_length != 4;

                if(!bad) fw->phy_config = read32(tlv);

                break;
            case IWX_UCODE_TLV_API_CHANGES_SET:
            case IWX_UCODE_TLV_ENABLED_CAPABILITIES:
            {
                bool     api   = type == IWX_UCODE_TLV_API_CHANGES_SET;
                unsigned words = api ? IWX_NUM_UCODE_TLV_API / 32 : IWX_NUM_UCODE_TLV_CAPA / 32;
                uint32_t index = tlv_length == 8 ? read32(tlv) : words;

                if(index >= words)
                {
                    bad = true;
                    break;
                }

                for(unsigned i = 0; i < 32; i++)
                    if(read32(tlv + 4) & (1u << i)) set_bit(api ? fw->api_bits : fw->capa_bits, i + 32 * index);

                break;
            }
            case IWX_UCODE_TLV_SDIO_ADMA_ADDR:
            case IWX_UCODE_TLV_FW_GSCAN_CAPA:
                fw->ignored++;
                break;
            case IWX_UCODE_TLV_PAGING:
                bad = tlv_length != 4;
                break;
            case IWX_UCODE_TLV_N_SCAN_CHANNELS:
                bad = tlv_length != 4 || (fw->n_scan_channels = read32(tlv)) > 67;  // IWX_MAX_SCAN_CHANNELS
                break;
            case IWX_UCODE_TLV_FW_VERSION:
                bad = tlv_length != 12;

                if(!bad)
                {
                    fw->major = read32(tlv);
                    fw->minor = read32(tlv + 4);
                    fw->api   = read32(tlv + 8);
                }

                break;
            case IWX_UCODE_TLV_FW_DBG_DEST:
                // The firmware's debug destination, which iwx applies and IWX.SYS does not: its version must be 0.
                bad = tlv_length < 1 || tlv[0] != 0;
                fw->ignored++;
                break;
            case IWX_UCODE_TLV_FW_DBG_CONF:
                fw->ignored++;
                break;
            case IWX_UCODE_TLV_UMAC_DEBUG_ADDRS:
                bad = tlv_length != sizeof(struct iwx_umac_debug_addrs);

                if(!bad) fw->umac_error_table = read32(tlv) & ~0xC0000000u;  // IWX_FW_ADDR_CACHE_CONTROL

                break;
            case IWX_UCODE_TLV_LMAC_DEBUG_ADDRS:
                bad = tlv_length != sizeof(struct iwx_lmac_debug_addrs);

                if(!bad) fw->lmac_error_table = read32(tlv) & ~0xC0000000u;

                break;
            case IWX_UCODE_TLV_IML:
                fw->iml        = tlv;
                fw->iml_length = (uint32_t)tlv_length;
                break;
            case IWX_UCODE_TLV_CMD_VERSIONS:
            {
                size_t n = tlv_length / sizeof(struct iwx_fw_cmd_version);

                if(fw->cmd_version_count != 0 || n > IWX_MAX_FW_CMD_VERSIONS)
                {
                    bad = true;
                    break;
                }

                memcpy(fw->cmd_versions, tlv, n * sizeof(struct iwx_fw_cmd_version));
                fw->cmd_version_count = (unsigned)n;
                break;
            }
            case IWX_UCODE_TLV_PNVM_DATA:
                if(!fw->pnvm)
                {
                    fw->pnvm        = tlv;
                    fw->pnvm_length = (uint32_t)tlv_length;
                }

                break;
            case IWX_UCODE_TLV_FW_MEM_SEG:
            case IWX_UCODE_TLV_FW_RECOVERY_INFO:
            case IWX_UCODE_TLV_FW_FSEQ_VERSION:
            case IWX_UCODE_TLV_PHY_INTEGRATION_VERSION:
            case IWX_UCODE_TLV_FW_NUM_STATIONS:
            case IWX_UCODE_TLV_FW_NUM_BEACONS:
            case IWX_UCODE_TLV_TYPE_DEBUG_INFO:
            case IWX_UCODE_TLV_TYPE_BUFFER_ALLOCATION:
            case IWX_UCODE_TLV_TYPE_HCMD:
            case IWX_UCODE_TLV_TYPE_REGIONS:
            case IWX_UCODE_TLV_TYPE_TRIGGERS:
            case IWX_UCODE_TLV_TYPE_CONF_SET:
            case IWX_UCODE_TLV_SEC_TABLE_ADDR:
            case IWX_UCODE_TLV_D3_KEK_KCK_ADDR:
            case IWX_UCODE_TLV_CURRENT_PC:
            // Undocumented, as iwx found them in the images: 58 and 0x1000003-4 in cc-a0-46, 0x1000000 and 0x1000002 in
            // cc-a0-48, 0x100000b in cc-a0-67, 0x101 in ty-a0-gf-a0-73, 0x100000c in ty-a0-gf-a0-77, 65, 69 and 1092 in
            // bz-a0-gf-a0-92.
            case 58:
            case 0x1000000:
            case 0x1000002:
            case 0x1000003:
            case 0x1000004:
            case 0x100000b:
            case 0x100000c:
            case 0x101:
            case 65:
            case 69:
            case 1092:
                fw->ignored++;
                break;
            default:
                bad = true;
                break;
        }

        if(bad)
        {
            fw->bad_tlv = type;
            return IWX_FW_BAD_TLV;
        }

        // Padded to 4 bytes, but the last one may not be.
        size_t padded = (tlv_length + 3) & ~(size_t)3;

        if(padded > len) break;

        len -= padded;
        p += padded;
    }

    if(fw->section_count == 0) return IWX_FW_NO_IMAGE;

    // iwx_init_fw_sec()'s split: the LMAC's sections, a separator, the UMAC's, a separator, and the paging ones.
    fw->lmac_count   = count_sections(fw, 0);
    fw->umac_count   = count_sections(fw, fw->lmac_count + 1);
    fw->paging_count = count_sections(fw, fw->lmac_count + fw->umac_count + 2);
    return IWX_FW_OK;
}

uint8_t iwx_lookup_cmd_ver(const iwx_firmware *fw, uint8_t group, uint8_t command)
{
    for(unsigned i = 0; i < fw->cmd_version_count; i++)
        if(fw->cmd_versions[i].group == group && fw->cmd_versions[i].cmd == command) return fw->cmd_versions[i].cmd_ver;

    return IWX_FW_CMD_VER_UNKNOWN;
}

uint8_t iwx_lookup_notif_ver(const iwx_firmware *fw, uint8_t group, uint8_t command)
{
    for(unsigned i = 0; i < fw->cmd_version_count; i++)
        if(fw->cmd_versions[i].group == group && fw->cmd_versions[i].cmd == command)
            return fw->cmd_versions[i].notif_ver;

    return IWX_FW_CMD_VER_UNKNOWN;
}

static size_t append(char *text, size_t size, size_t at, const char *s)
{
    while(*s && at + 1 < size) text[at++] = *s++;

    if(size) text[at < size ? at : size - 1] = 0;

    return at;
}

static size_t append_number(char *text, size_t size, size_t at, uint32_t value, unsigned base, unsigned digits)
{
    char     digit[12];
    unsigned n = 0;

    do
    {
        digit[n++] = "0123456789abcdef"[value % base];
        value /= base;
    } while(value || n < digits);

    char s[12];

    for(unsigned i = 0; i < n; i++) s[i] = digit[n - 1 - i];

    s[n] = 0;
    return append(text, size, at, s);
}

void iwx_fw_version_text(const iwx_firmware *fw, char *text, size_t size)
{
    // From major version 35, Linux prints the minor version in hexadecimal.
    size_t at = append_number(text, size, 0, fw->major, 10, 1);

    at = append(text, size, at, ".");
    at = fw->major >= 35 ? append_number(text, size, at, fw->minor, 16, 8)
                         : append_number(text, size, at, fw->minor, 10, 1);
    at = append(text, size, at, ".");
    append_number(text, size, at, fw->api, 10, 1);
}

/// iwx_pnvm_parse() and iwx_pnvm_handle_section().

/** The sections of one SKU's part, from @p data: true when they are the device's, and not empty. */
static bool pnvm_section(const uint8_t *data, size_t len, uint32_t hw_rev, uint32_t rf_id, iwx_pnvm *pnvm)
{
    bool hw_match = false;

    memset(pnvm, 0, sizeof(*pnvm));

    while(len >= sizeof(struct iwx_ucode_tlv))
    {
        uint32_t type   = read32(data);
        uint32_t length = read32(data + 4);

        len -= sizeof(struct iwx_ucode_tlv);

        if(len < length) return false;

        data += sizeof(struct iwx_ucode_tlv);

        switch(type)
        {
            case IWX_UCODE_TLV_PNVM_VERSION:
                if(length >= 4) pnvm->version = read32(data);

                break;
            case IWX_UCODE_TLV_HW_TYPE:
                if(length >= 4 && !hw_match)
                {
                    uint16_t mac_type = (uint16_t)(read32(data) & 0xFFFF), rf = (uint16_t)(read32(data) >> 16);

                    hw_match = mac_type == IWX_CSR_HW_REV_TYPE(hw_rev) && rf == IWX_CSR_HW_RFID_TYPE(rf_id);
                }

                break;
            case IWX_UCODE_TLV_SEC_RT:
                // A deprecated separator.
                if(length >= 4 && read32(data) == 0xDDDDEEEE) break;

                if(length < sizeof(struct iwx_pnvm_section) || pnvm->count >= IWX_MAX_DRAM_ENTRY) return false;

                pnvm->data[pnvm->count]   = data + sizeof(struct iwx_pnvm_section);
                pnvm->length[pnvm->count] = length - (uint32_t)sizeof(struct iwx_pnvm_section);
                pnvm->total += pnvm->length[pnvm->count];
                pnvm->count++;
                break;
            case IWX_UCODE_TLV_PNVM_SKU:
                // The next SKU's part starts.
                return hw_match && pnvm->total;
            default:
                break;
        }

        size_t padded = (length + 3) & ~3u;

        if(padded > len) break;

        len -= padded;
        data += padded;
    }

    return hw_match && pnvm->total;
}

bool iwx_parse_pnvm(const uint8_t *data, size_t len, const uint32_t sku_id[3], uint32_t hw_rev, uint32_t rf_id,
                    iwx_pnvm *pnvm)
{
    while(len >= sizeof(struct iwx_ucode_tlv))
    {
        uint32_t type   = read32(data);
        uint32_t length = read32(data + 4);
        size_t   padded = (length + 3) & ~3u;

        len -= sizeof(struct iwx_ucode_tlv);

        if(len < length || padded > len) return false;

        const uint8_t *tlv = data + sizeof(struct iwx_ucode_tlv);

        data += sizeof(struct iwx_ucode_tlv) + padded;
        len -= padded;

        if(type == IWX_UCODE_TLV_PNVM_SKU && length >= 12 && read32(tlv) == sku_id[0] && read32(tlv + 4) == sku_id[1] &&
           read32(tlv + 8) == sku_id[2] && pnvm_section(data, len, hw_rev, rf_id, pnvm))
            return true;
    }

    return false;
}

/// iwx_desc_lookup().

static const struct
{
    const char *name;
    uint8_t     number;
} errors[] = {
    {                "NMI_INTERRUPT_WDG", 0x34},
    {                        "SYSASSERT", 0x35},
    {           "UCODE_VERSION_MISMATCH", 0x37},
    {                      "BAD_COMMAND", 0x38},
    {                      "BAD_COMMAND", 0x39},
    {     "NMI_INTERRUPT_DATA_ACTION_PT", 0x3C},
    {                      "FATAL_ERROR", 0x3D},
    {                   "NMI_TRM_HW_ERR", 0x46},
    {                "NMI_INTERRUPT_TRM", 0x4C},
    {        "NMI_INTERRUPT_BREAK_POINT", 0x54},
    {       "NMI_INTERRUPT_WDG_RXF_FULL", 0x5C},
    {"NMI_INTERRUPT_WDG_NO_RBD_RXF_FULL", 0x64},
    {               "NMI_INTERRUPT_HOST", 0x66},
    {         "NMI_INTERRUPT_LMAC_FATAL", 0x70},
    {         "NMI_INTERRUPT_UMAC_FATAL", 0x71},
    {   "NMI_INTERRUPT_OTHER_LMAC_FATAL", 0x73},
    {          "NMI_INTERRUPT_ACTION_PT", 0x7C},
    {            "NMI_INTERRUPT_UNKNOWN", 0x84},
    {     "NMI_INTERRUPT_INST_ACTION_PT", 0x86},
};

const char *iwx_error_name(uint32_t error_id)
{
    for(size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++)
        if(errors[i].number == (error_id & ~0xF0000000u)) return errors[i].name;

    return "ADVANCED_SYSASSERT";
}