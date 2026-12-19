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
 * @file cpuid.c
 * @brief SYSINFO's processor: CPUID decoded, from Intel's and AMD's manuals.
 *
 * The vendor, the brand string, the family, model and stepping with their extended parts, the codename from a table
 * of the families and models known, the topology, the caches (leaf 4, or AMD's 0x8000001D and 0x80000005-6), the
 * address sizes, the frequencies of leaf 0x16, the hypervisor's signature, and every feature flag in a table.
 */

#include "cpuid.h"

#include <string.h>

void cpuid_native(uint32_t leaf, uint32_t subleaf, uint32_t out[4])
{
#if defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("cpuid" : "=a"(out[0]), "=b"(out[1]), "=c"(out[2]), "=d"(out[3]) : "a"(leaf), "c"(subleaf));
#else
    (void)leaf;
    (void)subleaf;
    memset(out, 0, 16);
#endif
}

enum
{
    SET_1,
    SET_7,
    SET_7_1,
    SET_EXT_1,
    SET_6,
    SET_D_1,
    SET_EXT_7,
    SET_EXT_8,
};

enum
{
    EAX,
    EBX,
    ECX,
    EDX,
};

#define F(set, reg, bit, name, description) {set, reg, bit, name, description}

static const cpu_feature features[] = {
    F(SET_1, EDX, 0, "fpu", "x87 floating point unit"),
    F(SET_1, EDX, 1, "vme", "Virtual 8086 mode extensions"),
    F(SET_1, EDX, 2, "de", "Debugging extensions"),
    F(SET_1, EDX, 3, "pse", "Page size extension"),
    F(SET_1, EDX, 4, "tsc", "Time stamp counter"),
    F(SET_1, EDX, 5, "msr", "Model-specific registers"),
    F(SET_1, EDX, 6, "pae", "Physical address extension"),
    F(SET_1, EDX, 7, "mce", "Machine check exception"),
    F(SET_1, EDX, 8, "cx8", "CMPXCHG8B"),
    F(SET_1, EDX, 9, "apic", "On-chip APIC"),
    F(SET_1, EDX, 11, "sep", "SYSENTER and SYSEXIT"),
    F(SET_1, EDX, 12, "mtrr", "Memory type range registers"),
    F(SET_1, EDX, 13, "pge", "Page global enable"),
    F(SET_1, EDX, 14, "mca", "Machine check architecture"),
    F(SET_1, EDX, 15, "cmov", "Conditional moves"),
    F(SET_1, EDX, 16, "pat", "Page attribute table"),
    F(SET_1, EDX, 17, "pse36", "36-bit page size extension"),
    F(SET_1, EDX, 18, "psn", "Processor serial number"),
    F(SET_1, EDX, 19, "clflush", "CLFLUSH"),
    F(SET_1, EDX, 21, "ds", "Debug store"),
    F(SET_1, EDX, 22, "acpi", "Thermal monitor and clock control"),
    F(SET_1, EDX, 23, "mmx", "MMX"),
    F(SET_1, EDX, 24, "fxsr", "FXSAVE and FXRSTOR"),
    F(SET_1, EDX, 25, "sse", "SSE"),
    F(SET_1, EDX, 26, "sse2", "SSE2"),
    F(SET_1, EDX, 27, "ss", "Self snoop"),
    F(SET_1, EDX, 28, "htt", "Hyper-threading"),
    F(SET_1, EDX, 29, "tm", "Thermal monitor"),
    F(SET_1, EDX, 31, "pbe", "Pending break enable"),
    F(SET_1, ECX, 0, "sse3", "SSE3"),
    F(SET_1, ECX, 1, "pclmulqdq", "Carry-less multiplication"),
    F(SET_1, ECX, 2, "dtes64", "64-bit debug store"),
    F(SET_1, ECX, 3, "monitor", "MONITOR and MWAIT"),
    F(SET_1, ECX, 4, "ds_cpl", "CPL-qualified debug store"),
    F(SET_1, ECX, 5, "vmx", "Intel virtualization (VT-x)"),
    F(SET_1, ECX, 6, "smx", "Safer mode extensions"),
    F(SET_1, ECX, 7, "est", "Enhanced SpeedStep"),
    F(SET_1, ECX, 8, "tm2", "Thermal monitor 2"),
    F(SET_1, ECX, 9, "ssse3", "Supplemental SSE3"),
    F(SET_1, ECX, 10, "cnxt_id", "L1 context ID"),
    F(SET_1, ECX, 11, "sdbg", "Silicon debug"),
    F(SET_1, ECX, 12, "fma", "Fused multiply-add (FMA3)"),
    F(SET_1, ECX, 13, "cx16", "CMPXCHG16B"),
    F(SET_1, ECX, 14, "xtpr", "xTPR update control"),
    F(SET_1, ECX, 15, "pdcm", "Perfmon and debug capability"),
    F(SET_1, ECX, 17, "pcid", "Process-context identifiers"),
    F(SET_1, ECX, 18, "dca", "Direct cache access"),
    F(SET_1, ECX, 19, "sse4_1", "SSE4.1"),
    F(SET_1, ECX, 20, "sse4_2", "SSE4.2"),
    F(SET_1, ECX, 21, "x2apic", "x2APIC"),
    F(SET_1, ECX, 22, "movbe", "MOVBE"),
    F(SET_1, ECX, 23, "popcnt", "POPCNT"),
    F(SET_1, ECX, 24, "tsc_deadline", "TSC deadline timer"),
    F(SET_1, ECX, 25, "aes", "AES instructions"),
    F(SET_1, ECX, 26, "xsave", "XSAVE"),
    F(SET_1, ECX, 27, "osxsave", "XSAVE enabled by the system"),
    F(SET_1, ECX, 28, "avx", "AVX"),
    F(SET_1, ECX, 29, "f16c", "Half-precision conversion"),
    F(SET_1, ECX, 30, "rdrand", "RDRAND"),
    F(SET_1, ECX, 31, "hypervisor", "Running under a hypervisor"),
    F(SET_7, EBX, 0, "fsgsbase", "RDFSBASE and the others"),
    F(SET_7, EBX, 1, "tsc_adjust", "TSC adjust MSR"),
    F(SET_7, EBX, 2, "sgx", "Software guard extensions"),
    F(SET_7, EBX, 3, "bmi1", "Bit manipulation 1"),
    F(SET_7, EBX, 4, "hle", "Hardware lock elision"),
    F(SET_7, EBX, 5, "avx2", "AVX2"),
    F(SET_7, EBX, 6, "fdp_excptn", "FPU data pointer on exceptions only"),
    F(SET_7, EBX, 7, "smep", "Supervisor mode execution prevention"),
    F(SET_7, EBX, 8, "bmi2", "Bit manipulation 2"),
    F(SET_7, EBX, 9, "erms", "Enhanced REP MOVSB and STOSB"),
    F(SET_7, EBX, 10, "invpcid", "INVPCID"),
    F(SET_7, EBX, 11, "rtm", "Restricted transactional memory"),
    F(SET_7, EBX, 12, "pqm", "Platform QoS monitoring"),
    F(SET_7, EBX, 13, "fpu_csds", "FPU CS and DS deprecated"),
    F(SET_7, EBX, 14, "mpx", "Memory protection extensions"),
    F(SET_7, EBX, 15, "pqe", "Platform QoS enforcement"),
    F(SET_7, EBX, 16, "avx512f", "AVX-512 foundation"),
    F(SET_7, EBX, 17, "avx512dq", "AVX-512 doubleword and quadword"),
    F(SET_7, EBX, 18, "rdseed", "RDSEED"),
    F(SET_7, EBX, 19, "adx", "Multi-precision add-carry"),
    F(SET_7, EBX, 20, "smap", "Supervisor mode access prevention"),
    F(SET_7, EBX, 21, "avx512ifma", "AVX-512 integer fused multiply-add"),
    F(SET_7, EBX, 23, "clflushopt", "CLFLUSHOPT"),
    F(SET_7, EBX, 24, "clwb", "CLWB"),
    F(SET_7, EBX, 25, "intel_pt", "Processor trace"),
    F(SET_7, EBX, 26, "avx512pf", "AVX-512 prefetch"),
    F(SET_7, EBX, 27, "avx512er", "AVX-512 exponential and reciprocal"),
    F(SET_7, EBX, 28, "avx512cd", "AVX-512 conflict detection"),
    F(SET_7, EBX, 29, "sha", "SHA instructions"),
    F(SET_7, EBX, 30, "avx512bw", "AVX-512 byte and word"),
    F(SET_7, EBX, 31, "avx512vl", "AVX-512 vector length"),
    F(SET_7, ECX, 0, "prefetchwt1", "PREFETCHWT1"),
    F(SET_7, ECX, 1, "avx512vbmi", "AVX-512 vector bit manipulation"),
    F(SET_7, ECX, 2, "umip", "User-mode instruction prevention"),
    F(SET_7, ECX, 3, "pku", "Protection keys for user pages"),
    F(SET_7, ECX, 4, "ospke", "Protection keys enabled by the system"),
    F(SET_7, ECX, 5, "waitpkg", "UMONITOR, UMWAIT and TPAUSE"),
    F(SET_7, ECX, 6, "avx512vbmi2", "AVX-512 vector bit manipulation 2"),
    F(SET_7, ECX, 7, "cet_ss", "Control-flow shadow stack"),
    F(SET_7, ECX, 8, "gfni", "Galois field instructions"),
    F(SET_7, ECX, 9, "vaes", "Vector AES"),
    F(SET_7, ECX, 10, "vpclmulqdq", "Vector carry-less multiplication"),
    F(SET_7, ECX, 11, "avx512vnni", "AVX-512 vector neural network"),
    F(SET_7, ECX, 12, "avx512bitalg", "AVX-512 bit algorithms"),
    F(SET_7, ECX, 13, "tme", "Total memory encryption"),
    F(SET_7, ECX, 14, "avx512vpopcntdq", "AVX-512 population count"),
    F(SET_7, ECX, 16, "la57", "57-bit linear addresses (5-level paging)"),
    F(SET_7, ECX, 22, "rdpid", "RDPID"),
    F(SET_7, ECX, 23, "kl", "Key locker"),
    F(SET_7, ECX, 25, "cldemote", "Cache line demote"),
    F(SET_7, ECX, 27, "movdiri", "MOVDIRI"),
    F(SET_7, ECX, 28, "movdir64b", "MOVDIR64B"),
    F(SET_7, ECX, 29, "enqcmd", "Enqueue stores"),
    F(SET_7, ECX, 30, "sgx_lc", "SGX launch configuration"),
    F(SET_7, ECX, 31, "pks", "Protection keys for supervisor pages"),
    F(SET_7, EDX, 2, "avx512_4vnniw", "AVX-512 4-register neural network"),
    F(SET_7, EDX, 3, "avx512_4fmaps", "AVX-512 4-register multiply-accumulate"),
    F(SET_7, EDX, 4, "fsrm", "Fast short REP MOVSB"),
    F(SET_7, EDX, 5, "uintr", "User interrupts"),
    F(SET_7, EDX, 8, "avx512_vp2intersect", "AVX-512 intersection"),
    F(SET_7, EDX, 10, "md_clear", "VERW clears CPU buffers"),
    F(SET_7, EDX, 14, "serialize", "SERIALIZE"),
    F(SET_7, EDX, 15, "hybrid", "Hybrid of core types"),
    F(SET_7, EDX, 16, "tsxldtrk", "TSX suspend load address tracking"),
    F(SET_7, EDX, 18, "pconfig", "Platform configuration"),
    F(SET_7, EDX, 20, "cet_ibt", "Control-flow indirect branch tracking"),
    F(SET_7, EDX, 22, "amx_bf16", "AMX bfloat16"),
    F(SET_7, EDX, 23, "avx512_fp16", "AVX-512 half precision"),
    F(SET_7, EDX, 24, "amx_tile", "AMX tiles"),
    F(SET_7, EDX, 25, "amx_int8", "AMX 8-bit integers"),
    F(SET_7, EDX, 26, "ibrs_ibpb", "Indirect branch restrictions"),
    F(SET_7, EDX, 27, "stibp", "Single thread indirect branch predictors"),
    F(SET_7, EDX, 28, "l1d_flush", "L1 data cache flush"),
    F(SET_7, EDX, 29, "arch_capabilities", "Architectural capabilities MSR"),
    F(SET_7, EDX, 31, "ssbd", "Speculative store bypass disable"),
    F(SET_7_1, EAX, 4, "avx_vnni", "AVX neural network"),
    F(SET_7_1, EAX, 5, "avx512_bf16", "AVX-512 bfloat16"),
    F(SET_7_1, EAX, 10, "fzrm", "Fast zero-length REP MOVSB"),
    F(SET_7_1, EAX, 11, "fsrs", "Fast short REP STOSB"),
    F(SET_7_1, EAX, 12, "fsrc", "Fast short REP CMPSB and SCASB"),
    F(SET_7_1, EAX, 22, "hreset", "History reset"),
    F(SET_7_1, EAX, 23, "avx_ifma", "AVX integer fused multiply-add"),
    F(SET_7_1, EAX, 26, "lam", "Linear address masking"),
    F(SET_7_1, EDX, 19, "avx10", "AVX10"),
    F(SET_EXT_1, ECX, 0, "lahf_lm", "LAHF and SAHF in long mode"),
    F(SET_EXT_1, ECX, 1, "cmp_legacy", "Core multi-processing legacy mode"),
    F(SET_EXT_1, ECX, 2, "svm", "AMD virtualization (AMD-V)"),
    F(SET_EXT_1, ECX, 3, "extapic", "Extended APIC space"),
    F(SET_EXT_1, ECX, 4, "cr8_legacy", "CR8 in 32-bit mode"),
    F(SET_EXT_1, ECX, 5, "abm", "Advanced bit manipulation (LZCNT)"),
    F(SET_EXT_1, ECX, 6, "sse4a", "SSE4a"),
    F(SET_EXT_1, ECX, 7, "misalignsse", "Misaligned SSE mode"),
    F(SET_EXT_1, ECX, 8, "3dnowprefetch", "PREFETCH and PREFETCHW"),
    F(SET_EXT_1, ECX, 9, "osvw", "OS visible workarounds"),
    F(SET_EXT_1, ECX, 10, "ibs", "Instruction-based sampling"),
    F(SET_EXT_1, ECX, 11, "xop", "Extended operations"),
    F(SET_EXT_1, ECX, 12, "skinit", "SKINIT and STGI"),
    F(SET_EXT_1, ECX, 13, "wdt", "Watchdog timer"),
    F(SET_EXT_1, ECX, 15, "lwp", "Lightweight profiling"),
    F(SET_EXT_1, ECX, 16, "fma4", "Fused multiply-add (FMA4)"),
    F(SET_EXT_1, ECX, 17, "tce", "Translation cache extension"),
    F(SET_EXT_1, ECX, 21, "tbm", "Trailing bit manipulation"),
    F(SET_EXT_1, ECX, 22, "topoext", "Topology extensions"),
    F(SET_EXT_1, ECX, 23, "perfctr_core", "Core performance counter extensions"),
    F(SET_EXT_1, ECX, 24, "perfctr_nb", "Northbridge performance counters"),
    F(SET_EXT_1, ECX, 26, "bpext", "Data breakpoint extensions"),
    F(SET_EXT_1, ECX, 27, "ptsc", "Performance time stamp counter"),
    F(SET_EXT_1, ECX, 28, "perfctr_llc", "Last level cache performance counters"),
    F(SET_EXT_1, ECX, 29, "mwaitx", "MONITORX and MWAITX"),
    F(SET_EXT_1, EDX, 11, "syscall", "SYSCALL and SYSRET"),
    F(SET_EXT_1, EDX, 19, "mp", "Multiprocessor capable"),
    F(SET_EXT_1, EDX, 20, "nx", "No-execute pages"),
    F(SET_EXT_1, EDX, 22, "mmxext", "AMD MMX extensions"),
    F(SET_EXT_1, EDX, 25, "fxsr_opt", "Fast FXSAVE and FXRSTOR"),
    F(SET_EXT_1, EDX, 26, "pdpe1gb", "1 GB pages"),
    F(SET_EXT_1, EDX, 27, "rdtscp", "RDTSCP"),
    F(SET_EXT_1, EDX, 29, "lm", "Long mode (x86-64)"),
    F(SET_EXT_1, EDX, 30, "3dnowext", "3DNow! extensions"),
    F(SET_EXT_1, EDX, 31, "3dnow", "3DNow!"),
    F(SET_6, EAX, 0, "dts", "Digital thermal sensor"),
    F(SET_6, EAX, 1, "turbo", "Turbo Boost"),
    F(SET_6, EAX, 2, "arat", "APIC timer always running"),
    F(SET_6, EAX, 4, "pln", "Power limit notification"),
    F(SET_6, EAX, 6, "pts", "Package thermal status"),
    F(SET_6, EAX, 7, "hwp", "Hardware-controlled performance states"),
    F(SET_D_1, EAX, 0, "xsaveopt", "XSAVEOPT"),
    F(SET_D_1, EAX, 1, "xsavec", "XSAVEC"),
    F(SET_D_1, EAX, 2, "xgetbv1", "XGETBV with ECX 1"),
    F(SET_D_1, EAX, 3, "xsaves", "XSAVES and XRSTORS"),
    F(SET_EXT_7, EDX, 0, "ts", "Temperature sensor"),
    F(SET_EXT_7, EDX, 7, "hw_pstate", "Hardware P-states"),
    F(SET_EXT_7, EDX, 8, "constant_tsc", "Invariant TSC"),
    F(SET_EXT_7, EDX, 9, "cpb", "Core performance boost"),
    F(SET_EXT_8, EBX, 0, "clzero", "CLZERO"),
    F(SET_EXT_8, EBX, 1, "irperf", "Instructions retired counter"),
    F(SET_EXT_8, EBX, 4, "rdpru", "RDPRU"),
    F(SET_EXT_8, EBX, 9, "wbnoinvd", "WBNOINVD"),
};

const cpu_feature *cpuid_features(size_t *count)
{
    *count = sizeof(features) / sizeof(features[0]);
    return features;
}

bool cpuid_has(const cpu_info *info, const cpu_feature *f) { return info->registers[f->set][f->reg] >> f->bit & 1; }

bool cpuid_has_named(const cpu_info *info, const char *name)
{
    for(size_t i = 0; i < sizeof(features) / sizeof(features[0]); i++)
        if(!strcmp(features[i].name, name)) return cpuid_has(info, &features[i]);

    return false;
}

// ----- Codenames

typedef struct
{
    char        vendor;  ///< 'I' Intel, 'A' AMD.
    uint16_t    family;
    uint8_t     first, last;  ///< Models.
    const char *name;
} codename;

static const codename codenames[] = {
    {'I',  5, 0x01, 0x02,                                      "P5 (Pentium)"},
    {'I',  5, 0x04, 0x08,                                "P55C (Pentium MMX)"},
    {'I',  6, 0x01, 0x01,                                  "P6 (Pentium Pro)"},
    {'I',  6, 0x03, 0x06,                                   "P6 (Pentium II)"},
    {'I',  6, 0x07, 0x0B,                                  "P6 (Pentium III)"},
    {'I',  6, 0x09, 0x09,                                "Banias (Pentium M)"},
    {'I',  6, 0x0D, 0x0D,                                "Dothan (Pentium M)"},
    {'I',  6, 0x0E, 0x0E,                                      "Yonah (Core)"},
    {'I',  6, 0x0F, 0x0F,                                    "Merom (Core 2)"},
    {'I',  6, 0x16, 0x16,                                  "Merom-L (Core 2)"},
    {'I',  6, 0x17, 0x17,                                   "Penryn (Core 2)"},
    {'I',  6, 0x1D, 0x1D,                                 "Dunnington (Xeon)"},
    {'I',  6, 0x1A, 0x1A,                                           "Nehalem"},
    {'I',  6, 0x1E, 0x1F,                                           "Nehalem"},
    {'I',  6, 0x2E, 0x2E,                                        "Nehalem-EX"},
    {'I',  6, 0x25, 0x25,                                          "Westmere"},
    {'I',  6, 0x2C, 0x2C,                                       "Westmere-EP"},
    {'I',  6, 0x2F, 0x2F,                                       "Westmere-EX"},
    {'I',  6, 0x2A, 0x2A,                                      "Sandy Bridge"},
    {'I',  6, 0x2D, 0x2D,                                    "Sandy Bridge-E"},
    {'I',  6, 0x3A, 0x3A,                                        "Ivy Bridge"},
    {'I',  6, 0x3E, 0x3E,                                      "Ivy Bridge-E"},
    {'I',  6, 0x3C, 0x3C,                                           "Haswell"},
    {'I',  6, 0x3F, 0x3F,                                         "Haswell-E"},
    {'I',  6, 0x45, 0x46,                                           "Haswell"},
    {'I',  6, 0x3D, 0x3D,                                         "Broadwell"},
    {'I',  6, 0x47, 0x47,                                         "Broadwell"},
    {'I',  6, 0x4F, 0x4F,                                       "Broadwell-E"},
    {'I',  6, 0x56, 0x56,                                      "Broadwell-DE"},
    {'I',  6, 0x4E, 0x4E,                                           "Skylake"},
    {'I',  6, 0x5E, 0x5E,                                           "Skylake"},
    {'I',  6, 0x55, 0x55,                        "Skylake-SP or Cascade Lake"},
    {'I',  6, 0x8E, 0x8E, "Kaby Lake, Amber Lake, Whiskey Lake or Comet Lake"},
    {'I',  6, 0x9E, 0x9E,                          "Kaby Lake or Coffee Lake"},
    {'I',  6, 0xA5, 0xA6,                                        "Comet Lake"},
    {'I',  6, 0x66, 0x66,                                       "Cannon Lake"},
    {'I',  6, 0x7D, 0x7E,                                          "Ice Lake"},
    {'I',  6, 0x6A, 0x6C,                                       "Ice Lake-SP"},
    {'I',  6, 0x8C, 0x8D,                                        "Tiger Lake"},
    {'I',  6, 0xA7, 0xA7,                                       "Rocket Lake"},
    {'I',  6, 0x97, 0x97,                                        "Alder Lake"},
    {'I',  6, 0x9A, 0x9A,                                        "Alder Lake"},
    {'I',  6, 0xBE, 0xBE,                                      "Alder Lake-N"},
    {'I',  6, 0xB7, 0xB7,                                       "Raptor Lake"},
    {'I',  6, 0xBA, 0xBA,                                       "Raptor Lake"},
    {'I',  6, 0xBF, 0xBF,                                       "Raptor Lake"},
    {'I',  6, 0x8F, 0x8F,                                   "Sapphire Rapids"},
    {'I',  6, 0xCF, 0xCF,                                    "Emerald Rapids"},
    {'I',  6, 0xAD, 0xAE,                                    "Granite Rapids"},
    {'I',  6, 0xAF, 0xAF,                                     "Sierra Forest"},
    {'I',  6, 0xAA, 0xAC,                                       "Meteor Lake"},
    {'I',  6, 0xC5, 0xC6,                                        "Arrow Lake"},
    {'I',  6, 0xB5, 0xB5,                                        "Arrow Lake"},
    {'I',  6, 0xBD, 0xBD,                                        "Lunar Lake"},
    {'I',  6, 0xCC, 0xCC,                                      "Panther Lake"},
    {'I',  6, 0x1C, 0x1C,                                    "Bonnell (Atom)"},
    {'I',  6, 0x26, 0x26,                                    "Bonnell (Atom)"},
    {'I',  6, 0x36, 0x36,                                   "Saltwell (Atom)"},
    {'I',  6, 0x37, 0x37,                                 "Silvermont (Atom)"},
    {'I',  6, 0x4C, 0x4C,                                    "Airmont (Atom)"},
    {'I',  6, 0x4D, 0x4D,                               "Silvermont (Avoton)"},
    {'I',  6, 0x5C, 0x5C,                                   "Goldmont (Atom)"},
    {'I',  6, 0x5F, 0x5F,                              "Goldmont (Denverton)"},
    {'I',  6, 0x7A, 0x7A,                              "Goldmont Plus (Atom)"},
    {'I',  6, 0x86, 0x86,                              "Tremont (Snow Ridge)"},
    {'I',  6, 0x96, 0x96,                            "Tremont (Elkhart Lake)"},
    {'I',  6, 0x9C, 0x9C,                             "Tremont (Jasper Lake)"},
    {'I',  6, 0x57, 0x57,                                   "Knights Landing"},
    {'I',  6, 0x85, 0x85,                                      "Knights Mill"},
    {'I', 15, 0x00, 0x02,                  "NetBurst (Willamette, Northwood)"},
    {'I', 15, 0x03, 0x04,                               "NetBurst (Prescott)"},
    {'I', 15, 0x06, 0x06,                             "NetBurst (Cedar Mill)"},
    {'A',  5, 0x00, 0x03,                                                "K5"},
    {'A',  5, 0x06, 0x07,                                                "K6"},
    {'A',  5, 0x08, 0x08,                                              "K6-2"},
    {'A',  5, 0x09, 0x0D,                                            "K6-III"},
    {'A',  6, 0x00, 0xFF,                                       "K7 (Athlon)"},
    {'A', 15, 0x00, 0xFF,                                       "K8 (Hammer)"},
    {'A', 16, 0x00, 0xFF,                                               "K10"},
    {'A', 17, 0x00, 0xFF,                                     "K10 (Griffin)"},
    {'A', 18, 0x00, 0xFF,                                       "K10 (Llano)"},
    {'A', 20, 0x00, 0xFF,                                            "Bobcat"},
    {'A', 21, 0x00, 0x0F,                           "Bulldozer or Piledriver"},
    {'A', 21, 0x10, 0x2F,                                        "Piledriver"},
    {'A', 21, 0x30, 0x3F,                                       "Steamroller"},
    {'A', 21, 0x60, 0x7F,                                         "Excavator"},
    {'A', 22, 0x00, 0x0F,                                            "Jaguar"},
    {'A', 22, 0x30, 0x3F,                                              "Puma"},
    {'A', 23, 0x01, 0x01,                        "Zen (Summit Ridge, Naples)"},
    {'A', 23, 0x08, 0x08,                             "Zen+ (Pinnacle Ridge)"},
    {'A', 23, 0x11, 0x11,                                 "Zen (Raven Ridge)"},
    {'A', 23, 0x18, 0x18,                                    "Zen+ (Picasso)"},
    {'A', 23, 0x20, 0x20,                                        "Zen (Dali)"},
    {'A', 23, 0x31, 0x31,                         "Zen 2 (Rome, Castle Peak)"},
    {'A', 23, 0x60, 0x60,                                    "Zen 2 (Renoir)"},
    {'A', 23, 0x68, 0x68,                                  "Zen 2 (Lucienne)"},
    {'A', 23, 0x71, 0x71,                                   "Zen 2 (Matisse)"},
    {'A', 23, 0x90, 0x91,                                  "Zen 2 (Van Gogh)"},
    {'A', 23, 0xA0, 0xA0,                                 "Zen 2 (Mendocino)"},
    {'A', 24, 0x00, 0xFF,                                "Zen (Hygon Dhyana)"},
    {'A', 25, 0x01, 0x01,                                     "Zen 3 (Milan)"},
    {'A', 25, 0x08, 0x08,                                   "Zen 3 (Chagall)"},
    {'A', 25, 0x10, 0x11,                                     "Zen 4 (Genoa)"},
    {'A', 25, 0x21, 0x21,                                   "Zen 3 (Vermeer)"},
    {'A', 25, 0x40, 0x44,                                "Zen 3+ (Rembrandt)"},
    {'A', 25, 0x50, 0x50,                                   "Zen 3 (Cezanne)"},
    {'A', 25, 0x61, 0x61,                                   "Zen 4 (Raphael)"},
    {'A', 25, 0x74, 0x75,                                   "Zen 4 (Phoenix)"},
    {'A', 25, 0x78, 0x78,                                 "Zen 4 (Phoenix 2)"},
    {'A', 25, 0xA0, 0xAF,                                  "Zen 4c (Bergamo)"},
    {'A', 26, 0x00, 0x0F,                                     "Zen 5 (Turin)"},
    {'A', 26, 0x20, 0x2F,                               "Zen 5 (Strix Point)"},
    {'A', 26, 0x40, 0x4F,                             "Zen 5 (Granite Ridge)"},
    {'A', 26, 0x60, 0x6F,                             "Zen 5 (Krackan Point)"},
    {'A', 26, 0x70, 0x7F,                                "Zen 5 (Strix Halo)"},
};

static const char *codename_of(const cpu_info *info)
{
    char vendor = !strcmp(info->vendor, "GenuineIntel")                                            ? 'I'
                  : !strcmp(info->vendor, "AuthenticAMD") || !strcmp(info->vendor, "HygonGenuine") ? 'A'
                                                                                                   : 0;

    for(size_t i = 0; vendor && i < sizeof(codenames) / sizeof(codenames[0]); i++)
        if(codenames[i].vendor == vendor && codenames[i].family == info->family && info->model >= codenames[i].first &&
           info->model <= codenames[i].last)
            return codenames[i].name;

    return NULL;
}

// ----- Decoding

static void copy_registers(char *out, const uint32_t *registers, int count)
{
    for(int i = 0; i < count; i++) memcpy(out + i * 4, &registers[i], 4);
}

/** Leaf 4's or 0x8000001D's caches, one subleaf each until a null one. */
static void deterministic_caches(cpuid_function cpuid, uint32_t leaf, cpu_info *info)
{
    for(uint32_t sub = 0; sub < 16 && info->cache_count < CPU_CACHES_MAX; sub++)
    {
        uint32_t r[4];

        cpuid(leaf, sub, r);

        uint32_t type = r[0] & 0x1F;

        if(!type) break;

        cpu_cache *c = &info->caches[info->cache_count++];

        c->level     = (uint8_t)((r[0] >> 5) & 7);
        c->type      = type == 1 ? 'D' : type == 2 ? 'I' : 'U';
        c->shared_by = ((r[0] >> 14) & 0xFFF) + 1;
        c->ways      = (r[1] >> 22) + 1;
        c->line      = (r[1] & 0xFFF) + 1;
        c->sets      = r[2] + 1;
        c->size_kb   = (uint32_t)((uint64_t)c->ways * (((r[1] >> 12) & 0x3FF) + 1) * c->line * c->sets / 1024);
    }
}

/** AMD's older leaves: 0x80000005 for L1, 0x80000006 for L2 and L3. */
static void amd_caches(cpuid_function cpuid, cpu_info *info)
{
    uint32_t r[4];

    if(info->max_extended >= 0x80000005)
    {
        cpuid(0x80000005, 0, r);
        info->caches[info->cache_count++] = (cpu_cache){1, 'D', r[2] >> 24, (r[2] >> 16) & 0xFF, r[2] & 0xFF, 0, 1};
        info->caches[info->cache_count++] = (cpu_cache){1, 'I', r[3] >> 24, (r[3] >> 16) & 0xFF, r[3] & 0xFF, 0, 1};
    }

    if(info->max_extended >= 0x80000006)
    {
        cpuid(0x80000006, 0, r);

        if(r[2] >> 16) info->caches[info->cache_count++] = (cpu_cache){2, 'U', r[2] >> 16, 0, r[2] & 0xFF, 0, 1};

        if(r[3] >> 18)
            info->caches[info->cache_count++] = (cpu_cache){3, 'U', (r[3] >> 18) * 512, 0, r[3] & 0xFF, 0, 0};
    }
}

void cpuid_decode(cpuid_function cpuid, cpu_info *info)
{
    uint32_t r[4];

    memset(info, 0, sizeof(*info));
    cpuid(0, 0, r);
    info->max_leaf = r[0];
    memcpy(info->vendor, &r[1], 4);
    memcpy(info->vendor + 4, &r[3], 4);
    memcpy(info->vendor + 8, &r[2], 4);

    cpuid(0x80000000, 0, r);
    info->max_extended = r[0] >= 0x80000000 && r[0] < 0x80001000 ? r[0] : 0;

    if(info->max_leaf >= 1)
    {
        cpuid(1, 0, info->registers[SET_1]);

        uint32_t a = info->registers[SET_1][EAX], family = (a >> 8) & 0xF, model = (a >> 4) & 0xF;

        info->signature = a;
        info->stepping  = a & 0xF;
        info->type      = (a >> 12) & 3;
        info->family    = family == 0xF ? family + ((a >> 20) & 0xFF) : family;
        info->model     = family == 0x6 || family == 0xF ? model | ((a >> 16) & 0xF) << 4 : model;
        info->apic_id   = info->registers[SET_1][EBX] >> 24;

        if(info->registers[SET_1][EDX] >> 28 & 1) info->logical = (info->registers[SET_1][EBX] >> 16) & 0xFF;
    }

    if(info->max_leaf >= 6) cpuid(6, 0, info->registers[SET_6]);

    if(info->max_leaf >= 7)
    {
        cpuid(7, 0, info->registers[SET_7]);

        if(info->registers[SET_7][EAX] >= 1) cpuid(7, 1, info->registers[SET_7_1]);
    }

    if(info->max_leaf >= 0xD) cpuid(0xD, 1, info->registers[SET_D_1]);

    if(info->max_extended >= 0x80000001) cpuid(0x80000001, 0, info->registers[SET_EXT_1]);

    if(info->max_extended >= 0x80000007) cpuid(0x80000007, 0, info->registers[SET_EXT_7]);

    if(info->max_extended >= 0x80000008)
    {
        cpuid(0x80000008, 0, info->registers[SET_EXT_8]);
        info->physical_bits = info->registers[SET_EXT_8][EAX] & 0xFF;
        info->linear_bits   = (info->registers[SET_EXT_8][EAX] >> 8) & 0xFF;
    }

    // The brand string, its blanks before and after taken away.
    if(info->max_extended >= 0x80000004)
    {
        for(uint32_t i = 0; i < 3; i++)
        {
            cpuid(0x80000002 + i, 0, r);
            copy_registers(info->brand + i * 16, r, 4);
        }

        char *start = info->brand;

        while(*start == ' ') start++;

        memmove(info->brand, start, strlen(start) + 1);

        for(size_t n = strlen(info->brand); n && info->brand[n - 1] == ' ';) info->brand[--n] = '\0';
    }

    if(info->registers[SET_1][ECX] >> 31 & 1)
    {
        cpuid(0x40000000, 0, r);
        copy_registers(info->hypervisor, r + 1, 3);
    }

    if(info->max_leaf >= 0x16)
    {
        cpuid(0x16, 0, r);
        info->base_mhz = r[0] & 0xFFFF;
        info->max_mhz  = r[1] & 0xFFFF;
        info->bus_mhz  = r[2] & 0xFFFF;
    }

    // Cores: Intel's leaf 4, or AMD's 0x80000008.
    bool amd = !strcmp(info->vendor, "AuthenticAMD") || !strcmp(info->vendor, "HygonGenuine");

    if(!amd && info->max_leaf >= 4)
    {
        cpuid(4, 0, r);

        if(r[0] & 0x1F) info->cores = (r[0] >> 26) + 1;
    }
    else if(amd && info->max_extended >= 0x80000008)
    {
        // NC counts the threads; with topology extensions, 0x8000001E says how many a core runs.
        uint32_t threads = (info->registers[SET_EXT_8][ECX] & 0xFF) + 1, per_core = 1;

        if(cpuid_has_named(info, "topoext") && info->max_extended >= 0x8000001E)
        {
            cpuid(0x8000001E, 0, r);
            per_core = ((r[1] >> 8) & 0xFF) + 1;
        }

        info->logical = threads;
        info->cores   = threads / per_core;
    }

    if(!amd && info->max_leaf >= 4)
        deterministic_caches(cpuid, 4, info);
    else if(amd && cpuid_has_named(info, "topoext") && info->max_extended >= 0x8000001D)
        deterministic_caches(cpuid, 0x8000001D, info);
    else if(amd)
        amd_caches(cpuid, info);

    info->codename = codename_of(info);
}