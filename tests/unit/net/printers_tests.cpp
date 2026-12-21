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
 * @file printers_tests.cpp
 * @brief Tests of network printers: what LPTn's print jobs hold, and when they end.
 */

extern "C"
{
#include <dos64/syscalls.h>

#include "core/printers.h"
}

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace
{
/// The server's side: the jobs it was given, and whether the last is still open.
struct Server
{
    std::vector<std::string> names, jobs;
    bool                     open = false;
    int64_t                  fail = 0;  ///< A write's error, when not 0.
};

Server server;

int64_t begin(void *, const char *name)
{
    server.names.push_back(name);
    server.jobs.emplace_back();
    server.open = true;
    return 0;
}

int64_t write(void *, const void *data, size_t length)
{
    if(server.fail) return server.fail;

    // A server that takes little at a time.
    size_t n = length > 5 ? 5 : length;

    server.jobs.back().append(static_cast<const char *>(data), n);
    return static_cast<int64_t>(n);
}

void end(void *) { server.open = false; }

const printer_job_ops ops = {begin, write, end, nullptr};

int64_t print(const std::string &text, uint64_t process = 7)
{ return printers_write(0, process, "PROGRAM.EXE", text.data(), text.size()); }

class Printers : public ::testing::Test
{
protected:
    void SetUp() override
    {
        printers_reset();
        server = Server();
        ASSERT_EQ(printers_add(0, "\\\\HOST\\PRINTER", &ops), 0);
    }
};
}  // namespace

TEST_F(Printers, OnlyNetworkPrintersArePrintedOn)
{
    char unc[64];

    EXPECT_TRUE(printers_network(0, unc, sizeof(unc)));
    EXPECT_STREQ(unc, "\\\\HOST\\PRINTER");
    EXPECT_FALSE(printers_network(1, nullptr, 0));
    EXPECT_EQ(printers_write(1, 7, "X", "a", 1), -DOS64_E_INVALID_DRIVE);
    EXPECT_EQ(printers_add(0, "\\\\OTHER\\P", &ops), -DOS64_E_ALREADY_ASSIGNED);
}

TEST_F(Printers, AJobIsNamedForItsProgramAndBeginsWithTheSetupString)
{
    ASSERT_EQ(printers_set_setup(0, "\x1B@", 2), 0);
    EXPECT_EQ(print("Hello\r\n"), 7);
    EXPECT_EQ(print("again\r\n"), 7);
    ASSERT_EQ(server.jobs.size(), 1u);
    EXPECT_EQ(server.names[0], "PROGRAM.EXE");
    EXPECT_EQ(server.jobs[0], "\x1B@Hello\r\nagain\r\n");
    EXPECT_TRUE(server.open);

    char setup[DOS64_PRINTER_SETUP_MAX];

    EXPECT_EQ(printers_setup(0, setup, sizeof(setup)), 2u);
    EXPECT_EQ(printers_set_setup(0, setup, DOS64_PRINTER_SETUP_MAX + 1), -DOS64_E_INVALID_PARAMETER);
}

TEST_F(Printers, TextModeExpandsTabsToTheNextColumnOfEight)
{
    // The backspace steps back a column: after "abc" the head is at column 11, and the tab goes on to 16.
    EXPECT_EQ(print("a\tb\r\n\tc\babc\td\f\te"), 16);
    EXPECT_EQ(server.jobs[0], "a       b\r\n        c\babc     d\f        e");

    printers_flush(0);
    ASSERT_EQ(printers_set_mode(0, DOS64_PRINTER_BINARY), 0);
    EXPECT_EQ(printers_mode(0), static_cast<unsigned>(DOS64_PRINTER_BINARY));
    print("a\tb");
    EXPECT_EQ(server.jobs[1], "a\tb");
}

TEST_F(Printers, ClosingTheHandleThatPrintedEndsTheJob)
{
    print("one");
    printers_closed(0, 8);
    EXPECT_TRUE(server.open);
    printers_closed(0, 7);
    EXPECT_FALSE(server.open);
    print("two");
    EXPECT_EQ(server.jobs.size(), 2u);
}

TEST_F(Printers, SeparateJobsEndWithTheProgramCombinedOnesWhenFlushed)
{
    print("one", 7);
    printers_process_ended(7);
    EXPECT_FALSE(server.open);

    printers_set_jobs(DOS64_PRINTER_COMBINED);
    print("two", 7);
    printers_process_ended(7);
    print("three", 8);
    printers_process_ended(8);
    EXPECT_TRUE(server.open);
    EXPECT_EQ(server.jobs.size(), 2u);
    EXPECT_EQ(server.jobs[1], "twothree");

    // Separate jobs again: what was combined prints now.
    printers_set_jobs(DOS64_PRINTER_SEPARATE);
    EXPECT_FALSE(server.open);
    EXPECT_EQ(printers_jobs(), static_cast<unsigned>(DOS64_PRINTER_SEPARATE));
}

TEST_F(Printers, RemovingAPrinterPrintsItsJob)
{
    print("last");
    EXPECT_EQ(printers_remove(0), 0);
    EXPECT_FALSE(server.open);
    EXPECT_EQ(printers_remove(0), -DOS64_E_INVALID_DRIVE);
}

TEST_F(Printers, AFailedWriteIsTheWritesErrorAndEndsTheJob)
{
    server.fail = -DOS64_E_NOT_READY;
    EXPECT_EQ(print("lost"), -DOS64_E_NOT_READY);
    EXPECT_FALSE(server.open);

    // The next write begins a job of its own.
    server.fail = 0;
    EXPECT_EQ(print("again"), 5);
    ASSERT_EQ(server.jobs.size(), 2u);
    EXPECT_EQ(server.jobs[1], "again");
    EXPECT_TRUE(server.open);
}

TEST_F(Printers, AShareNameTooLongIsRefused)
{
    std::string unc = "\\\\HOST\\" + std::string(260, 'P');

    EXPECT_EQ(printers_add(1, unc.c_str(), &ops), -DOS64_E_INVALID_PARAMETER);
    EXPECT_FALSE(printers_network(1, nullptr, 0));

    unc.resize(259);
    EXPECT_EQ(printers_add(1, unc.c_str(), &ops), 0);

    char back[260];

    EXPECT_TRUE(printers_network(1, back, sizeof(back)));
    EXPECT_EQ(unc, back);
}