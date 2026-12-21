// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2010 Damien Bergamini <damien.bergamini@free.fr>
 * Copyright (c) 2015 Stefan Sperling <stsp@openbsd.org>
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
 * @file tables.h
 * @brief The values RTL8XXXU.SYS writes to the RTL8188CUS, RTL8192CU and RTL8188EUS's MAC, baseband and RF as it starts
 * them, and the choice of them by chip and board.
 *
 * Ported from OpenBSD's r92creg.h (1.32, ISC license, by Damien Bergamini and Stefan Sperling), for the RTL8188C,
 * RTL8192C and RTL8188E on USB.
 */

#ifndef RTL8XXXU_TABLES_H
#define RTL8XXXU_TABLES_H

#include <stddef.h>
#include <stdint.h>

/** A MAC register's value. */
typedef struct
{
    uint16_t reg;
    uint8_t  val;
} rtl8xxxu_mac_value;

/** The baseband's registers and values, and the AGC table's. */
typedef struct
{
    size_t          count;
    const uint16_t *regs;
    const uint32_t *vals;
    size_t          agccount;
    const uint32_t *agcvals;
} rtl8xxxu_bb_prog;

/** An RF chain's registers and values; registers 0xf9 to 0xfe are waits. */
typedef struct
{
    size_t          count;
    const uint16_t *regs;
    const uint32_t *vals;
} rtl8xxxu_rf_prog;

/** The transmit gain of an RF chain for each group of channels and each rate. */
typedef struct
{
    uint8_t pwr[3][28];
} rtl8xxxu_txpwr;

extern const rtl8xxxu_mac_value rtl8192cu_mac[];
extern const size_t             rtl8192cu_mac_count;

extern const rtl8xxxu_bb_prog rtl8192ce_bb_prog;  ///< RTL8192C on a mini card.
extern const rtl8xxxu_bb_prog rtl8192cu_bb_prog;  ///< RTL8192C.
extern const rtl8xxxu_bb_prog rtl8188ce_bb_prog;  ///< RTL8188C on a mini card.
extern const rtl8xxxu_bb_prog rtl8188cu_bb_prog;  ///< RTL8188C.
extern const rtl8xxxu_bb_prog rtl8188ru_bb_prog;  ///< RTL8188C with a high-power amplifier, the RTL8188RU.

extern const rtl8xxxu_rf_prog rtl8192ce_rf_prog[2];
extern const rtl8xxxu_rf_prog rtl8188ce_rf_prog[1];
extern const rtl8xxxu_rf_prog rtl8188cu_rf_prog[1];
extern const rtl8xxxu_rf_prog rtl8188ru_rf_prog[1];

extern const rtl8xxxu_txpwr rtl8192cu_txagc[2];
extern const rtl8xxxu_txpwr rtl8188ru_txagc[1];

/// The RTL8188EU's: one program each, whatever the board.
extern const rtl8xxxu_mac_value rtl8188eu_mac[];
extern const size_t             rtl8188eu_mac_count;
extern const rtl8xxxu_bb_prog   rtl8188eu_bb_prog;
extern const rtl8xxxu_rf_prog   rtl8188eu_rf_prog[1];

/** The MAC's values for chip @p chip (RTL8XXXU_CHIP_*), and their count in @p count. */
const rtl8xxxu_mac_value *rtl8xxxu_mac_program(uint32_t chip, size_t *count);

/** The baseband's program for chip @p chip and board @p board_type, as urtwn_bb_init() chooses it. */
const rtl8xxxu_bb_prog *rtl8xxxu_bb_program(uint32_t chip, uint8_t board_type);

/** The RF's program, each chain's in turn, for chip @p chip and board @p board_type, as rtwn_rf_init() chooses it. */
const rtl8xxxu_rf_prog *rtl8xxxu_rf_program(uint32_t chip, uint8_t board_type);

#endif  // RTL8XXXU_TABLES_H