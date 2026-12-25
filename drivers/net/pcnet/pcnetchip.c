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
 * @file pcnetchip.c
 * @brief PCNET.SYS: the interrupt's acknowledgement, decided from CSR0 and CSR4, which the host's unit tests compile.
 */

#include "pcnet.h"

bool pcnet_acknowledge(uint16_t csr0, uint16_t csr4, pcnet_ack *ack)
{
    if(!(csr0 & PCNET_CSR0_INTR) || csr0 == 0xFFFF) return false;

    ack->csr0 = csr0 & PCNET_CSR0_ACK;

    // Written back as read, which clears the causes set and keeps the setup, but never UINTCMD, which would ask for
    // another user interrupt.
    ack->csr4       = csr4 & (uint16_t)~PCNET_CSR4_UINTCMD;
    ack->csr4_write = (csr4 & PCNET_CSR4_ACK) != 0;
    return true;
}