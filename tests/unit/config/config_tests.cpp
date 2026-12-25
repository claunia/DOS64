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
 * @file config_tests.cpp
 * @brief Unit tests for the CONFIG.SYS parser: lines, menus and the walk over the lines that apply.
 */

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "core/config.h"

namespace
{

config_line parse(const char *text)
{
    config_line line;

    config_parse_line(text, std::strlen(text), 1, &line);

    return line;
}

std::string value(const config_line &line) { return std::string(line.value, line.value_length); }

std::string name(const config_line &line) { return std::string(line.name, line.name_length); }

/** config_host_name() on a line's text. */
bool host_name(const char *text, char *name, size_t size)
{
    config_line line = parse(text);

    return config_host_name(&line, name, size);
}

/** The lines config_walk() visits, as "NAME=value". */
std::vector<std::string> walk(const std::string &text, const char *chosen)
{
    std::vector<std::string> seen;

    config_walk(
        text.data(), text.size(), chosen,
        [](void *context, const config_line *line)
        {
            static_cast<std::vector<std::string> *>(context)->push_back(name(*line) + "=" + value(*line));
            return true;
        },
        &seen);

    return seen;
}

const char *const kMenuConfig = "; Three ways to start\r\n"
                                "[menu]\r\n"
                                "menuitem=Normal, Start normally\r\n"
                                "MENUITEM = Net,Start with the network\r\n"
                                "submenu=More\r\n"
                                "menudefault=Net, 5\r\n"
                                "menucolor=15,1\r\n"
                                "numlock=off\r\n"
                                "[More]\r\n"
                                "menuitem=Clean\r\n"
                                "[common]\r\n"
                                "FILES=40\r\n"
                                "[Normal]\r\n"
                                "BUFFERS=20\r\n"
                                "[Net]\r\n"
                                "INCLUDE=Normal\r\n"
                                "DEVICE=C:\\NET\\NIC.SYS /IRQ=5\r\n"
                                "[Clean]\r\n"
                                "SHELL=C:\\COMMAND.COM\r\n"
                                "[COMMON]\r\n"
                                "SET PATH=C:\\DOS64\r\n"
                                "\x1A"
                                "FILES=99\r\n";

}  // namespace

TEST(Config, ParsesDirectivesAndValues)
{
    config_line line = parse("  files = 30  ");

    EXPECT_EQ(line.directive, CONFIG_FILES);
    EXPECT_EQ(name(line), "files");
    EXPECT_EQ(value(line), "30");
    EXPECT_FALSE(line.ask);

    line = parse("DEVICEHIGH=C:\\DOS64\\ANSI.SYS /X");
    EXPECT_EQ(line.directive, CONFIG_DEVICE);
    EXPECT_EQ(value(line), "C:\\DOS64\\ANSI.SYS /X");

    // Blanks instead of =, and a value that holds =.
    line = parse("SET PATH=C:\\;C:\\DOS64\r");
    EXPECT_EQ(line.directive, CONFIG_SET);
    EXPECT_EQ(value(line), "PATH=C:\\;C:\\DOS64");

    line = parse("InstallHigh C:\\TSR.EXE");
    EXPECT_EQ(line.directive, CONFIG_INSTALL);
    EXPECT_EQ(value(line), "C:\\TSR.EXE");

    // The upper memory options of DEVICEHIGH and INSTALLHIGH are not the file name.
    line = parse("DEVICEHIGH=/L:1 C:\\DOS64\\ANSI.SYS /X");
    EXPECT_EQ(value(line), "C:\\DOS64\\ANSI.SYS /X");

    line = parse("DEVICEHIGH /l:1,12048;2 /S C:\\DOS64\\ANSI.SYS");
    EXPECT_EQ(value(line), "C:\\DOS64\\ANSI.SYS");

    line = parse("DEVICEHIGH SIZE=1A0 C:\\DOS64\\ANSI.SYS");
    EXPECT_EQ(value(line), "C:\\DOS64\\ANSI.SYS");

    line = parse("INSTALLHIGH=/L:2 /s C:\\TSR.EXE /S");
    EXPECT_EQ(line.directive, CONFIG_INSTALL);
    EXPECT_EQ(value(line), "C:\\TSR.EXE /S");

    // DR-DOS's names: HIDEVICE's SIZE= is passed over too.
    line = parse("HIDEVICE SIZE=1A0 C:\\DOS64\\ANSI.SYS");
    EXPECT_EQ(line.directive, CONFIG_DEVICE);
    EXPECT_EQ(value(line), "C:\\DOS64\\ANSI.SYS");
    EXPECT_EQ(parse("HIINSTALL=C:\\TSR.EXE").directive, CONFIG_INSTALL);
    EXPECT_EQ(parse("HIBUFFERS=20").directive, CONFIG_BUFFERS);
    EXPECT_EQ(parse("HIDOS=ON").directive, CONFIG_DOS);
    EXPECT_EQ(parse("CHAIN=D:\\CONFIG.SYS").directive, CONFIG_CHAIN);
    EXPECT_EQ(value(parse("CHAIN = D:\\CONFIG.SYS")), "D:\\CONFIG.SYS");

    // DEVICE takes no such options.
    EXPECT_EQ(value(parse("DEVICE=/L:1 C:\\X.SYS")), "/L:1 C:\\X.SYS");

    EXPECT_EQ(parse("FROBNICATE=1").directive, CONFIG_UNKNOWN);
}

