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
 * @file vdm_tests.cpp
 * @brief Tests of the VDM's sound card settings in VDM.INI (apps/mixer/vdm.c).
 */

extern "C"
{
#include "mixer.h"
}

#include <gtest/gtest.h>
#include <cstring>
#include <string>

namespace
{
int find(const char *key)
{
    for(int i = 0; i < VDM_SETTINGS; i++)
        if(!std::strcmp(vdm_settings[i].key, key)) return i;

    return -1;
}

std::string chosen(const vdm_value *values, const char *key)
{
    int i = find(key);

    return values[i].chosen < 0 ? "other:" + std::string(values[i].other)
                                : vdm_settings[i].choices[values[i].chosen].value;
}
}  // namespace

TEST(MixerVdm, FallsBackToDosboxsDefaults)
{
    vdm_value values[VDM_SETTINGS];

    vdm_settings_read("", 0, values);

    EXPECT_EQ(chosen(values, "sbtype"), "sb16");
    EXPECT_EQ(chosen(values, "sbbase"), "220");
    EXPECT_EQ(chosen(values, "irq"), "7");
    EXPECT_EQ(chosen(values, "dma"), "1");
    EXPECT_EQ(chosen(values, "hdma"), "5");
    EXPECT_EQ(chosen(values, "gus"), "off");
    EXPECT_EQ(chosen(values, "gusbase"), "240");
    EXPECT_EQ(chosen(values, "pcspeaker"), "impulse");
    EXPECT_EQ(chosen(values, "model"), "auto");
}

TEST(MixerVdm, ReadsWhatVdmIniSays)
{
    std::string text = "; settings\r\n[sblaster]\r\nsbtype = SBPRO2 ; the old one\r\nsbbase = 0x240\r\n"
                       "[gus]\r\ngus = on\r\ngusirq = 11\r\n[midi]\r\nmididevice = port\r\n";
    vdm_value   values[VDM_SETTINGS];

    vdm_settings_read(text.data(), text.size(), values);

    EXPECT_EQ(chosen(values, "sbtype"), "sbpro2");
    EXPECT_EQ(chosen(values, "sbbase"), "240");
    EXPECT_EQ(chosen(values, "gus"), "on");
    EXPECT_EQ(chosen(values, "gusirq"), "11");
    EXPECT_EQ(chosen(values, "mididevice"), "other:port");  // Kept as it is, though not a choice.
}

TEST(MixerVdm, WritesOnlyWhatChanged)
{
    std::string text = "# VDM.INI\r\n[sblaster]\r\nsbtype = sb16\r\n\r\n[mixer]\r\nnosound = off\r\n";
    vdm_value   values[VDM_SETTINGS];
    char        out[4096];

    vdm_settings_read(text.data(), text.size(), values);
    values[find("sbtype")]  = {3, "", true};  // sb2
    values[find("gusbase")] = {1, "", true};  // 210

    size_t n = vdm_settings_write(text.data(), text.size(), values, out, sizeof(out));

    EXPECT_EQ(std::string(out, n), "# VDM.INI\r\n[sblaster]\r\nsbtype = sb2\r\n\r\n[mixer]\r\nnosound = off\r\n"
                                   "\r\n[gus]\r\ngusbase = 210\r\n");
}

TEST(MixerVdm, WritesAnEmptyFile)
{
    vdm_value values[VDM_SETTINGS];
    char      out[256];

    vdm_settings_read("", 0, values);
    values[find("pcspeaker")] = {2, "", true};

    size_t n = vdm_settings_write("", 0, values, out, sizeof(out));

    EXPECT_EQ(std::string(out, n), "[speaker]\r\npcspeaker = off\r\n");
}