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
 * @file settings.cpp
 * @brief VDM /SETTINGS file: writes every setting the VDM has, for CONFIGURE to show and change VDM.INI's.
 *
 * One line a section, [name], then one a setting, its fields separated by tabs: its name, its type (bool, int, hex,
 * double, string or list), its default, the values it takes separated by |, empty when any is taken, and its help
 * text, its line ends written as \n. The text is ASCII: DOSBox's markup goes, and its typographic quotes and dashes
 * become plain ones. Deprecated settings and the [autoexec] section are left out.
 */

#include "launch.h"

#include "config/config.h"
#include "config/setup.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <string>

/** Whether a markup tag starts at @p at: [, maybe /, one of DOSBox's tags, maybe = and a value, then ]. */
static bool markup(const std::string &text, size_t at)
{
    // DOSBox's tags (its ansi_code_markup.cpp); the first four take a value.
    static const char *const tags[] = {"color", "bgcolor", "erasel", "erases", "i",       "b",    "u",
                                       "s",     "blink",   "dim",    "hidden", "inverse", "reset"};
    size_t                   i      = at + 1;

    if(i < text.size() && text[i] == '/') i++;

    std::string name;

    for(; i < text.size() && std::isalpha((unsigned char)text[i]); i++)
        name += (char)std::tolower((unsigned char)text[i]);

    size_t tag = 0;

    while(tag < sizeof(tags) / sizeof(tags[0]) && name != tags[tag]) tag++;

    if(tag == sizeof(tags) / sizeof(tags[0])) return false;

    if(tag < 4 && i < text.size() && text[i] == '=')
        for(i++; i < text.size() && (std::isalpha((unsigned char)text[i]) || text[i] == '-');) i++;

    return i < text.size() && text[i] == ']';
}

/** @p text in ASCII, its markup taken out, tabs as blanks, and line ends as \n. */
static std::string plain(const std::string &text)
{
    std::string out;

    for(size_t i = 0; i < text.size(); i++)
    {
        unsigned char c = (unsigned char)text[i];

        // DOSBox's markup, as [reset], [/b] or [color=light-green]; other brackets, as [serial], stay.
        if(c == '[' && markup(text, i))
        {
            i = text.find(']', i);
            continue;
        }

        if(c == '\n')
            out += "\\n";
        else if(c == '\t')
            out += ' ';
        else if(c == '\\')
            out += "\\\\";
        else if(c < 0x80)
            out += (char)c;
        else if(c == 0xE2 && i + 2 < text.size() && (unsigned char)text[i + 1] == 0x80)
        {
            // General punctuation: quotes, dashes and the ellipsis.
            unsigned char d = (unsigned char)text[i + 2];

            out += d == 0x98 || d == 0x99 ? "'" : d == 0x9C || d == 0x9D ? "\"" : d == 0xA6 ? "..." : "-";
            i += 2;
        }
        else if((c & 0xC0) == 0xC0)
        {
            // Another character: a ? in its place.
            out += '?';

            while(i + 1 < text.size() && ((unsigned char)text[i + 1] & 0xC0) == 0x80) i++;
        }
    }

    return out;
}

static const char *type_name(const Property &property)
{
    if(dynamic_cast<const PropMultiVal *>(&property)) return "list";

    switch(property.GetType())
    {
        case Value::V_BOOL:
            return "bool";
        case Value::V_INT:
            return "int";
        case Value::V_HEX:
            return "hex";
        case Value::V_DOUBLE:
            return "double";
        default:
            return "string";
    }
}

/** Writes every setting to @p path: false when it cannot. */
static bool write_settings(const char *path)
{
    FILE *out = std::fopen(path, "w");

    if(!out) return false;

    for(Section *section : *control)
    {
        auto *properties = dynamic_cast<SectionProp *>(section);

        if(!properties) continue;

        std::fprintf(out, "[%s]\n", section->GetName());

        for(Property *property : *properties)
        {
            if(property->IsDeprecated()) continue;

            std::string values;

            for(const auto &value : property->GetValues())
            {
                if(!values.empty()) values += '|';

                values += value.ToString();
            }

            std::fprintf(out, "%s\t%s\t%s\t%s\t%s\n", property->propname.c_str(), type_name(*property),
                         plain(property->GetDefaultValue().ToString()).c_str(), plain(values).c_str(),
                         plain(property->GetHelpRaw()).c_str());
        }
    }

    return std::fclose(out) == 0;
}

bool VDM_MaybeWriteSettings(const std::string &first, const std::string &path)
{
    if(first != "/SETTINGS" && first != "/settings") return false;

    std::exit(path.empty() || !write_settings(path.c_str()) ? 1 : 0);
}