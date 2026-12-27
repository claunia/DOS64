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
 * @file edit_tests.cpp
 * @brief CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT: directives and commands set, added and removed, every
 * other line kept.
 */

#include <gtest/gtest.h>
#include <cstdlib>
#include <string>

#include "edit.h"

namespace
{

/** The text after @p edit is applied to @p before. */
template <typename Edit>
std::string edited(const std::string &before, Edit edit)
{
    config_text text;
    size_t      length;

    EXPECT_TRUE(config_text_read(&text, before.data(), before.size()));
    edit(text);

    char       *out = config_text_write(&text, &length);
    std::string after(out, length);

    free(out);
    config_text_free(&text);
    return after;
}

}  // namespace

TEST(ConfigureEdit, ReplacesADirectiveKeepingTheOtherLines)
{
    std::string before = "REM settings\r\nCOUNTRY=001,437\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "COUNTRY", "049,850"); }),
              "REM settings\r\nCOUNTRY=049,850\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n");
}

TEST(ConfigureEdit, FindsDirectivesHoweverTheyAreWritten)
{
    config_text text;
    std::string before = "  country ?= 044 \r\nTz=Europe/Madrid\r\n";
    char        value[64];

    ASSERT_TRUE(config_text_read(&text, before.data(), before.size()));
    EXPECT_EQ(config_find_directive(&text, "COUNTRY"), 0);
    EXPECT_TRUE(config_directive_value(&text, "COUNTRY", value, sizeof(value)));
    EXPECT_STREQ(value, "044");
    EXPECT_TRUE(config_directive_value(&text, "TZ", value, sizeof(value)));
    EXPECT_STREQ(value, "Europe/Madrid");
    EXPECT_FALSE(config_directive_value(&text, "RTC", value, sizeof(value)));
    // A longer name is another directive.
    EXPECT_EQ(config_find_directive(&text, "COUNT"), -1);
    config_text_free(&text);
}

TEST(ConfigureEdit, AddsANewDirectiveAtTheCommonPartsEnd)
{
    // Lines before the first block are common; the new one goes after them, and blank lines stay where they were.
    std::string before = "FILES=40\r\n\r\n[NETWORK]\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "TZ", "Europe/Lisbon"); }),
              "FILES=40\r\nTZ=Europe/Lisbon\r\n\r\n[NETWORK]\r\nDEVICE=C:\\DOS64\\VIRTIO.SYS\r\n");
}

TEST(ConfigureEdit, UsesTheCommonBlocksAndLeavesOtherBlocksAlone)
{
    std::string before = "[MENU]\r\nMENUITEM=A\r\n[A]\r\nRTC=LOCAL\r\n[COMMON]\r\nFILES=40\r\n";

    // [A]'s RTC is not the common part's: a common one is added, to [COMMON].
    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "RTC", "UTC"); }),
              "[MENU]\r\nMENUITEM=A\r\n[A]\r\nRTC=LOCAL\r\n[COMMON]\r\nFILES=40\r\nRTC=UTC\r\n");
}

TEST(ConfigureEdit, RemovesEveryCommonLineOfADirective)
{
    std::string before = "TZ=UTC\r\nFILES=40\r\ntz = Europe/Madrid\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_directive(&t, "TZ"); }), "FILES=40\r\n");
}

TEST(ConfigureEdit, KeepsLfLineEndsAndStopsAtCtrlZ)
{
    std::string before = "FILES=40\nBUFFERS=20\n\x1agarbage";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_directive(&t, "TZ", "UTC"); }),
              "FILES=40\nBUFFERS=20\nTZ=UTC\n");
    EXPECT_EQ(edited("", [](config_text &t) { config_set_directive(&t, "TZ", "UTC"); }), "TZ=UTC\r\n");
}

