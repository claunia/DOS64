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
 * @brief Unit tests for Sapphire's themes: the default, the built-in presets (Default, FreeGEM's classic look,
 *        DR DOS 6's eight colour sets), and GEM's VDI colours and dither patterns.
 */

#include <cstdio>
#include <cstring>

#include <gtest/gtest.h>

#include "sap_theme.h"

/** Compares two colours, for GoogleTest. Static: control_tests.cpp defines the same operator for its own file. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/** Compares two patterns, for GoogleTest. */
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

/* ----- The presets. */

TEST(SapphireThemePresets, CountIsEleven)
{
    EXPECT_EQ(sap_theme_preset_count(), SAP_THEME_PRESET_COUNT);
    EXPECT_EQ(sap_theme_preset_count(), 11);
}

TEST(SapphireThemePresets, NamesArePresentAndDistinct)
{
    const char *seen[SAP_THEME_PRESET_COUNT] = {};

    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        const char *name = sap_theme_preset_name(i);
        ASSERT_NE(name, nullptr) << "index " << i;
        EXPECT_GT(std::strlen(name), 0u) << "index " << i;
        for(int j = 0; j < i; j++)
            EXPECT_STRNE(name, seen[j]) << "index " << i;
        seen[i] = name;
    }

    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_DEFAULT), "Default");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_VIEWMAX), "ViewMAX");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_FREEGEM), "FreeGEM");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_MONOCHROME), "Monochrome");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_COLOR), "Color");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_LCD_PLASMA), "LCD/Plasma");
    EXPECT_STREQ(sap_theme_preset_name(SAP_THEME_PRESET_SUNSET), "Sunset");
}

TEST(SapphireThemePresets, NamesOutOfRangeAreNull)
{
    EXPECT_EQ(sap_theme_preset_name(-1), nullptr);
    EXPECT_EQ(sap_theme_preset_name(SAP_THEME_PRESET_COUNT), nullptr);
}

TEST(SapphireThemePresets, OutOfRangeIsRefused)
{
    sap_theme t;

    EXPECT_FALSE(sap_theme_preset(-1, &t));
    EXPECT_FALSE(sap_theme_preset(SAP_THEME_PRESET_COUNT, &t));
    EXPECT_FALSE(sap_theme_preset(SAP_THEME_PRESET_DEFAULT, nullptr));
}

TEST(SapphireThemePresets, FindByName)
{
    EXPECT_EQ(sap_theme_preset_find("Default"), SAP_THEME_PRESET_DEFAULT);
    EXPECT_EQ(sap_theme_preset_find("viewmax"), SAP_THEME_PRESET_VIEWMAX);
    EXPECT_EQ(sap_theme_preset_find("freegem"), SAP_THEME_PRESET_FREEGEM);
    EXPECT_EQ(sap_theme_preset_find("LCD/PLASMA"), SAP_THEME_PRESET_LCD_PLASMA);
    EXPECT_EQ(sap_theme_preset_find("Sunset"), SAP_THEME_PRESET_SUNSET);
    EXPECT_EQ(sap_theme_preset_find("NoSuchTheme"), -1);
    EXPECT_EQ(sap_theme_preset_find(""), -1);
    EXPECT_EQ(sap_theme_preset_find(nullptr), -1);
}

TEST(SapphireThemePresets, EqualComparesEveryField)
{
    sap_theme a = sap_theme_default();
    sap_theme b = sap_theme_default();

    EXPECT_TRUE(sap_theme_equal(&a, &b));

    b.track_bg = (sap_colour){0x00, 0x00, 0x00, 0xFF};
    EXPECT_FALSE(sap_theme_equal(&a, &b));

    b = a;
    b.title_pattern.rows[3] ^= 0xFF;
    EXPECT_FALSE(sap_theme_equal(&a, &b));
}

TEST(SapphireThemePresets, DefaultPresetIsTheDefaultTheme)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_DEFAULT, &t));
    expect_same_theme(t, sap_theme_default());
}

