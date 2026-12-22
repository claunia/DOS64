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
 * @file ref_helpers.h
 * @brief What the reference's and the help's tests share: the reference made from apps/rbasic/ref by
 *        tools/rbasic/mkrbhelp.py, once a test program, in a directory of its own (D333).
 *
 * The generator also checks that docs/rbasic/reference*.adoc are what the topics make. With RBREF_PARTIAL set in the
 * environment it runs with --partial, for while the topics are being written, and RBREF_FILES then names the source's
 * files to read (`flow.txt,procedures.txt`).
 */

#ifndef RBASIC_TESTS_REF_HELPERS_H
#define RBASIC_TESTS_REF_HELPERS_H

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <sys/wait.h>
#include <unistd.h>

namespace rbref_test
{
namespace fs = std::filesystem;

inline fs::path source_root() { return fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path(); }

inline std::string read_file(const fs::path &p)
{
    std::ifstream     in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

/** The generated reference: where it is, and the generator's exit status and messages. */
struct Generated
{
    fs::path    dir;
    int         status = -1;
    std::string messages;

    fs::path help_file() const { return dir / "RBASIC.HLP"; }

    fs::path examples() const { return dir / "examples"; }
};

/** Runs the generator, once a test program. */
inline const Generated &generated()
{
    static Generated g = []
    {
        Generated r;
        r.dir = fs::temp_directory_path() / ("rbref-" + std::to_string(getpid()));
        fs::remove_all(r.dir);
        fs::create_directories(r.dir);
        fs::path    root = source_root();
        std::string cmd  = "python3 -I \"" + (root / "tools/rbasic/mkrbhelp.py").string() + "\" --help-file \"" +
                           r.help_file().string() + "\" --examples \"" + r.examples().string() + "\"";
        if(std::getenv("RBREF_PARTIAL"))
        {
            cmd += " --partial";
            if(const char *files = std::getenv("RBREF_FILES")) cmd += std::string(" --files \"") + files + "\"";
        }
        else
            cmd += " --check-adoc \"" + (root / "docs/rbasic").string() + "\"";
        cmd += " 2> \"" + (r.dir / "messages.txt").string() + "\"";
        int st     = std::system(cmd.c_str());
        r.status   = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
        r.messages = read_file(r.dir / "messages.txt");
        return r;
    }();

    static struct Cleanup
    {
        fs::path dir;

        ~Cleanup()
        {
            std::error_code ec;
            fs::remove_all(dir, ec);
        }
    } cleanup{g.dir};

    return g;
}

}  // namespace rbref_test

#endif