TEST(ConfigureEdit, FindsCommandsByTheirProgramHoweverWritten)
{
    config_text text;
    std::string before = "@ECHO OFF\r\nPATH C:\\DOS64\r\nLH C:\\DOS64\\keyb.exe GR,,KEYBOARD.SYS\r\n"
                         "NTP /R:60\r\nKEYBD /N1\r\n";

    ASSERT_TRUE(config_text_read(&text, before.data(), before.size()));
    EXPECT_EQ(config_find_command(&text, "KEYB"), 2);
    EXPECT_EQ(config_find_command(&text, "NTP"), 3);
    EXPECT_EQ(config_find_command(&text, "KEYBD"), 4);
    EXPECT_EQ(config_find_command(&text, "MIXER"), -1);
    config_text_free(&text);
}

TEST(ConfigureEdit, DoesNotTakeAnAssignmentForACommand)
{
    config_text text;
    std::string before = "PATH=C:\\DOS64;C:\\DOS64\\SAPPHIRE\r\nSET PROMPT=$P$G\r\nSAPPHIRE C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\n";

    ASSERT_TRUE(config_text_read(&text, before.data(), before.size()));
    EXPECT_EQ(config_find_command(&text, "SAPPHIRE"), 2);
    EXPECT_EQ(config_find_command(&text, "PATH"), -1);
    EXPECT_EQ(config_find_command(&text, "SET"), 1);
    config_text_free(&text);

    // Removing the program takes its line, not the assignment whose value ends in its name.
    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_command(&t, "SAPPHIRE"); }),
              "PATH=C:\\DOS64;C:\\DOS64\\SAPPHIRE\r\nSET PROMPT=$P$G\r\n");
}

TEST(ConfigureEdit, SetsAddsAndRemovesCommands)
{
    std::string before = "@ECHO OFF\r\nKEYB US\r\nPROMPT $P$G\r\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_set_command(&t, "KEYB", "KEYB GR"); }),
              "@ECHO OFF\r\nKEYB GR\r\nPROMPT $P$G\r\n");
    EXPECT_EQ(edited(before, [](config_text &t) { config_set_command(&t, "NTP", "NTP /R"); }),
              "@ECHO OFF\r\nKEYB US\r\nPROMPT $P$G\r\nNTP /R\r\n");
    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_command(&t, "KEYB"); }),
              "@ECHO OFF\r\nPROMPT $P$G\r\n");
}

namespace
{

/** The lines @p after gains and loses against @p before, as "+line" and "-line" joined by newlines. */
std::string diff(const std::string &before, const std::string &after)
{
    config_text a, b;
    std::string result;

    EXPECT_TRUE(config_text_read(&a, before.data(), before.size()));
    EXPECT_TRUE(config_text_read(&b, after.data(), after.size()));
    EXPECT_TRUE(config_text_diff(
        &a, &b, [](void *context, char kind, const char *line)
        { *static_cast<std::string *>(context) += std::string(1, kind) + line + "\n"; }, &result));
    config_text_free(&a);
    config_text_free(&b);
    return result;
}

}  // namespace

TEST(ConfigureEdit, ListsTheLinesGainedAndLost)
{
    EXPECT_EQ("", diff("FILES=40\r\nBUFFERS=20\r\n", "FILES=40\r\nBUFFERS=20\r\n"));
    EXPECT_EQ("-FILES=40\n+FILES=60\n", diff("FILES=40\r\nBUFFERS=20\r\n", "FILES=60\r\nBUFFERS=20\r\n"));
    EXPECT_EQ("+DEVICE=C:\\DOS64\\ANSI.SYS\n", diff("FILES=40\r\n", "FILES=40\r\nDEVICE=C:\\DOS64\\ANSI.SYS\r\n"));
    EXPECT_EQ("-KEYB GR,850\n", diff("@ECHO OFF\r\nKEYB GR,850\r\nMOUSE\r\n", "@ECHO OFF\r\nMOUSE\r\n"));
    EXPECT_EQ("+A\n+B\n", diff("", "A\r\nB\r\n"));
}

TEST(ConfigureEdit, CopiesATextLineByLine)
{
    config_text from, to;

    ASSERT_TRUE(config_text_read(&from, "A\nB\n", 4));
    ASSERT_TRUE(config_text_copy(&to, &from));
    free(from.lines[0]);
    from.lines[0] = strdup("Z");
    EXPECT_EQ(2u, to.count);
    EXPECT_STREQ("A", to.lines[0]);
    EXPECT_FALSE(to.crlf);
    config_text_free(&from);
    config_text_free(&to);
}