TEST(SapphireThemePresets, ViewMaxPresetKeepsTheClassicScheme)
{
    /* The ViewMAX preset is the scheme the default theme was until D454. */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &t));
    EXPECT_EQ(t.text, SAP_BLACK);
    EXPECT_EQ(t.paper, SAP_WHITE);
    EXPECT_EQ(t.mnemonic, SAP_LIGHT_RED);
    EXPECT_EQ(t.desktop_fg, SAP_LIGHT_BLUE);
    EXPECT_EQ(t.desktop_bg, SAP_LIGHT_GRAY);
    EXPECT_EQ(t.face_fg, SAP_LIGHT_CYAN);
    EXPECT_EQ(t.title_fg, SAP_LIGHT_BLUE);
    EXPECT_EQ(t.title_bg, SAP_LIGHT_CYAN);
    EXPECT_EQ(t.track_fg, SAP_LIGHT_CYAN);
}

TEST(SapphireThemePresets, DefaultThemeIsThePurplesAndPinksScheme)
{
    /* D454's default: dark aubergine on near-white pink, a lavender desktop, pale pink raised things. */
    sap_theme t = sap_theme_default(), v;

    EXPECT_EQ(t.text, (sap_colour{0x3A, 0x2A, 0x4A, 0xFF}));
    EXPECT_EQ(t.paper, (sap_colour{0xFF, 0xF6, 0xFA, 0xFF}));
    EXPECT_EQ(t.desktop_fg, (sap_colour{0xC9, 0xB6, 0xDC, 0xFF}));
    EXPECT_EQ(t.face_fg, (sap_colour{0xF7, 0xE8, 0xF1, 0xFF}));

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &v));
    EXPECT_FALSE(sap_theme_equal(&t, &v));
}

TEST(SapphireThemePresets, DrDosColorSetIsTheViewMAXScheme)
{
    /* DR DOS 6's Color set is the classic ViewMAX scheme the default theme was until D454. */
    sap_theme t, v;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_COLOR, &t));
    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &v));
    expect_same_theme(t, v);
}

TEST(SapphireThemePresets, EveryPresetIsOpaque)
{
    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        sap_theme t;
        ASSERT_TRUE(sap_theme_preset(i, &t)) << "index " << i;

        const sap_colour colours[] = {t.text,          t.paper,       t.mnemonic,     t.highlight,
                                      t.shadow,        t.desktop_fg,  t.desktop_bg,   t.face_fg,
                                      t.face_bg,       t.title_fg,    t.title_bg,     t.inactive_fg,
                                      t.inactive_bg,   t.info_fg,     t.info_bg,      t.track_fg,
                                      t.track_bg};
        for(const sap_colour &c : colours)
            EXPECT_EQ(c.a, 0xFF) << "index " << i;
    }
}

/* ----- FreeGEM's classic look, measured from OpenGEM Release 7 RC3 on VGA. */

TEST(SapphireThemePresets, FreeGemDesktopIsOliveDitheredOverLightGrey)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_EQ(t.desktop_pattern, sap_half);
    EXPECT_EQ(t.desktop_fg, (sap_colour{0xAA, 0xAA, 0x00, 0xFF})); /* GEM's "brown" slot, olive on VGA. */
    EXPECT_EQ(t.desktop_bg, SAP_LIGHT_GRAY);
}

TEST(SapphireThemePresets, FreeGemTitleAndInfoAreSolidRed)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_EQ(t.title_fg, SAP_RED);
    EXPECT_EQ(t.title_bg, SAP_RED);
    EXPECT_EQ(t.info_fg, SAP_RED);
    EXPECT_EQ(t.info_bg, SAP_RED);
}

TEST(SapphireThemePresets, FreeGemButtonsAndInactiveAreSolidLightGrey)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_EQ(t.face_pattern, sap_solid);
    EXPECT_EQ(t.face_fg, SAP_LIGHT_GRAY);
    EXPECT_EQ(t.inactive_pattern, sap_solid);
    EXPECT_EQ(t.inactive_fg, SAP_LIGHT_GRAY);
}

TEST(SapphireThemePresets, FreeGemTrackIsLightGreyDitheredOverWhite)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_EQ(t.track_pattern, sap_half);
    EXPECT_EQ(t.track_fg, SAP_LIGHT_GRAY);
    EXPECT_EQ(t.track_bg, SAP_WHITE);
}

TEST(SapphireThemePresets, FreeGemTextAndEdges)
{
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &t));
    EXPECT_EQ(t.text, SAP_BLACK);
    EXPECT_EQ(t.paper, SAP_WHITE);
    EXPECT_EQ(t.highlight, SAP_WHITE);
    EXPECT_EQ(t.shadow, SAP_DARK_GRAY);
}

/* ----- DR DOS 6's sets, converted from GEM's VDI terms. */

TEST(SapphireThemePresets, DrDosSetsKeepTheViewMAXScalars)
{
    /* VIEWMAX.INI gives only the six fills; the scalar colours stay the ViewMAX scheme's. */
    sap_theme v;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_VIEWMAX, &v));

    for(int i = SAP_THEME_PRESET_MONOCHROME; i < SAP_THEME_PRESET_COUNT; i++)
    {
        sap_theme t;
        ASSERT_TRUE(sap_theme_preset(i, &t)) << "index " << i;
        EXPECT_EQ(t.text, v.text) << "index " << i;
        EXPECT_EQ(t.paper, v.paper) << "index " << i;
        EXPECT_EQ(t.mnemonic, v.mnemonic) << "index " << i;
        EXPECT_EQ(t.highlight, v.highlight) << "index " << i;
        EXPECT_EQ(t.shadow, v.shadow) << "index " << i;
    }
}

TEST(SapphireThemePresets, MonochromeTitleIsBlackOnWhiteWithGemPatternFive)
{
    /* Monochrome's title {1, 0, 2, 5}: black on white, GEM's dither of density 5. */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_MONOCHROME, &t));
    EXPECT_EQ(t.title_fg, SAP_BLACK);
    EXPECT_EQ(t.title_bg, SAP_WHITE);
    EXPECT_EQ(t.title_pattern, *sap_theme_gem_pattern(5));
}

TEST(SapphireThemePresets, BrightDesktopIsSolidYellow)
{
    /* Bright's desktop {6, 6, 1, 0}: solid, yellow on yellow. */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_BRIGHT, &t));
    EXPECT_EQ(t.desktop_pattern, sap_solid);
    EXPECT_EQ(t.desktop_fg, SAP_YELLOW);
    EXPECT_EQ(t.desktop_bg, SAP_YELLOW);
}

TEST(SapphireThemePresets, TradInactiveIsGreenDitheredOverWhite)
{
    /* Trad's inactive {11, 0, 2, 4}: green on white, GEM's dither of density 4 (half). */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_TRAD, &t));
    EXPECT_EQ(t.inactive_fg, SAP_GREEN);
    EXPECT_EQ(t.inactive_bg, SAP_WHITE);
    EXPECT_EQ(t.inactive_pattern, sap_half);
}

TEST(SapphireThemePresets, LcdPlasmaInfoIsSolidWhiteOnBlack)
{
    /* LCD/Plasma's info {0, 1, 1, 0}: solid, VDI 0 (white) on VDI 1 (black). */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_LCD_PLASMA, &t));
    EXPECT_EQ(t.info_pattern, sap_solid);
    EXPECT_EQ(t.info_fg, SAP_WHITE);
    EXPECT_EQ(t.info_bg, SAP_BLACK);
}