TEST(Config, SkipsBlankLinesAndComments)
{
    EXPECT_EQ(parse("").directive, CONFIG_NONE);
    EXPECT_EQ(parse("   \t ").directive, CONFIG_NONE);
    EXPECT_EQ(parse("; a comment").directive, CONFIG_NONE);
    EXPECT_EQ(parse("REM DEVICE=X.SYS").directive, CONFIG_NONE);
    EXPECT_EQ(parse("rem").directive, CONFIG_NONE);

    // REMARK is not REM.
    EXPECT_EQ(parse("REMARK=1").directive, CONFIG_UNKNOWN);
}

TEST(Config, ReadsQuestionMarks)
{
    config_line line = parse("DEVICE?=C:\\HIMEM.SYS");

    EXPECT_EQ(line.directive, CONFIG_DEVICE);
    EXPECT_TRUE(line.ask);
    EXPECT_EQ(line.prompt, nullptr);
    EXPECT_EQ(value(line), "C:\\HIMEM.SYS");

    line = parse("?\"Load the mouse driver\" DEVICE=MOUSE.SYS");
    EXPECT_EQ(line.directive, CONFIG_DEVICE);
    EXPECT_TRUE(line.ask);
    EXPECT_EQ(std::string(line.prompt, line.prompt_length), "Load the mouse driver");
    EXPECT_EQ(value(line), "MOUSE.SYS");

    line = parse("?BUFFERS=10");
    EXPECT_EQ(line.directive, CONFIG_BUFFERS);
    EXPECT_TRUE(line.ask);
}

TEST(Config, ReadsFileSystemDrivers)
{
    // IFS= is a line of its own, which the menus' blocks, F8 and ? take as they take DEVICE=.
    config_line line = parse("IFS=C:\\DOS64\\BTRFS.IFS /SUBVOL:@home");

    EXPECT_EQ(line.directive, CONFIG_IFS);
    EXPECT_FALSE(line.ask);
    EXPECT_EQ(value(line), "C:\\DOS64\\BTRFS.IFS /SUBVOL:@home");

    line = parse("ifs?=C:\\TESTS\\TESTFS.IFS");
    EXPECT_EQ(line.directive, CONFIG_IFS);
    EXPECT_TRUE(line.ask);
    EXPECT_EQ(value(line), "C:\\TESTS\\TESTFS.IFS");

    line = parse("?\"Read the test volumes\" IFS C:\\TESTS\\TESTFS.IFS /ONLY:B*");
    EXPECT_EQ(line.directive, CONFIG_IFS);
    EXPECT_TRUE(line.ask);
    EXPECT_EQ(value(line), "C:\\TESTS\\TESTFS.IFS /ONLY:B*");

    EXPECT_EQ(parse("IFSX=1").directive, CONFIG_UNKNOWN);

    std::string text = "[MENU]\nMENUITEM=A\nMENUITEM=B\n[A]\nIFS=A.IFS\nDEVICE=D.SYS\nIFS=A.IFS /X\n[B]\nIFS=B.IFS\n";

    EXPECT_EQ(walk(text, "A"), (std::vector<std::string>{"IFS=A.IFS", "DEVICE=D.SYS", "IFS=A.IFS /X"}));
    EXPECT_EQ(walk(text, "B"), (std::vector<std::string>{"IFS=B.IFS"}));
}

