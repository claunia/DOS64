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
 * @file pe_tests.cpp
 * @brief Unit tests for lib/pe.
 *
 * The tests build a small PE32+ image in memory with three sections: .text holding a 64-bit and a 32-bit absolute
 * address, .data with uninitialised data after its raw bytes, and .reloc relocating both addresses. The import, export
 * and TLS tests write their directories straight into a laid-out image.
 */

#include <cstdint>
#include <cstring>
#include <vector>

#include <gtest/gtest.h>

#include <pe/pe.h>

namespace
{

constexpr uint64_t kBase          = 0x140000000ULL;
constexpr uint32_t kPeOffset      = 0x80;
constexpr uint32_t kOptional      = kPeOffset + 4 + 20;
constexpr uint32_t kOptionalSize  = 112 + 16 * 8;
constexpr uint32_t kSectionTable  = kOptional + kOptionalSize;
constexpr uint32_t kHeadersSize   = 0x400;
constexpr uint32_t kImageSize     = 0x5000;
constexpr uint32_t kTextRva       = 0x1000;
constexpr uint32_t kDataRva       = 0x2000;
constexpr uint32_t kDataVirtual   = 0x1800;
constexpr uint32_t kRelocRva      = 0x4000;
constexpr uint32_t kTextFile      = 0x400;
constexpr uint32_t kDataFile      = 0x600;
constexpr uint32_t kRelocFile     = 0x800;
constexpr uint32_t kRawSize       = 0x200;
constexpr uint32_t kPointer64     = 0x10;  // Offsets in .text of the absolute addresses.
constexpr uint32_t kPointer32     = 0x20;
constexpr uint32_t kRelocBlockLen = 16;

void put16(std::vector<uint8_t> &f, uint32_t at, uint16_t v)
{
    f[at]     = (uint8_t)v;
    f[at + 1] = (uint8_t)(v >> 8);
}

void put32(std::vector<uint8_t> &f, uint32_t at, uint32_t v)
{
    put16(f, at, (uint16_t)v);
    put16(f, at + 2, (uint16_t)(v >> 16));
}

void put64(std::vector<uint8_t> &f, uint32_t at, uint64_t v)
{
    put32(f, at, (uint32_t)v);
    put32(f, at + 4, (uint32_t)(v >> 32));
}

uint64_t get64(const uint8_t *p)
{
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

uint32_t get32(const uint8_t *p)
{
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void put_section(std::vector<uint8_t> &f, int index, const char *name, uint32_t virtual_size, uint32_t rva,
                 uint32_t raw_size, uint32_t raw_offset)
{
    uint32_t at = kSectionTable + index * 40;

    std::memcpy(&f[at], name, std::strlen(name));
    put32(f, at + 8, virtual_size);
    put32(f, at + 12, rva);
    put32(f, at + 16, raw_size);
    put32(f, at + 20, raw_offset);
}

std::vector<uint8_t> build_image()
{
    std::vector<uint8_t> f(kRelocFile + kRawSize, 0);

    f[0] = 'M';
    f[1] = 'Z';
    put32(f, 0x3C, kPeOffset);
    std::memcpy(&f[kPeOffset], "PE\0\0", 4);

    put16(f, kPeOffset + 4, 0x8664);               // Machine
    put16(f, kPeOffset + 6, 3);                    // NumberOfSections
    put16(f, kPeOffset + 20, kOptionalSize);       // SizeOfOptionalHeader
    put16(f, kPeOffset + 22, 0x0022);              // Executable, large address aware
    put16(f, kOptional, 0x20B);                    // PE32+
    put32(f, kOptional + 16, kTextRva);            // AddressOfEntryPoint
    put64(f, kOptional + 24, kBase);               // ImageBase
    put32(f, kOptional + 32, 0x1000);              // SectionAlignment
    put32(f, kOptional + 36, 0x200);               // FileAlignment
    put32(f, kOptional + 56, kImageSize);          // SizeOfImage
    put32(f, kOptional + 60, kHeadersSize);        // SizeOfHeaders
    put16(f, kOptional + 68, 1);                   // Subsystem: native
    put16(f, kOptional + 70, 0x0160);              // DllCharacteristics
    put32(f, kOptional + 108, 16);                 // NumberOfRvaAndSizes
    put32(f, kOptional + 112 + 5 * 8, kRelocRva);  // Base relocation directory
    put32(f, kOptional + 112 + 5 * 8 + 4, kRelocBlockLen);

    put_section(f, 0, ".text", 0x100, kTextRva, kRawSize, kTextFile);
    put_section(f, 1, ".data", kDataVirtual, kDataRva, kRawSize, kDataFile);
    put_section(f, 2, ".reloc", kRelocBlockLen, kRelocRva, kRawSize, kRelocFile);

    for(uint32_t i = 0; i < kRawSize; i++)
    {
        f[kTextFile + i] = 0xC3;
        f[kDataFile + i] = 0xDA;
    }

    put64(f, kTextFile + kPointer64, kBase + kDataRva);
    put32(f, kTextFile + kPointer32, (uint32_t)(kBase + kDataRva + 8));

    put32(f, kRelocFile, kTextRva);
    put32(f, kRelocFile + 4, kRelocBlockLen);
    put16(f, kRelocFile + 8, (uint16_t)(10 << 12 | kPointer64));  // DIR64
    put16(f, kRelocFile + 10, (uint16_t)(3 << 12 | kPointer32));  // HIGHLOW
    put16(f, kRelocFile + 12, 0);                                 // ABSOLUTE padding
    put16(f, kRelocFile + 14, 0);

    return f;
}

struct Loaded
{
    pe_image             image{};
    std::vector<uint8_t> memory;
};

Loaded parse_and_load(const std::vector<uint8_t> &f)
{
    Loaded l;

    EXPECT_EQ(pe_parse(&l.image, f.data(), f.size()), PE_OK);
    l.memory.assign(l.image.image_size, 0x55);
    EXPECT_EQ(pe_load(&l.image, l.memory.data(), l.memory.size()), PE_OK);

    return l;
}

}  // namespace

TEST(Pe, ParsesHeaders)
{
    auto     f = build_image();
    pe_image image;

    ASSERT_EQ(pe_parse(&image, f.data(), f.size()), PE_OK);
    EXPECT_EQ(image.image_base, kBase);
    EXPECT_EQ(image.image_size, kImageSize);
    EXPECT_EQ(image.headers_size, kHeadersSize);
    EXPECT_EQ(image.entry_rva, kTextRva);
    EXPECT_EQ(image.subsystem, PE_SUBSYSTEM_NATIVE);
    EXPECT_EQ(image.section_count, 3);
    EXPECT_EQ(image.relocations_rva, kRelocRva);
    EXPECT_EQ(image.relocations_size, kRelocBlockLen);
}

TEST(Pe, LoadCopiesSectionsAndZeroesTheRest)
{
    auto f = build_image();
    auto l = parse_and_load(f);

    EXPECT_EQ(std::memcmp(l.memory.data(), f.data(), kHeadersSize), 0);
    EXPECT_EQ(l.memory[kTextRva], 0xC3);
    EXPECT_EQ(l.memory[kTextRva + 0xFF], 0xC3);
    EXPECT_EQ(l.memory[kTextRva + 0x100], 0) << "bytes past VirtualSize are not copied";
    EXPECT_EQ(l.memory[kDataRva + kRawSize - 1], 0xDA);
    EXPECT_EQ(l.memory[kDataRva + kRawSize], 0) << "uninitialised data is zero";
    EXPECT_EQ(l.memory[kDataRva + kDataVirtual - 1], 0);
    EXPECT_EQ(l.memory[kImageSize - 1], 0);
}

TEST(Pe, LoadRejectsSmallBuffer)
{
    auto                 f = build_image();
    pe_image             image;
    std::vector<uint8_t> memory(kImageSize - 1);

    ASSERT_EQ(pe_parse(&image, f.data(), f.size()), PE_OK);
    EXPECT_EQ(pe_load(&image, memory.data(), memory.size()), PE_BUFFER_TOO_SMALL);
}

TEST(Pe, RelocatesAbsoluteAddresses)
{
    auto           f        = build_image();
    auto           l        = parse_and_load(f);
    const uint64_t new_base = 0xFFFFFFFF80000000ULL;

    ASSERT_EQ(pe_relocate(&l.image, l.memory.data(), new_base), PE_OK);
    EXPECT_EQ(get64(&l.memory[kTextRva + kPointer64]), new_base + kDataRva);
    EXPECT_EQ(get32(&l.memory[kTextRva + kPointer32]), (uint32_t)(new_base + kDataRva + 8));
}

TEST(Pe, RelocatingToThePreferredBaseChangesNothing)
{
    auto f      = build_image();
    auto l      = parse_and_load(f);
    auto before = l.memory;

    ASSERT_EQ(pe_relocate(&l.image, l.memory.data(), kBase), PE_OK);
    EXPECT_EQ(l.memory, before);
}

TEST(Pe, RejectsUnknownRelocationType)
{
    auto f = build_image();

    put16(f, kRelocFile + 12, (uint16_t)(5 << 12));

    auto l = parse_and_load(f);

    EXPECT_EQ(pe_relocate(&l.image, l.memory.data(), kBase + 0x10000), PE_BAD_RELOCATION);
}

TEST(Pe, RejectsRelocationOutsideTheImage)
{
    auto f = build_image();

    put32(f, kRelocFile, kImageSize - 4);  // Page RVA near the end; DIR64 at offset 0x10 overflows.

    auto l = parse_and_load(f);

    EXPECT_EQ(pe_relocate(&l.image, l.memory.data(), kBase + 0x10000), PE_BAD_RELOCATION);
}

TEST(Pe, RejectsMalformedRelocationBlock)
{
    auto f = build_image();

    put32(f, kRelocFile + 4, 4);  // Block smaller than its own header.

    auto l = parse_and_load(f);

    EXPECT_EQ(pe_relocate(&l.image, l.memory.data(), kBase + 0x10000), PE_BAD_RELOCATION);
}

TEST(Pe, StrippedRelocationsPreventMoving)
{
    auto f = build_image();

    put32(f, kOptional + 112 + 5 * 8, 0);
    put32(f, kOptional + 112 + 5 * 8 + 4, 0);
    put16(f, kPeOffset + 22, 0x0023);  // Relocations stripped

    auto l = parse_and_load(f);

    EXPECT_EQ(pe_relocate(&l.image, l.memory.data(), kBase), PE_OK);
    EXPECT_EQ(pe_relocate(&l.image, l.memory.data(), kBase + 0x10000), PE_NO_RELOCATIONS);
}

TEST(Pe, RejectsBrokenHeaders)
{
    pe_image image;

    {
        auto f = build_image();
        f[1]   = 'X';
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_DOS_HEADER);
    }
    {
        auto f = build_image();
        put32(f, 0x3C, (uint32_t)f.size());
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_DOS_HEADER);
    }
    {
        auto f           = build_image();
        f[kPeOffset + 1] = 'X';
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_SIGNATURE);
    }
    {
        auto f = build_image();
        put16(f, kPeOffset + 4, 0x014C);
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_NOT_AMD64);
    }
    {
        auto f = build_image();
        put16(f, kOptional, 0x10B);
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_NOT_PE32_PLUS);
    }
    {
        auto f = build_image();
        put32(f, kOptional + 16, kImageSize);
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_LAYOUT);
    }
    {
        auto f = build_image();
        EXPECT_EQ(pe_parse(&image, f.data(), 1), PE_TRUNCATED);
        EXPECT_EQ(pe_parse(&image, f.data(), kSectionTable + 40), PE_TRUNCATED);
    }
}

