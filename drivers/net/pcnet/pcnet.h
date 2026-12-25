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
 * @file pcnet.h
 * @brief PCNET.SYS: the PCnet chips' interrupt registers, and what the driver does with them away from the chip.
 *
 * pcnetchip.c holds what decides from the registers' values alone, so that the host's unit tests compile it; pcnet.c
 * is the module, on DOS64's Linux driver interface.
 */

#ifndef DOS64_PCNET_H
#define DOS64_PCNET_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PCNET_CSR0_INIT 0x0001
#define PCNET_CSR0_STRT 0x0002
#define PCNET_CSR0_STOP 0x0004
#define PCNET_CSR0_TDMD 0x0008
#define PCNET_CSR0_IENA 0x0040
#define PCNET_CSR0_INTR 0x0080
#define PCNET_CSR0_IDON 0x0100
#define PCNET_CSR0_TINT 0x0200
#define PCNET_CSR0_RINT 0x0400
#define PCNET_CSR0_MERR 0x0800
#define PCNET_CSR0_MISS 0x1000
#define PCNET_CSR0_CERR 0x2000
#define PCNET_CSR0_BABL 0x4000
/// CSR0's interrupt causes, which a one written clears.
#define PCNET_CSR0_ACK                                                                                           \
    (PCNET_CSR0_IDON | PCNET_CSR0_TINT | PCNET_CSR0_RINT | PCNET_CSR0_MERR | PCNET_CSR0_MISS | PCNET_CSR0_CERR | \
     PCNET_CSR0_BABL)

/// CSR4, test and features control: interrupt causes beside CSR0's, each with its mask bit, which reset sets.
#define PCNET_CSR4_JABM     0x0001
#define PCNET_CSR4_JAB      0x0002  ///< Jabber.
#define PCNET_CSR4_TXSTRTM  0x0004
#define PCNET_CSR4_TXSTRT   0x0008  ///< A frame started going out: set at every transmission.
#define PCNET_CSR4_RCVCCOM  0x0010
#define PCNET_CSR4_RCVCCO   0x0020  ///< The receive collision counter overflowed.
#define PCNET_CSR4_UINT     0x0040  ///< The user interrupt UINTCMD asked for.
#define PCNET_CSR4_UINTCMD  0x0080
#define PCNET_CSR4_MFCOM    0x0100
#define PCNET_CSR4_MFCO     0x0200  ///< The missed frame counter overflowed.
#define PCNET_CSR4_APAD_XMT 0x0800  ///< The chip pads short frames.
#define PCNET_CSR4_DMAPLUS  0x4000
/// CSR4's interrupt causes, which a one written clears.
#define PCNET_CSR4_ACK      (PCNET_CSR4_JAB | PCNET_CSR4_TXSTRT | PCNET_CSR4_RCVCCO | PCNET_CSR4_UINT | PCNET_CSR4_MFCO)

/**
 * CSR4 as the driver programs it: short frames padded, and CSR4's own causes kept masked. The chip raises INTR for any
 * unmasked one, and the driver wants none of them: TXSTRT, unmasked, would hold the interrupt at every frame sent.
 */
#define PCNET_CSR4_SETUP                                                                                     \
    (PCNET_CSR4_APAD_XMT | PCNET_CSR4_DMAPLUS | PCNET_CSR4_MFCOM | PCNET_CSR4_RCVCCOM | PCNET_CSR4_TXSTRTM | \
     PCNET_CSR4_JABM)

    /** What the interrupt handler writes back to acknowledge an interrupt. */
    typedef struct pcnet_ack
    {
        uint16_t csr0;        ///< CSR0's causes, with IENA clear until the poll is done.
        uint16_t csr4;        ///< CSR4 with its causes, its setup kept, written when csr4_write says.
        bool     csr4_write;  ///< Whether CSR4 holds a cause to clear.
    } pcnet_ack;

    /**
     * Decides how to acknowledge the interrupt CSR0 and CSR4, read in the handler, show: false when the chip is not
     * interrupting (CSR0's INTR clear) or is gone (all ones). Every cause set is cleared, CSR0's and CSR4's, as the
     * chip's INTR, and with it its interrupt line, stays up while any unmasked cause is set.
     */
    bool pcnet_acknowledge(uint16_t csr0, uint16_t csr4, pcnet_ack *ack);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PCNET_H