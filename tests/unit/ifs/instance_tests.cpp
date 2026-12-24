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
 * @file instance_tests.cpp
 * @brief Unit tests of the IFS manager's FSDs loaded from files and their instances (D392).
 *
 * Checks that an image's exports make an FSD, or why one is refused; that FSDs loaded from files are polled before the
 * built-in ones, each instance in the place its line made; that an instance knows its number in FS_MOUNT and in the
 * VPB, a volume polled with one instance alone; and that a line the same as an earlier one is told.
 */

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include "fs/ifs.h"
}

namespace
{
/** What FS_MOUNT was asked, as "NAME/instance". */
std::vector<std::string> polls;

/** The instances of each FSD that take a volume whose first sector starts with the FSD's letter. */
std::map<std::string, std::vector<unsigned short>> takers;

template <int N>
int fake_mount(unsigned short flag, vpfsi *fsi, vpfsd *, unsigned short, char *boot)
{
    static const char *const names[] = {"BUILTIN", "FIRST", "SECOND"};
    const char              *name    = names[N];

    if(flag != MOUNT_MOUNT) return 0;

    polls.push_back(std::string(name) + "/" + std::to_string(fsi->vpi_instance));

    if(boot[0] != name[0]) return ERROR_VOLUME_NOT_MOUNTED;

    for(unsigned short taker : takers[name])
        if(taker == fsi->vpi_instance)
        {
            fsi->vpi_vid = 7;
            std::snprintf(fsi->vpi_text, sizeof(fsi->vpi_text), "VOL");
            return 0;
        }

    return ERROR_VOLUME_NOT_MOUNTED;
}

ifs_fsd builtin_fsd, first_fsd, second_fsd;

void fill(ifs_fsd &fsd, const char *name, __typeof__(FS_MOUNT) *mount)
{
    std::memset(&fsd, 0, sizeof(fsd));
    std::snprintf(fsd.name, sizeof(fsd.name), "%s", name);
    fsd.attribute = FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION);
    fsd.mount     = mount;
}

class Instances : public ::testing::Test
{
protected:
    static void SetUpTestSuite()
    {
        fill(builtin_fsd, "BUILTIN", fake_mount<0>);
        fill(first_fsd, "FIRST", fake_mount<1>);
        fill(second_fsd, "SECOND", fake_mount<2>);
        builtin_fsd.builtin = true;
        std::snprintf(first_fsd.path, sizeof(first_fsd.path), "C:\\DOS64\\FIRST.IFS");
        std::snprintf(second_fsd.path, sizeof(second_fsd.path), "C:\\TESTS\\SECOND.IFS");

        // The built-in FSD first, as the kernel registers it before CONFIG.SYS: loaded ones still go before it.
        ASSERT_TRUE(ifs_register(&builtin_fsd, ""));
        ASSERT_TRUE(ifs_register(&first_fsd, ""));
        ASSERT_TRUE(ifs_register(&second_fsd, " /A "));
        ASSERT_EQ(ifs_add_instance(&first_fsd, "/SUBVOL:@home"), 1);
        ASSERT_EQ(ifs_add_instance(&first_fsd, "/SUBVOL:@var"), 2);
    }

    void SetUp() override
    {
        polls.clear();
        takers.clear();
    }

    void TearDown() override
    {
        for(unsigned short h = 1; h <= IFS_VPBS; h++)
            if(ifs_vpb_get(h)) ifs_release(h);
    }

    static fs_status mount(char letter, unsigned short *hvpb)
    {
        char sector[512] = {letter};

        return ifs_mount(nullptr, 512, 2048, 0, 2, sector, hvpb);
    }
};

/** The exports of an image, as a test makes them. */
struct Exports
{
    std::map<std::string, void *> by_name;
    char                          name[16]  = "TEST";
    unsigned long                 attribute = FSA_LARGEFILE | FSA_LVL7 | FSA_VERSION(DOS64_IFS_VERSION);