TEST(SapphireThemePresets, SunsetTrackIsYellowWithGemPatternFive)
{
    /* Sunset's track {6, 6, 2, 5}: yellow on yellow, GEM's dither of density 5. */
    sap_theme t;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_SUNSET, &t));
    EXPECT_EQ(t.track_fg, SAP_YELLOW);
    EXPECT_EQ(t.track_bg, SAP_YELLOW);
    EXPECT_EQ(t.track_pattern, *sap_theme_gem_pattern(5));
}

/* ----- GEM's VDI colours. */

TEST(SapphireThemeVdiColour, SpotChecks)
{
    EXPECT_EQ(sap_theme_vdi_colour(0), SAP_WHITE);
    EXPECT_EQ(sap_theme_vdi_colour(1), SAP_BLACK);
    EXPECT_EQ(sap_theme_vdi_colour(8), SAP_LIGHT_GRAY);
    EXPECT_EQ(sap_theme_vdi_colour(9), SAP_DARK_GRAY);
    EXPECT_EQ(sap_theme_vdi_colour(10), SAP_RED);
    EXPECT_EQ(sap_theme_vdi_colour(15), SAP_MAGENTA);
}

TEST(SapphireThemeVdiColour, BrownSlotIsOlive)
{
    /* GEM's VGA palette carries its "brown" slot as olive, measured from OpenGEM on VGA. */
    EXPECT_EQ(sap_theme_vdi_colour(14), (sap_colour{0xAA, 0xAA, 0x00, 0xFF}));
}

TEST(SapphireThemeVdiColour, IndicesWrap)
{
    EXPECT_EQ(sap_theme_vdi_colour(16), sap_theme_vdi_colour(0));
    EXPECT_EQ(sap_theme_vdi_colour(17), sap_theme_vdi_colour(1));
    EXPECT_EQ(sap_theme_vdi_colour(-1), sap_theme_vdi_colour(15));
}

/* ----- GEM's dither patterns. */

TEST(SapphireThemeGemPattern, DensityFourIsHalfAndEightIsSolid)
{
    EXPECT_EQ(*sap_theme_gem_pattern(4), sap_half);
    EXPECT_EQ(*sap_theme_gem_pattern(8), sap_solid);
}

TEST(SapphireThemeGemPattern, StylesClamp)
{
    EXPECT_EQ(*sap_theme_gem_pattern(0), *sap_theme_gem_pattern(1));
    EXPECT_EQ(*sap_theme_gem_pattern(-3), *sap_theme_gem_pattern(1));
    EXPECT_EQ(*sap_theme_gem_pattern(9), *sap_theme_gem_pattern(8));
    EXPECT_EQ(*sap_theme_gem_pattern(100), *sap_theme_gem_pattern(8));
}

TEST(SapphireThemeGemPattern, DensitiesDiffer)
{
    for(int a = 1; a <= 8; a++)
        for(int b = a + 1; b <= 8; b++)
            EXPECT_FALSE(*sap_theme_gem_pattern(a) == *sap_theme_gem_pattern(b)) << a << " vs " << b;
}

/* ----- SAPPHIRE.INI. */

/** Feeds formatted INI text back through sap_theme_ini_pair, line by line. */
static void parse_ini(sap_theme *theme, const char *text)
{
    char buf[SAP_THEME_INI_MAX];

    snprintf(buf, sizeof(buf), "%s", text);

    char *save = nullptr;

    for(char *line = strtok_r(buf, "\r\n", &save); line; line = strtok_r(nullptr, "\r\n", &save))
    {
        char *eq = strchr(line, '=');

        ASSERT_NE(eq, nullptr) << "line " << line;
        *eq = 0;
        sap_theme_ini_pair(theme, line, eq + 1);
    }
}

TEST(SapphireThemeIni, PresetByName)
{
    sap_theme t = sap_theme_default();
    sap_theme want;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_FREEGEM, &want));
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme", "FreeGEM"), SAP_THEME_INI_PRESET);
    expect_same_theme(t, want);
}

