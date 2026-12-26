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
 * @brief Unit tests for MAXVIEW's system theme (D269): ui_theme_from_system()'s mapping of the host's
 *        sap_theme, and the Color Schemes dialog's preset chooser, through the SDK bindings against a
 *        fake host.
 */

#include <cstring>

#include <gtest/gtest.h>

#include <sapphire/control.h>
#include <sapphire/theme.h>

#include "schemes.h"
#include "mvstrings.h"
#include "resource_server.h"

#ifndef MAXVIEW_RES_BIN
#define MAXVIEW_RES_BIN "maxview_res.bin"
#endif

/** Compares two colours, for GoogleTest. Static: the other test files define the same operator for themselves. */
static bool operator==(const sap_colour &a, const sap_colour &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

namespace
{

/* ----- The fake host: the api table entries schemes.c uses, recording what the dialog does. */

const char *g_names[16];
int         g_preset_count = 0;
const char *g_current_name = "Default";

sap_theme g_preset_theme;   ///< What theme_preset writes.
int       g_preset_index = -1;
int       g_preset_calls = 0;

char      g_set_name[32];
sap_theme g_set_theme;
int       g_set_calls = 0;

int g_dialog_script[8];      ///< What dialog_run returns, call by call; the last repeats.
int g_dialog_script_len = 0;
int g_dialog_script_at  = 0;
int g_dialog_pick   = -1;  ///< The selection the fake user makes; -1 leaves it as the dialog set it.
int g_dialog_initial_selected = -2;  ///< The selection the dialog started with.
int g_dialog_calls = 0;
int g_alert_calls = 0;
const char *g_alert_text = nullptr;
bool g_resources_ok = false;

sap_object *g_dialog_tree = nullptr;

extern "C"
{

int theme_preset_count_stub(void *ctx)
{
    (void)ctx;
    return g_preset_count;
}

const char *theme_preset_name_stub(void *ctx, int index)
{
    (void)ctx;
    return index >= 0 && index < g_preset_count ? g_names[index] : nullptr;
}

const char *theme_name_stub(void *ctx)
{
    (void)ctx;
    return g_current_name;
}

bool theme_preset_stub(void *ctx, int index, sap_theme *theme)
{
    (void)ctx;
    g_preset_calls++;
    g_preset_index = index;

    if(index < 0 || index >= g_preset_count) return false;

    *theme = g_preset_theme;
    return true;
}

bool theme_set_stub(void *ctx, const sap_theme *theme, const char *name)
{
    (void)ctx;
    g_set_calls++;
    snprintf(g_set_name, sizeof(g_set_name), "%s", name ? name : "");
    g_set_theme = *theme;
    return true;
}

int dialog_run_stub(void *ctx, sap_object *tree)
{
    (void)ctx;
    g_dialog_calls++;
    g_dialog_tree = tree;

    /* The list is the dialog's first child; its value is the sap_list state. */
    sap_object *list = tree->child;
    sap_list   *ls   = list ? (sap_list *)list->value : nullptr;

    if(ls)
    {
        g_dialog_initial_selected = ls->selected;
        if(g_dialog_pick >= 0) ls->selected = g_dialog_pick;
    }

    int result = g_dialog_script_len ? g_dialog_script[g_dialog_script_at < g_dialog_script_len
                                                            ? g_dialog_script_at
                                                            : g_dialog_script_len - 1]
                                     : 0;
    if(g_dialog_script_at < g_dialog_script_len) g_dialog_script_at++;

    return result;
}

int dialog_alert_stub(void *ctx, int icon, const char *text, const char *buttons, int default_button)
{
    (void)ctx; (void)icon; (void)buttons; (void)default_button;
    g_alert_calls++;
    g_alert_text = text;
    return 0;
}

const void *resource_data_stub(void *ctx, sap_resource_type type, int number, size_t *size)
{
    (void)ctx;
    return test_resource_data((int)type, number, size);
}

const char *resource_string_stub(void *ctx, int table_id, int string_id)
{
    (void)ctx;
    return test_resource_string(table_id, string_id);
}

}  // extern "C"

/** A handle connected to the fake host. */
struct FakeHost
{
    sap_host_api api;
    sap_handle  *h;

    FakeHost()
    {
        std::memset(&api, 0, sizeof(api));
        api.theme_preset_count = theme_preset_count_stub;
        api.theme_preset_name  = theme_preset_name_stub;
        api.theme_name         = theme_name_stub;
        api.theme_preset       = theme_preset_stub;
        api.theme_set          = theme_set_stub;
        api.dialog_run         = dialog_run_stub;
        api.dialog_alert       = dialog_alert_stub;
        api.resource_data      = resource_data_stub;
        api.resource_string    = resource_string_stub;

        h = sap_init(&api);

        /* The real program loads its strings at start-up (main.c); the fake host serves the same compiled
         * resources (resource_server.cpp), so the dialog and its alerts read what maxview.srs says. */
        if(!g_resources_ok) g_resources_ok = test_resources_open(MAXVIEW_RES_BIN);
        mv_strings_load(h);

        g_preset_count = 0;
        g_current_name = "Default";
        std::memset(&g_preset_theme, 0, sizeof(g_preset_theme));
        g_preset_index = -1;
        g_preset_calls = 0;
        g_set_calls    = 0;
        g_set_name[0]   = 0;
        g_dialog_script_len = 0;
        g_dialog_script_at  = 0;
        g_dialog_pick   = -1;
        g_dialog_initial_selected = -2;
        g_dialog_calls = 0;
        g_alert_calls  = 0;
        g_alert_text   = nullptr;
        g_dialog_tree  = nullptr;
    }

    ~FakeHost() { sap_exit(h); }
};

/* ----- The mapping. */

TEST(MaxviewTheme, FromSystemMapsEveryField)
{
    sap_theme sys;
    std::memset(&sys, 0, sizeof(sys));

    sys.text      = {1, 2, 3, 0xFF};
    sys.paper     = {4, 5, 6, 0xFF};
    sys.mnemonic  = {7, 8, 9, 0xFF};
    sys.highlight = {10, 11, 12, 0xFF};
    sys.shadow    = {13, 14, 15, 0xFF};

    sap_pattern *patterns[] = {&sys.desktop_pattern, &sys.face_pattern, &sys.title_pattern,
                               &sys.inactive_pattern, &sys.info_pattern, &sys.track_pattern};
    for(int p = 0; p < 6; p++)
        for(int i = 0; i < 8; i++)
            patterns[p]->rows[i] = (uint8_t)(p * 8 + i + 1);

    sys.desktop_fg = {20, 0, 0, 0xFF}; sys.desktop_bg = {21, 0, 0, 0xFF};
    sys.face_fg    = {22, 0, 0, 0xFF}; sys.face_bg    = {23, 0, 0, 0xFF};
    sys.title_fg   = {24, 0, 0, 0xFF}; sys.title_bg   = {25, 0, 0, 0xFF};
    sys.inactive_fg = {26, 0, 0, 0xFF}; sys.inactive_bg = {27, 0, 0, 0xFF};
    sys.info_fg    = {28, 0, 0, 0xFF}; sys.info_bg    = {29, 0, 0, 0xFF};
    sys.track_fg   = {30, 0, 0, 0xFF}; sys.track_bg   = {31, 0, 0, 0xFF};

    ui_theme t = ui_theme_from_system(&sys);

    EXPECT_EQ(t.text, sys.text);
    EXPECT_EQ(t.paper, sys.paper);
    EXPECT_EQ(t.mnemonic, sys.mnemonic);
    EXPECT_EQ(t.highlight, sys.highlight);
    EXPECT_EQ(t.shadow, sys.shadow);

    EXPECT_EQ(t.desktop.foreground, sys.desktop_fg);
    EXPECT_EQ(t.desktop.background, sys.desktop_bg);
    EXPECT_EQ(std::memcmp(t.desktop.pattern.rows, sys.desktop_pattern.rows, 8), 0);
    EXPECT_EQ(t.face.foreground, sys.face_fg);
    EXPECT_EQ(t.face.background, sys.face_bg);
    EXPECT_EQ(std::memcmp(t.face.pattern.rows, sys.face_pattern.rows, 8), 0);
    EXPECT_EQ(t.title.foreground, sys.title_fg);
    EXPECT_EQ(t.title.background, sys.title_bg);
    EXPECT_EQ(std::memcmp(t.title.pattern.rows, sys.title_pattern.rows, 8), 0);
    EXPECT_EQ(t.inactive.foreground, sys.inactive_fg);
    EXPECT_EQ(t.inactive.background, sys.inactive_bg);
    EXPECT_EQ(std::memcmp(t.inactive.pattern.rows, sys.inactive_pattern.rows, 8), 0);
    EXPECT_EQ(t.info.foreground, sys.info_fg);
    EXPECT_EQ(t.info.background, sys.info_bg);
    EXPECT_EQ(std::memcmp(t.info.pattern.rows, sys.info_pattern.rows, 8), 0);
    EXPECT_EQ(t.track.foreground, sys.track_fg);
    EXPECT_EQ(t.track.background, sys.track_bg);
    EXPECT_EQ(std::memcmp(t.track.pattern.rows, sys.track_pattern.rows, 8), 0);
}

TEST(MaxviewTheme, DialogTitleDerivesFromTextAndPaper)
{
    sap_theme sys;
    std::memset(&sys, 0, sizeof(sys));

    sys.text  = {1, 2, 3, 0xFF};
    sys.paper = {4, 5, 6, 0xFF};

    ui_theme t = ui_theme_from_system(&sys);

    /* GEM's lightest dither, density 1, in the text colour on the paper colour: what ViewMAX's Color
     *  scheme — the default theme — had for dialog title bars. */
    const uint8_t lightest[8] = {0x44, 0x00, 0x11, 0x00, 0x44, 0x00, 0x11, 0x00};
    EXPECT_EQ(std::memcmp(t.dialog_title.pattern.rows, lightest, 8), 0);
    EXPECT_EQ(t.dialog_title.foreground, sys.text);
    EXPECT_EQ(t.dialog_title.background, sys.paper);
}

/* ----- The Color Schemes dialog. */

TEST(MaxviewTheme, DialogListsThePresetsAndPreselectsTheCurrent)
{
    FakeHost host;
    ASSERT_TRUE(g_resources_ok);

    g_names[0] = "Default";
    g_names[1] = "FreeGEM";
    g_names[2] = "Sunset";
    g_preset_count = 3;
    g_current_name = "FreeGEM";

    g_dialog_script[0] = 0;  // Cancel: nothing is set.
    g_dialog_script_len = 1;

    EXPECT_FALSE(schemes_dialog(host.h));
    EXPECT_EQ(g_dialog_calls, 1);
    EXPECT_EQ(g_set_calls, 0);

    /* The dialog's tree: a box titled Color Schemes, its first child the list of the preset names. */
    ASSERT_NE(g_dialog_tree, nullptr);
    EXPECT_STREQ(g_dialog_tree->text, "Color Schemes");
    ASSERT_NE(g_dialog_tree->child, nullptr);
    EXPECT_STREQ(g_dialog_tree->child->text, "Default\nFreeGEM\nSunset");

    /* The current theme's preset is preselected. */
    EXPECT_EQ(g_dialog_initial_selected, 1);
}

TEST(MaxviewTheme, DialogOkSetsTheSystemTheme)
{
    FakeHost host;
    ASSERT_TRUE(g_resources_ok);

    g_names[0] = "Default";
    g_names[1] = "FreeGEM";
    g_names[2] = "Sunset";
    g_preset_count = 3;
    g_current_name = "Default";

    g_preset_theme.text = {9, 9, 9, 0xFF};
    g_dialog_script[0]  = 1;  // OK.
    g_dialog_script_len = 1;
    g_dialog_pick       = 2;  // The user picks Sunset.

    EXPECT_TRUE(schemes_dialog(host.h));

    EXPECT_EQ(g_preset_calls, 1);
    EXPECT_EQ(g_preset_index, 2);
    EXPECT_EQ(g_set_calls, 1);
    EXPECT_STREQ(g_set_name, "Sunset");
    EXPECT_EQ(g_set_theme.text, (sap_colour{9, 9, 9, 0xFF}));
}

TEST(MaxviewTheme, DialogOkWithNoSelectionSetsNothing)
{
    FakeHost host;
    ASSERT_TRUE(g_resources_ok);

    g_names[0] = "Default";
    g_preset_count = 1;
    g_current_name = "Custom";  // A custom theme matches no preset.

    g_dialog_script[0] = 1;  // OK, but the user picks nothing.
    g_dialog_script_len = 1;
    g_dialog_pick   = -1;

    EXPECT_FALSE(schemes_dialog(host.h));
    EXPECT_EQ(g_dialog_initial_selected, -1);
    EXPECT_EQ(g_set_calls, 0);
}

TEST(MaxviewTheme, DialogCancelSetsNothing)
{
    FakeHost host;
    ASSERT_TRUE(g_resources_ok);

    g_names[0] = "Default";
    g_preset_count = 1;

    g_dialog_script[0] = 0;  // Cancel.
    g_dialog_script_len = 1;
    g_dialog_pick   = 0;

    EXPECT_FALSE(schemes_dialog(host.h));
    EXPECT_EQ(g_preset_calls, 0);
    EXPECT_EQ(g_set_calls, 0);
}

TEST(MaxviewTheme, DialogHelpShowsTheAlertAndReturnsToTheDialog)
{
    FakeHost host;
    ASSERT_TRUE(g_resources_ok);

    g_names[0] = "Default";
    g_preset_count = 1;

    g_dialog_script[0] = 2;  // The ? button: help.
    g_dialog_script[1] = 0;  // Then Cancel.
    g_dialog_script_len = 2;

    EXPECT_FALSE(schemes_dialog(host.h));
    EXPECT_EQ(g_dialog_calls, 2);
    EXPECT_EQ(g_alert_calls, 1);

    /* The alert's text is STRINGTABLE 1's entry, served by the fake host from the compiled resources. */
    ASSERT_NE(g_alert_text, nullptr);
    EXPECT_STREQ(g_alert_text, "Chooses the system theme - one for the\n"
                               "whole of DOS64, used by every Sapphire\n"
                               "program - from the built-in presets.\n"
                               "OK sets it for every program and keeps\n"
                               "it in SAPPHIRE.INI. CONFIGURE's theme\n"
                               "pages edit a custom theme's colours.");
    EXPECT_EQ(g_set_calls, 0);
}

}  // namespace