TEST(Config, ReadsBlockHeaders)
{
    config_line line = parse("[ Common ]");

    EXPECT_EQ(line.directive, CONFIG_BLOCK);
    EXPECT_EQ(name(line), "Common");
}

TEST(Config, ReadsMenus)
{
    std::string text = kMenuConfig;
    config_menu menu;

    ASSERT_TRUE(config_read_menu(text.data(), text.size(), "MENU", &menu));
    ASSERT_EQ(menu.count, 3u);
    EXPECT_STREQ(menu.items[0].name, "Normal");
    EXPECT_STREQ(menu.items[0].text, "Start normally");
    EXPECT_STREQ(menu.items[1].name, "Net");
    EXPECT_STREQ(menu.items[1].text, "Start with the network");
    EXPECT_STREQ(menu.items[2].name, "More");
    EXPECT_STREQ(menu.items[2].text, "More");
    EXPECT_TRUE(menu.items[2].submenu);
    EXPECT_FALSE(menu.items[0].submenu);
    EXPECT_EQ(menu.default_item, 1u);
    EXPECT_EQ(menu.timeout, 5);
    EXPECT_EQ(menu.foreground, 15);
    EXPECT_EQ(menu.background, 1);
    EXPECT_EQ(menu.numlock, 0);

    ASSERT_TRUE(config_read_menu(text.data(), text.size(), "more", &menu));
    ASSERT_EQ(menu.count, 1u);
    EXPECT_STREQ(menu.items[0].name, "Clean");
    EXPECT_EQ(menu.timeout, -1);
    EXPECT_EQ(menu.numlock, -1);

    EXPECT_FALSE(config_read_menu(text.data(), text.size(), "Nothing", &menu));
}

TEST(Config, WalksTheChosenBlockWithCommonAndIncludes)
{
    std::string text = kMenuConfig;

    // Ctrl-Z ends the text: the last FILES line is never seen.
    EXPECT_EQ(walk(text, "Normal"), (std::vector<std::string>{"FILES=40", "BUFFERS=20", "SET=PATH=C:\\DOS64"}));
    EXPECT_EQ(walk(text, "net"), (std::vector<std::string>{"FILES=40", "BUFFERS=20", "DEVICE=C:\\NET\\NIC.SYS /IRQ=5",
                                                           "SET=PATH=C:\\DOS64"}));
    EXPECT_EQ(walk(text, "Clean"),
              (std::vector<std::string>{"FILES=40", "SHELL=C:\\COMMAND.COM", "SET=PATH=C:\\DOS64"}));
    EXPECT_EQ(walk(text, nullptr), (std::vector<std::string>{"FILES=40", "SET=PATH=C:\\DOS64"}));
}

TEST(Config, WalksAFileWithoutMenus)
{
    std::string text = "FILES=30\nBUFFERS=10\n\nDEVICE=A.SYS";

    EXPECT_EQ(walk(text, nullptr), (std::vector<std::string>{"FILES=30", "BUFFERS=10", "DEVICE=A.SYS"}));
}

TEST(Config, StopsWhenTheVisitorSaysSo)
{
    std::string text  = "FILES=30\nBUFFERS=10\n";
    int         calls = 0;

    config_walk(
        text.data(), text.size(), nullptr,
        [](void *context, const config_line *)
        {
            ++*static_cast<int *>(context);
            return false;
        },
        &calls);

    EXPECT_EQ(calls, 1);
}