TEST(ConfigureEdit, FindsSetsAndRemovesDrivers)
{
    const std::string config = "FILES=40\r\nDEVICEHIGH=c:\\dos64\\ne2000.sys /IO:300 /IRQ:3\r\n[GAMES]\r\n"
                               "DEVICE=ANSI.SYS\r\n";

    config_text text;
    char        arguments[64];

    ASSERT_TRUE(config_text_read(&text, config.data(), config.size()));
    EXPECT_EQ(1, config_find_device(&text, "NE2000"));
    EXPECT_EQ(-1, config_find_device(&text, "ANSI"));  // Only in a block of its own.
    EXPECT_TRUE(config_device_arguments(&text, "NE2000", arguments, sizeof(arguments)));
    EXPECT_STREQ("/IO:300 /IRQ:3", arguments);
    config_text_free(&text);

    EXPECT_EQ("FILES=40\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:280 /IRQ:5\r\n[GAMES]\r\nDEVICE=ANSI.SYS\r\n",
              edited(config, [](config_text &t)
                     { config_set_device(&t, "NE2000", "DEVICE=C:\\DOS64\\NE2000.SYS /IO:280 /IRQ:5"); }));
    EXPECT_EQ("FILES=40\r\nDEVICEHIGH=c:\\dos64\\ne2000.sys /IO:300 /IRQ:3\r\nDEVICE=C:\\DOS64\\ANSI.SYS\r\n[GAMES]\r\n"
              "DEVICE=ANSI.SYS\r\n",
              edited(config, [](config_text &t) { config_set_device(&t, "ANSI", "DEVICE=C:\\DOS64\\ANSI.SYS"); }));
    EXPECT_EQ("FILES=40\r\n[GAMES]\r\nDEVICE=ANSI.SYS\r\n",
              edited(config, [](config_text &t) { config_remove_device(&t, "NE2000"); }));
}

TEST(ConfigureEdit, MovesTheNetworkClientAfterTheCardsDriver)
{
    // The Network client page takes SMB.SYS out and adds it again when a card's driver comes after it.
    const std::string config = "DEVICE=C:\\DOS64\\SMB.SYS\r\nDEVICE=C:\\DOS64\\E1000.SYS\r\n";
    config_text       text;

    ASSERT_TRUE(config_text_read(&text, config.data(), config.size()));
    EXPECT_LT(config_find_device(&text, "SMB"), config_find_device(&text, "E1000"));
    config_text_free(&text);

    EXPECT_EQ("DEVICE=C:\\DOS64\\E1000.SYS\r\nDEVICE=C:\\DOS64\\SMB.SYS\r\n",
              edited(config,
                     [](config_text &t)
                     {
                         config_remove_device(&t, "SMB");
                         config_set_device(&t, "SMB", "DEVICE=C:\\DOS64\\SMB.SYS");
                     }));
}

TEST(ConfigureEdit, TellsCommandsApartByTheirFirstArgument)
{
    const std::string autoexec = "@ECHO OFF\r\nMODE COM2: 9600,N,8,1\r\nmode con lines=50\r\nMODE COM1 BAUD=115200\r\n";
    config_text       text;

    ASSERT_TRUE(config_text_read(&text, autoexec.data(), autoexec.size()));
    EXPECT_EQ(2, config_find_command_for(&text, "MODE", "CON"));
    EXPECT_EQ(1, config_find_command_for(&text, "MODE", "COM2"));
    EXPECT_EQ(3, config_find_command_for(&text, "MODE", "COM1"));
    EXPECT_EQ(-1, config_find_command_for(&text, "MODE", "COM3"));
    EXPECT_EQ(-1, config_find_command_for(&text, "MODE", "CO"));
    config_text_free(&text);

    EXPECT_EQ("@ECHO OFF\r\nMODE COM2: 9600,N,8,1\r\nMODE COM1 BAUD=115200\r\n",
              edited(autoexec, [](config_text &t) { config_remove_command_for(&t, "MODE", "CON"); }));
    EXPECT_EQ("@ECHO OFF\r\nMODE COM2: 9600,N,8,1\r\nmode con lines=50\r\nMODE COM1 BAUD=115200\r\nMODE COM3 2400\r\n",
              edited(autoexec, [](config_text &t) { config_set_command_for(&t, "MODE", "COM3", "MODE COM3 2400"); }));
}

