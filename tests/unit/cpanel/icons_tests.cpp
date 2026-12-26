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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file icons_tests.cpp
 * @brief CPANEL's fourteen SVG DATA resources against the category descriptors (D409).
 */

#include <fstream>
#include <iterator>
#include <map>
#include <regex>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#ifndef CPANEL_DIR
#define CPANEL_DIR "."
#endif

namespace
{

std::string read_file(const std::string &path)
{
    std::ifstream input(path, std::ios::binary);

    EXPECT_TRUE(input.good()) << "cannot open " << path;
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

TEST(CpanelIcons, DataResourcesExistAndAreConnected)
{
    const std::string         script = read_file(std::string(CPANEL_DIR) + "/cpanel.srs");
    const std::regex          entry(R"(^\s*DATA\s+([0-9]+)\s+\"([^\"]+)\")");
    std::istringstream        lines(script);
    std::string               line;
    std::map<int, std::string> icons;

    while(std::getline(lines, line))
    {
        std::smatch match;

        if(std::regex_search(line, match, entry)) icons[std::stoi(match[1])] = match[2];
    }

    ASSERT_EQ(icons.size(), 14);

    const std::string categories = read_file(std::string(CPANEL_DIR) + "/categories.c");
    const std::regex  any_resource(R"(SAPP_DATA_[0-9]+)");
    std::map<std::string, int> connections;

    for(std::sregex_iterator at(categories.begin(), categories.end(), any_resource), end; at != end; ++at)
        connections[(*at).str()]++;

    EXPECT_EQ(connections.size(), 14);

    for(int id = 1; id <= 14; id++)
    {
        ASSERT_TRUE(icons.count(id)) << "DATA " << id << " is missing";

        const std::string svg = read_file(std::string(CPANEL_DIR) + "/" + icons[id]);

        EXPECT_NE(svg.find("<svg"), std::string::npos) << icons[id];
        EXPECT_NE(svg.find("viewBox=\"0 0 32 32\""), std::string::npos) << icons[id];
        EXPECT_NE(svg.find("Gradient"), std::string::npos) << icons[id] << " has no full-colour gradient";

        EXPECT_EQ(connections["SAPP_DATA_" + std::to_string(id)], 1)
            << "SAPP_DATA_" << id << " is not connected exactly once";
    }
}

}  // namespace