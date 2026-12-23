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
 * @file fw.h
 * @brief BTINTEL.SYS's firmware files, without the controller (D377): Intel Read Version's TLVs, the files' names,
 * the Secure Send fragments of a .sfi and the records of a .ddc.
 *
 * Written from FreeBSD's iwmbtfw (usr.sbin/bluetooth/iwmbtfw, BSD-2-Clause, Vladimir Kondratyev and Future Crew LLC),
 * whose ways of reading the TLVs, naming the files, cutting the .sfi into Secure Send's fragments and finding the boot
 * parameter are used here.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_BTINTEL_FW_H
#define DOS64_DRIVERS_BLUETOOTH_BTINTEL_FW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define BTINTEL_READ_VERSION  0xFC05  ///< Intel Read Version; with FFh, its TLVs.
#define BTINTEL_RESET         0xFC01  ///< Intel Reset: boots the firmware loaded.
#define BTINTEL_SECURE_SEND   0xFC09  ///< A fragment of the .sfi: its type, then up to 252 bytes.
#define BTINTEL_WRITE_BOOT    0xFC0E  ///< In the .sfi's commands: its parameter is the firmware's boot address.
#define BTINTEL_SET_EVENTS    0xFC52  ///< Intel Set Event Mask.
#define BTINTEL_WRITE_DDC     0xFC8B  ///< A record of the .ddc, its length byte first.
#define BTINTEL_EVENT_BOOTED  0x02    ///< The vendor event (FFh) that tells the firmware booted.
#define BTINTEL_EVENT_LOADED  0x06    ///< The vendor event that tells the result of Secure Send.
#define BTINTEL_FRAGMENT      252     ///< Bytes of a Secure Send fragment at most.
#define BTINTEL_IMAGE_BOOT    0x01    ///< The image type of the bootloader.
#define BTINTEL_IMAGE_RUNNING 0x03    ///< The image type of the firmware.

#define BTINTEL_E_FORMAT (-1)  ///< A file or an answer not as it should be.

    /** What Intel Read Version's TLVs tell. */
    typedef struct
    {
        uint32_t cnvi_top, cnvr_top;  ///< The CNVi's and the CNVr's top: they name the files.
        uint32_t cnvi_bt;             ///< Its platform (bits 8-15) and its hardware variant (bits 16-21).
        uint16_t dev_rev_id;
        uint8_t  image;  ///< BTINTEL_IMAGE_*.
        uint16_t timestamp;
        uint8_t  build_type;
        uint32_t build_num;
        uint8_t  secure_boot, limited_cce, sbe_type;  ///< sbe_type: 0 RSA, 1 ECDSA.
        uint8_t  otp_address[6];
    } btintel_version;

    /**
     * Reads Intel Read Version's return parameters, the status first: false when the status is not 0, when they are
     * the version older controllers answer with, or when a TLV runs past their end.
     */
    bool btintel_parse_version(const uint8_t *reply, size_t length, btintel_version *version);

    /** Whether Intel Read Version's return parameters are the version older controllers answer with, before TLVs. */
    bool btintel_legacy_version(const uint8_t *reply, size_t length);

    /** The hardware variant of @p version. */
    uint8_t btintel_hw_variant(const btintel_version *version);

    /** The file of @p version with @p suffix ("sfi", "ddc"), as "ibt-0041-0041.sfi", in @p out. */
    void btintel_file_name(const btintel_version *version, const char *suffix, char *out, size_t size);

    /** Sends a Secure Send fragment of @p type: 0, or a negative number that stops the sending. */
    typedef int (*btintel_fragment_function)(void *context, uint8_t type, const uint8_t *data, uint8_t length);

    /**
     * Sends a .sfi of @p size bytes through @p send: its CSS header, public key and signature, RSA's (@p sbe_type 0)
     * or ECDSA's (1), then its commands, in fragments that end where a command does, four bytes aligned, or are 252
     * bytes long. The boot address goes to @p boot_param (0 when the file has none). 0, BTINTEL_E_FORMAT for a file
     * not of @p hw_variant's layout, or @p send's error.
     */
    int btintel_send_sfi(const uint8_t *file, size_t size, uint8_t hw_variant, uint8_t sbe_type,
                         btintel_fragment_function send, void *context, uint32_t *boot_param);

    /** Sends a .ddc record, its length byte first, @p length bytes: 0, or a negative number that stops. */
    typedef int (*btintel_record_function)(void *context, const uint8_t *record, uint8_t length);

    /** Sends each record of a .ddc of @p size bytes: 0, BTINTEL_E_FORMAT for one cut short, or @p send's error. */
    int btintel_send_ddc(const uint8_t *file, size_t size, btintel_record_function send, void *context);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_DRIVERS_BLUETOOTH_BTINTEL_FW_H