TEST(Pe, RejectsSectionsOutsideFileOrImage)
{
    pe_image image;

    {
        auto f = build_image();
        put32(f, kSectionTable + 40 + 20, (uint32_t)f.size());  // .data raw data past the end of the file
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_SECTION);
    }
    {
        auto f = build_image();
        put32(f, kSectionTable + 40 + 12, kImageSize - 0x100);  // .data extends past the image
        EXPECT_EQ(pe_parse(&image, f.data(), f.size()), PE_BAD_SECTION);
    }
}

TEST(Pe, StatusTextIsAlwaysAvailable)
{
    EXPECT_STREQ(pe_status_text(PE_OK), "success");
    EXPECT_STRNE(pe_status_text(PE_BAD_RELOCATION), "unknown error");
    EXPECT_STREQ(pe_status_text((pe_status)999), "unknown error");
}

/** A laid-out image of 16 KiB to write directories into, and the pe_image describing it. */
struct Laid
{
    std::vector<uint8_t> m = std::vector<uint8_t>(0x4000, 0);
    pe_image             image{};

    Laid() { image.image_size = (uint32_t)m.size(); }

    void string(uint32_t at, const char *text) { std::memcpy(&m[at], text, std::strlen(text) + 1); }
};

TEST(Pe, WalksImports)
{
    Laid l;

    // Two descriptors and the terminating one at 0x100: KERNEL.DLL by name and ordinal, OTHER.DLL by name.
    l.image.directory_rva[PE_DIRECTORY_IMPORT]  = 0x100;
    l.image.directory_size[PE_DIRECTORY_IMPORT] = 60;
    put32(l.m, 0x100, 0x200);  // Lookup table
    put32(l.m, 0x10C, 0x300);  // Name
    put32(l.m, 0x110, 0x400);  // Address table
    put32(l.m, 0x114, 0);      // No lookup table: the address table holds the lookups
    put32(l.m, 0x120, 0x310);
    put32(l.m, 0x124, 0x500);
    l.string(0x300, "KERNEL.DLL");
    l.string(0x310, "OTHER.DLL");
    put64(l.m, 0x200, 0x600);
    put64(l.m, 0x208, 0x8000000000000007ULL);
    put16(l.m, 0x600, 3);
    l.string(0x602, "open");
    put64(l.m, 0x500, 0x610);
    l.string(0x612, "close");

    pe_import_module module;
    pe_import        import;

    ASSERT_EQ(pe_import_module_at(&l.image, l.m.data(), 0, &module), PE_OK);
    EXPECT_STREQ(module.dll, "KERNEL.DLL");
    EXPECT_EQ(module.address_rva, 0x400u);
    ASSERT_EQ(pe_import_at(&l.image, l.m.data(), &module, 0, &import), PE_OK);
    EXPECT_STREQ(import.name, "open");
    EXPECT_EQ(import.hint, 3);
    EXPECT_EQ(import.slot_rva, 0x400u);
    ASSERT_EQ(pe_import_at(&l.image, l.m.data(), &module, 1, &import), PE_OK);
    EXPECT_EQ(import.name, nullptr);
    EXPECT_EQ(import.ordinal, 7);
    EXPECT_EQ(import.slot_rva, 0x408u);
    EXPECT_EQ(pe_import_at(&l.image, l.m.data(), &module, 2, &import), PE_END);

    ASSERT_EQ(pe_import_module_at(&l.image, l.m.data(), 1, &module), PE_OK);
    EXPECT_STREQ(module.dll, "OTHER.DLL");
    EXPECT_EQ(module.lookup_rva, 0x500u);
    ASSERT_EQ(pe_import_at(&l.image, l.m.data(), &module, 0, &import), PE_OK);
    EXPECT_STREQ(import.name, "close");
    EXPECT_EQ(pe_import_module_at(&l.image, l.m.data(), 2, &module), PE_END);

    // A name that runs off the image is refused.
    put32(l.m, 0x10C, (uint32_t)l.m.size() - 2);
    std::memset(&l.m[l.m.size() - 2], 'x', 2);
    EXPECT_EQ(pe_import_module_at(&l.image, l.m.data(), 0, &module), PE_BAD_IMPORTS);

    pe_image none{};
    none.image_size = l.image.image_size;
    EXPECT_EQ(pe_import_module_at(&none, l.m.data(), 0, &module), PE_END);
}

