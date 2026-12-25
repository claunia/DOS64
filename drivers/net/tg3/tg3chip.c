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
 * @file tg3chip.c
 * @brief TG3.SYS: the interrupt's decisions, from the status block and the PCI state register, which the host's unit
 * tests compile.
 */

#include "tg3.h"

bool tg3_interrupt_is_ours(uint32_t status, uint32_t pci_state)
{
    if(pci_state == 0xFFFFFFFF) return false;

    return (status & TG3_SB_UPDATED) || !(pci_state & TG3_PCISTATE_INT_NOT_ACTIVE);
}

bool tg3_poll_again(uint32_t status) { return (status & TG3_SB_UPDATED) != 0; }