    Exports()
    {
        static const char *const entries[] = {
            "FS_ATTACH",        "FS_CHDIR",        "FS_CHGFILEPTRL",   "FS_CLOSE",    "FS_COMMIT",     "FS_COPY",
            "FS_DELETE",        "FS_EXIT",         "FS_FILEATTRIBUTE", "FS_FILEINFO", "FS_FILELOCKSL", "FS_FINDCLOSE",
            "FS_FINDFIRST",     "FS_FINDFROMNAME", "FS_FINDNEXT",      "FS_FLUSHBUF", "FS_FSCTL",      "FS_FSINFO",
            "FS_INIT",          "FS_IOCTL",        "FS_MKDIR",         "FS_MOUNT",    "FS_MOVE",       "FS_NEWSIZEL",
            "FS_OPENCREATE",    "FS_PATHINFO",     "FS_PROCESSNAME",   "FS_READ",     "FS_RMDIR",      "FS_SHUTDOWN",
            "FS_VERIFYUNCNAME", "FS_WRITE"};

        for(size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); i++)
            by_name[entries[i]] = reinterpret_cast<void *>(0x1000 + i * 0x10);

        by_name["FS_NAME"]      = name;
        by_name["FS_ATTRIBUTE"] = &attribute;
    }

    static void *lookup(void *context, const char *name)
    {
        auto &map   = static_cast<Exports *>(context)->by_name;
        auto  found = map.find(name);

        return found == map.end() ? nullptr : found->second;
    }

    int make(ifs_fsd &fsd, std::string &why)
    {
        const char *reason = nullptr;
        int         error  = ifs_fsd_from_exports(&fsd, lookup, this, &reason);

        why = reason ? reason : "";
        return error;
    }
};
}  // namespace

TEST(Exports, MakeAnFsdOfAnImage)
{
    Exports     e;
    ifs_fsd     fsd;
    std::string why;

    ASSERT_EQ(e.make(fsd, why), 0);
    EXPECT_STREQ(fsd.name, "TEST");
    EXPECT_EQ(fsd.attribute, e.attribute);
    EXPECT_EQ(reinterpret_cast<void *>(fsd.mount), e.by_name["FS_MOUNT"]);
    EXPECT_EQ(reinterpret_cast<void *>(fsd.delete_file), e.by_name["FS_DELETE"]);
    EXPECT_EQ(reinterpret_cast<void *>(fsd.init), e.by_name["FS_INIT"]);
    EXPECT_FALSE(fsd.builtin);

    // FS_COPY may be left out, as DOS64 calls it for nothing yet.
    e.by_name.erase("FS_COPY");
    ASSERT_EQ(e.make(fsd, why), 0);
    EXPECT_EQ(fsd.copy, nullptr);
}

TEST(Exports, RefuseWhatIsNoFsdOfThisInterface)
{
    ifs_fsd     fsd;
    std::string why;

    {
        Exports e;

        e.by_name.erase("FS_NAME");
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT);
        EXPECT_NE(why.find("FS_NAME"), std::string::npos);
    }

    for(const char *name : {"", "NINELETTR", "BAD NAME", "FAT-32"})
    {
        Exports e;

        std::snprintf(e.name, sizeof(e.name), "%s", name);
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT) << name;
    }

    {
        Exports e;

        std::snprintf(e.name, sizeof(e.name), "Ext4");
        EXPECT_EQ(e.make(fsd, why), 0);
        e.by_name.erase("FS_ATTRIBUTE");
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT);
    }

    {
        // Every size of DOS64's is 64-bit: an FSD without large files is refused.
        Exports e;

        e.attribute &= ~FSA_LARGEFILE;
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT);
        EXPECT_NE(why.find("FSA_LARGEFILE"), std::string::npos);
    }

    for(unsigned long version : {0ul, 2ul, 7ul})
    {
        Exports e;

        e.attribute = (e.attribute & ~FSA_VERSION_MASK) | FSA_VERSION(version);
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT) << version;
    }

    {
        Exports e;

        e.attribute |= FSA_ADDITIONAL;
        EXPECT_EQ(e.make(fsd, why), DOS64_E_BAD_FORMAT);
    }

    {
        // Each entry point the kernel calls must be there; the reason names the one missing.
        Exports e;

        e.by_name.erase("FS_FINDFROMNAME");
        EXPECT_EQ(e.make(fsd, why), DOS64_E_PROC_NOT_FOUND);
        EXPECT_EQ(why, "FS_FINDFROMNAME");
    }
}

