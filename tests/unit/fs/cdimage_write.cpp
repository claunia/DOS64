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
 * @file cdimage_write.cpp
 * @brief Writes a small High Sierra or CD-i image with cdimage.h, for the LEMU scenario that reads them on DOS64.
 *
 * Usage: cdimage_write hsf|cdi <image>. The image holds README.TXT, a directory with NESTED.TXT and, on CD-i, a CD-DA
 * file, padded to 300 blocks so that the virtual CD-ROM drive takes it.
 */

#include <cstdio>
#include <cstring>
#include <fstream>

#include "cdimage.h"

int main(int argc, char **argv)
{
    if(argc != 3 || (std::strcmp(argv[1], "hsf") && std::strcmp(argv[1], "cdi")))
    {
        std::fprintf(stderr, "usage: cdimage_write hsf|cdi <image>\n");
        return 2;
    }

    bool          cdi = !std::strcmp(argv[1], "cdi");
    CdImageWriter writer(cdi ? CdImageWriter::Cdi : CdImageWriter::HighSierra);
    std::string   version = cdi ? "" : ";1";
    CdNode        root;
    CdNode        sub{cdi ? "CDI" : "HSF", true, false, false, "", {}};

    writer.label = cdi ? "DOS64 CD-I" : "DOS64 HSF";
    root.children.push_back({"README.TXT" + version,
                             false,
                             false,
                             false,
                             cdi ? "A CD-i disc, read by DOS64.\r\n" : "A High Sierra disc, read by DOS64.\r\n",
                             {}});
    sub.children.push_back({"NESTED.TXT" + version, false, false, false, "nested\r\n", {}});
    root.children.push_back(sub);

    if(cdi) root.children.push_back({"Track01.cdda", false, false, true, std::string(4096, '\0'), {}});

    std::vector<uint8_t> bytes = writer.write(root);

    bytes.resize(bytes.size() < 300 * 2048 ? 300 * 2048 : bytes.size(), 0);

    std::ofstream file(argv[2], std::ios::binary);

    file.write((const char *)bytes.data(), (std::streamsize)bytes.size());

    return file ? 0 : 1;
}