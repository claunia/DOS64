// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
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
 * @file definition_tests.cpp
 * @brief Tests of mkpkg's package definitions: reading them, and which package owns a staged file.
 */

#include <gtest/gtest.h>

#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "definition.h"

namespace
{
const char dos64[] = "; A definition\n"
                     "[Package]\n"
                     "Name=DOS64\n"
                     "Title=DOS64\n"
                     "Description=The system\n"
                     "\n"
                     "[Paths]\n"
                     "DOS64.SYS\n"
                     "DOS64/\n"
                     "\n"
                     "[Licenses]\n"
                     "DOS64 = GPL-3.0-or-later : LICENSE\n"
                     "mbedTLS = Apache-2.0 : third_party/mbedtls/LICENSE\n"
                     "SDL2 = Zlib : third_party/sdl2/LICENSE.txt\n"
                     "zlib = Zlib : third_party/zlib/LICENSE\n";

const char tool[] = "[Package]\n"
                    "Name=RBASIC\n"
                    "Depends=DOS64 >= 0.1\n"
                    "[Paths]\n"
                    "DOS64\\RBASIC.EXE\n"
                    "DOS64\\QBASIC.COM\n"
                    "[Licenses]\n"
                    "Rapid BASIC = GPL-3.0-or-later : LICENSE\n";

struct Definitions
{
    std::vector<mkpkg_definition> list;

    Definitions(std::initializer_list<const char *> texts)
    {
        for(const char *text : texts)
        {
            mkpkg_definition d;
            char             error[256];

            EXPECT_TRUE(mkpkg_definition_parse(text, "0.1.0", &d, error, sizeof(error))) << error;
            list.push_back(d);
        }
    }

    ~Definitions()
    {
        for(auto &d : list) mkpkg_definition_free(&d);
    }

    int owner(const char *path) const { return mkpkg_owner(list.data(), (uint32_t)list.size(), path); }
};
}  // namespace

TEST(MkpkgDefinition, Read)
{
    Definitions d{dos64};
    const auto &p = d.list[0];

    EXPECT_STREQ(p.manifest.name, "DOS64");
    EXPECT_STREQ(p.manifest.version, "0.1.0");
    EXPECT_STREQ(p.manifest.description, "The system");
    ASSERT_EQ(p.path_count, 2u);
    EXPECT_STREQ(p.paths[1], "DOS64");  // Without the separator at its end.
    ASSERT_EQ(p.license_count, 4u);
    EXPECT_STREQ(p.licenses[1].component, "mbedTLS");
    EXPECT_STREQ(p.licenses[1].spdx, "Apache-2.0");
    EXPECT_STREQ(p.licenses[1].file, "third_party/mbedtls/LICENSE");

    char field[256], path[256];

    mkpkg_licenses_field(&p, field, sizeof(field));
    EXPECT_STREQ(field, "GPL-3.0-or-later, Apache-2.0, Zlib");
    mkpkg_license_path(&p, &p.licenses[2], path, sizeof(path));
    EXPECT_STREQ(path, "DOS64\\LICENSES\\DOS64\\SDL2.TXT");
}

TEST(MkpkgDefinition, Errors)
{
    struct Case
    { const char *text, *error; };

    std::vector<Case> cases;

    cases.push_back({"[Package]\nName=A\nVersion=2\n[Paths]\nA\n[Licenses]\nA = MIT : LICENSE\n",
                     "line 3: the version is the build's, and a definition does not give it"});
    cases.push_back({"[Package]\nName=A\n[Paths]\nA\n", "line 4: the package has no [Licenses]"});
    cases.push_back({"[Package]\nName=A\n[Paths]\nA\n[Licenses]\nA = MIT\n",
                     "line 6: a license is not \"component = SPDX identifier : file\""});
    cases.push_back({"[Package]\nName=A\n[Paths]\nA\n[Licenses]\nA/B = MIT : LICENSE\n",
                     "line 6: a license's component, identifier or file is missing or wrong"});
    cases.push_back({"Name=A\n", "line 1: a line is outside [Package], [Paths], [Groups] and [Licenses]"});

    for(auto &c : cases)
    {
        mkpkg_definition d;
        char             error[256];

        EXPECT_FALSE(mkpkg_definition_parse(c.text, "1", &d, error, sizeof(error))) << c.text;
        EXPECT_STREQ(error, c.error) << c.text;
        mkpkg_definition_free(&d);
    }
}

TEST(MkpkgDefinition, ListedPaths)
{
    // A library in the SDK's own directory: its files are the build's list, and the rest stays the SDK's.
    Definitions d{"[Package]\nName=SDK\n[Paths]\nDEV\n[Licenses]\nA = MIT : LICENSE\n",
                  "[Package]\nName=LIBBZ2\nDepends=SDK\n[Licenses]\nA = MIT : LICENSE\n"};
    char        error[256];

    EXPECT_EQ(d.list[1].path_count, 0u);
    EXPECT_EQ(d.owner("DEV\\INCLUDE\\bzlib.h"), 0);

    ASSERT_TRUE(mkpkg_definition_add_paths(&d.list[1], "DEV\\INCLUDE\\bzlib.h\r\n\nDEV/LIB/libbz2.a\n", error,
                                           sizeof(error)));
    EXPECT_EQ(d.list[1].path_count, 2u);
    EXPECT_EQ(d.owner("DEV\\INCLUDE\\bzlib.h"), 1);
    EXPECT_EQ(d.owner("DEV\\LIB\\libbz2.a"), 1);
    EXPECT_EQ(d.owner("DEV\\LIB\\libz.a"), 0);

    std::string longest(PKG_PATH_MAX, 'A');

    EXPECT_FALSE(mkpkg_definition_add_paths(&d.list[1], ("B\n" + longest).c_str(), error, sizeof(error)));
    EXPECT_STREQ(error, "line 2: a path is too long");
}