TEST(Config, IncludesAreLimitedInDepth)
{
    // A block that includes itself must not loop for ever.
    std::string text = "[A]\nINCLUDE=A\nFILES=1\n";
    auto        seen = walk(text, "A");

    EXPECT_FALSE(seen.empty());
    EXPECT_LT(seen.size(), 20u);
}

TEST(Config, TheTimeZoneHasTwoNames)
{
    EXPECT_EQ(config_directive_of("TZ", 2), CONFIG_TZ);
    EXPECT_EQ(config_directive_of("timezone", 8), CONFIG_TZ);
    EXPECT_EQ(config_directive_of("TIMEZON", 7), CONFIG_UNKNOWN);
}

TEST(Config, ReadsNumbersAndSwitches)
{
    unsigned number;
    bool     on;

    EXPECT_TRUE(config_number(&(const config_line &)parse("FILES=255"), &number));
    EXPECT_EQ(number, 255u);
    EXPECT_FALSE(config_number(&(const config_line &)parse("FILES=12x"), &number));
    EXPECT_FALSE(config_number(&(const config_line &)parse("FILES="), &number));
    EXPECT_FALSE(config_number(&(const config_line &)parse("FILES=99999999999"), &number));

    EXPECT_TRUE(config_on_off(&(const config_line &)parse("BREAK=on"), &on));
    EXPECT_TRUE(on);
    EXPECT_TRUE(config_on_off(&(const config_line &)parse("NUMLOCK OFF"), &on));
    EXPECT_FALSE(on);
    EXPECT_FALSE(config_on_off(&(const config_line &)parse("BREAK=maybe"), &on));
}

TEST(Config, ReadsThePowerTimers)
{
    config_powersave_settings p;

    ASSERT_TRUE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:10,MONITOR:5,SLEEP:30,OFF:60"), &p));
    EXPECT_EQ(parse("POWERSAVE=DISK:10").directive, CONFIG_POWERSAVE);
    EXPECT_EQ(p.disk, 10u);
    EXPECT_EQ(p.monitor, 5u);
    EXPECT_EQ(p.sleep, 30u);
    EXPECT_EQ(p.off, 60u);

    // Any order, blanks or commas, names in any case, OFF or 0 for never, and those left out never.
    ASSERT_TRUE(config_powersave(&(const config_line &)parse("POWERSAVE off:1440  monitor:OFF, Disk:0"), &p));
    EXPECT_EQ(p.off, 1440u);
    EXPECT_EQ(p.monitor, 0u);
    EXPECT_EQ(p.disk, 0u);
    EXPECT_EQ(p.sleep, 0u);
    ASSERT_TRUE(config_powersave(&(const config_line &)parse("POWERSAVE="), &p));
    EXPECT_EQ(p.monitor, 0u);

    // Unknown names, repeated ones, times past a day or not numbers, and names without a time.
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=SCREEN:5"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:5,DISK:6"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:1441"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:-1"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:5m"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:"), &p));
    EXPECT_FALSE(config_powersave(&(const config_line &)parse("POWERSAVE=DISK:99999999999"), &p));
}

TEST(Config, ReadsTheMouseSpeed)
{
    config_mouse_settings m;

    ASSERT_TRUE(config_mouse(&(const config_line &)parse("MOUSE=60,40,70,3"), &m));
    EXPECT_EQ(m.across, 60u);
    EXPECT_EQ(m.down, 40u);
    EXPECT_EQ(m.threshold, 70u);
    EXPECT_EQ(m.profile, 3u);
    EXPECT_EQ(parse("MOUSE=60,40,70,3").directive, CONFIG_MOUSE);

    // Fields left out keep their defaults; blanks may surround them.
    ASSERT_TRUE(config_mouse(&(const config_line &)parse("MOUSE=,,,2"), &m));
    EXPECT_EQ(m.across, 0u);
    EXPECT_EQ(m.profile, 2u);
    ASSERT_TRUE(config_mouse(&(const config_line &)parse("MOUSE = 30 , 30"), &m));
    EXPECT_EQ(m.down, 30u);
    EXPECT_EQ(m.threshold, 0u);

    // Out of range, not numbers, or too many.
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=101"), &m));
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=0"), &m));
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=,,,5"), &m));
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=fast"), &m));
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=1,2,3,4,5"), &m));
    EXPECT_FALSE(config_mouse(&(const config_line &)parse("MOUSE=50 50"), &m));
}

