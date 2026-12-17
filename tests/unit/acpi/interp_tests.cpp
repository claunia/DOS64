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
 * @file interp_tests.cpp
 * @brief Unit tests for the AML interpreter, against a table iasl compiles from asl/interp.asl.
 */

#include <gtest/gtest.h>

#include "fake_host.h"

namespace
{

class Interp : public ::testing::Test
{
protected:
    FakeHost h;

    void SetUp() override
    {
        if(!h.load(DOS64_ACPI_TABLES "/interp.aml")) GTEST_SKIP() << "interp.aml was not built";
    }

    aml_object *eval(const char *path, std::vector<uint64_t> values = {}, int expected = AML_OK)
    {
        std::vector<aml_object *> args;
        aml_object               *result = nullptr;

        for(uint64_t v : values) args.push_back(aml_integer(h.ns, v));

        EXPECT_EQ(aml_evaluate(h.ns, nullptr, path, args.data(), static_cast<uint32_t>(args.size()), &result), expected)
            << path;

        for(aml_object *a : args) aml_unref(h.ns, a);

        return result;
    }

    uint64_t integer(const char *path, std::vector<uint64_t> args = {})
    {
        aml_object *r = eval(path, args);
        uint64_t    v = 0xBAD;

        EXPECT_TRUE(r && r->type == AML_INTEGER) << path;

        if(r && r->type == AML_INTEGER) v = r->integer;

        aml_unref(h.ns, r);

        return v;
    }

    std::string string(const char *path, std::vector<uint64_t> args = {})
    {
        aml_object *r = eval(path, args);
        std::string s = "(not a string)";

        EXPECT_TRUE(r && r->type == AML_STRING) << path;

        if(r && r->type == AML_STRING) s.assign(r->string.data, r->string.length);

        aml_unref(h.ns, r);

        return s;
    }

