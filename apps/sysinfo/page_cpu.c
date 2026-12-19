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
 * @file page_cpu.c
 * @brief SYSINFO's processor pages: CPUID decoded, the speed measured, and every feature flag.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include "sysinfo.h"

static cpu_info cpu;
static bool     decoded;
static uint32_t mhz;

const cpu_info *sysinfo_cpu(void)
{
    if(!decoded)
    {
        cpuid_decode(cpuid_native, &cpu);
        decoded = true;
    }

    return &cpu;
}

static uint64_t rdtsc(void)
{
    uint32_t low, high;

    __asm__ volatile("rdtsc" : "=a"(low), "=d"(high));
    return (uint64_t)high << 32 | low;
}

uint32_t sysinfo_cpu_mhz(void)
{
    if(mhz || !cpuid_has_named(sysinfo_cpu(), "tsc")) return mhz;

    // The time stamp counter's ticks in a tenth of a second, counted from a microsecond's edge.
    int64_t start = dos64_microseconds(), now;

    while((now = dos64_microseconds()) == start) {}

    uint64_t ticks = rdtsc();

    while(dos64_microseconds() - now < 100000) {}

    ticks = rdtsc() - ticks;
    mhz   = (uint32_t)((ticks + 50000) / 100000);
    return mhz;
}

