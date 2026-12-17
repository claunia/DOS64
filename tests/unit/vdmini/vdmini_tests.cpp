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
 * @file vdmini_tests.cpp
 * @brief Unit tests for VDM.INI's memory settings and HIMEM's, EMM386's and DPMS's command lines.
 */

#include <cstdio>
#include <string>

#include <gtest/gtest.h>

#include <vdmini/vdmini.h>

namespace
{

std::string get(const std::string &text, const char *section, const char *name)
{
    char value[64];

    return vdmini_get(text.data(), text.size(), section, name, value, sizeof(value)) ? value : "<none>";
}

std::string set(const std::string &text, const char *section, const char *name, const char *value)
{
    char   out[1024];
    size_t length = vdmini_set(text.data(), text.size(), section, name, value, out, sizeof(out));

    return std::string(out, length);
}

std::string apply_changes(const std::string &text, const vdmini_changes &changes)
{
    char   out[1024], scratch[1024];
    size_t length = vdmini_apply(text.data(), text.size(), &changes, out, scratch, sizeof(out));

    return std::string(out, length);
}

vdmini_state state_of(const std::string &text)
{
    vdmini_state state;

    vdmini_read(text.data(), text.size(), &state);
    return state;
}

const std::string shipped = "# The VDM's settings.\n"
                            "\n"
                            "[dosbox]\n"
                            "automount = off\n"
                            "\n"
                            "[dpmi]\n"
                            "# The native host.\n"
                            "host = native";

}  // namespace

TEST(VdmIni, GetFindsTheLastValueOfANameInItsSection)
{
    const std::string text = "[DOS]\r\n  XMS=off \r\nums = 1\r\n[dpmi]\r\nxms = on\r\n[dos]\r\nxms = false\r\n";

    EXPECT_EQ(get(text, "dos", "xms"), "false");
    EXPECT_EQ(get(text, "dpmi", "xms"), "on");
    EXPECT_EQ(get(text, "dos", "umb"), "<none>");
    EXPECT_EQ(get(text, "cpu", "xms"), "<none>");
    EXPECT_EQ(get("# xms = on\nxms = on", "dos", "xms"), "<none>");
}

TEST(VdmIni, SetReplacesAValueAndKeepsTheRest)
{
    EXPECT_EQ(set(shipped, "dpmi", "host", "off"), "# The VDM's settings.\n\n[dosbox]\nautomount = off\n\n[dpmi]\n"
                                                   "# The native host.\nhost = off");
    EXPECT_EQ(set("[dos]\r\nxms=on   \r\n", "DOS", "XMS", "off"), "[dos]\r\nxms= off   \r\n");
}

TEST(VdmIni, SetAddsALineAfterTheSectionsLastSetting)
{
    EXPECT_EQ(set(shipped, "dosbox", "memsize", "32"),
              "# The VDM's settings.\n\n[dosbox]\nautomount = off\nmemsize = 32\n\n[dpmi]\n# The native host.\n"
              "host = native");
    EXPECT_EQ(set("[dos]\r\n\r\n[cpu]\r\n", "dos", "xms", "on"), "[dos]\r\nxms = on\r\n\r\n[cpu]\r\n");
}

TEST(VdmIni, SetAddsTheSectionAtTheEnd)
{
    EXPECT_EQ(set(shipped, "dos", "xms", "off"), shipped + "\n\n[dos]\nxms = off");
    EXPECT_EQ(set("[cpu]\r\ncycles = max\r\n", "dos", "umb", "on"),
              "[cpu]\r\ncycles = max\r\n\r\n[dos]\r\numb = on\r\n");
    EXPECT_EQ(set("", "dos", "ems", "off"), "[dos]\nems = off");
}

TEST(VdmIni, SetFailsWhenTheBufferIsTooSmall)
{
    char out[8];

    EXPECT_EQ(vdmini_set(shipped.data(), shipped.size(), "dpmi", "host", "off", out, sizeof(out)), 0u);
}