    std::vector<uint8_t> buffer(const char *path)
    {
        aml_object          *r = eval(path);
        std::vector<uint8_t> b;

        EXPECT_TRUE(r && r->type == AML_BUFFER) << path;

        if(r && r->type == AML_BUFFER) b.assign(r->buffer.data, r->buffer.data + r->buffer.length);

        aml_unref(h.ns, r);

        return b;
    }
};

TEST_F(Interp, LoadsWithoutErrors)
{
    EXPECT_FALSE(h.errors()) << h.text();
    EXPECT_NE(aml_find(h.ns, nullptr, "\\DEV1.CHLD"), nullptr);
    EXPECT_NE(aml_find(h.ns, nullptr, "\\PCI0.BRG1.SLT3.VDID"), nullptr);
    EXPECT_EQ(aml_find(h.ns, nullptr, "\\NOPE"), nullptr);
}

TEST_F(Interp, NamedObjects)
{
    EXPECT_EQ(integer("INT1"), 0x1234u);
    EXPECT_EQ(string("\\STR1"), "Hello");
    EXPECT_EQ(integer("ALIA"), 0x1234u);

    aml_object *p = eval("PKG1");

    ASSERT_TRUE(p && p->type == AML_PACKAGE);
    EXPECT_EQ(p->package.count, 4u);
    EXPECT_EQ(p->package.items[3]->type, AML_PACKAGE);
    aml_unref(h.ns, p);
}

TEST_F(Interp, Arithmetic)
{
    EXPECT_EQ(integer("ARIT"), 1u);
    EXPECT_EQ(integer("SHFT"), 0x50u);
    EXPECT_EQ(integer("BITS"), 55u);
    EXPECT_EQ(integer("BCD1"), 0x1234u + 56);
    EXPECT_EQ(integer("DIVI"), 23u);
    EXPECT_EQ(integer("INCR"), 10u);
    EXPECT_EQ(integer("NAN1"), 0xCFu);
    EXPECT_EQ(integer("NOR1"), 0x03u);
    EXPECT_EQ(integer("XOR1"), 0xCCu);
    EXPECT_EQ(integer("NOT1"), 0xF0u);
}

TEST_F(Interp, Logic)
{
    EXPECT_EQ(integer("LCMP"), ~0ULL);
    EXPECT_EQ(integer("LNE1"), ~0ULL);
}

TEST_F(Interp, CallsAndControlFlow)
{
    EXPECT_EQ(integer("CALL"), 12u);
    EXPECT_EQ(integer("LOOP", {10}), 45u);
    EXPECT_EQ(integer("BRK1"), 5u);
    EXPECT_EQ(integer("CONT"), 5u);
    EXPECT_EQ(string("IFEL", {1}), "one");
    EXPECT_EQ(string("IFEL", {2}), "two");
    EXPECT_EQ(string("IFEL", {3}), "many");
    EXPECT_EQ(integer("RECU", {10}), 55u);
}

// A native method that multiplies its two arguments.
bool multiply(aml_namespace *ns, aml_object **args, uint32_t count, aml_object **result)
{
    uint64_t a = 0, b = 0;

    if(count != 2 || !aml_to_integer(ns, args[0], &a) || !aml_to_integer(ns, args[1], &b)) return false;

    *result = aml_integer(ns, a * b);
    return true;
}

TEST_F(Interp, OverriddenMethods)
{
    ASSERT_TRUE(aml_override_method(h.ns, nullptr, "\\ADD2", multiply));
    EXPECT_EQ(integer("CALL"), 60u);  // ADD2 (3, ADD2 (4, 5)) now multiplies, also when CALL calls it.
    EXPECT_FALSE(aml_override_method(h.ns, nullptr, "\\STR1", multiply));
    EXPECT_FALSE(aml_override_method(h.ns, nullptr, "\\NONE", multiply));
}

TEST_F(Interp, StringsAndConversions)
{
    EXPECT_EQ(string("STRS"), "Hello world");
    EXPECT_EQ(string("CATI"), "x000000000000001F");
    EXPECT_EQ(string("TOHX"), "0x1F,0x02");
    EXPECT_EQ(string("TODS"), "123");
    EXPECT_EQ(integer("TOIN"), 43u);
    EXPECT_EQ(buffer("TOBF"), (std::vector<uint8_t>{'a', 'b', 0}));
    EXPECT_EQ(string("TOST"), "AB");
    EXPECT_EQ(string("MID1"), "cde");
    EXPECT_EQ(integer("STOR"), 0x1Fu);
}

TEST_F(Interp, BuffersAndPackages)
{
    EXPECT_EQ(buffer("BUFS"), (std::vector<uint8_t>{1, 0x20, 3, 4}));
    EXPECT_EQ(string("PKGI"), "two");
    EXPECT_EQ(integer("SIZE"), 13u);
    EXPECT_EQ(buffer("BFLD"), (std::vector<uint8_t>{0x11, 0xDD, 0xCC, 0xBB, 0xAA, 0x66, 0x77, 0x88}));
    EXPECT_EQ(integer("BFRD"), 0x1234FFu);
    EXPECT_EQ(integer("MATC"), 1u);
    EXPECT_EQ(integer("MATN"), ~0ULL);
    EXPECT_EQ(integer("PKGW"), 7u);
    EXPECT_EQ(integer("VPKG", {6}), 6u);
    EXPECT_EQ(buffer("CRES"),
              (std::vector<uint8_t>{0x47, 0x01, 0x60, 0x00, 0x60, 0x00, 0x01, 0x01, 0x22, 0x02, 0x00, 0x79, 0x00}));
}

TEST_F(Interp, ReferencesAndTypes)
{
    EXPECT_EQ(integer("OBJT"), 246u);
    EXPECT_EQ(integer("REFS"), 0x1234u);
    EXPECT_EQ(integer("REFW"), 0x55u);
    EXPECT_EQ(integer("CREF"), 0x1234u);
    EXPECT_EQ(integer("DRFS"), 0x1234u);
    EXPECT_EQ(integer("CPYO"), static_cast<uint64_t>(AML_STRING));
}

TEST_F(Interp, NamesInMethodsAreTemporary)
{
    EXPECT_EQ(integer("TEMP"), 10u);
    EXPECT_EQ(integer("TEMP"), 10u);
    EXPECT_EQ(aml_find(h.ns, nullptr, "\\TEMP.TMP1"), nullptr);
}

TEST_F(Interp, OperatingSystemInterfaces)
{
    EXPECT_EQ(integer("OSI1"), ~0ULL);
    EXPECT_EQ(integer("OSI2"), 0u);
    EXPECT_EQ(string("\\_OS"), "Microsoft Windows NT");
    EXPECT_EQ(integer("\\_REV"), 2u);
}

TEST_F(Interp, SynchronizationAndTime)
{
    EXPECT_EQ(integer("SYNC"), 0u);
    EXPECT_EQ(h.slept, 10u);
    EXPECT_EQ(h.stalled, 5u);
    EXPECT_GT(integer("TIME"), 0u);
}

TEST_F(Interp, FailuresEndOnlyTheMethod)
{
    aml_unref(h.ns, eval("FATL", {}, AML_FAILED));
    aml_unref(h.ns, eval("UNDF", {}, AML_FAILED));
    aml_unref(h.ns, eval("DEEP", {1}, AML_FAILED));
    aml_unref(h.ns, eval("MOD0", {0}, AML_FAILED));
    EXPECT_EQ(integer("MOD0", {3}), 2u);
    aml_object *r;

    EXPECT_EQ(aml_evaluate(h.ns, nullptr, "\\NOPE", nullptr, 0, &r), AML_NOT_FOUND);
    EXPECT_EQ(integer("CALL"), 12u);
}

TEST_F(Interp, DebugObject)
{
    aml_unref(h.ns, eval("DBUG"));

    bool found = false;

    for(const auto &line : h.log) found |= line.find("debug text") != std::string::npos;

    EXPECT_TRUE(found);
}

TEST_F(Interp, MemoryAndPortFields)
{
    std::memcpy(&h.memory[0], "\x78\x56\x34\x12\x9A\xC0", 6);
    EXPECT_EQ(integer("RMEM"), 0x12345678u + 0x9AULL * 0x100000000ULL + 0xCULL * 0x10000000000ULL);

    h.memory[5]    = 0x03;
    h.memory[0x20] = 0x00;
    h.memory[0x22] = 0xFF;
    aml_unref(h.ns, eval("WMEM"));
    EXPECT_EQ(h.memory[0], 0xEF);
    EXPECT_EQ(h.memory[3], 0xDE);
    EXPECT_EQ(h.memory[4], 0x9A);
    EXPECT_EQ(h.memory[5], 0xA3);  // The low nibble, outside the field, is preserved.
    EXPECT_EQ(h.memory[0x10], 0x08);
    EXPECT_EQ(h.memory[0x17], 0x01);
    EXPECT_EQ(h.memory[0x20], 0xF5);  // Write as ones.
    EXPECT_EQ(h.memory[0x22], 0x03);  // Write as zeros.
    EXPECT_EQ(h.io[0x80], 0x42);

    for(int i = 0; i < 12; i++) h.memory[0x18 + i] = static_cast<uint8_t>(i + 1);

    EXPECT_EQ(buffer("RBIG"), (std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}));
}