TEST(ConfigureEdit, ReadsSetsAndRemovesIniKeys)
{
    const std::string ini = "[configuration]\r\ndays=7\r\npercentage = 20 \r\n\r\n[sentry.drives]\r\nC=\r\n";
    config_text       text;
    char              value[16];

    ASSERT_TRUE(config_text_read(&text, ini.data(), ini.size()));
    EXPECT_TRUE(config_ini_value(&text, "Configuration", "PERCENTAGE", value, sizeof(value)));
    EXPECT_STREQ("20", value);
    EXPECT_TRUE(config_ini_value(&text, "sentry.drives", "c", value, sizeof(value)));
    EXPECT_STREQ("", value);
    EXPECT_FALSE(config_ini_value(&text, "sentry.drives", "D", value, sizeof(value)));
    EXPECT_FALSE(config_ini_value(&text, "configuration", "C", value, sizeof(value)));
    config_text_free(&text);

    // A key set again keeps its place; a new one goes after its section's last line, before the blank one.
    EXPECT_EQ("[configuration]\r\ndays=14\r\npercentage = 20 \r\nmaximum=5\r\n\r\n[sentry.drives]\r\nC=\r\n",
              edited(ini,
                     [](config_text &t)
                     {
                         config_ini_set(&t, "configuration", "days", "14");
                         config_ini_set(&t, "configuration", "maximum", "5");
                     }));
    // A new section goes at the end, after a blank line.
    EXPECT_EQ(ini + "\r\n[mirror.drives]\r\nD=\r\n",
              edited(ini, [](config_text &t) { config_ini_set(&t, "mirror.drives", "D", ""); }));
    EXPECT_EQ("[configuration]\r\ndays=7\r\npercentage = 20 \r\n\r\n[sentry.drives]\r\n",
              edited(ini, [](config_text &t) { config_ini_remove(&t, "sentry.drives", "C"); }));
}

TEST(ConfigureEdit, AppendsAndRemovesLines)
{
    const std::string cfg = "Link Driver AUTO\r\n\r\nProtocol TCPIP\r\n    IP_Address DHCP\r\n";

    EXPECT_EQ("Link Driver AUTO\r\n\r\n", edited(cfg, [](config_text &t) { config_text_remove(&t, 2, 10); }));
    EXPECT_EQ("Protocol TCPIP\r\n    IP_Address DHCP\r\n",
              edited(cfg, [](config_text &t) { config_text_remove(&t, 0, 2); }));
    EXPECT_EQ(cfg + "    Bind VIRTIO\r\n",
              edited(cfg, [](config_text &t) { config_text_append(&t, "    Bind VIRTIO"); }));
}

TEST(ConfigureEdit, FindsSetsAndRemovesInstalledPrograms)
{
    const std::string cfg = "DEVICE=C:\\DOS64\\LOGIN.SYS\r\ninstallhigh = c:\\dos64\\login.exe c:\\dos64\r\n";
    config_text       text;

    ASSERT_TRUE(config_text_read(&text, cfg.data(), cfg.size()));
    EXPECT_EQ(1, config_find_install(&text, "LOGIN"));
    EXPECT_EQ(0, config_find_device(&text, "LOGIN"));
    EXPECT_EQ(-1, config_find_install(&text, "LOG"));
    config_text_free(&text);

    EXPECT_EQ("DEVICE=C:\\DOS64\\LOGIN.SYS\r\n",
              edited(cfg, [](config_text &t) { config_remove_install(&t, "LOGIN"); }));
    EXPECT_EQ(
        "DEVICE=C:\\DOS64\\LOGIN.SYS\r\nINSTALL=C:\\DOS64\\LOGIN.EXE C:\\DOS64\r\n",
        edited(cfg, [](config_text &t) { config_set_install(&t, "LOGIN", "INSTALL=C:\\DOS64\\LOGIN.EXE C:\\DOS64"); }));
}