TEST(MkpkgDefinition, Owners)
{
    Definitions d{dos64, tool};

    EXPECT_EQ(d.owner("DOS64.SYS"), 0);
    EXPECT_EQ(d.owner("DOS64\\EDIT.EXE"), 0);
    EXPECT_EQ(d.owner("dos64\\nls\\x"), 0);
    // The longest path wins, whatever the order of the definitions.
    EXPECT_EQ(d.owner("DOS64\\RBASIC.EXE"), 1);
    EXPECT_EQ(d.owner("DOS64\\qbasic.com"), 1);
    // A path that only starts the same is not held.
    EXPECT_EQ(d.owner("DOS64X\\A"), -1);
    EXPECT_EQ(d.owner("DOS64.SYSX"), -1);
    EXPECT_EQ(d.owner("COMMAND.COM"), -1);

    char error[256];

    EXPECT_TRUE(mkpkg_paths_distinct(d.list.data(), 2, error, sizeof(error)));

    Definitions twice{dos64, "[Package]\nName=B\n[Paths]\ndos64\n[Licenses]\nB = MIT : X\n"};

    EXPECT_FALSE(mkpkg_paths_distinct(twice.list.data(), 2, error, sizeof(error)));
    EXPECT_STREQ(error, "DOS64 and B both name DOS64");
}

TEST(MkpkgDefinition, RepositoryDefinitions)
{
    // DOS64's own definitions read, and the licenses they name are in the repository.
    for(const char *name :
        {"DOS64", "DEMOS", "SDK", "TESTS", "LIBBZ2", "ZLIB-NG", "LIBLZMA", "LIBLZ4", "LIBLZO", "BROTLI",
         "LIBARCHIVE", "PCRE2", "EXPAT", "LIBXML2", "CJSON", "INIH", "PDCURSES", "LIBPNG", "GIFLIB", "LIBWEBP",
         "LIBJPEG", "LIBSQLITE", "SQLITE", "XZ", "CURL", "MINIZIP",
         "LIBDE265", "LIBHEIF", "LIBDAV1D", "LIBAOM", "LIBKVAZAAR", "LIBAVIF", "FREETYPE", "HARFBUZZ",
         "LIBOGG", "LIBVORBIS",
         "LIBFLAC", "FLAC",
         "LIBOPUS", "OPUSFILE",
         "DR_LIBS", "LIBXMP", "SPEEXDSP", "FLUIDSYNTH", "LIBMT32EMU", "SDL2", "SDL3",
         "SDL2_IMAGE", "SDL3_IMAGE", "SDL2_MIXER",
         "SDL3_MIXER", "SDL2_TTF", "SDL3_TTF",
         "SDL2_NET", "SDL3_NET", "PHYSFS", "TINYGL", "BOX2D", "CHIPMUNK2D", "LIBNGHTTP2", "LIBCURL", "LIBSSH2",
         "GOOGLETEST", "UNITY"})
    {
        std::ifstream     in(std::string(DOS64_SOURCE_DIR) + "/packages/" + name + ".INI");
        std::stringstream text;

        ASSERT_TRUE(in) << name;
        text << in.rdbuf();

        mkpkg_definition d;
        char             error[256];

        ASSERT_TRUE(mkpkg_definition_parse(text.str().c_str(), "0.1.0", &d, error, sizeof(error))) << name << error;
        EXPECT_STREQ(d.manifest.name, name);

        for(uint32_t i = 0; i < d.license_count; i++)
            EXPECT_TRUE(std::ifstream(std::string(DOS64_SOURCE_DIR) + "/" + d.licenses[i].file))
                << name << ": " << d.licenses[i].file;

        mkpkg_definition_free(&d);
    }
}
TEST(MkpkgDefinition, Groups)
{
    const char paint[] = "[Package]\n"
                         "Name=PAINT\n"
                         "Title=Sapphire Paint\n"
                         "[Paths]\n"
                         "APPS\\PAINT\n"
                         "\n"
                         "[Groups]\n"
                         "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\n"
                         "Shortcut=Main|Paint 2|C:\\APPS\\PAINT\\PAINT2.APP\n"
                         "\n"
                         "[Licenses]\n"
                         "Sapphire Paint = GPL-3.0-or-later : LICENSE\n";

    Definitions d{paint};
    const auto &p = d.list[0];

    // The shortcuts reach the manifest, in their own section, not passed over as [Package] keys.
    ASSERT_EQ(p.manifest.shortcut_count, 2u);
    EXPECT_STREQ(p.manifest.shortcuts[0].group, "Applications");
    EXPECT_STREQ(p.manifest.shortcuts[0].label, "Sapphire Paint");
    EXPECT_STREQ(p.manifest.shortcuts[0].command, "C:\\APPS\\PAINT\\PAINT.APP");
    EXPECT_STREQ(p.manifest.shortcuts[1].group, "Main");

    // And the manifest's format carries them back.
    char *text = pkg_manifest_format(&p.manifest);

    ASSERT_NE(text, nullptr);
    EXPECT_NE(std::strstr(text, "[Groups]"), nullptr);
    EXPECT_NE(std::strstr(text, "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP"), nullptr);

    pkg_manifest again;
    char         error[256];

    ASSERT_TRUE(pkg_manifest_parse(text, &again, error, sizeof(error))) << error;
    ASSERT_EQ(again.shortcut_count, 2u);
    EXPECT_STREQ(again.shortcuts[1].command, "C:\\APPS\\PAINT\\PAINT2.APP");

    std::free(text);
    pkg_manifest_free(&again);
}