static const char *vendor_name(const char *vendor)
{
    static const struct
    {
        const char *id, *name;
    } names[] = {
        {"GenuineIntel",                  "Intel"},
        {"AuthenticAMD",                    "AMD"},
        {"HygonGenuine",                  "Hygon"},
        {"CentaurHauls",          "Centaur (VIA)"},
        {"  Shanghai  ",                "Zhaoxin"},
        {"CyrixInstead",                  "Cyrix"},
        {"GenuineTMx86",              "Transmeta"},
        {"Geode by NSC", "National Semiconductor"},
        {"NexGenDriven",                 "NexGen"},
        {"RiseRiseRise",                   "Rise"},
        {"SiS SiS SiS ",                    "SiS"},
        {"UMC UMC UMC ",                    "UMC"},
        {"Vortex86 SoC",          "DM&P Vortex86"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(!strcmp(vendor, names[i].id)) return names[i].name;

    return vendor;
}

const char *sysinfo_hypervisor(const char *signature)
{
    static const struct
    {
        const char *id, *name;
    } names[] = {
        {   "KVMKVMKVM",                  "KVM"},
        {"TCGTCGTCGTCG",                 "QEMU"},
        {"Microsoft Hv",              "Hyper-V"},
        {"VMwareVMware",               "VMware"},
        {"XenVMMXenVMM",                  "Xen"},
        {"VBoxVBoxVBox",           "VirtualBox"},
        {" lrpepyh  vr",            "Parallels"},
        {"bhyve bhyve ",                "bhyve"},
        {"ACRNACRNACRN",                 "ACRN"},
        {  "QNXQVMBSQG",                  "QNX"},
        {    "Apple VZ", "Apple Virtualization"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(!strncmp(signature, names[i].id, strlen(names[i].id))) return names[i].name;

    return signature;
}

void page_processor(doc *d)
{
    const cpu_info *c     = sysinfo_cpu();
    uint32_t        speed = sysinfo_cpu_mhz();

    doc_heading(d, "Processor");
    doc_pair(d, "Name", "%s", c->brand[0] ? c->brand : "(no brand string)");
    doc_pair(d, "Vendor", "%s (%s)", vendor_name(c->vendor), c->vendor);

    if(c->codename) doc_pair(d, "Microarchitecture", "%s", c->codename);

    doc_pair(d, "Family", "%u (0x%X)", c->family, c->family);
    doc_pair(d, "Model", "%u (0x%X)", c->model, c->model);
    doc_pair(d, "Stepping", "%u", c->stepping);
    doc_pair(d, "Signature", "%08X", c->signature);

    if(c->type) doc_pair(d, "Type", "%s", c->type == 1 ? "OverDrive" : c->type == 2 ? "Secondary" : "Reserved");

    doc_heading(d, "Speed");

    if(speed) doc_pair(d, "Measured", "%u MHz", speed);

    if(c->base_mhz) doc_pair(d, "Base", "%u MHz", c->base_mhz);

    if(c->max_mhz) doc_pair(d, "Maximum", "%u MHz", c->max_mhz);

    if(c->bus_mhz) doc_pair(d, "Bus (reference)", "%u MHz", c->bus_mhz);

    doc_pair(d, "Invariant TSC", "%s", cpuid_has_named(c, "constant_tsc") ? "Yes" : "No");

    doc_heading(d, "Topology");

    if(c->cores) doc_pair(d, "Cores per package", "%u", c->cores);

    if(c->logical) doc_pair(d, "Threads per package", "%u", c->logical);

    doc_pair(d, "APIC ID", "%u", c->apic_id);
    doc_pair(d, "Hyper-threading", "%s", c->cores && c->logical > c->cores ? "Yes" : "No");

    if(c->cache_count)
    {
        doc_heading(d, "Caches");
        doc_table(d, "Level\tType\t>Size\t>Ways\t>Line\t>Shared");

        for(unsigned i = 0; i < c->cache_count; i++)
        {
            const cpu_cache *k = &c->caches[i];
            char             ways[16];

            if(k->ways == 0xFF || k->ways == 0x10000)
                snprintf(ways, sizeof(ways), "full");
            else if(k->ways)
                snprintf(ways, sizeof(ways), "%u", k->ways);
            else
                snprintf(ways, sizeof(ways), "-");

            char size[32];

            doc_row(d, "L%u\t%s\t%s\t%s\t%u\t%u", k->level,
                    k->type == 'D'   ? "Data"
                    : k->type == 'I' ? "Instructions"
                                     : "Unified",
                    sysinfo_size((uint64_t)k->size_kb * 1024, size, sizeof(size)), ways, k->line, k->shared_by);
        }
    }

    doc_heading(d, "Addresses");

    if(c->physical_bits) doc_pair(d, "Physical", "%u bits", c->physical_bits);

    if(c->linear_bits) doc_pair(d, "Linear", "%u bits", c->linear_bits);

    doc_pair(d, "Highest leaf", "0x%X", c->max_leaf);

    if(c->max_extended) doc_pair(d, "Highest extended leaf", "0x%X", c->max_extended);

    if(c->hypervisor[0])
    {
        doc_heading(d, "Virtual machine");
        doc_pair(d, "Hypervisor", "%s", sysinfo_hypervisor(c->hypervisor));
        doc_pair(d, "Signature", "%s", c->hypervisor);
    }

    // What the main extensions are, at a glance.
    static const char *const groups[][2] = {
        {    "MMX",      "mmx"},
        {    "SSE",      "sse"},
        {   "SSE2",     "sse2"},
        {   "SSE3",     "sse3"},
        {  "SSSE3",    "ssse3"},
        { "SSE4.1",   "sse4_1"},
        { "SSE4.2",   "sse4_2"},
        {  "SSE4a",    "sse4a"},
        {    "AVX",      "avx"},
        {   "AVX2",     "avx2"},
        {"AVX-512",  "avx512f"},
        {   "FMA3",      "fma"},
        {   "FMA4",     "fma4"},
        {    "AES",      "aes"},
        {    "SHA",      "sha"},
        { "x86-64",       "lm"},
        {   "VT-x",      "vmx"},
        {  "AMD-V",      "svm"},
        {     "NX",       "nx"},
        { "RDRAND",   "rdrand"},
        { "3DNow!",    "3dnow"},
        {    "AMX", "amx_tile"},
    };
    char list[512] = "";

    for(size_t i = 0; i < sizeof(groups) / sizeof(groups[0]); i++)
        if(cpuid_has_named(c, groups[i][1]))
            snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s", list[0] ? ", " : "", groups[i][0]);

    doc_heading(d, "Extensions");
    doc_text(d, "%s", list[0] ? list : "None");
}

void page_features(doc *d)
{
    const cpu_info    *c = sysinfo_cpu();
    size_t             count, present = 0;
    const cpu_feature *f = cpuid_features(&count);

    for(size_t i = 0; i < count; i++) present += cpuid_has(c, &f[i]);

    doc_heading(d, "Feature flags");
    doc_text(d, "%zu of the %zu features SYSINFO knows are present.", present, count);
    doc_table(d, "Flag\tFeature");

    for(size_t i = 0; i < count; i++)
        if(cpuid_has(c, &f[i])) doc_row(d, "%s\t%s", f[i].name, f[i].description);

    doc_heading(d, "Not present");
    doc_table(d, "Flag\tFeature");

    for(size_t i = 0; i < count; i++)
        if(!cpuid_has(c, &f[i])) doc_row(d, "%s\t%s", f[i].name, f[i].description);
}