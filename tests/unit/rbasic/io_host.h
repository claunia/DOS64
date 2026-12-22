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
 * @file io_host.h
 * @brief The host's side of RBASIC's files for its unit tests: a drive C: on a temporary directory, and devices kept
 *        in memory.
 *
 * Names are case-insensitive as DOS's are: the host keeps every name in capitals on its disk. The screen, the printer
 * and the serial ports write to strings the tests read, and the keyboard and the serial ports read what the tests
 * queue.
 */

#ifndef RBASIC_TESTS_IO_HOST_H
#define RBASIC_TESTS_IO_HOST_H

#include <cstdint>
#include <deque>
#include <filesystem>
#include <string>
#include <vector>

#include "runtime_helpers.h"

extern "C"
{
#include "io/io.h"
}

namespace rbio_test
{
/** A drive C: in a temporary directory, with devices in memory, and the rbio that uses them. */
class Host
{
public:
    Host();
    ~Host();

    rbio      io;
    rbrt_heap heap;

    std::filesystem::path root;  ///< The drive's root directory.
    std::string           cwd;   ///< The current directory, from the root, without separators at its ends.
    uint64_t              free_bytes = 123456789;

    std::string                           screen;    ///< What SCRN: wrote.
    std::string                           console;   ///< What CONS: wrote.
    std::string                           printer;   ///< What LPTn: wrote.
    std::string                           com_sent;  ///< What COMn: sent.
    std::deque<uint8_t>                   keys;      ///< What KYBD: reads.
    std::deque<uint8_t>                   com_in;    ///< What COMn: receives.
    rbio_com_options                      com_options{};
    std::vector<std::string>              shell_commands;      ///< What SHELL ran.
    std::vector<std::vector<std::string>> shell_environments;  ///< The environment each command was given.

    /** Writes a file of the drive, by its DOS name. */
    void                  write_file(const std::string &name, const std::string &data);
    /** Reads a file of the drive, by its DOS name; "<none>" if there is none. */
    std::string           read_file(const std::string &name);
    /** Whether a file or directory exists. */
    bool                  exists(const std::string &name);
    /** Makes a file read-only. */
    void                  read_only(const std::string &name);
    /** The host's path of a DOS name. */
    std::filesystem::path map(const std::string &name) const;

    /** A constant string, outside the string space, as a program's constants are. */
    rbrt_str           str(const std::string &text);
    static std::string text(const rbrt_str &s);

private:
    std::deque<std::string> constants;
    alignas(16) uint8_t memory[1 << 16];
};
}  // namespace rbio_test

#endif