TEST(Pe, FindsExports)
{
    Laid l;

    // Ordinal base 10; functions alpha (0x1000), beta (forwarded), gamma (0x3000), and an unnamed one (0x3800).
    l.image.directory_rva[PE_DIRECTORY_EXPORT]  = 0x100;
    l.image.directory_size[PE_DIRECTORY_EXPORT] = 0x200;
    put32(l.m, 0x100 + 16, 10);
    put32(l.m, 0x100 + 20, 4);
    put32(l.m, 0x100 + 24, 3);
    put32(l.m, 0x100 + 28, 0x140);
    put32(l.m, 0x100 + 32, 0x160);
    put32(l.m, 0x100 + 36, 0x180);
    put32(l.m, 0x140, 0x1000);
    put32(l.m, 0x144, 0x1C0);
    put32(l.m, 0x148, 0x3000);
    put32(l.m, 0x14C, 0x3800);
    put32(l.m, 0x160, 0x1A0);
    put32(l.m, 0x164, 0x1A8);
    put32(l.m, 0x168, 0x1B0);
    put16(l.m, 0x180, 0);
    put16(l.m, 0x182, 1);
    put16(l.m, 0x184, 2);
    l.string(0x1A0, "alpha");
    l.string(0x1A8, "beta");
    l.string(0x1B0, "gamma");
    l.string(0x1C0, "OTHER.delta");

    uint32_t    rva       = 0;
    const char *forwarder = nullptr;

    ASSERT_EQ(pe_find_export(&l.image, l.m.data(), "gamma", 0, 0, &rva, &forwarder), PE_OK);
    EXPECT_EQ(rva, 0x3000u);
    EXPECT_EQ(forwarder, nullptr);
    ASSERT_EQ(pe_find_export(&l.image, l.m.data(), "alpha", 0, 0, &rva, &forwarder), PE_OK);  // Right hint
    EXPECT_EQ(rva, 0x1000u);
    ASSERT_EQ(pe_find_export(&l.image, l.m.data(), "beta", 0, 0, &rva, &forwarder), PE_OK);
    EXPECT_STREQ(forwarder, "OTHER.delta");
    EXPECT_EQ(pe_find_export(&l.image, l.m.data(), "omega", 0, 0, &rva, &forwarder), PE_NOT_FOUND);

    ASSERT_EQ(pe_find_export(&l.image, l.m.data(), nullptr, 0, 13, &rva, &forwarder), PE_OK);
    EXPECT_EQ(rva, 0x3800u);
    EXPECT_EQ(pe_find_export(&l.image, l.m.data(), nullptr, 0, 9, &rva, &forwarder), PE_NOT_FOUND);
    EXPECT_EQ(pe_find_export(&l.image, l.m.data(), nullptr, 0, 14, &rva, &forwarder), PE_NOT_FOUND);

    // A function table that runs off the image is refused.
    put32(l.m, 0x100 + 28, (uint32_t)l.m.size() - 4);
    EXPECT_EQ(pe_find_export(&l.image, l.m.data(), "alpha", 0, 0, &rva, &forwarder), PE_BAD_EXPORTS);
}

