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
 * @file nfsini_tests.cpp
 * @brief Tests of NFS.INI's reading (drivers/nfs/nfsini.c): its sections' order, its keys and what it ignores.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "nfsini.h"

namespace
{
struct Read
{
    nfsini_settings          settings;
    std::vector<std::string> warnings;

    Read(const std::string &text, const char *server = "nas", const char *export_path = "/srv/data")
    {
        nfsini_defaults(&settings);
        nfsini_read(&settings, text.data(), text.size(), server, export_path, Warn, this);
    }

    static void Warn(void *context, unsigned line, const char *why)
    { static_cast<Read *>(context)->warnings.push_back(std::to_string(line) + ": " + why); }
};
}  // namespace

TEST(NfsIni, DefaultsAreNobodyAndAuto)
{
    Read r("");

    EXPECT_EQ(r.settings.uid, 65534u);
    EXPECT_EQ(r.settings.gid, 65534u);
    EXPECT_EQ(r.settings.group_count, 0u);
    EXPECT_EQ(r.settings.version, NFSINI_VERSION_AUTO);
    EXPECT_EQ(r.settings.rpcbind_port, 111);
    EXPECT_EQ(r.settings.port, 0);
    EXPECT_TRUE(r.settings.hide_dot_files);
    EXPECT_FALSE(r.settings.sync);
    EXPECT_FALSE(r.settings.secure);
    EXPECT_STREQ(r.settings.machine, "");
    EXPECT_TRUE(r.warnings.empty());
}

TEST(NfsIni, TheMostParticularSectionWinsKeyByKey)
{
    Read r("[Default]\r\n"
           "UID=1000\r\n"
           "GID=1000\r\n"
           "Sync=Yes\r\n"
           "[NAS]\r\n"
           "uid = 1001 ; the server's\r\n"
           "Port=20490\r\n"
           "[nas:/srv/data]\r\n"
           "UID=1002\r\n"
           "[nas:/srv/DATA]\r\n"
           "UID=9\r\n"
           "[other]\r\n"
           "GID=7\r\n");

    EXPECT_EQ(r.settings.uid, 1002u);  // The export's, compared exactly; the server's without regard to case.
    EXPECT_EQ(r.settings.gid, 1000u);  // [Default]'s, as neither of the others has it.
    EXPECT_TRUE(r.settings.sync);
    EXPECT_EQ(r.settings.port, 20490);
    EXPECT_TRUE(r.warnings.empty());
}

TEST(NfsIni, ReadsEveryKey)
{
    Read r("[Default]\n"
           "Groups=27, 100,1000\n"
           "MachineName=retro\n"
           "Version=3\n"
           "MountPort=20491\n"
           "NLMPort=20492\n"
           "NSMPort=20493\n"
           "RpcbindPort=20494\n"
           "Domain=example.org\n"
           "User=nat\n"
           "Group=staff\n"
           "HideDotFiles=No\n"
           "Secure=yes\n");

    ASSERT_EQ(r.settings.group_count, 3u);
    EXPECT_EQ(r.settings.groups[0], 27u);
    EXPECT_EQ(r.settings.groups[1], 100u);
    EXPECT_EQ(r.settings.groups[2], 1000u);
    EXPECT_STREQ(r.settings.machine, "retro");
    EXPECT_EQ(r.settings.version, NFSINI_VERSION_3);
    EXPECT_EQ(r.settings.mount_port, 20491);
    EXPECT_EQ(r.settings.nlm_port, 20492);
    EXPECT_EQ(r.settings.nsm_port, 20493);
    EXPECT_EQ(r.settings.rpcbind_port, 20494);
    EXPECT_STREQ(r.settings.domain, "example.org");
    EXPECT_STREQ(r.settings.user, "nat");
    EXPECT_STREQ(r.settings.group, "staff");
    EXPECT_FALSE(r.settings.hide_dot_files);
    EXPECT_TRUE(r.settings.secure);
    EXPECT_TRUE(r.warnings.empty());

    EXPECT_EQ(Read("[Default]\nVersion=4.0").settings.version, NFSINI_VERSION_40);
    EXPECT_EQ(Read("[Default]\nVersion=4.1").settings.version, NFSINI_VERSION_41);
    EXPECT_EQ(Read("[Default]\nVersion=auto").settings.version, NFSINI_VERSION_AUTO);
}

TEST(NfsIni, BadValuesAndUnknownKeysAreIgnoredAndTold)
{
    Read r("[Default]\n"
           "UID=1000\n"
           "[nas]\n"
           "UID=4294967296\n"
           "Groups=1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17\n"
           "Port=0\n"
           "Version=5\n"
           "Colour=blue\n"
           "no equals here\n"
           "Sync=maybe\n");

    EXPECT_EQ(r.settings.uid, 1000u);  // [nas]'s is too large: [Default]'s stands.
    EXPECT_EQ(r.settings.group_count, 0u);
    EXPECT_EQ(r.settings.port, 0);
    EXPECT_EQ(r.settings.version, NFSINI_VERSION_AUTO);
    EXPECT_FALSE(r.settings.sync);
    EXPECT_EQ(r.warnings,
              (std::vector<std::string>{"4: a bad value of UID", "5: a bad value of Groups", "6: a bad value of Port",
                                        "7: a bad value of Version", "8: an unknown key, Colour",
                                        "9: not Key=Value: no equals here", "10: a bad value of Sync"}));
}

TEST(NfsIni, SectionsOfOtherServersAreNotChecked)
{
    Read r("[elsewhere]\nColour=blue\n[elsewhere:/srv/data]\nUID=x\n");

    EXPECT_TRUE(r.warnings.empty());
    EXPECT_EQ(r.settings.uid, 65534u);
}

TEST(NfsIni, AnIpv6ServerSplitsAtItsLastColonSlash)
{
    Read r("[fe80::1:/x]\nUID=5\n[fe80::1]\nGID=6\n", "fe80::1", "/x");

    EXPECT_EQ(r.settings.uid, 5u);
    EXPECT_EQ(r.settings.gid, 6u);
}

TEST(NfsIni, AMachineNameTooLongIsRefused)
{
    Read r("[Default]\nMachineName=" + std::string(300, 'a') + "\n");

    EXPECT_STREQ(r.settings.machine, "");
    EXPECT_EQ(r.warnings.size(), 1u);
}