TEST_F(Interp, IndexAndBankFields)
{
    h.cmos[0x10] = 0x5A;
    EXPECT_EQ(integer("RIDX"), 0x5Au);
    EXPECT_EQ(h.cmos[0x11], 0xEF);
    EXPECT_EQ(h.cmos[0x12], 0xBE);

    EXPECT_EQ(integer("RBNK"), 0x77u);
    EXPECT_EQ(h.bank_at_access, 2);
}

TEST_F(Interp, PciConfigurationRegions)
{
    // The bridge at 00:1C.0 leads to bus 5, where the device at 3.1 is.
    h.pci[AML_PCI_ADDRESS(0, 0, 0x1C, 0, 0x19)] = 5;

    for(int i = 0; i < 4; i++) h.pci[AML_PCI_ADDRESS(0, 5, 3, 1, i)] = static_cast<uint8_t>(0x78 - 0x22 * i);

    h.pci[AML_PCI_ADDRESS(0, 0, 2, 0, 0x40)] = 0x99;

    EXPECT_EQ(integer("RPCI"), 0x12345678u);
    EXPECT_EQ(integer("RPC2"), 0x99u);
}

TEST_F(Interp, DeviceInitialization)
{
    EXPECT_EQ(aml_initialize(h.ns), 4u);
    EXPECT_EQ(integer("INIC"), 10012u);
    EXPECT_EQ(aml_device_status(h.ns, aml_find(h.ns, nullptr, "\\DEV2")), 0u);
    EXPECT_EQ(aml_device_status(h.ns, aml_find(h.ns, nullptr, "\\DEV1.CHLD")), 0x0Fu);
}

TEST_F(Interp, DeviceIdentification)
{
    aml_node *dev1 = aml_find(h.ns, nullptr, "\\DEV1");
    aml_node *dev2 = aml_find(h.ns, nullptr, "\\DEV2");
    aml_node *dev3 = aml_find(h.ns, nullptr, "\\DEV3");

    EXPECT_TRUE(aml_device_matches(h.ns, dev1, "PNP0A03"));
    EXPECT_TRUE(aml_device_matches(h.ns, dev2, "TEST0002"));
    EXPECT_TRUE(aml_device_matches(h.ns, dev2, "PNP0C02"));
    EXPECT_FALSE(aml_device_matches(h.ns, dev2, "PNP0A03"));

    EXPECT_EQ(aml_find_device(h.ns, "PNP0C02", nullptr), dev2);
    EXPECT_EQ(aml_find_device(h.ns, "PNP0C02", dev2), dev3);
    EXPECT_EQ(aml_find_device(h.ns, "PNP0C02", dev3), nullptr);
    EXPECT_EQ(aml_find_device(h.ns, "PNP0A03", nullptr), dev1);
    EXPECT_EQ(aml_find_device(h.ns, "PNP0A03", dev1), aml_find(h.ns, nullptr, "\\PCI0"));

    char path[64], id[16];

    aml_path(aml_find(h.ns, nullptr, "\\DEV1.CHLD"), path, sizeof(path));
    EXPECT_STREQ(path, "\\DEV1.CHLD");

    aml_object *uid = eval("\\DEV1._UID");

    EXPECT_TRUE(aml_id_string(uid, id, sizeof(id)));
    EXPECT_STREQ(id, "1");
    aml_unref(h.ns, uid);

    aml_eisa_id(0x0007D041, id);
    EXPECT_STREQ(id, "PNP0700");
}