TEST(Pe, ReadsTheTlsDirectory)
{
    Laid   l;
    pe_tls tls;

    EXPECT_EQ(pe_tls_directory(&l.image, l.m.data(), &tls), PE_NOT_FOUND);

    l.image.directory_rva[PE_DIRECTORY_TLS]  = 0x100;
    l.image.directory_size[PE_DIRECTORY_TLS] = 40;
    put64(l.m, 0x100, kBase + 0x2000);
    put64(l.m, 0x108, kBase + 0x2010);
    put64(l.m, 0x110, kBase + 0x3000);
    put64(l.m, 0x118, kBase + 0x3008);
    put32(l.m, 0x120, 0x20);
    put32(l.m, 0x124, 0x00500000);  // IMAGE_SCN_ALIGN_16BYTES

    ASSERT_EQ(pe_tls_directory(&l.image, l.m.data(), &tls), PE_OK);
    EXPECT_EQ(tls.start, kBase + 0x2000);
    EXPECT_EQ(tls.end - tls.start, 0x10u);
    EXPECT_EQ(tls.index_address, kBase + 0x3000);
    EXPECT_EQ(tls.callbacks, kBase + 0x3008);
    EXPECT_EQ(tls.zero_fill, 0x20u);
    EXPECT_EQ(tls.alignment, 16u);

    put64(l.m, 0x108, kBase);
    EXPECT_EQ(pe_tls_directory(&l.image, l.m.data(), &tls), PE_BAD_TLS);
}

TEST(Pe, ParseFillsTheDirectories)
{
    pe_image image;
    auto     f = build_image();

    put32(f, kOptional + 72, 0x200000);                           // SizeOfStackReserve
    put32(f, kOptional + 112 + PE_DIRECTORY_IMPORT * 8, 0x2100);  // Import directory
    put32(f, kOptional + 112 + PE_DIRECTORY_IMPORT * 8 + 4, 40);

    ASSERT_EQ(pe_parse(&image, f.data(), f.size()), PE_OK);
    EXPECT_EQ(image.stack_reserve, 0x200000u);
    EXPECT_EQ(image.directory_rva[PE_DIRECTORY_IMPORT], 0x2100u);
    EXPECT_EQ(image.directory_size[PE_DIRECTORY_IMPORT], 40u);
    EXPECT_EQ(image.directory_rva[PE_DIRECTORY_BASERELOC], kRelocRva);
}