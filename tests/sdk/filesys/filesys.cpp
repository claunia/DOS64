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
 * @file filesys.cpp
 * @brief Checks the SDK's C++ file system library, <filesystem> and <fstream>, over DOS64's POSIX functions, and
 * std::random_device, over the RANDOM$ device.
 *
 * Built with the SDK, as a user would build it. It works in C:\\TESTS\\FSDIR and reports on AUX: "FILESYS.EXE: all
 * passed" or the mask of failed checks, which is also its exit code.
 */

#include <dos64/dos64.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>
#include <system_error>

namespace fs = std::filesystem;

namespace
{

constexpr int AUX = 3;

const fs::path base = "C:/TESTS/FSDIR";

void report(int failed)
{
    char line[64];
    int  n = failed ? std::snprintf(line, sizeof(line), "FILESYS.EXE: failed 0x%08x\r\n", failed)
                    : std::snprintf(line, sizeof(line), "FILESYS.EXE: all passed\r\n");

    dos64_write(AUX, line, static_cast<size_t>(n));
}

/** Directories are made, several levels at once, and the working directory moves into them. */
bool directories()
{
    std::error_code ec;

    fs::remove_all(base, ec);

    if(!fs::create_directories(base / "a" / "b", ec) || ec) return false;
    if(!fs::is_directory(base / "a" / "b")) return false;

    fs::current_path(base, ec);
    return !ec && fs::exists("a") && fs::equivalent(fs::current_path(), base, ec);
}

/** A file written with ofstream reads back with ifstream, and has the size written: binary, as text mode writes each
 * LF as CR LF (D040). */
bool streams()
{
    {
        std::ofstream out(base / "data.txt", std::ios::binary);
        out << "line one\n" << 42 << '\n';
    }

    std::ifstream in(base / "data.txt", std::ios::binary);
    std::string   word;
    int           number = 0;

    std::getline(in, word);
    in >> number;
    return word == "line one" && number == 42 && fs::file_size(base / "data.txt") == 12;
}

/** Files are copied, renamed, resized and removed. */
bool files()
{
    std::error_code ec;

    if(!fs::copy_file(base / "data.txt", base / "copy.txt", ec) || ec) return false;
    if(fs::file_size(base / "copy.txt") != 12) return false;

    fs::rename(base / "copy.txt", base / "a" / "moved.txt", ec);
    if(ec || fs::exists(base / "copy.txt") || !fs::exists(base / "a" / "moved.txt")) return false;

    fs::resize_file(base / "a" / "moved.txt", 4, ec);
    if(ec || fs::file_size(base / "a" / "moved.txt") != 4) return false;

    return fs::remove(base / "a" / "moved.txt", ec) && !fs::exists(base / "a" / "moved.txt");
}

/** A directory iterator lists what is there, and a recursive one what is below too. */
bool iterators()
{
    std::ofstream(base / "a" / "b" / "deep.txt") << "x";

    std::set<std::string> top, all;

    for(const auto &entry : fs::directory_iterator(base)) top.insert(entry.path().filename().string());
    for(const auto &entry : fs::recursive_directory_iterator(base)) all.insert(entry.path().filename().string());

    return top == std::set<std::string>{"a", "data.txt"} && all.count("deep.txt") && all.count("b");
}

/** canonical gives the full path of something that exists, and fails for what does not. */
bool canonical()
{
    std::error_code ec;
    fs::path        full = fs::canonical("data.txt", ec);

    if(ec || full.string().find("DATA.TXT") == std::string::npos && full.string().find("data.txt") == std::string::npos)
        return false;

    (void)fs::canonical("missing.txt", ec);
    return static_cast<bool>(ec);
}

/** The drive has a size and free space, and a file's write time can be set. */
bool space_and_times()
{
    std::error_code ec;
    fs::space_info  info = fs::space(base, ec);

    if(ec || info.capacity == 0 || info.free > info.capacity) return false;

    auto when = fs::file_time_type::clock::now() - std::chrono::hours(24 * 365);

    fs::last_write_time(base / "data.txt", when, ec);
    if(ec) return false;

    auto back = fs::last_write_time(base / "data.txt", ec);
    auto diff = back > when ? back - when : when - back;

    return !ec && diff < std::chrono::seconds(3);
}

/** Taking away write permission makes a file read-only. */
bool permissions()
{
    std::error_code ec;

    fs::permissions(base / "data.txt", fs::perms::owner_write, fs::perm_options::remove, ec);
    if(ec) return false;

    bool read_only = (fs::status(base / "data.txt").permissions() & fs::perms::owner_write) == fs::perms::none;

    fs::permissions(base / "data.txt", fs::perms::owner_write, fs::perm_options::add, ec);
    return read_only && !ec;
}

/** remove_all takes away a tree. */
bool remove_tree()
{
    std::error_code ec;

    fs::current_path("C:/TESTS", ec);
    auto removed = fs::remove_all(base, ec);

    return !ec && removed >= 5 && !fs::exists(base);
}

/** Paths are DOS paths: either separator, a drive letter as the root name, and "\\" to join (D088). */
bool dos_paths()
{
    const fs::path file = "C:\\DOS64\\VDM\\VDM.EXE";

    return file.root_name() == "C:" && file.root_directory() == "\\" && file.parent_path() == "C:\\DOS64\\VDM" &&
           file.filename() == "VDM.EXE" && file.extension() == ".EXE" && file.is_absolute() &&
           !fs::path("\\DOS64").is_absolute() && !fs::path("C:DOS64").is_absolute() &&
           (fs::path("C:\\DOS64") / "VDM").native() == "C:\\DOS64\\VDM" &&
           (fs::path("C:\\DOS64") / "D:\\X").native() == "D:\\X" &&
           fs::path("C:/DOS64/VDM").parent_path() == "C:/DOS64" && file.generic_string() == "C:/DOS64/VDM/VDM.EXE";
}

/** The random device gives numbers, and not the same one every time. */
bool random_device()
{
    std::random_device device;
    unsigned           first = device(), same = 0;

    for(int i = 0; i < 8; i++)
        if(device() == first) same++;

    return same < 8;
}

}  // namespace

int main()
{
    bool (*const checks[])() = {directories,     streams,     files,       iterators,     canonical,
                                space_and_times, permissions, remove_tree, random_device, dos_paths};
    int failed               = 0;

    for(size_t i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
        if(!checks[i]()) failed |= 1 << i;

    report(failed);
    return failed;
}