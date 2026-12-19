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
 * @file cpuid.h
 * @brief SYSINFO's processor: what CPUID tells, decoded.
 */

#ifndef DOS64_SYSINFO_CPUID_H
#define DOS64_SYSINFO_CPUID_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Runs CPUID: EAX, EBX, ECX and EDX of leaf @p leaf, subleaf @p subleaf, into @p out. */
    typedef void (*cpuid_function)(uint32_t leaf, uint32_t subleaf, uint32_t out[4]);

    /** The processor's own CPUID. */
    void cpuid_native(uint32_t leaf, uint32_t subleaf, uint32_t out[4]);

#define CPU_CACHES_MAX 8

    typedef struct
    {
        uint8_t  level;
        char     type;  ///< 'D' data, 'I' instructions, 'U' both.
        uint32_t size_kb, ways, line, sets, shared_by;
    } cpu_cache;

    typedef struct
    {
        char        vendor[13];
        char        brand[49];       ///< Without the blanks the firmware pads it with.
        char        hypervisor[13];  ///< The hypervisor's signature, when the processor runs under one.
        const char *codename;        ///< As "Skylake" or "Zen 3", or NULL when the table has none.
        uint32_t    max_leaf, max_extended;
        uint32_t    signature;                      ///< Leaf 1's EAX.
        uint32_t    family, model, stepping, type;  ///< With the extended family and model added in.
        uint32_t    apic_id;
        uint32_t    logical;  ///< Logical processors in the package, 0 when CPUID does not say.
        uint32_t    cores;    ///< Cores in the package, 0 when CPUID does not say.
        uint32_t    physical_bits, linear_bits;
        uint32_t    base_mhz, max_mhz, bus_mhz;  ///< Leaf 0x16's, 0 when it has none.
        cpu_cache   caches[CPU_CACHES_MAX];
        unsigned    cache_count;
        uint32_t    registers[8][4];  ///< Leaves 1, 7.0, 7.1, 0x80000001, 6, 0xD.1, 0x80000007, 0x80000008.
    } cpu_info;

    void cpuid_decode(cpuid_function cpuid, cpu_info *out);

    /** A feature CPUID tells: where, and its name and meaning. */
    typedef struct
    {
        uint8_t     set;  ///< Which of cpu_info's registers: 0 leaf 1, 1 leaf 7.0, and so on.
        uint8_t     reg;  ///< 0 EAX, 1 EBX, 2 ECX, 3 EDX.
        uint8_t     bit;
        const char *name;
        const char *description;
    } cpu_feature;

    /** Every feature known, in order; @p count gets how many. */
    const cpu_feature *cpuid_features(size_t *count);

    bool cpuid_has(const cpu_info *info, const cpu_feature *feature);

    /** Whether the processor has the feature called @p name, as "avx2". */
    bool cpuid_has_named(const cpu_info *info, const char *name);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_CPUID_H