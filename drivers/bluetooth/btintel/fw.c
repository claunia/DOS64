// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file fw.c
 * @brief BTINTEL.SYS's firmware files, without the controller (D377).
 *
 * Written from FreeBSD's iwmbtfw (usr.sbin/bluetooth/iwmbtfw/iwmbt_fw.c, iwmbt_hw.c and main.c, BSD-2-Clause,
 * Copyright (c) 2019 Vladimir Kondratyev, (c) 2023 Future Crew LLC): the TLVs it reads, the files' names from the
 * CNVi's and CNVr's tops, the .sfi's layout (an RSA header of 644 bytes, then on the hardware variants from 17h an
 * ECDSA header of 320, then the commands) and how its commands are cut into Secure Send's fragments.
 */

#include "fw.h"

#define RSA_HEADER   644
#define ECDSA_HEADER 320
#define ECDSA_OFFSET RSA_HEADER
#define CSS_VERSION  8  ///< Where the CSS header's version is, in each header.

enum
{
    TLV_CNVI_TOP    = 0x10,
    TLV_CNVR_TOP    = 0x11,
    TLV_CNVI_BT     = 0x12,
    TLV_DEV_REV_ID  = 0x16,
    TLV_IMAGE_TYPE  = 0x1C,
    TLV_TIME_STAMP  = 0x1D,
    TLV_BUILD_TYPE  = 0x1E,
    TLV_BUILD_NUM   = 0x1F,
    TLV_SECURE_BOOT = 0x28,
    TLV_LIMITED_CCE = 0x2E,
    TLV_SBE_TYPE    = 0x2F,
    TLV_OTP_BDADDR  = 0x30,
};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

bool btintel_legacy_version(const uint8_t *reply, size_t length) { return length == 10 && reply[1] == 0x37; }

bool btintel_parse_version(const uint8_t *reply, size_t length, btintel_version *v)
{
    if(length < 1 || reply[0] != 0 || btintel_legacy_version(reply, length)) return false;

    *v = (btintel_version){0};

    for(size_t at = 1; at + 2 <= length;)
    {
        uint8_t        type = reply[at], size = reply[at + 1];
        const uint8_t *data = reply + at + 2;

        if(at + 2 + size > length) return false;

        switch(type)
        {
            case TLV_CNVI_TOP:
                if(size == 4) v->cnvi_top = le32(data);
                break;
            case TLV_CNVR_TOP:
                if(size == 4) v->cnvr_top = le32(data);
                break;
            case TLV_CNVI_BT:
                if(size == 4) v->cnvi_bt = le32(data);
                break;
            case TLV_DEV_REV_ID:
                if(size == 2) v->dev_rev_id = le16(data);
                break;
            case TLV_IMAGE_TYPE:
                if(size == 1) v->image = data[0];
                break;
            case TLV_TIME_STAMP:
                if(size == 2) v->timestamp = le16(data);
                break;
            case TLV_BUILD_TYPE:
                if(size == 1) v->build_type = data[0];
                break;
            case TLV_BUILD_NUM:
                if(size == 4) v->build_num = le32(data);
                break;
            case TLV_SECURE_BOOT:
                if(size == 1) v->secure_boot = data[0];
                break;
            case TLV_LIMITED_CCE:
                if(size == 1) v->limited_cce = data[0];
                break;
            case TLV_SBE_TYPE:
                if(size == 1) v->sbe_type = data[0];
                break;
            case TLV_OTP_BDADDR:
                if(size == 6)
                    for(int i = 0; i < 6; i++) v->otp_address[i] = data[i];
                break;
            default:
                break;
        }

        at += 2 + (size_t)size;
    }

    return true;
}

uint8_t btintel_hw_variant(const btintel_version *v) { return (uint8_t)(v->cnvi_bt >> 16 & 0x3F); }

/** A top's type and step, packed as the files are named: the step's nibble, then the type's 12 bits, swapped. */
static uint16_t pack_top(uint32_t top)
{ return (uint16_t)((top & 0x0F000000) >> 16 | (top & 0x0000000F) << 12 | (top & 0x00000FF0) >> 4); }

static size_t put(char *out, size_t size, size_t at, const char *text)
{
    for(; *text; text++)
        if(at + 1 < size) out[at++] = *text;

    return at;
}

