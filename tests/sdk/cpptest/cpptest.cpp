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
 * @file cpptest.cpp
 * @brief CPPTEST.EXE: what the DOS64 C++ Library Reference says of libc++ on DOS64.
 *
 * Checks, and shows, what libc++ does on DOS64 where the standard lets the system choose: threads, which are
 * cooperative, std::filesystem on DOS paths and DOS64's files, file streams' text and binary modes, the "C" locale,
 * the clocks and time zones, std::random_device, exceptions across calls and threads, and thread_local. Ends with how
 * many checks failed.
 */

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <locale>
#include <mutex>
#include <print>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <text_encoding>
#include <thread>
#include <vector>

#include <dos64/dos64.h>

namespace fs = std::filesystem;

static int failures;

static void check(const char *what, bool ok)
{
    std::printf("%-50s %s\n", what, ok ? "ok" : "FAILED");

    if(!ok) failures++;
}

static std::atomic<int> destroyed;

struct Counted
{
    ~Counted() { destroyed++; }
};

static thread_local Counted per_thread;

static thread_local int own = 10;

static int throws(int depth)
{
    if(depth == 0) throw std::runtime_error("deep");

    std::string keep(64, 'x');
    return throws(depth - 1) + static_cast<int>(keep.size());
}

int main()
{
    // Threads.
    std::println("hardware_concurrency: {}", std::thread::hardware_concurrency());
    check("hardware_concurrency is 1", std::thread::hardware_concurrency() == 1);

    std::mutex               lock;
    std::condition_variable  ready;
    int                      turn = 0;
    std::vector<int>         order;
    std::vector<std::thread> threads;

    for(int i = 0; i < 3; i++)
        threads.emplace_back(
            [&, i]
            {
                (void)per_thread;
                std::unique_lock held(lock);
                ready.wait(held, [&] { return turn == i; });
                order.push_back(i);
                turn++;
                ready.notify_all();
            });

    for(auto &thread : threads) thread.join();

    check("threads take turns through a condition variable", order == std::vector<int>{0, 1, 2});
    check("thread_local destructors run as threads end", destroyed == 3);

    // Each thread has its own thread_local variables, starting from their initial value, which the others' turns in
    // between leave alone.
    int seen[2] = {};

    {
        std::thread first(
            [&]
            {
                for(int i = 0; i < 5; i++, std::this_thread::yield()) own += 1;
                seen[0] = own;
            });
        std::thread second(
            [&]
            {
                for(int i = 0; i < 5; i++, std::this_thread::yield()) own += 100;
                seen[1] = own;
            });
        first.join();
        second.join();
    }
    std::println("thread_local int: {} and {}, main's {}", seen[0], seen[1], own);
    check("each thread has its own thread_local", seen[0] == 15 && seen[1] == 510 && own == 10);

    // Each thread has its own exceptions being caught: a handler that lets another thread throw and catch keeps
    // its own.
    std::string rethrown[2];

    {
        auto handler = [&](int which)
        {
            try
            {
                throw std::runtime_error(which ? "second" : "first");
            }
            catch(const std::exception &)
            {
                std::this_thread::yield();
                std::this_thread::yield();

                try
                {
                    throw;
                }
                catch(const std::exception &again)
                {
                    rethrown[which] = again.what();
                }
            }
        };
        std::thread first(handler, 0), second(handler, 1);
        first.join();
        second.join();
    }
    check("each thread rethrows its own exception", rethrown[0] == "first" && rethrown[1] == "second");

    auto answer = std::async(std::launch::async, [] { return 6 * 7; });
    check("std::async", answer.get() == 42);

    {
        std::jthread worker(
            [](std::stop_token stop)
            {
                while(!stop.stop_requested()) std::this_thread::yield();
            });
    }
    check("std::jthread stops and joins", true);

    auto before = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    check("sleep_for waits", std::chrono::steady_clock::now() - before >= std::chrono::milliseconds(50));

    // Exceptions.
    bool caught = false;

    try
    {
        throws(20);
    }
    catch(const std::runtime_error &error)
    {
        caught = std::string(error.what()) == "deep";
    }

    check("an exception crosses 20 calls", caught);

    // The file system.
    fs::path path("C:\\DEV\\CPPTEST\\Data.txt");
    check("path: root name C:", path.root_name() == "C:");
    check("path: root directory \\", path.root_directory() == "\\");
    check("path: filename and extension", path.filename() == "Data.txt" && path.extension() == ".txt");
    check("path: \\ and / both separate", fs::path("C:/DEV/X").parent_path() == "C:/DEV");
    check("path: absolute only with a drive and a root", path.is_absolute() && !fs::path("\\DEV").is_absolute());
    std::println("generic_string: {}", path.generic_string());

    std::error_code error;
    fs::create_directories("CPPTEST\\SUB", error);
    check("create_directories", !error && fs::is_directory("CPPTEST\\SUB"));

    {
        std::ofstream text("CPPTEST\\TEXT.TXT");
        text << "one\ntwo\n";
    }
    check("ofstream: a text stream, LF as CR LF", fs::file_size("CPPTEST\\TEXT.TXT") == 10);

    {
        std::ofstream binary("CPPTEST\\BIN.DAT", std::ios::binary);
        binary << "one\ntwo\n";
    }
    check("ofstream: binary with ios::binary", fs::file_size("CPPTEST\\BIN.DAT") == 8);

    {
        std::ifstream text("CPPTEST\\TEXT.TXT");
        std::string   line;
        std::getline(text, line);
        check("ifstream: CR LF read as LF", line == "one");
    }

    check("equivalent: the same file in another case", fs::equivalent("CPPTEST\\TEXT.TXT", "cpptest/text.txt"));
    check("is_regular_file", fs::is_regular_file("CPPTEST\\TEXT.TXT"));

    auto status = fs::status("CPPTEST\\TEXT.TXT");
    std::println("permissions: {:o}", static_cast<unsigned>(status.permissions()));
    fs::permissions("CPPTEST\\TEXT.TXT", fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove, error);
    std::println("after removing write: {:o}", static_cast<unsigned>(fs::status("CPPTEST\\TEXT.TXT").permissions()));
    check("removing write makes the file read-only",
          !error && (fs::status("CPPTEST\\TEXT.TXT").permissions() & fs::perms::owner_write) == fs::perms::none);
    fs::permissions("CPPTEST\\TEXT.TXT", fs::perms::owner_write, fs::perm_options::add, error);

    fs::create_symlink("CPPTEST\\TEXT.TXT", "CPPTEST\\LINK.TXT", error);
    std::println("create_symlink: {}", error.message());
    check("create_symlink fails", static_cast<bool>(error));
    fs::create_hard_link("CPPTEST\\TEXT.TXT", "CPPTEST\\HARD.TXT", error);
    std::println("create_hard_link: {}", error.message());
    check("create_hard_link fails", static_cast<bool>(error));

    auto written = fs::last_write_time("CPPTEST\\TEXT.TXT");
    std::println("last_write_time: {}", written);
    check("last_write_time is near now",
          std::chrono::abs(fs::file_time_type::clock::now() - written) < std::chrono::minutes(2));

    fs::copy_file("CPPTEST\\TEXT.TXT", "CPPTEST\\SUB\\COPY.TXT", error);
    check("copy_file", !error && fs::file_size("CPPTEST\\SUB\\COPY.TXT") == 10);
    fs::rename("CPPTEST\\SUB\\COPY.TXT", "CPPTEST\\SUB\\MOVED.TXT", error);
    check("rename", !error && fs::exists("CPPTEST\\SUB\\MOVED.TXT"));

    int entries = 0;
    for(auto &entry : fs::recursive_directory_iterator("CPPTEST")) entries += entry.exists();
    check("recursive_directory_iterator", entries == 4);

    auto space = fs::space("C:\\", error);
    std::println("space: {} free of {}", space.free, space.capacity);
    check("space", !error && space.capacity > 0 && space.free <= space.capacity);
    std::println("temp_directory_path: {}", fs::temp_directory_path(error).string());
    std::println("current_path: {}", fs::current_path().string());
    check("remove_all", fs::remove_all("CPPTEST", error) == 5 && !error && !fs::exists("CPPTEST"));
    (void)fs::status("C:\\NOTHERE\\X.TXT", error);
    std::println("missing file: {}", error.message());
    check("a missing file is errc::no_such_file_or_directory", error == std::errc::no_such_file_or_directory);

    // Locales.
    std::println("locale(\"\"): \"{}\"", std::locale("").name());
    bool refused = false;

    try
    {
        std::locale("es_ES.UTF-8");
    }
    catch(const std::runtime_error &)
    {
        refused = true;
    }

    check("locale: another name throws", refused);
    std::ostringstream number;
    number << 1234567.5;
    check("streams write numbers in the \"C\" locale", number.str() == "1.23457e+06");

    // Time.
    auto system_now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    check("system_clock is time()", std::abs(system_now - std::time(nullptr)) <= 1);
    std::println("system_clock: {:%Y-%m-%d %H:%M:%S} UTC",
                 std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));

    // Time zones, from \\DOS64\\ZONEINFO's tzdata.zi.
    try
    {
        const auto &database = std::chrono::get_tzdb();
        const auto *zone     = std::chrono::current_zone();
        std::println("tzdb {}: {} zones, current {}", database.version, database.zones.size(), zone->name());
        dos64_time_zone kernel{};
        kernel.size = sizeof(kernel);
        dos64_time_zone_info(&kernel);
        check("tzdb: the current zone is CONFIG.SYS's",
              zone->name() == kernel.name || (std::string_view(kernel.name) == "UTC" && zone->name() == "Etc/UTC"));
        auto madrid = std::chrono::zoned_time("Europe/Madrid", std::chrono::sys_days{std::chrono::July / 1 / 2026});
        std::println("Madrid on 2026-07-01 00:00 UTC: {:%Y-%m-%d %H:%M %Z}", madrid);
        check("zoned_time: Madrid is CEST in July", std::format("{:%H %Z}", madrid) == "02 CEST");
    }
    catch(const std::exception &error)
    {
        std::println("tzdb: {}", error.what());
        check("tzdb loads", false);
    }

    // libc++'s fixes for DOS64 (patches 0008 to 0013, D277).
    fs::create_directory("CPPFIX", error);
    check("create_directory on an existing directory gives false", !fs::create_directory("CPPFIX", error) && !error);
    {
        std::ofstream("CPPFIX\\HIDDEN.TXT") << "x";
    }
    dos64_set_attributes("CPPFIX\\HIDDEN.TXT", DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM);
    check("remove deletes a hidden system file",
          fs::remove("CPPFIX\\HIDDEN.TXT", error) && !fs::exists("CPPFIX\\HIDDEN.TXT"));
    {
        std::ofstream("CPPFIX\\NOW.TXT") << "x";
    }
    auto age = fs::file_time_type::clock::now() - fs::last_write_time("CPPFIX\\NOW.TXT");
    check("a file just written has a time near now, in any zone",
          age < std::chrono::seconds(10) && age > -std::chrono::seconds(10));
    fs::remove_all("CPPFIX", error);
    check("generic_wstring writes /",
          fs::path("C:\\A\\B").generic_wstring() == L"C:/A/B" && fs::path("C:\\A\\B").generic_u8string() == u8"C:/A/B");

    std::atomic<__int128> wide_atomic{1};
    __int128              expected = 1;
    check("a 16-byte atomic links and works", wide_atomic.compare_exchange_strong(expected, 2) && wide_atomic == 2);

    const auto &collate = std::use_facet<std::collate<char>>(std::locale::classic());
    const char  high[] = "\xC3", low[] = "z";
    check("the classic collate orders bytes as unsigned", collate.compare(high, high + 1, low, low + 1) == 1);
    check("the environment's encoding is UTF-8", std::text_encoding::environment().name() == std::string_view("UTF-8"));
    check("to_wstring of a double", std::to_wstring(1.5) == L"1.500000");

    // Random numbers.
    std::random_device device;
    std::println("random_device entropy: {}", device.entropy());
    check("random_device gives different numbers", device() != device() || device() != device());

    std::println("CPPTEST: {} failed", failures);
    return failures != 0;
}