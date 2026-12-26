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
 * @file sapphire_tests.cpp
 * @brief Unit tests of CONFIGURE's Sapphire Scale subject (apps/configure/sapphire.c), which make no system call.
 */

#include <cstdlib>
#include <string>

#include <gtest/gtest.h>

extern "C"
{
#include "configure.h"
}

/* The frame's global, which the subject's read and apply use; this test provides it instead of configure.c. */
struct configure configure;

static unsigned    page_choice;
static bool        change_page_choice;
static unsigned    page_count;
static std::string page_custom;

/* The page framework, which the subject references; these tests drive its choice directly. */
extern "C" int configure_choice_page(const char *title, const char *explanation, const char *text,
                                     const char *const *choices, unsigned count, unsigned *chosen, bool first)
{
    (void)title;
    (void)explanation;
    (void)text;
    (void)first;
    page_count  = count;
    page_custom = count > 5 ? choices[5] : "";

    if(change_page_choice)
    {
        *chosen            = page_choice;
        change_page_choice = false;
    }

    return CONFIGURE_NEXT;
}

namespace
{
int scale_read(const std::string &data)
{
    config_text text;

    EXPECT_TRUE(config_text_read(&text, data.data(), data.size()));
    int scale = configure_scale_read(&text);
    config_text_free(&text);
    return scale;
}

std::string written(const std::string &before, int scale)
{
    config_text text;
    size_t      length;

    EXPECT_TRUE(config_text_read(&text, before.data(), before.size()));
    configure_scale_write(&text, scale);

    char       *out = config_text_write(&text, &length);
    std::string after(out, length);

    free(out);
    config_text_free(&text);
    return after;
}

std::string subject_text()
{
    size_t      length;
    char       *out = config_text_write(&configure.files[FILE_SAPPHIRE].text, &length);
    std::string after(out, length);

    free(out);
    return after;
}

void subject_read(const std::string &data)
{
    ASSERT_TRUE(config_text_read(&configure.files[FILE_SAPPHIRE].original, data.data(), data.size()));
    ASSERT_TRUE(config_text_copy(&configure.files[FILE_SAPPHIRE].text, &configure.files[FILE_SAPPHIRE].original));
    configure_sapphire.read();
}

void subject_free()
{
    config_text_free(&configure.files[FILE_SAPPHIRE].original);
    config_text_free(&configure.files[FILE_SAPPHIRE].text);
}
}  // namespace

TEST(ConfigureSapphire, ReadMatchesSapphireKeyRecognition)
{
    const std::string data = "; Scale=9\r\n"
                             "SCALE=8\r\n"
                             "Scale =7\r\n"
                             "Scale=1\r\n"
                             "scale=2\r\n"
                             " Scale=\t3 \t\r\n"
                             "Scale=\r\n"
                             "scale=   \r\n";

    EXPECT_EQ(scale_read(data), 3);
    EXPECT_EQ(scale_read("Scale=1\r\nscale=2junk\r\n"), 2);
    EXPECT_EQ(scale_read("Scale=1\r\nscale=2junk\r\nScale=4\r\n"), 4);
}

TEST(ConfigureSapphire, ReadSeesAKeyInALongLinesNextChunk)
{
    EXPECT_EQ(scale_read(std::string(511, 'x') + "Scale=7\r\n"), 7);
    EXPECT_EQ(scale_read("Scale=1" + std::string(600, 'x') + "\r\n"), 1);
    EXPECT_EQ(scale_read("Scale=1" + std::string(504, 'x') + "Scale=2\r\n"), 2);
    EXPECT_EQ(scale_read("Scale=1" + std::string(504, 'x') + "Scale=\r\n"), 1);
}

TEST(ConfigureSapphire, WriteRemovesEveryRecognizedDuplicateAndKeepsOtherLines)
{
    const std::string before = "Directory=C:\\DOS64\\SAPPHIRE\r\n"
                               "; Scale=9\r\n"
                               "Scale=1\r\n"
                               "scale=2\r\n"
                               "SCALE=3\r\n"
                               "Scale =4\r\n"
                               " Scale=\t\r\n"
                               "Theme=Sunset\r\n";
    const std::string after  = "Directory=C:\\DOS64\\SAPPHIRE\r\n"
                               "; Scale=9\r\n"
                               "SCALE=3\r\n"
                               "Scale =4\r\n"
                               "Theme=Sunset\r\n"
                               "Scale=4\r\n";

    EXPECT_EQ(written(before, 4), after);
}

TEST(ConfigureSapphire, WriteRemovesALongLineWhoseNextChunkIsAKey)
{
    const std::string before = std::string(511, 'x') + "scale=5\r\nTheme=Default\r\n";

    EXPECT_EQ(written(before, 2), "Theme=Default\r\nScale=2\r\n");
}

TEST(ConfigureSapphire, SubjectReadAndApplyLeaveAnUnchangedFileAlone)
{
    const std::string data = "Directory=C:\\DOS64\\SAPPHIRE\r\nScale=2\r\nTheme=Sunset\r\n";

    subject_read(data);
    configure_sapphire.apply();

    EXPECT_EQ(subject_text(), data);
    subject_free();
}

TEST(ConfigureSapphire, PageKeepsTheChangeUntilApplyAndWritesAutomatic)
{
    subject_read("Scale=2\r\nTheme=Sunset\r\n");
    page_choice        = 0;
    change_page_choice = true;

    EXPECT_EQ(configure_sapphire.pages[0].show(false), CONFIGURE_NEXT);
    EXPECT_TRUE(config_text_equal(&configure.files[FILE_SAPPHIRE].original, &configure.files[FILE_SAPPHIRE].text));

    configure_sapphire.apply();
    EXPECT_EQ(subject_text(), "Theme=Sunset\r\nScale=0\r\n");
    subject_free();
}

TEST(ConfigureSapphire, PageOffersAnExistingValueAboveFour)
{
    subject_read("Scale=7\r\n");
    page_count  = 0;
    page_custom = "";

    EXPECT_EQ(configure_sapphire.pages[0].show(false), CONFIGURE_NEXT);
    EXPECT_EQ(page_count, 6u);
    EXPECT_EQ(page_custom, "Current value (7)");

    configure_sapphire.apply();
    EXPECT_EQ(subject_text(), "Scale=7\r\n");
    subject_free();
}