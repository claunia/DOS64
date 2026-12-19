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
 * @file cpuid_tests.cpp
 * @brief Unit tests for SYSINFO's CPUID decoding, on made-up processors.
 */

#include <array>
#include <cstring>
#include <map>
#include <utility>

#include <gtest/gtest.h>

#include "cpuid.h"

namespace
{

using leaves = std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 4>>;

leaves *current;

void fake(uint32_t leaf, uint32_t subleaf, uint32_t out[4])
{
    auto it = current->find({leaf, subleaf});

    if(it == current->end()) it = current->find({leaf, 0xFFFFFFFF});  // Any subleaf.

    if(it == current->end())
    {
        std::memset(out, 0, 16);
        return;
    }

    std::memcpy(out, it->second.data(), 16);
}

std::array<uint32_t, 4> text(const char *s)
{
    std::array<uint32_t, 4> r{};

    std::memcpy(r.data(), s, 16);
    return r;
}

/** Twelve characters of a vendor in EBX, EDX, ECX. */
std::array<uint32_t, 4> vendor(uint32_t max, const char *name)
{
    std::array<uint32_t, 4> r{max, 0, 0, 0};

    std::memcpy(&r[1], name, 4);
    std::memcpy(&r[3], name + 4, 4);
    std::memcpy(&r[2], name + 8, 4);
    return r;
}

}  // namespace

TEST(SysinfoCpuid, IntelSkylake)
{
    leaves l;

    l[{0, 0}]          = vendor(0x16, "GenuineIntel");
    l[{1, 0}]          = {0x000506E3, 0x00100800, 0x7FFAFBBF, 0xBFEBFBFF};  // Family 6, model 0x5E, stepping 3.
    l[{4, 0}]          = {0x1C004121, 0x01C0003F, 0x0000003F, 0};  // L1 data: 8 ways, 64 bytes, 64 sets: 32 KB.
    l[{4, 1}]          = {0x1C004122, 0x01C0003F, 0x0000003F, 0};
    l[{4, 2}]          = {0x1C004143, 0x00C0003F, 0x000003FF, 0};  // L2: 4 ways, 1024 sets: 256 KB.
    l[{4, 3}]          = {0x1C03C163, 0x02C0003F, 0x00001FFF, 6};  // L3: 12 ways, 8192 sets: 6 MB.
    l[{7, 0}]          = {0, 0x029C67AF, 0, 0};
    l[{0x16, 0}]       = {3400, 4000, 100, 0};
    l[{0x80000000, 0}] = {0x80000008, 0, 0, 0};
    l[{0x80000001, 0}] = {0, 0, 0x121, 0x2C100800};
    l[{0x80000002, 0}] = text("Intel(R) Core(TM");
    l[{0x80000003, 0}] = text(") i5-6600 CPU @ ");
    l[{0x80000004, 0}] = text("3.30GHz\0\0\0\0\0\0\0\0");
    l[{0x80000008, 0}] = {0x3027, 0, 0, 0};
    current            = &l;

    cpu_info info;

    cpuid_decode(fake, &info);
    EXPECT_STREQ(info.vendor, "GenuineIntel");
    EXPECT_STREQ(info.brand, "Intel(R) Core(TM) i5-6600 CPU @ 3.30GHz");
    EXPECT_EQ(info.family, 6u);
    EXPECT_EQ(info.model, 0x5Eu);
    EXPECT_EQ(info.stepping, 3u);
    ASSERT_NE(info.codename, nullptr);
    EXPECT_STREQ(info.codename, "Skylake");
    EXPECT_EQ(info.cores, 8u) << "leaf 4's EAX[31:26] + 1";
    EXPECT_EQ(info.logical, 16u);
    EXPECT_EQ(info.physical_bits, 39u);
    EXPECT_EQ(info.linear_bits, 48u);
    EXPECT_EQ(info.base_mhz, 3400u);
    EXPECT_EQ(info.max_mhz, 4000u);

    ASSERT_EQ(info.cache_count, 4u);
    EXPECT_EQ(info.caches[0].level, 1);
    EXPECT_EQ(info.caches[0].type, 'D');
    EXPECT_EQ(info.caches[0].size_kb, 32u);
    EXPECT_EQ(info.caches[1].type, 'I');
    EXPECT_EQ(info.caches[2].size_kb, 256u);
    EXPECT_EQ(info.caches[3].size_kb, 6144u);
    EXPECT_EQ(info.caches[3].level, 3);

    EXPECT_TRUE(cpuid_has_named(&info, "sse4_2"));
    EXPECT_TRUE(cpuid_has_named(&info, "avx2"));
    EXPECT_TRUE(cpuid_has_named(&info, "lm"));
    EXPECT_TRUE(cpuid_has_named(&info, "hypervisor") == false);
    EXPECT_FALSE(cpuid_has_named(&info, "avx512f"));
    EXPECT_FALSE(cpuid_has_named(&info, "nope"));
}

TEST(SysinfoCpuid, AmdZen3UnderAHypervisor)
{
    leaves l;

    l[{0, 0}]          = vendor(0x10, "AuthenticAMD");
    l[{1, 0}]          = {0x00A20F10, 0x00100800, 0xFED83203 | 0x80000000u, 0x178BFBFF};  // Family 0x19, model 0x21.
    l[{0x40000000, 0}] = {0x40000001, 0x4B4D564B, 0x564B4D56, 0x0000004D};                // "KVMKVMKVM".
    l[{0x80000000, 0}] = {0x80000021, 0, 0, 0};
    l[{0x80000001, 0}] = {0, 0, 0x75C237FF, 0x2FD3FBFF};
    l[{0x80000008, 0}] = {0x3030, 0, 0x0000400F, 0};  // 16 threads.
    l[{0x8000001E, 0}] = {0, 0x00000100, 0, 0};       // Two threads a core.
    l[{0x8000001D, 0}] = {0x00004121, 0x01C0003F, 0x0000003F, 0};
    l[{0x8000001D, 1}] = {0x00004143, 0x01C0003F, 0x000003FF, 0};  // L2 512 KB.
    current            = &l;

    cpu_info info;

    cpuid_decode(fake, &info);
    EXPECT_EQ(info.family, 0x19u);
    EXPECT_EQ(info.model, 0x21u);
    ASSERT_NE(info.codename, nullptr);
    EXPECT_STREQ(info.codename, "Zen 3 (Vermeer)");
    EXPECT_STREQ(info.hypervisor, "KVMKVMKVM");
    EXPECT_EQ(info.logical, 16u);
    EXPECT_EQ(info.cores, 8u);
    ASSERT_EQ(info.cache_count, 2u);
    EXPECT_EQ(info.caches[1].size_kb, 512u);
    EXPECT_TRUE(cpuid_has_named(&info, "svm"));
    EXPECT_TRUE(cpuid_has_named(&info, "topoext"));
}

TEST(SysinfoCpuid, TheFeatureTableIsWellFormed)
{
    size_t             count;
    const cpu_feature *f = cpuid_features(&count);

    ASSERT_GT(count, 150u);

    for(size_t i = 0; i < count; i++)
    {
        EXPECT_LT(f[i].bit, 32) << f[i].name;
        EXPECT_LT(f[i].reg, 4) << f[i].name;

        for(size_t j = i + 1; j < count; j++)
        {
            EXPECT_STRNE(f[i].name, f[j].name);
            EXPECT_FALSE(f[i].set == f[j].set && f[i].reg == f[j].reg && f[i].bit == f[j].bit) << f[i].name;
        }
    }
}