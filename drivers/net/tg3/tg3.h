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
 * @file tg3.h
 * @brief TG3.SYS: the Tigon3's interrupt registers, and what the driver decides from them away from the chip.
 *
 * tg3chip.c holds what decides from the registers' values alone, so that the host's unit tests compile it; tg3.c is
 * the module, on DOS64's Linux driver interface.
 */

#ifndef DOS64_TG3_H
#define DOS64_TG3_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Miscellaneous host control, in PCI configuration space at 68h.
#define TG3_MHC_CLEAR_INT       0x00000001  ///< A one written takes INTA down.
#define TG3_MHC_MASK_PCI_INT    0x00000002  ///< Keeps INTA from asserting, whatever the chip wants.
#define TG3_MHC_PCISTATE_RW     0x00000010
#define TG3_MHC_INDIRECT_ACCESS 0x00000080

/// Registers in host order, indirect access and PCI state writable, with the interrupt masked or not.
#define TG3_MHC_SETUP (TG3_MHC_PCISTATE_RW | TG3_MHC_INDIRECT_ACCESS)

/**
 * The PCI state register, at 70h in configuration space and in the registers' first 256 bytes, which mirror it:
 * INT_NOT_ACTIVE is clear while the chip asserts INTA.
 */
#define TG3_REG_PCI_STATE           0x0070
#define TG3_PCISTATE_INT_NOT_ACTIVE 0x00000002

/**
 * Interrupt mailbox 0: a one written masks the interrupt and takes the line down, a zero unmasks it. The chip does not
 * interrupt again for a status block written while it was masked.
 */
#define TG3_REG_INT_MAILBOX 0x0204

/// The status block's first word.
#define TG3_SB_UPDATED      0x00000001  ///< The host coalescing engine wrote the block; the host clears it.
#define TG3_SB_LINK_CHANGED 0x00000002

    /**
     * Whether an interrupt is the card's, from the status block's first word and the PCI state register: an updated
     * status block, or INTA asserted, which can reach the processor before the block's write does. False on a line
     * another card asserted, and for a card gone (all ones).
     */
    bool tg3_interrupt_is_ours(uint32_t status, uint32_t pci_state);

    /**
     * After the poll has unmasked the interrupt, from the status block's first word read then: whether the poll must
     * run again, the block having been written while the interrupt was masked, which the chip does not tell again.
     */
    bool tg3_poll_again(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif