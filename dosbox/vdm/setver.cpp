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
 * @file setver.cpp
 * @brief SETVER's table: the DOS version the VDM tells a program, by its file name (D194).
 *
 * SETVER.EXE keeps the table in \DOS64\VDM\SETVER.INI, beside VDM.EXE: lines NAME.EXT=major.minor, with ; comments
 * and [section] lines passed over. When EXEC loads a program, DOSBox asks here for its file name (patch 0025) and
 * puts the version found in the program's PSP, where INT 21h AH=30h reads it; the others keep VDM.INI's [dos] ver.
 */

#include <dos64/dos64.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>

namespace
{
struct version
{ uint8_t major, minor; };

std::string upper(std::string text)
{
    for(auto &c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));

    return text;
}

std::string trim(const std::string &text)
{
    const auto first = text.find_first_not_of(" \t\r\n");

    if(first == std::string::npos) return {};

    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

/** The table, read once, as the VDM runs one program and those it starts. */
const std::map<std::string, version> &table()
{
    static std::map<std::string, version> entries;
    static bool                           read = false;

    if(read) return entries;

    read = true;

    const auto path = std::filesystem::path(dos64_get_pib()->program).parent_path() / "SETVER.INI";
    FILE      *file = std::fopen(path.string().c_str(), "r");

    if(!file) return entries;

    char line[256];

    while(std::fgets(line, sizeof(line), file))
    {
        const std::string text  = trim(line);
        const auto        equal = text.find('=');

        if(text.empty() || text[0] == ';' || text[0] == '[' || equal == std::string::npos) continue;

        unsigned major = 0, minor = 0;

        if(std::sscanf(text.c_str() + equal + 1, " %u.%u", &major, &minor) != 2 || major > 99 || minor > 99) continue;

        entries[upper(trim(text.substr(0, equal)))] = {static_cast<uint8_t>(major), static_cast<uint8_t>(minor)};
    }

    std::fclose(file);
    return entries;
}
}  // namespace

bool VDM_SetverVersion(const char *program, uint8_t *major, uint8_t *minor)
{
    // The file name, without its drive and directories.
    const char *name = program;

    for(const char *p = program; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') name = p + 1;

    const auto &entries = table();
    const auto  found   = entries.find(upper(name));

    if(found == entries.end()) return false;

    *major = found->second.major;
    *minor = found->second.minor;
    return true;
}