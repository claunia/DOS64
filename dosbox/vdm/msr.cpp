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
 * @file msr.cpp
 * @brief The memory type range registers DOS programs see in the VDM: a copy of their own, never the CPU's (D365).
 */

#include "msr.h"

#include <array>

namespace
{

constexpr unsigned variable_pairs = 8;

/// 36 bits of physical address, as the processors of the programs' time had: PHYSBASE and PHYSMASK keep bits 12-35.
constexpr uint64_t address_bits = 0xFFFFFF000ULL;

constexpr uint64_t mask_valid = 0x800;  ///< PHYSMASK's V bit: the pair is in use.

// The memory types.
constexpr uint64_t type_uc = 0, type_wc = 1, type_wt = 4, type_wp = 5, type_wb = 6;

/// The fixed ranges' MSRs, in the order of the copy: 64 KiB pieces of 0-7FFFFh, 16 KiB of 80000h-BFFFFh, 4 KiB of
/// C0000h-FFFFFh.
constexpr std::array<uint32_t, 11> fixed_msrs = {0x250, 0x258, 0x259, 0x268, 0x269, 0x26A,
                                                 0x26B, 0x26C, 0x26D, 0x26E, 0x26F};

/// MTRRCAP: VCNT 8, FIX (bit 8) and WC (bit 10).
constexpr uint64_t capabilities = variable_pairs | 0x100 | 0x400;

/// Eight bytes of memory type @p type, one for each range an MSR of the fixed ones covers.
constexpr uint64_t eight(uint64_t type) { return type * 0x0101010101010101ULL; }

struct Mtrrs
{
    uint64_t                                 default_type = 0;
    std::array<uint64_t, 2 * variable_pairs> variable{};
    std::array<uint64_t, fixed_msrs.size()>  fixed{};
};

/** The MTRRs as the VDM starts with them. */
Mtrrs initial()
{
    Mtrrs m;

    // Memory write-back by default, with the fixed (bit 10) and variable (bit 11) ranges on.
    m.default_type = type_wb | 0x400 | 0x800;

    // Conventional memory write-back, the VGA window (A0000h-BFFFFh) uncacheable, the adapter's and the system's
    // BIOS write-protected.
    m.fixed[0] = eight(type_wb);
    m.fixed[1] = eight(type_wb);
    m.fixed[2] = eight(type_uc);

    for(unsigned i = 3; i < fixed_msrs.size(); i++) m.fixed[i] = eight(type_wp);

    // The emulated adapter's linear framebuffer, 16 MiB at C0000000h, uncacheable.
    m.variable[0] = 0xC0000000ULL | type_uc;
    m.variable[1] = (~(0x1000000ULL - 1) & address_bits) | mask_valid;
    return m;
}

Mtrrs mtrrs = initial();

bool valid_type(uint64_t type) { return type == type_uc || type == type_wc || (type >= type_wt && type <= type_wb); }

int fixed_index(uint32_t msr)
{
    for(unsigned i = 0; i < fixed_msrs.size(); i++)
        if(fixed_msrs[i] == msr) return static_cast<int>(i);

    return -1;
}

bool variable_msr(uint32_t msr)
{ return msr >= VDM_MSR_MTRR_PHYSBASE0 && msr < VDM_MSR_MTRR_PHYSBASE0 + 2 * variable_pairs; }

}  // namespace

void VDM_ResetMsrs() { mtrrs = initial(); }

bool VDM_ReadMsr(uint32_t msr, uint64_t *value)
{
    if(msr == VDM_MSR_MTRRCAP)
        *value = capabilities;
    else if(msr == VDM_MSR_MTRR_DEF_TYPE)
        *value = mtrrs.default_type;
    else if(variable_msr(msr))
        *value = mtrrs.variable[msr - VDM_MSR_MTRR_PHYSBASE0];
    else if(const int i = fixed_index(msr); i >= 0)
        *value = mtrrs.fixed[static_cast<unsigned>(i)];
    else
        return false;

    return true;
}

bool VDM_WriteMsr(uint32_t msr, uint64_t value)
{
    if(msr == VDM_MSR_MTRR_DEF_TYPE)
    {
        if((value & ~0xCFFULL) || !valid_type(value & 0xFF)) return false;

        mtrrs.default_type = value;
        return true;
    }

    if(variable_msr(msr))
    {
        const unsigned index = msr - VDM_MSR_MTRR_PHYSBASE0;

        // PHYSBASE: the address and a type; PHYSMASK: the mask and V.
        if(index & 1)
        {
            if(value & ~(address_bits | mask_valid)) return false;
        }
        else if((value & ~(address_bits | 0xFF)) || !valid_type(value & 0xFF))
            return false;

        mtrrs.variable[index] = value;
        return true;
    }

    if(const int i = fixed_index(msr); i >= 0)
    {
        for(unsigned b = 0; b < 8; b++)
            if(!valid_type((value >> (8 * b)) & 0xFF)) return false;

        mtrrs.fixed[static_cast<unsigned>(i)] = value;
        return true;
    }

    return false;
}