TEST_F(Instances, PollTheLoadedFsdsLinesBeforeTheBuiltInOnes)
{
    unsigned short hvpb = 0;

    takers["BUILTIN"] = {0};

    // A volume none of the loaded FSDs takes reaches the built-in FSD last.
    ASSERT_EQ(mount('B', &hvpb), FS_OK);
    EXPECT_EQ(polls, (std::vector<std::string>{"FIRST/0", "SECOND/0", "FIRST/1", "FIRST/2", "BUILTIN/0"}));
    EXPECT_EQ(ifs_fsd_of(hvpb), &builtin_fsd);
    EXPECT_EQ(ifs_vpb_get(hvpb)->fsi.vpi_instance, 0);
}

TEST_F(Instances, AnInstanceThatTakesTheVolumeIsItsVpbs)
{
    unsigned short hvpb = 0;

    // The first instance refuses it, as its parameters do not ask for it: the second takes it.
    takers["FIRST"] = {1, 2};
    ASSERT_EQ(mount('F', &hvpb), FS_OK);
    EXPECT_EQ(polls, (std::vector<std::string>{"FIRST/0", "SECOND/0", "FIRST/1"}));
    EXPECT_EQ(ifs_fsd_of(hvpb), &first_fsd);
    EXPECT_EQ(ifs_vpb_get(hvpb)->fsi.vpi_instance, 1);

    // The later instances are polled alone, each on a VPB of its own.
    unsigned short more        = 0;
    char           sector[512] = {'F'};

    polls.clear();
    ASSERT_EQ(ifs_mount_instance(&first_fsd, 2, nullptr, 512, 2048, 0, 5, sector, &more), FS_OK);
    EXPECT_EQ(polls, (std::vector<std::string>{"FIRST/2"}));
    EXPECT_NE(more, hvpb);
    EXPECT_EQ(ifs_vpb_get(more)->fsi.vpi_instance, 2);
    EXPECT_EQ(ifs_vpb_get(more)->fsi.vpi_drive, 5);

    // Two instances' VPBs of one volume are not one volume: each has its drive.
    EXPECT_FALSE(ifs_same_volume(hvpb, more));

    unsigned short none = 0;

    EXPECT_EQ(ifs_mount_instance(&first_fsd, 0, nullptr, 512, 2048, 0, 5, sector, &none), FS_NOT_FS);
    EXPECT_EQ(ifs_mount_instance(&first_fsd, 3, nullptr, 512, 2048, 0, 5, sector, &none), FS_NOT_FS);
    EXPECT_EQ(none, 0);
}

TEST_F(Instances, TellTheirLinesAndFiles)
{
    EXPECT_EQ(first_fsd.instances, 3);
    EXPECT_EQ(second_fsd.instances, 1);
    EXPECT_EQ(builtin_fsd.instances, 1);
    EXPECT_TRUE(ifs_any_further_instances());

    // A line the same as an earlier one, blanks around its parameters aside, makes no instance.
    EXPECT_TRUE(ifs_has_instance(&first_fsd, ""));
    EXPECT_TRUE(ifs_has_instance(&first_fsd, "  /SUBVOL:@home "));
    EXPECT_FALSE(ifs_has_instance(&first_fsd, "/SUBVOL:@HOME"));
    EXPECT_TRUE(ifs_has_instance(&second_fsd, "/A"));
    EXPECT_FALSE(ifs_has_instance(&second_fsd, ""));

    EXPECT_EQ(ifs_loaded_from("c:\\dos64\\first.ifs"), &first_fsd);
    EXPECT_EQ(ifs_loaded_from("C:\\TESTS\\SECOND.IFS"), &second_fsd);
    EXPECT_EQ(ifs_loaded_from("C:\\DOS64\\SECOND.IFS"), nullptr);
    EXPECT_EQ(ifs_loaded_from(""), nullptr);
    EXPECT_EQ(ifs_find_fsd("second"), &second_fsd);
}

TEST_F(Instances, ThePollHasItsRoom)
{
    // The poll holds so many instances; when it is full, none is added.
    int added = 0;

    while(ifs_poll_room())
    {
        ASSERT_GE(ifs_add_instance(&second_fsd, std::to_string(added).c_str()), 0);
        added++;
    }

    EXPECT_EQ(ifs_add_instance(&second_fsd, "full"), -1);
    EXPECT_EQ(second_fsd.instances, 1 + added);
}