TEST(VdmIni, StateHasTheDefaultsWhereTheFileSaysNothing)
{
    vdmini_state s = state_of(shipped);

    EXPECT_TRUE(s.xms);
    EXPECT_TRUE(s.umb);
    EXPECT_TRUE(s.ems);
    EXPECT_FALSE(s.vcpi);
    EXPECT_TRUE(s.dpmi_host);

    s = state_of("[dos]\nxms = false\numb = off\nems = emm386\n[dpmi]\nhost = OFF");
    EXPECT_FALSE(s.xms);
    EXPECT_FALSE(s.umb);
    EXPECT_TRUE(s.ems);
    EXPECT_TRUE(s.vcpi);
    EXPECT_FALSE(s.dpmi_host);

    EXPECT_FALSE(state_of("[dos]\nems = off").ems);
}

TEST(Himem, TurnsXmsOnOrOff)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_himem("", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.xms, VDMINI_ON);
    EXPECT_EQ(c.ems, VDMINI_SAME);
    EXPECT_EQ(c.dpmi_host, VDMINI_SAME);
    ASSERT_EQ(vdmini_himem("/TESTMEM:OFF /numhandles=64  /v /MACHINE:1", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.xms, VDMINI_ON);
    ASSERT_EQ(vdmini_himem("/OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.xms, VDMINI_OFF);
    EXPECT_EQ(vdmini_himem("/?", &c, bad, sizeof(bad)), VDMINI_HELP);
    EXPECT_EQ(vdmini_himem("/A20CONTROL:ON /BOGUS", &c, bad, sizeof(bad)), VDMINI_BAD);
    EXPECT_STREQ(bad, "/BOGUS");
    EXPECT_EQ(vdmini_himem("TESTMEM", &c, bad, sizeof(bad)), VDMINI_BAD);
    EXPECT_STREQ(bad, "TESTMEM");
}

TEST(Emm386, WithoutAWordOnlyShowsTheState)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_emm386("  ", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_SAME);
    EXPECT_EQ(c.vcpi, VDMINI_SAME);
    EXPECT_EQ(c.umb, VDMINI_SAME);
    EXPECT_EQ(c.xms, VDMINI_SAME);
    ASSERT_EQ(vdmini_emm386("W=OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_SAME);
    EXPECT_FALSE(c.weitek);
    ASSERT_EQ(vdmini_emm386("w=on", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_TRUE(c.weitek);
}

TEST(Emm386, OnAndOff)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_emm386("ON", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_ON);
    EXPECT_EQ(c.vcpi, VDMINI_ON);
    EXPECT_EQ(c.umb, VDMINI_SAME);
    ASSERT_EQ(vdmini_emm386("auto", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_ON);
    ASSERT_EQ(vdmini_emm386("OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_OFF);
    EXPECT_EQ(c.umb, VDMINI_OFF);
}

TEST(Emm386, DeviceOptions)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_emm386("RAM", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_ON);
    EXPECT_EQ(c.umb, VDMINI_ON);
    ASSERT_EQ(vdmini_emm386("NOEMS", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_OFF);
    EXPECT_EQ(c.umb, VDMINI_ON);
    ASSERT_EQ(vdmini_emm386("1024 NOVCPI RAM=C800-EFFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_ON);
    EXPECT_EQ(c.vcpi, VDMINI_OFF);
    EXPECT_EQ(c.umb, VDMINI_ON);
    ASSERT_EQ(vdmini_emm386("FRAME=E000 X=A000-C7FF /PE000 P0=D000 M9 HIGHSCAN NOHI D=64", &c, bad, sizeof(bad)),
              VDMINI_RUN);
    EXPECT_EQ(c.ems, VDMINI_ON);
    EXPECT_EQ(c.umb, VDMINI_SAME);
    EXPECT_EQ(vdmini_emm386("/?", &c, bad, sizeof(bad)), VDMINI_HELP);
    EXPECT_EQ(vdmini_emm386("ON BANANA", &c, bad, sizeof(bad)), VDMINI_BAD);
    EXPECT_STREQ(bad, "BANANA");
    EXPECT_EQ(vdmini_emm386("W=MAYBE", &c, bad, sizeof(bad)), VDMINI_BAD);
    EXPECT_STREQ(bad, "W=MAYBE");
}

TEST(Dpms, TurnsTheHostOnOrOff)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_dpms("", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.dpmi_host, VDMINI_ON);
    EXPECT_EQ(c.xms, VDMINI_SAME);
    ASSERT_EQ(vdmini_dpms("off", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.dpmi_host, VDMINI_OFF);
    ASSERT_EQ(vdmini_dpms("/ON", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(c.dpmi_host, VDMINI_ON);
    EXPECT_EQ(vdmini_dpms("/?", &c, bad, sizeof(bad)), VDMINI_HELP);
    EXPECT_EQ(vdmini_dpms("ON=1", &c, bad, sizeof(bad)), VDMINI_BAD);
}

TEST(VdmIni, ApplyWritesEveryChange)
{
    vdmini_changes c;
    char           bad[32];

    ASSERT_EQ(vdmini_emm386("NOVCPI RAM", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(apply_changes(shipped, c), shipped + "\n\n[dos]\numb = on\nems = on");

    const std::string emm386 = "[dos]\nems = emm386\n";

    ASSERT_EQ(vdmini_emm386("ON", &c, bad, sizeof(bad)), VDMINI_RUN);
    c.vcpi = VDMINI_SAME;
    EXPECT_EQ(apply_changes(emm386, c), emm386);

    ASSERT_EQ(vdmini_dpms("OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(apply_changes(shipped, c),
              "# The VDM's settings.\n\n[dosbox]\nautomount = off\n\n[dpmi]\n# The native host.\n"
              "host = off");

    ASSERT_EQ(vdmini_himem("/OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    EXPECT_EQ(apply_changes("[dos]\nxms = on\n", c), "[dos]\nxms = off\n");
}

TEST(VdmIni, PathIsBesideTheProgram)
{
    char path[128];

    vdmini_path("C:\\DOS64\\EMM386.EXE", "D:\\COMMAND.COM", path, sizeof(path));
    EXPECT_STREQ(path, "C:\\DOS64\\VDM\\VDM.INI");
    vdmini_path("EMM386", "d:\\COMMAND.COM", path, sizeof(path));
    EXPECT_STREQ(path, "D:\\DOS64\\VDM\\VDM.INI");
    vdmini_path("EMM386", nullptr, path, sizeof(path));
    EXPECT_STREQ(path, "C:\\DOS64\\VDM\\VDM.INI");
}

TEST(VdmIni, UpdateChangesTheFile)
{
    const std::string path = ::testing::TempDir() + "vdmini_update.ini";
    vdmini_changes    c;
    vdmini_state      s;
    char              bad[32];

    std::remove(path.c_str());

    // No file: the defaults, and nothing written when nothing changes.
    ASSERT_EQ(vdmini_emm386("", &c, bad, sizeof(bad)), VDMINI_RUN);
    ASSERT_EQ(vdmini_update(path.c_str(), &c, &s), VDMINI_FILE_OK);
    EXPECT_TRUE(s.ems);
    EXPECT_EQ(std::fopen(path.c_str(), "rb"), nullptr);

    ASSERT_EQ(vdmini_dpms("OFF", &c, bad, sizeof(bad)), VDMINI_RUN);
    ASSERT_EQ(vdmini_update(path.c_str(), &c, &s), VDMINI_FILE_OK);
    EXPECT_FALSE(s.dpmi_host);

    ASSERT_EQ(vdmini_emm386("NOEMS", &c, bad, sizeof(bad)), VDMINI_RUN);
    ASSERT_EQ(vdmini_update(path.c_str(), &c, &s), VDMINI_FILE_OK);
    EXPECT_FALSE(s.ems);
    EXPECT_FALSE(s.dpmi_host);

    FILE *file = std::fopen(path.c_str(), "rb");

    ASSERT_NE(file, nullptr);

    char   text[256];
    size_t length = std::fread(text, 1, sizeof(text), file);

    std::fclose(file);
    std::remove(path.c_str());
    EXPECT_EQ(std::string(text, length), "[dpmi]\nhost = off\n\n[dos]\numb = on\nems = off");
}