TEST(SapphireThemeIni, KeysAndValuesAreCaseInsensitive)
{
    sap_theme t = sap_theme_default();
    sap_theme want;

    ASSERT_TRUE(sap_theme_preset(SAP_THEME_PRESET_SUNSET, &want));
    EXPECT_EQ(sap_theme_ini_pair(&t, "theme", "sunset"), SAP_THEME_INI_PRESET);
    expect_same_theme(t, want);
    EXPECT_EQ(sap_theme_ini_pair(&t, "THEME.TEXT", "ff0000"), SAP_THEME_INI_FIELD);
    EXPECT_EQ(t.text, (sap_colour{0xFF, 0x00, 0x00, 0xFF}));
}

TEST(SapphireThemeIni, CustomLeavesTheThemeAlone)
{
    sap_theme t = sap_theme_default();
    sap_theme want = t;

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme", "Custom"), SAP_THEME_INI_CUSTOM);
    expect_same_theme(t, want);
}

TEST(SapphireThemeIni, UnknownPresetNameIsAnError)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme", "NoSuchTheme"), SAP_THEME_INI_ERROR);
}

TEST(SapphireThemeIni, ScalarField)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Mnemonic", "  12aB34"), SAP_THEME_INI_FIELD);
    EXPECT_EQ(t.mnemonic, (sap_colour{0x12, 0xAB, 0x34, 0xFF}));
}

TEST(SapphireThemeIni, PartFieldWithGemDensity)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Desktop", "AAAA00,AAAAAA,4"), SAP_THEME_INI_FIELD);
    EXPECT_EQ(t.desktop_fg, (sap_colour{0xAA, 0xAA, 0x00, 0xFF}));
    EXPECT_EQ(t.desktop_bg, SAP_LIGHT_GRAY);
    EXPECT_EQ(t.desktop_pattern, sap_half);
}

TEST(SapphireThemeIni, PartFieldWithRawPattern)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Title", "FF0000,00FF00,AA77AADDAA77AADD"), SAP_THEME_INI_FIELD);
    EXPECT_EQ(t.title_fg, (sap_colour{0xFF, 0x00, 0x00, 0xFF}));
    EXPECT_EQ(t.title_bg, (sap_colour{0x00, 0xFF, 0x00, 0xFF}));
    EXPECT_EQ(t.title_pattern, (sap_pattern{{0xAA, 0x77, 0xAA, 0xDD, 0xAA, 0x77, 0xAA, 0xDD}}));
}

TEST(SapphireThemeIni, MalformedValuesAreErrors)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Text", "FF00"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Text", "GG0000"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Text", "FF000000"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Desktop", "AAAA00,AAAAAA"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Desktop", "AAAA00,AAAAAA,9"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Desktop", "AAAA00,AAAAAA,XYZ"), SAP_THEME_INI_ERROR);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Desktop", "AAAA00,AAA,4"), SAP_THEME_INI_ERROR);
}

TEST(SapphireThemeIni, UnrelatedAndUnknownKeysAreIgnored)
{
    sap_theme t = sap_theme_default();

    EXPECT_EQ(sap_theme_ini_pair(&t, "Directory", "C:\\DOS64\\SAPPHIRE"), SAP_THEME_INI_IGNORED);
    EXPECT_EQ(sap_theme_ini_pair(&t, "Scale", "2"), SAP_THEME_INI_IGNORED);
    EXPECT_EQ(sap_theme_ini_pair(&t, "ThemeX", "1"), SAP_THEME_INI_IGNORED);
    /* An unknown Theme.* key is skipped, so a newer SAPPHIRE's keys do not break an older one. */
    EXPECT_EQ(sap_theme_ini_pair(&t, "Theme.Font", "8"), SAP_THEME_INI_IGNORED);
}

TEST(SapphireThemeIni, PresetMatch)
{
    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        sap_theme t;

        ASSERT_TRUE(sap_theme_preset(i, &t));
        /* ViewMAX and DR DOS's Color are the same scheme, so either matches the first, ViewMAX. */
        int want = i == SAP_THEME_PRESET_COLOR ? SAP_THEME_PRESET_VIEWMAX : i;
        EXPECT_EQ(sap_theme_preset_match(&t), want) << "index " << i;
    }

    sap_theme custom = sap_theme_default();
    custom.text = (sap_colour){0x12, 0x34, 0x56, 0xFF};
    EXPECT_EQ(sap_theme_preset_match(&custom), -1);
}

TEST(SapphireThemeIni, FormatPresetIsOneLine)
{
    char buf[SAP_THEME_INI_MAX];

    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        sap_theme t;
        char      want[64];

        ASSERT_TRUE(sap_theme_preset(i, &t));
        /* ViewMAX and DR DOS's Color are the same scheme, so both are written as ViewMAX. */
        const char *name = i == SAP_THEME_PRESET_COLOR ? "ViewMAX" : sap_theme_preset_name(i);
        snprintf(want, sizeof(want), "Theme=%s\r\n", name);
        size_t n = sap_theme_ini_format(&t, buf, sizeof(buf));
        EXPECT_STREQ(buf, want) << "index " << i;
        EXPECT_EQ(n, std::strlen(want)) << "index " << i;
    }
}

TEST(SapphireThemeIni, FormatCustomListsEveryField)
{
    sap_theme t = sap_theme_default();
    char      buf[SAP_THEME_INI_MAX];

    t.text = (sap_colour){0x12, 0x34, 0x56, 0xFF};
    /* A pattern that is none of GEM's, so it is written as sixteen hex digits. */
    t.track_pattern = (sap_pattern){{0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0}};

    size_t n = sap_theme_ini_format(&t, buf, sizeof(buf));

    EXPECT_EQ(n, std::strlen(buf));
    EXPECT_EQ(std::strncmp(buf, "Theme=Custom\r\n", 14), 0);
    EXPECT_NE(std::strstr(buf, "Theme.Text=123456\r\n"), nullptr);
    EXPECT_NE(std::strstr(buf, "Theme.Track="), nullptr);
    EXPECT_NE(std::strstr(buf, "123456789ABCDEF0"), nullptr);
}

TEST(SapphireThemeIni, RoundTripCustom)
{
    sap_theme t = sap_theme_default();
    char      buf[SAP_THEME_INI_MAX];

    t.text          = (sap_colour){0x12, 0x34, 0x56, 0xFF};
    t.desktop_fg    = (sap_colour){0xAA, 0xAA, 0x00, 0xFF};
    t.track_pattern = (sap_pattern){{0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0}};

    sap_theme_ini_format(&t, buf, sizeof(buf));

    sap_theme back = sap_theme_default();
    parse_ini(&back, buf);
    expect_same_theme(back, t);
}

TEST(SapphireThemeIni, RoundTripEveryPreset)
{
    char buf[SAP_THEME_INI_MAX];

    for(int i = 0; i < sap_theme_preset_count(); i++)
    {
        sap_theme t, back = sap_theme_default();

        ASSERT_TRUE(sap_theme_preset(i, &t));
        sap_theme_ini_format(&t, buf, sizeof(buf));
        parse_ini(&back, buf);
        expect_same_theme(back, t);
    }
}

TEST(SapphireThemeIni, FormatTruncatesButReportsTheFullLength)
{
    sap_theme t = sap_theme_default();
    char      small[12];
    char      full[SAP_THEME_INI_MAX];

    t.text = (sap_colour){0x12, 0x34, 0x56, 0xFF};

    size_t want = sap_theme_ini_format(&t, full, sizeof(full));
    size_t n    = sap_theme_ini_format(&t, small, sizeof(small));

    EXPECT_EQ(n, want);
    EXPECT_LT(std::strlen(small), sizeof(small));
    EXPECT_EQ(std::strncmp(small, full, sizeof(small) - 1), 0);
}

} // namespace