/** Builds a definition block around @p body. */
std::vector<uint8_t> table(std::vector<uint8_t> body, uint8_t revision = 2)
{
    std::vector<uint8_t> t(36, 0);
    uint32_t             length = static_cast<uint32_t>(36 + body.size());

    std::memcpy(t.data(), "DSDT", 4);
    std::memcpy(&t[4], &length, 4);
    t[8] = revision;
    t.insert(t.end(), body.begin(), body.end());

    return t;
}

TEST(InterpRaw, UnknownOpcodesFailTheMethodOnly)
{
    FakeHost h;
    // Method (BAD_) { <undefined opcode> } and Method (GOOD) { Return (7) }
    auto     t = table({0x14, 0x07, 'B', 'A', 'D', '_', 0x00, 0xFD,  //
                        0x14, 0x09, 'G', 'O', 'O', 'D', 0x00, 0xA4, 0x0A, 0x07});

    ASSERT_TRUE(aml_load_table(h.ns, t.data(), t.size()));

    aml_object *r;

    EXPECT_EQ(aml_evaluate(h.ns, nullptr, "BAD_", nullptr, 0, &r), AML_FAILED);
    EXPECT_EQ(r, nullptr);
    EXPECT_EQ(aml_evaluate(h.ns, nullptr, "GOOD", nullptr, 0, &r), AML_OK);
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->integer, 7u);
    aml_unref(h.ns, r);
}

TEST(InterpRaw, LoadErrorsSkipTheEnclosingScopeOnly)
{
    FakeHost h;
    // Scope (\_SB) { Name (AAAA, 1) <undefined opcode> Name (BBBB, 2) } Name (CCCC, 3)
    auto     t = table({0x10, 0x14, '\\', '_',  'S', 'B',  '_', 0x08, 'A',  'A',  'A',
                        'A',  0x01, 0xFD, 0x08, 'B', 'B',  'B', 'B',  0x0A, 0x02,  //
                        0x08, 'C',  'C',  'C',  'C', 0x0A, 0x03});

    ASSERT_TRUE(aml_load_table(h.ns, t.data(), t.size()));
    EXPECT_NE(aml_find(h.ns, nullptr, "\\_SB.AAAA"), nullptr);
    EXPECT_EQ(aml_find(h.ns, nullptr, "\\_SB.BBBB"), nullptr);
    EXPECT_NE(aml_find(h.ns, nullptr, "\\CCCC"), nullptr);
}

TEST(InterpRaw, TruncatedTablesAreSafe)
{
    FakeHost h;
    // A package whose length runs past the end of the table, and a method cut short.
    auto     t = table({0x08, 'P', 'P', 'P', 'P', 0x12, 0x3F, 0x02, 0x01});

    EXPECT_TRUE(aml_load_table(h.ns, t.data(), t.size()));
    EXPECT_EQ(aml_find(h.ns, nullptr, "\\PPPP"), nullptr);

    auto u = table({0x14, 0x20, 'M', 'M', 'M', 'M'});

    EXPECT_TRUE(aml_load_table(h.ns, u.data(), u.size()));
    EXPECT_FALSE(aml_load_table(h.ns, u.data(), 20));
}

TEST(InterpRaw, Revision1HasThirtyTwoBitIntegers)
{
    FakeHost h;
    // Name (ONES, Ones) Name (BIG_, 0x1122334455667788)
    auto     t = table({0x08, 'O',  'N',  'E',  'S',  0xFF, 0x08, 'B',  'I',  'G',
                        '_',  0x0E, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11},
                       1);
    uint64_t v;

    ASSERT_TRUE(aml_load_table(h.ns, t.data(), t.size()));
    EXPECT_EQ(aml_evaluate_integer(h.ns, nullptr, "ONES", &v), AML_OK);
    EXPECT_EQ(v, 0xFFFFFFFFu);
    EXPECT_EQ(aml_evaluate_integer(h.ns, nullptr, "BIG_", &v), AML_OK);
    EXPECT_EQ(v, 0x55667788u);
}

}  // namespace