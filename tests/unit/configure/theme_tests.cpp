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
 * @file theme_tests.cpp
 * @brief Unit tests of CONFIGURE's Sapphire theme subject (apps/configure/theme.c): writing the system theme
 *        into SAPPHIRE.INI's text, and the subject's read and apply, which make no system call (D269).
 */

#include <cstdlib>
#include <cstring>
#include <string>

#include <gtest/gtest.h>

extern "C"
{
#include "configure.h"
}

/* The frame's global, which the subject's read and apply use; this test provides it instead of configure.c. */
struct configure configure;

/* The pages' framework, which the subject references but these tests never call. */
extern "C" int configure_fields_page(const char *title, const char *explanation, const char *const *labels,
                                     char **values, size_t size, unsigned count,
                                     bool (*valid)(char **values, char *why, size_t why_size), bool secret,
                                     bool first)
{
    (void)title; (void)explanation; (void)labels; (void)values; (void)size; (void)count; (void)valid;
    (void)secret; (void)first;
    return CONFIGURE_CANCEL;
}

namespace
{

/** The text after @p write is applied to @p before. */
std::string written(const std::string &before, const sap_theme &theme)
{
    config_text text;
    size_t      length;

    EXPECT_TRUE(config_text_read(&text, before.data(), before.size()));
    configure_theme_write(&text, &theme);

    char       *out = config_text_write(&text, &length);
    std::string after(out, length);

    free(out);
    config_text_free(&text);
    return after;
}

/** Parses a text's Theme keys back into a theme, as SAPPHIRE does. */
sap_theme parsed(const std::string &text)
{
    sap_theme theme = sap_theme_default();
    size_t     at = 0;

    while(at < text.size())
    {
        size_t      end = text.find("\r\n", at);
        std::string line = text.substr(at, end == std::string::npos ? end : end - at);
        at = end == std::string::npos ? text.size() : end + 2;

        if(line.empty() || line[0] == ';' || line[0] == '#') continue;

        size_t eq = line.find('=');

        if(eq == std::string::npos) continue;

        sap_theme_ini_pair(&theme, line.substr(0, eq).c_str(), line.c_str() + eq + 1);
    }

    return theme;
}

}  // namespace

TEST(ConfigureTheme, WriteKeepsTheOtherLinesAndReplacesTheThemeKeys)
{
    sap_theme theme;
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &theme));

    std::string before = "Directory=C:\\DOS64\\SAPPHIRE\r\n; a comment\r\nScale=2\r\nTheme=Default\r\n"
                         "Theme.Text=000000\r\n  Theme.Paper=FFFFFF\r\n";
    std::string after = written(before, theme);

    EXPECT_NE(after.find("Directory=C:\\DOS64\\SAPPHIRE\r\n"), std::string::npos);
    EXPECT_NE(after.find("; a comment\r\n"), std::string::npos);
    EXPECT_NE(after.find("Scale=2\r\n"), std::string::npos);
    EXPECT_EQ(after.find("Theme=Default"), std::string::npos);
    EXPECT_EQ(after.find("Theme.Text"), std::string::npos);
    EXPECT_EQ(after.find("Theme.Paper"), std::string::npos);
    EXPECT_NE(after.find("Theme=FreeGEM\r\n"), std::string::npos);
}

TEST(ConfigureTheme, WriteCustomThemeListsTheFields)
{
    sap_theme theme = sap_theme_default();
    theme.text = {0x12, 0x34, 0x56, 0xFF};

    std::string after = written("Scale=2\r\n", theme);

    EXPECT_NE(after.find("Theme=Custom\r\n"), std::string::npos);
    EXPECT_NE(after.find("Theme.Text=123456\r\n"), std::string::npos);
    EXPECT_NE(after.find("Scale=2\r\n"), std::string::npos);
}

TEST(ConfigureTheme, WriteRoundTripsThroughTheKeys)
{
    sap_theme theme;
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_SUNSET, &theme));
    theme.track_pattern = {{0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0}};  // no GEM pattern

    std::string after = written("Directory=C:\\DOS64\\SAPPHIRE\r\n", theme);
    sap_theme  back = parsed(after);

    EXPECT_TRUE(sap_theme_equal(&back, &theme));
}

TEST(ConfigureTheme, WritePreservesAKnownOnlyToANewerConfigureKey)
{
    sap_theme theme;
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_DEFAULT, &theme));

    /* A Theme key this CONFIGURE does not know is kept, so a newer one's settings are not lost. */
    std::string after = written("Theme=Default\r\nTheme.Font=8\r\n", theme);

    EXPECT_NE(after.find("Theme.Font=8\r\n"), std::string::npos);
}

TEST(ConfigureTheme, SubjectReadAndApplyLeaveAnUnchangedFileAlone)
{
    const char data[] = "Directory=C:\\DOS64\\SAPPHIRE\r\nScale=2\r\nTheme=Sunset\r\n";

    ASSERT_TRUE(config_text_read(&configure.files[FILE_SAPPHIRE].original, data, sizeof(data) - 1));
    ASSERT_TRUE(config_text_copy(&configure.files[FILE_SAPPHIRE].text, &configure.files[FILE_SAPPHIRE].original));

    configure_theme.read();
    configure_theme.apply();

    size_t      length;
    char       *out = config_text_write(&configure.files[FILE_SAPPHIRE].text, &length);
    std::string after(out, length);

    free(out);

    EXPECT_EQ(after, std::string(data, sizeof(data) - 1));

    config_text_free(&configure.files[FILE_SAPPHIRE].original);
    config_text_free(&configure.files[FILE_SAPPHIRE].text);
}
