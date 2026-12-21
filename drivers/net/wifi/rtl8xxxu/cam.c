// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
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
 * @file cam.c
 * @brief RTL8XXXU.SYS: the CAM's entries of the CCMP keys the chip encrypts and decrypts with.
 *
 * Ported from OpenBSD's rtwn.c (1.63), ISC license: rtwn_set_key() and rtwn_delete_key(), for CCMP only, through
 * rtwn_cam_write()'s CAMWRITE and CAMCMD. A group key takes the entry of its key ID, 0 to 3, with an address of zeros;
 * the pairwise key takes entry 4, with the access point's address. The RTL8188C, RTL8192C and RTL8188E have the same
 * CAM. Nothing here touches the device, so the host's unit tests compile it.
 */

#include "rtl8xxxu.h"

/** The bytes at @p p as a little-endian 32-bit word, as OpenBSD's LE_READ_4(). */
static uint32_t le32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

uint32_t rtl8xxxu_cam_command(uint32_t address)
{ return R92C_CAMCMD_POLLING | R92C_CAMCMD_WRITE | SM(R92C_CAMCMD_ADDR, address); }

/** Adds rtwn_cam_write()'s two register writes of @p data to CAM address @p address. */
static unsigned cam_write(rtl8xxxu_reg_write *writes, unsigned n, uint32_t address, uint32_t data)
{
    writes[n++] = (rtl8xxxu_reg_write){R92C_CAMWRITE, data};
    writes[n++] = (rtl8xxxu_reg_write){R92C_CAMCMD, rtl8xxxu_cam_command(address)};
    return n;
}

unsigned rtl8xxxu_cam_entry(bool group, uint8_t index) { return group ? index : RTL8XXXU_CAM_PAIRWISE; }

unsigned rtl8xxxu_cam_set(bool group, uint8_t index, const uint8_t peer[6], const uint8_t key[16],
                          rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES])
{
    static const uint8_t zero[6] = {0};
    const uint8_t       *mac     = group ? zero : peer;
    unsigned             entry   = rtl8xxxu_cam_entry(group, index);
    unsigned             n       = 0;

    // The key first.
    for(unsigned i = 0; i < 4; i++) n = cam_write(writes, n, R92C_CAM_KEY(entry, i), le32(key + 4 * i));

    // CTL0 last, since it makes the entry valid.
    n = cam_write(writes, n, R92C_CAM_CTL1(entry), le32(mac + 2));
    cam_write(writes, n, R92C_CAM_CTL0(entry),
              SM(R92C_CAM_ALGO, R92C_CAM_ALGO_AES) | SM(R92C_CAM_KEYID, index) |
                  SM(R92C_CAM_MACLO, (uint32_t)(mac[0] | mac[1] << 8)) | R92C_CAM_VALID);
    return entry;
}

unsigned rtl8xxxu_cam_clear(bool group, uint8_t index, rtl8xxxu_reg_write writes[RTL8XXXU_CAM_WRITES])
{
    unsigned entry = rtl8xxxu_cam_entry(group, index);
    unsigned n     = 0;

    // CTL0 first, which makes the entry invalid; then the address and the key.
    n = cam_write(writes, n, R92C_CAM_CTL0(entry), 0);
    n = cam_write(writes, n, R92C_CAM_CTL1(entry), 0);

    for(unsigned i = 0; i < 4; i++) n = cam_write(writes, n, R92C_CAM_KEY(entry, i), 0);

    return entry;
}