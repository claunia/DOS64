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
 * @file images.h
 * @brief The images of DEBUG's readers' tests, read whole into memory.
 */

#ifndef DOS64_TESTS_DBGINFO_IMAGES_H
#define DOS64_TESTS_DBGINFO_IMAGES_H

#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

/** The bytes of images/@p name, or none when it cannot be read. */
inline std::vector<uint8_t> read_image(const char *name)
{
    std::ifstream file(std::string(DOS64_DBGINFO_IMAGES) + "/" + name, std::ios::binary);

    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

/** The full path of images/@p name. */
inline std::string image_path(const char *name) { return std::string(DOS64_DBGINFO_IMAGES) + "/" + name; }

#endif