TEST(ConfigureEdit, FindsSetsAndRemovesFileSystemDrivers)
{
    // Two lines of one driver, each an instance of it; a DEVICE= line of a file of the same name is no IFS= line.
    const std::string cfg = "DEVICE=C:\\DOS64\\TESTFS.SYS\r\nIFS=c:\\dos64\\testfs.ifs\r\nFILES=40\r\n"
                            "ifs = C:\\DOS64\\TESTFS.IFS /ONLY:B*\r\n[NET]\r\nIFS=C:\\DOS64\\OTHER.IFS\r\n";
    config_text       text;

    ASSERT_TRUE(config_text_read(&text, cfg.data(), cfg.size()));
    EXPECT_EQ(1, config_find_ifs(&text, "TESTFS"));
    EXPECT_EQ(0, config_find_device(&text, "TESTFS"));
    EXPECT_EQ(-1, config_find_ifs(&text, "OTHER"));  // Only in a block of its own.
    config_text_free(&text);

    EXPECT_EQ("DEVICE=C:\\DOS64\\TESTFS.SYS\r\nFILES=40\r\n[NET]\r\nIFS=C:\\DOS64\\OTHER.IFS\r\n",
              edited(cfg, [](config_text &t) { config_remove_ifs(&t, "TESTFS"); }));
    EXPECT_EQ("DEVICE=C:\\DOS64\\TESTFS.SYS\r\nIFS=c:\\dos64\\testfs.ifs\r\nFILES=40\r\n"
              "ifs = C:\\DOS64\\TESTFS.IFS /ONLY:B*\r\nIFS=C:\\DOS64\\OTHER.IFS\r\n[NET]\r\n"
              "IFS=C:\\DOS64\\OTHER.IFS\r\n",
              edited(cfg, [](config_text &t) { config_set_ifs(&t, "OTHER", "IFS=C:\\DOS64\\OTHER.IFS"); }));
}

TEST(ConfigureEdit, PutsUdfBeforeCdfs)
{
    const std::string cfg = "IFS=C:\\DOS64\\FAT.IFS\r\nIFS=C:\\DOS64\\CDFS.IFS\r\nFILES=40\r\n";

    EXPECT_EQ("IFS=C:\\DOS64\\FAT.IFS\r\nIFS=C:\\DOS64\\UDF.IFS\r\nIFS=C:\\DOS64\\CDFS.IFS\r\nFILES=40\r\n",
              edited(cfg, [](config_text &t) { config_set_ifs_before(&t, "UDF", "IFS=C:\\DOS64\\UDF.IFS", "CDFS"); }));

    // Without CDFS.IFS's line, at the end of the common part, as config_set_ifs() puts it.
    EXPECT_EQ("FILES=40\r\nIFS=C:\\DOS64\\UDF.IFS\r\n",
              edited("FILES=40\r\n",
                     [](config_text &t) { config_set_ifs_before(&t, "UDF", "IFS=C:\\DOS64\\UDF.IFS", "CDFS"); }));
}

TEST(ConfigureEdit, TakesKeysAnywhereWithoutASection)
{
    const std::string ini = "; LOADER.INI\r\nlog=screen\r\n[old]\r\nresolution=1024x768\r\n";
    config_text       text;
    char              value[16];

    ASSERT_TRUE(config_text_read(&text, ini.data(), ini.size()));
    EXPECT_TRUE(config_ini_value(&text, nullptr, "RESOLUTION", value, sizeof(value)));
    EXPECT_STREQ("1024x768", value);
    EXPECT_TRUE(config_ini_value(&text, nullptr, "log", value, sizeof(value)));
    config_text_free(&text);

    EXPECT_EQ("; LOADER.INI\r\nlog=none\r\n[old]\r\nresolution=1024x768\r\nruntime=off\r\n",
              edited(ini,
                     [](config_text &t)
                     {
                         config_ini_set(&t, nullptr, "log", "none");
                         config_ini_set(&t, nullptr, "runtime", "off");
                     }));
    EXPECT_EQ("; LOADER.INI\r\nlog=screen\r\n[old]\r\n",
              edited(ini, [](config_text &t) { config_ini_remove(&t, nullptr, "resolution"); }));
}