TEST(Config, FindsADirectiveInAnyBlock)
{
    std::string text = "[menu]\nmenuitem=A\n[A]\nSWITCHES=/N\n";
    config_line line;

    ASSERT_TRUE(config_find(text.data(), text.size(), CONFIG_SWITCHES, &line));
    EXPECT_EQ(value(line), "/N");
    EXPECT_EQ(line.number, 4u);
    EXPECT_FALSE(config_find(text.data(), text.size(), CONFIG_SHELL, &line));
}

namespace
{

/** The lines config_walk_with() visits, picking option @p pick at each SWITCH. */
std::vector<std::string> walk_dr(const std::string &text, unsigned pick)
{
    struct context
    {
        std::vector<std::string> seen;
        unsigned                 pick;
    } c{{}, pick};

    config_walk_with(
        text.data(), text.size(), nullptr,
        [](void *ctx, const config_line *line)
        {
            static_cast<context *>(ctx)->seen.push_back(name(*line) + "=" + value(*line));
            return true;
        },
        [](void *ctx, const config_line *, unsigned options)
        {
            auto *self = static_cast<context *>(ctx);
            return self->pick <= options ? self->pick : 0u;
        },
        &c);

    return c.seen;
}

}  // namespace

TEST(Config, ReadsLabelsAndDrDosDirectives)
{
    config_line line = parse(":Network");

    EXPECT_EQ(line.directive, CONFIG_LABEL);
    EXPECT_EQ(name(line), "Network");
    EXPECT_EQ(parse("GOSUB=net").directive, CONFIG_GOSUB);
    EXPECT_EQ(parse("echo Hello world").directive, CONFIG_ECHO);
    EXPECT_EQ(value(parse("echo Hello world")), "Hello world");
    EXPECT_EQ(parse("CPOS 10,5").directive, CONFIG_CPOS);
    EXPECT_EQ(parse("TIMEOUT=5").directive, CONFIG_TIMEOUT);
}

TEST(Config, FollowsGotoGosubAndReturn)
{
    std::string text = "FILES=1\n"
                       "GOSUB sub\n"
                       "FILES=3\n"
                       "GOTO end\n"
                       "FILES=99\n"
                       ":sub\n"
                       "FILES=2\n"
                       "RETURN\n"
                       ":end\n"
                       "FILES=4\n"
                       "EXIT\n"
                       "FILES=100\n";

    EXPECT_EQ(walk_dr(text, 0), (std::vector<std::string>{"FILES=1", "FILES=2", "FILES=3", "FILES=4"}));
}

TEST(Config, SwitchCallsTheLabelPicked)
{
    std::string text = "ECHO 1 or 2?\n"
                       "SWITCH one, two\n"
                       "FILES=9\n"
                       "EXIT\n"
                       ":one\n"
                       "FILES=1\n"
                       "RETURN\n"
                       ":two\n"
                       "FILES=2\n"
                       "RETURN\n";

    EXPECT_EQ(walk_dr(text, 1), (std::vector<std::string>{"ECHO=1 or 2?", "FILES=1", "FILES=9"}));
    EXPECT_EQ(walk_dr(text, 2), (std::vector<std::string>{"ECHO=1 or 2?", "FILES=2", "FILES=9"}));
    EXPECT_EQ(walk_dr(text, 0), (std::vector<std::string>{"ECHO=1 or 2?", "FILES=9"}));
}

