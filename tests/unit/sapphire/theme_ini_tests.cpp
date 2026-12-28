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
 * @file theme_ini_tests.cpp
 * @brief Unit tests for the system theme as SAPPHIRE.INI keeps it: theme_ini.c's loading and saving against
 *        temporary files.
 */

#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include "theme_ini.h"

/** Compares two colours, for GoogleTest. Static: the other test files define the same operator for themselves. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static bool operator==(const sap_pattern &a, const sap_pattern &b)
{
    return std::memcmp(a.rows, b.rows, sizeof(a.rows)) == 0;
}

namespace
{

/** Expects two themes to agree in every field. */
static void expect_same_theme(const sap_theme &a, const sap_theme &b)
{
    EXPECT_EQ(a.text, b.text);
    EXPECT_EQ(a.paper, b.paper);
    EXPECT_EQ(a.mnemonic, b.mnemonic);
    EXPECT_EQ(a.highlight, b.highlight);
    EXPECT_EQ(a.shadow, b.shadow);
    EXPECT_EQ(a.desktop_pattern, b.desktop_pattern);
    EXPECT_EQ(a.desktop_fg, b.desktop_fg);
    EXPECT_EQ(a.desktop_bg, b.desktop_bg);
    EXPECT_EQ(a.face_pattern, b.face_pattern);
    EXPECT_EQ(a.face_fg, b.face_fg);
    EXPECT_EQ(a.face_bg, b.face_bg);
    EXPECT_EQ(a.title_pattern, b.title_pattern);
    EXPECT_EQ(a.title_fg, b.title_fg);
    EXPECT_EQ(a.title_bg, b.title_bg);
    EXPECT_EQ(a.inactive_pattern, b.inactive_pattern);
    EXPECT_EQ(a.inactive_fg, b.inactive_fg);
    EXPECT_EQ(a.inactive_bg, b.inactive_bg);
    EXPECT_EQ(a.info_pattern, b.info_pattern);
    EXPECT_EQ(a.info_fg, b.info_fg);
    EXPECT_EQ(a.info_bg, b.info_bg);
    EXPECT_EQ(a.track_pattern, b.track_pattern);
    EXPECT_EQ(a.track_fg, b.track_fg);
    EXPECT_EQ(a.track_bg, b.track_bg);
}

/** A temporary INI file, removed on destruction. */
struct TempIni
{
    char path[64];

    TempIni()
    {
        static int counter = 0;
        snprintf(path, sizeof(path), "/tmp/dos64-theme-ini-%d-%d.ini", (int)getpid(), counter++);
        std::remove(path);
    }

    ~TempIni() { std::remove(path); }

    void write(const char *content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        std::fputs(content, f);
        std::fclose(f);
    }

    std::string read()
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";
        std::string out;
        char        buf[512];
        size_t      n;
        while((n = std::fread(buf, 1, sizeof(buf), f)) > 0)
            out.append(buf, n);
        std::fclose(f);
        return out;
    }
};

/* ----- Loading. */

TEST(ThemeIniLoad, MissingFileGivesTheDefault)
{
    TempIni   ini;
    sap_theme t;
    char      name[32];

    theme_ini_load(ini.path, &t, name, sizeof(name));
    expect_same_theme(t, sap_theme_default());
    EXPECT_STREQ(name, "Default");
}

TEST(ThemeIniLoad, PresetKey)
{
    TempIni   ini;
    sap_theme t, want;
    char      name[32];

    ini.write("Theme=FreeGEM\r\n");
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &want));
    theme_ini_load(ini.path, &t, name, sizeof(name));
    expect_same_theme(t, want);
    EXPECT_STREQ(name, "FreeGEM");
}

TEST(ThemeIniLoad, KeysAreCaseInsensitiveAndSpacesAreStripped)
{
    TempIni   ini;
    sap_theme t, want;
    char      name[32];

    ini.write("; a comment\r\n  theme=pastel  \r\n");
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_PASTEL, &want));
    theme_ini_load(ini.path, &t, name, sizeof(name));
    expect_same_theme(t, want);
    EXPECT_STREQ(name, "Pastel");
}

TEST(ThemeIniLoad, OtherKeysAreIgnored)
{
    TempIni   ini;
    sap_theme t, want;
    char      name[32];

    ini.write("Directory=C:\\DOS64\\SAPPHIRE\r\nScale=2\r\nTheme=Sunset\r\n");
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_SUNSET, &want));
    theme_ini_load(ini.path, &t, name, sizeof(name));
    expect_same_theme(t, want);
    EXPECT_STREQ(name, "Sunset");
}

TEST(ThemeIniLoad, CustomKeyAndFields)
{
    TempIni   ini;
    sap_theme t;
    char      name[32];

    ini.write("Theme=Custom\r\nTheme.Text=123456\r\n");
    theme_ini_load(ini.path, &t, name, sizeof(name));
    EXPECT_STREQ(name, "Custom");
    EXPECT_EQ(t.text, (sap_colour{0x12, 0x34, 0x56, 0xFF}));
    EXPECT_EQ(t.paper, sap_theme_default().paper); /* the rest stays the default's */
}

TEST(ThemeIniLoad, FieldOverPresetMakesItCustom)
{
    TempIni   ini;
    sap_theme t, want;
    char      name[32];

    ini.write("Theme=FreeGEM\r\nTheme.Text=123456\r\n");
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &want));
    theme_ini_load(ini.path, &t, name, sizeof(name));
    EXPECT_STREQ(name, "Custom");
    EXPECT_EQ(t.text, (sap_colour{0x12, 0x34, 0x56, 0xFF}));
    EXPECT_EQ(t.desktop_fg, want.desktop_fg); /* the preset's other fields survive */
}

TEST(ThemeIniLoad, UnknownPresetNameKeepsTheDefault)
{
    TempIni   ini;
    sap_theme t;
    char      name[32];

    ini.write("Theme=NoSuchTheme\r\n");
    theme_ini_load(ini.path, &t, name, sizeof(name));
    expect_same_theme(t, sap_theme_default());
}

/* ----- Saving. */

TEST(ThemeIniSave, CreatesTheFileWithOneLineForAPreset)
{
    TempIni   ini;
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_TRUE(theme_ini_save(ini.path, &t, "FreeGEM"));
    EXPECT_EQ(ini.read(), "Theme=FreeGEM\r\n");
}

TEST(ThemeIniSave, KeepsTheChosenNameForTheSameScheme)
{
    /* DR DOS's Color and the ViewMAX scheme are the same scheme; the name chosen is the one written. */
    TempIni   ini;
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &t));

    EXPECT_TRUE(theme_ini_save(ini.path, &t, "Color"));
    EXPECT_EQ(ini.read(), "Theme=Color\r\n");
}

TEST(ThemeIniSave, PreservesTheFilesOtherKeys)
{
    TempIni   ini;
    sap_theme t;

    ini.write("Directory=C:\\DOS64\\SAPPHIRE\r\n; a comment\r\nScale=2\r\nTheme=Default\r\nTheme.Text=000000\r\n");
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_SUNSET, &t));
    EXPECT_TRUE(theme_ini_save(ini.path, &t, "Sunset"));

    std::string content = ini.read();
    EXPECT_NE(content.find("Directory=C:\\DOS64\\SAPPHIRE\r\n"), std::string::npos);
    EXPECT_NE(content.find("; a comment\r\n"), std::string::npos);
    EXPECT_NE(content.find("Scale=2\r\n"), std::string::npos);
    EXPECT_EQ(content.find("Theme=Default"), std::string::npos);
    EXPECT_EQ(content.find("Theme.Text"), std::string::npos);
    EXPECT_NE(content.find("Theme=Sunset\r\n"), std::string::npos);
}

TEST(ThemeIniSave, CustomThemeWritesTheFields)
{
    TempIni   ini;
    sap_theme t = sap_theme_default();

    t.text = (sap_colour){0x12, 0x34, 0x56, 0xFF};
    EXPECT_TRUE(theme_ini_save(ini.path, &t, "Custom"));

    std::string content = ini.read();
    EXPECT_EQ(content.find("Theme=Custom\r\n"), 0u);
    EXPECT_NE(content.find("Theme.Text=123456\r\n"), std::string::npos);
}

TEST(ThemeIniSave, EmptyNameFallsBackToTheFormat)
{
    TempIni   ini;
    sap_theme t = sap_theme_default();

    EXPECT_TRUE(theme_ini_save(ini.path, &t, ""));
    EXPECT_EQ(ini.read(), "Theme=Default\r\n");
}

/* ----- Round trips. */

TEST(ThemeIniRoundTrip, EveryPresetWithItsName)
{
    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        TempIni   ini;
        sap_theme t, back;
        char      name[32], back_name[32];

        ASSERT_TRUE(sap_theme_preset(i, &t));
        snprintf(name, sizeof(name), "%s", sap_theme_preset_name(i));
        ASSERT_TRUE(theme_ini_save(ini.path, &t, name)) << "index " << i;
        theme_ini_load(ini.path, &back, back_name, sizeof(back_name));
        expect_same_theme(back, t);
        EXPECT_STREQ(back_name, name) << "index " << i;
    }
}

TEST(ThemeIniRoundTrip, CustomTheme)
{
    TempIni   ini;
    sap_theme t = sap_theme_default(), back;
    char      name[32];

    t.text          = (sap_colour){0x12, 0x34, 0x56, 0xFF};
    t.track_pattern = (sap_pattern){{0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0}};
    ASSERT_TRUE(theme_ini_save(ini.path, &t, "Custom"));
    theme_ini_load(ini.path, &back, name, sizeof(name));
    expect_same_theme(back, t);
    EXPECT_STREQ(name, "Custom");
}

} // namespace
