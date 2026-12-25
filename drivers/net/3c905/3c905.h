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
 * @file 3c905.h
 * @brief 3C905.SYS: the EtherLink XL's interrupt status bits, and what the driver decides from them away from the card.
 *
 * 3c905chip.c holds what decides from the registers' values alone, so that the host's unit tests compile it; 3c905.c
 * is the module, on DOS64's Linux driver interface.
 */

#ifndef DOS64_3C905_H
#define DOS64_3C905_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// IntStatus, read at 0Eh: the line is up while a cause set is enabled in both SetStatusEnb and SetIntrEnb.
#define TC905_INT_LATCH       0x0001
#define TC905_INT_HOST_ERROR  0x0002  ///< A bus error: only a reset clears it, AckIntr does not.
#define TC905_INT_TX_COMPLETE 0x0004
#define TC905_INT_RX_COMPLETE 0x0010
#define TC905_INT_REQUESTED   0x0040
#define TC905_INT_LINK_EVENT  0x0100
#define TC905_INT_DN_COMPLETE 0x0200
#define TC905_INT_UP_COMPLETE 0x0400
#define TC905_INT_CMD_BUSY    0x1000
/// The causes the driver enables.
#define TC905_INTERRUPTS \
    (TC905_INT_HOST_ERROR | TC905_INT_LINK_EVENT | TC905_INT_DN_COMPLETE | TC905_INT_UP_COMPLETE | TC905_INT_REQUESTED)
/// The causes AckIntr clears.
#define TC905_INT_ACK \
    (TC905_INT_LATCH | TC905_INT_REQUESTED | TC905_INT_LINK_EVENT | TC905_INT_DN_COMPLETE | TC905_INT_UP_COMPLETE)

    /**
     * The causes to leave enabled once the poll has seen @p status with @p enabled: hostError, which no acknowledgement
     * clears and which would hold the line up, is taken out once it came.
     */
    uint16_t tc905_enables_after(uint16_t status, uint16_t enabled);

#ifdef __cplusplus
}
#endif

#endif