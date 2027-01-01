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
 * @file inirtest.cpp
 * @brief Runtime test of the SDK's INIReader: values of each type asked from an INI file, and what it does not have.
 *
 * Prints "inirtest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <cstdio>
#include <cstring>

#include <INIReader.h>

static int failures;

static void check(bool ok, const char *what)
{
    if(ok) return;

    std::printf("inirtest: failed: %s\n", what);
    failures++;
}

int main()
{
    static const char name[]     = "INIRTEST.INI";
    static const char document[] = "[Video]\r\nColumns=80\r\nBase=0xB8000\r\nBig=5000000000\r\nGamma=2.25\r\n"
                                   "Blink=Off\r\nTitle=DOS64\r\n";
    std::FILE        *file       = std::fopen(name, "wb");
    bool              ok         = file && std::fputs(document, file) >= 0;

    if(file) ok = !std::fclose(file) && ok;

    INIReader reader(name);

    check(ok && reader.ParseError() == 0, "a file");
    check(reader.Get("video", "TITLE", "") == "DOS64", "text, by a name in either case");
    check(reader.GetInteger("Video", "Columns", 0) == 80 && reader.GetInteger("Video", "Base", 0) == 0xB8000,
          "integers");
    check(reader.GetInteger64("Video", "Big", 0) == 5000000000, "a large integer");
    check(reader.GetReal("Video", "Gamma", 0) == 2.25, "a real number");
    check(!reader.GetBoolean("Video", "Blink", true), "a boolean");
    check(reader.GetInteger("Video", "Rows", 25) == 25 && !reader.HasSection("Sound"), "what is not there");
    check(reader.Sections().size() == 1 && reader.Keys("Video").size() == 6, "the names");
    std::remove(name);

    INIReader none(name);

    check(none.ParseError() == -1 && !none.ParseErrorMessage().empty(), "a file that is not there");

    if(!failures) std::puts("inirtest: ok");

    return failures;
}