TEST(ConfigureEdit, TakesTheLinesBeforeAnySectionAsTheEmptyOne)
{
    const std::string ini = "History=4096\r\n[Primary]\r\nHistory=256\r\n";
    config_text       text;
    char              value[16];

    ASSERT_TRUE(config_text_read(&text, ini.data(), ini.size()));
    EXPECT_TRUE(config_ini_value(&text, "", "History", value, sizeof(value)));
    EXPECT_STREQ("4096", value);
    EXPECT_TRUE(config_ini_value(&text, "Primary", "History", value, sizeof(value)));
    EXPECT_STREQ("256", value);
    config_text_free(&text);

    EXPECT_EQ("History=8192\r\nNoClobber=Yes\r\n[Primary]\r\nHistory=256\r\n",
              edited(ini,
                     [](config_text &t)
                     {
                         config_ini_set(&t, "", "History", "8192");
                         config_ini_set(&t, "", "NoClobber", "Yes");
                     }));
    EXPECT_EQ("BatchEcho=No\r\n[Primary]\r\nHistory=256\r\n", edited("[Primary]\r\nHistory=256\r\n", [](config_text &t)
                                                                     { config_ini_set(&t, "", "BatchEcho", "No"); }));
}

TEST(ConfigureEdit, ComparesTextsAndInsertsLines)
{
    const std::string autoexec = "PROMPT $P$G\r\nMIXER /LOAD\r\n";
    config_text       a, b;

    ASSERT_TRUE(config_text_read(&a, autoexec.data(), autoexec.size()));
    ASSERT_TRUE(config_text_copy(&b, &a));
    EXPECT_TRUE(config_text_equal(&a, &b));
    EXPECT_TRUE(config_text_insert(&b, 0, "@ECHO OFF"));
    EXPECT_FALSE(config_text_equal(&a, &b));
    EXPECT_FALSE(config_text_insert(&b, 9, "REM"));
    config_text_free(&a);
    config_text_free(&b);

    EXPECT_EQ("@ECHO OFF\r\n" + autoexec,
              edited(autoexec, [](config_text &t) { config_text_insert(&t, 0, "@ECHO OFF"); }));
}

TEST(ConfigureEdit, RemovesTheFirstStartsLineKeepingTheOthers)
{
    std::string before =
        "@ECHO OFF\r\nPATH %PATH%;C:\\FREEDOS\\BIN\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\nPROMPT $P$G\r\n";
    bool found = false;

    EXPECT_EQ(edited(before, [&](config_text &t) { found = config_remove_first_boot(&t, "CONFIGURE"); }),
              "@ECHO OFF\r\nPATH %PATH%;C:\\FREEDOS\\BIN\r\nPROMPT $P$G\r\n");
    EXPECT_TRUE(found);
}

TEST(ConfigureEdit, FindsTheFirstStartsLineHoweverItIsWritten)
{
    std::string before = "@if exist \\1stboot c:\\dos64\\configure.exe\nif   exist d:\\1STBOOT  CONFIGURE /MONO\nREM\n";

    EXPECT_EQ(edited(before, [](config_text &t) { config_remove_first_boot(&t, "CONFIGURE"); }), "REM\n");
}

TEST(ConfigureEdit, LeavesOtherConditionsAndProgramsAlone)
{
    std::string before = "IF EXIST C:\\1STBOOT ECHO first\r\nIF EXIST C:\\FIRST CONFIGURE\r\nCONFIGURE\r\n"
                         "IF EXIST C:\\X\\1STBOOT.TXT CONFIGURE\r\n";
    bool        found  = true;

    EXPECT_EQ(edited(before, [&](config_text &t) { found = config_remove_first_boot(&t, "CONFIGURE"); }), before);
    EXPECT_FALSE(found);
}