TEST(Config, PassesOverMissingLabelsAndEndsLoops)
{
    EXPECT_EQ(walk_dr("GOTO nowhere\nFILES=1\n", 0), (std::vector<std::string>{"FILES=1"}));

    // A loop ends after a bounded number of lines rather than hanging.
    auto seen = walk_dr(":top\nFILES=1\nGOTO top\n", 0);

    EXPECT_GT(seen.size(), 100u);
    EXPECT_LT(seen.size(), 100000u);
}

TEST(Config, FindsTheCountryLineThatApplies)
{
    std::string text = "COUNTRY=034,850\n"
                       "[MENU]\n"
                       "MENUITEM=JP\n"
                       "MENUITEM=DE\n"
                       "[JP]\n"
                       "COUNTRY=081,932\n"
                       "[DE]\n"
                       "FILES=20\n";
    config_line line;

    ASSERT_TRUE(config_country(text.data(), text.size(), "JP", &line));
    EXPECT_EQ(value(line), "081,932");
    ASSERT_TRUE(config_country(text.data(), text.size(), "DE", &line));
    EXPECT_EQ(value(line), "034,850");
    ASSERT_TRUE(config_country(text.data(), text.size(), nullptr, &line));
    EXPECT_EQ(value(line), "034,850");

    std::string none = "[MENU]\nMENUITEM=A\n[A]\nCOUNTRY=049\n";

    EXPECT_FALSE(config_country(none.data(), none.size(), nullptr, &line));
    EXPECT_TRUE(config_country(none.data(), none.size(), "A", &line));
}

TEST(Config, FindsTheLastHostNameThatApplies)
{
    std::string text = "HOSTNAME=FIRST\n"
                       "DEVICE=C:\\DOS64\\VIRTIO.SYS\n"
                       "HOSTNAME=SECOND\n"
                       "[MENU]\n"
                       "MENUITEM=LAB\n"
                       "MENUITEM=HOME\n"
                       "[LAB]\n"
                       "HOSTNAME=LABBOX\n"
                       "[HOME]\n"
                       "FILES=20\n";
    config_line line;

    ASSERT_TRUE(config_last(text.data(), text.size(), "LAB", CONFIG_HOSTNAME, &line));
    EXPECT_EQ(value(line), "LABBOX");
    ASSERT_TRUE(config_last(text.data(), text.size(), "HOME", CONFIG_HOSTNAME, &line));
    EXPECT_EQ(value(line), "SECOND");
    EXPECT_EQ(line.number, 3u);
    EXPECT_FALSE(config_last(text.data(), text.size(), "HOME", CONFIG_TZ, &line));
}

TEST(Config, ReadsHostNames)
{
    char name[CONFIG_HOST_NAME_MAX + 1];

    EXPECT_EQ(parse("HOSTNAME=TESTBOX").directive, CONFIG_HOSTNAME);
    EXPECT_EQ(parse("hostname testbox").directive, CONFIG_HOSTNAME);

    ASSERT_TRUE(host_name("HOSTNAME=TestBox", name, sizeof(name)));
    EXPECT_STREQ(name, "TestBox");
    ASSERT_TRUE(host_name("HOSTNAME = lab-pc-2", name, sizeof(name)));
    EXPECT_STREQ(name, "lab-pc-2");
    ASSERT_TRUE(host_name("HOSTNAME=7", name, sizeof(name)));
    EXPECT_STREQ(name, "7");

    // 63 characters, a DNS label's longest; 64 are too many.
    std::string longest(63, 'a'), line = "HOSTNAME=" + longest;

    ASSERT_TRUE(host_name(line.c_str(), name, sizeof(name)));
    EXPECT_EQ(longest, name);
    line += "a";
    EXPECT_FALSE(host_name(line.c_str(), name, sizeof(name)));

    // No room for it in the caller's buffer.
    char small[8];

    EXPECT_FALSE(host_name("HOSTNAME=TESTBOX1", small, sizeof(small)));
    EXPECT_TRUE(host_name("HOSTNAME=TESTBOX", small, sizeof(small)));

    for(const char *bad : {"HOSTNAME=", "HOSTNAME=-BOX", "HOSTNAME=BOX-", "HOSTNAME=MY BOX", "HOSTNAME=MY_BOX",
                           "HOSTNAME=box.example.com", "HOSTNAME=CAF\xC3\x89", "HOSTNAME=A*"})
        EXPECT_FALSE(host_name(bad, name, sizeof(name))) << bad;
}