static size_t put_hex16(char *out, size_t size, size_t at, uint16_t value)
{
    static const char digits[] = "0123456789abcdef";

    for(int shift = 12; shift >= 0; shift -= 4)
        if(at + 1 < size) out[at++] = digits[value >> shift & 0xF];

    return at;
}

void btintel_file_name(const btintel_version *v, const char *suffix, char *out, size_t size)
{
    if(!size) return;

    size_t at = put(out, size, 0, "ibt-");

    at      = put_hex16(out, size, at, pack_top(v->cnvi_top));
    at      = put(out, size, at, "-");
    at      = put_hex16(out, size, at, pack_top(v->cnvr_top));
    at      = put(out, size, at, ".");
    at      = put(out, size, at, suffix);
    out[at] = 0;
}

int btintel_send_sfi(const uint8_t *file, size_t size, uint8_t hw_variant, uint8_t sbe_type,
                     btintel_fragment_function send, void *context, uint32_t *boot_param)
{
    size_t header;
    int    error;

    *boot_param = 0;

    if(sbe_type > 1) return BTINTEL_E_FORMAT;

    if(hw_variant <= 0x14)
    {
        // An RSA header alone, of a CSS header of version 1.0.
        header = RSA_HEADER;

        if(size < header || le32(file + CSS_VERSION) != 0x00010000 || sbe_type != 0) return BTINTEL_E_FORMAT;
    }
    else if(hw_variant >= 0x17)
    {
        // An RSA header, then an ECDSA one of a CSS header of version 2.0.
        header = ECDSA_OFFSET + ECDSA_HEADER;

        if(size < header || file[ECDSA_OFFSET] != 0x06 || le32(file + ECDSA_OFFSET + CSS_VERSION) != 0x00020000)
            return BTINTEL_E_FORMAT;
    }
    else
        return BTINTEL_E_FORMAT;

    if(sbe_type == 0)
    {
        // The CSS header, the public key's two halves, its exponent's four bytes skipped, the signature's halves.
        if((error = send(context, 0x00, file + 0, 128)) < 0 || (error = send(context, 0x03, file + 128, 128)) < 0 ||
           (error = send(context, 0x03, file + 256, 128)) < 0 || (error = send(context, 0x02, file + 388, 128)) < 0 ||
           (error = send(context, 0x02, file + 516, 128)) < 0)
            return error;
    }
    else if((error = send(context, 0x00, file + ECDSA_OFFSET, 128)) < 0 ||
            (error = send(context, 0x03, file + ECDSA_OFFSET + 128, 96)) < 0 ||
            (error = send(context, 0x02, file + ECDSA_OFFSET + 224, 96)) < 0)
        return error;

    // The commands: as many as end four bytes aligned go together, in fragments of 252 bytes at most.
    size_t sent = header, ready = 0;

    while(size - sent - ready >= 3)
    {
        const uint8_t *command = file + sent + ready;
        size_t         length  = 3 + (size_t)command[2];

        if(sent + ready + length > size) return BTINTEL_E_FORMAT;

        if(le16(command) == BTINTEL_WRITE_BOOT && command[2] >= 4) *boot_param = le32(command + 3);

        ready += length;

        for(; ready >= BTINTEL_FRAGMENT; ready -= BTINTEL_FRAGMENT, sent += BTINTEL_FRAGMENT)
            if((error = send(context, 0x01, file + sent, BTINTEL_FRAGMENT)) < 0) return error;

        if(ready && ready % 4 == 0)
        {
            if((error = send(context, 0x01, file + sent, (uint8_t)ready)) < 0) return error;

            sent += ready;
            ready = 0;
        }
    }

    // Commands that never ended aligned, or bytes too few for one, would be a file not as Intel makes them.
    return ready || sent != size ? BTINTEL_E_FORMAT : 0;
}

int btintel_send_ddc(const uint8_t *file, size_t size, btintel_record_function send, void *context)
{
    for(size_t at = 0; at < size;)
    {
        size_t length = 1 + (size_t)file[at];
        int    error;

        if(at + length > size || length > 255) return BTINTEL_E_FORMAT;
        if((error = send(context, file + at, (uint8_t)length)) < 0) return error;

        at += length;
    }

    return 0;
}