TEST(Config, ReadsCountryValues)
{
    unsigned    country, codepage;
    const char *file;
    size_t      file_length;
    config_line first = parse("COUNTRY=049");

    ASSERT_TRUE(config_parse_country(&first, &country, &codepage, &file, &file_length));
    EXPECT_EQ(country, 49u);
    EXPECT_EQ(codepage, 0u);
    EXPECT_EQ(file_length, 0u);

    config_line line = parse("COUNTRY=034,850,C:\\DOS64\\COUNTRY.SYS");

    ASSERT_TRUE(config_parse_country(&line, &country, &codepage, &file, &file_length));
    EXPECT_EQ(country, 34u);
    EXPECT_EQ(codepage, 850u);
    EXPECT_EQ(std::string(file, file_length), "C:\\DOS64\\COUNTRY.SYS");

    line = parse("COUNTRY=001,,A:\\COUNTRY.SYS");
    ASSERT_TRUE(config_parse_country(&line, &country, &codepage, &file, &file_length));
    EXPECT_EQ(codepage, 0u);
    EXPECT_EQ(std::string(file, file_length), "A:\\COUNTRY.SYS");

    line = parse("COUNTRY=1000");
    EXPECT_FALSE(config_parse_country(&line, &country, &codepage, &file, &file_length));
    line = parse("COUNTRY=US");
    EXPECT_FALSE(config_parse_country(&line, &country, &codepage, &file, &file_length));
    line = parse("COUNTRY=");
    EXPECT_FALSE(config_parse_country(&line, &country, &codepage, &file, &file_length));
}

std::string to_utf8(const std::string &text, uint16_t codepage)
{
    std::string out(text.size() * 3, '\0');

    out.resize(config_to_utf8(text.data(), text.size(), nls_codepage_find(codepage), out.data()));

    return out;
}

TEST(Config, ReadsEachLineAsUtf8OrInTheCodePage)
{
    // É is 90h in code pages 437 and 850, Ø is 9Dh in 850; a line in UTF-8 is kept.
    EXPECT_EQ(to_utf8("DEVICE=C:\\DRIVERS\\CAF\x90\\SAMPLE.SYS\r\n", 850),
              "DEVICE=C:\\DRIVERS\\CAF\xC3\x89\\SAMPLE.SYS\r\n");
    EXPECT_EQ(to_utf8("SET A=S\x9D\r\nSET B=S\xC3\x98\r\n", 850), "SET A=S\xC3\x98\r\nSET B=S\xC3\x98\r\n");
    EXPECT_EQ(to_utf8("SET A=S\x9D\n", 437), "SET A=S\xC2\xA5\n");

    // A line with one byte that is not UTF-8 is all code page: C3h A9h is ├® in 850, not é.
    EXPECT_EQ(to_utf8("SET A=\xC3\xA9\x82\n", 850), "SET A=\xE2\x94\x9C\xC2\xAE\xC3\xA9\n");

    // The last line may have no end, and ASCII control bytes stay.
    EXPECT_EQ(to_utf8("REM\tx\x1A", 437), "REM\tx\x1A");
    EXPECT_EQ(to_utf8("", 437), "");
}

TEST(Config, MenuTextsReadInTheCodePage)
{
    std::string raw  = "[MENU]\nMENUITEM=A,Caf\x82\n[A]\n";
    std::string text = to_utf8(raw, 850);
    config_menu menu;

    ASSERT_TRUE(config_read_menu(text.data(), text.size(), "MENU", &menu));
    EXPECT_STREQ(menu.items[0].text, "Caf\xC3\xA9");
}