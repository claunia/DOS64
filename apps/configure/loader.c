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
 * @file loader.c
 * @brief CONFIGURE's Loader category: LOADER.INI's settings, where the loader is (D262): where the log goes, the
 * graphics mode, the firmware's runtime services and the EDID dump.
 *
 * LOADER.INI's settings may sit under any section; a setting at its default has no line. Where the log goes decides
 * whether the Serial ports category offers COM1.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include "configure.h"

#define MODES 24

enum
{
    LOG_SERIAL,  ///< The default.
    LOG_SCREEN,
    LOG_BOTH,
    LOG_NONE,
};

static const char *const log_values[] = {"serial", "screen", "both", "none"};

static struct
{
    unsigned log, was_log;
    char    *modes[MODES];  ///< "keep", then sizes as WIDTHxHEIGHT.
    char     labels[MODES][64];
    unsigned mode_count;
    int      mode, was_mode;
    unsigned runtime, was_runtime;  ///< 0 on, 1 off.
    unsigned edid, was_edid;        ///< 0 no, 1 dump.
    char     now[32];               ///< The mode in use, as the kernel has it.
} c;

bool configure_log_serial(void) { return c.log == LOG_SERIAL || c.log == LOG_BOTH; }

static void add_mode(const char *size)
{
    for(unsigned i = 1; i < c.mode_count; i++)
        if(!dos64_stricmp(c.labels[i], size)) return;

    if(c.mode_count < MODES) snprintf(c.labels[c.mode_count++], sizeof(c.labels[0]), "%s", size);
}

static void read(void)
{
    const config_text *ini = configure_original(FILE_LOADER);
    char               value[32];

    if(config_ini_value(ini, NULL, "log", value, sizeof(value)))
        for(unsigned i = 0; i < 4; i++)
            if(!dos64_stricmp(value, log_values[i])) c.log = i;

    // The modes most displays take, from 4:3 to 16:9, and the one LOADER.INI names.
    static const char *const sizes[] = {"640x480",   "800x600",   "1024x768",  "1280x720",  "1280x800",
                                        "1280x1024", "1366x768",  "1440x900",  "1600x900",  "1600x1200",
                                        "1680x1050", "1920x1080", "1920x1200", "2560x1440", "3840x2160"};

    snprintf(c.labels[0], sizeof(c.labels[0]), "Keep the firmware's mode (the default)");
    c.mode_count = 1;

    for(size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) add_mode(sizes[i]);

    if(config_ini_value(ini, NULL, "resolution", value, sizeof(value)) && dos64_stricmp(value, "keep"))
    {
        add_mode(value);

        for(unsigned i = 1; i < c.mode_count; i++)
            if(!dos64_stricmp(c.labels[i], value)) c.mode = (int)i;
    }

    for(unsigned i = 0; i < c.mode_count; i++) c.modes[i] = c.labels[i];

    c.runtime = config_ini_value(ini, NULL, "runtime", value, sizeof(value)) && !dos64_stricmp(value, "off");
    c.edid    = config_ini_value(ini, NULL, "edid", value, sizeof(value)) && !dos64_stricmp(value, "dump");

    // The framebuffer's own mode is the one the loader chose.
    for(int64_t m = dos64_video_next_mode(-1); m >= 0; m = dos64_video_next_mode(m))
    {
        dos64_video_mode info;

        if(dos64_video_mode_info((unsigned)m, &info) >= 0 && info.graphics && info.native)
            snprintf(c.now, sizeof(c.now), "%ux%u", info.width, info.height);
    }

    c.was_log     = c.log;
    c.was_mode    = c.mode;
    c.was_runtime = c.runtime;
    c.was_edid    = c.edid;
}

static int log_page(bool first)
{
    static const char *const choices[] = {"The &serial port, COM1 (the default)",
                                          "The s&creen: COM1 is left to programs",
                                          "&Both the serial port and the screen", "&Nowhere: COM1 is left to programs"};

    return configure_choice_page(
        "Start-up log",
        "The loader and the kernel log every step of start-up, for finding what went wrong. COM1 receives it unless "
        "told otherwise, and the debug monitor waits there for commands; but most computers have no serial port "
        "now. On the screen the log shows while DOS64 starts, with squares counting the steps after the firmware is "
        "left. COM1 is free for programs when the log is not there. LOADER.INI's log= keeps it.",
        "The log goes to:", choices, 4, &c.log, first);
}

static int mode_page(bool first)
{
    char explanation[600];

    snprintf(explanation, sizeof(explanation),
             "The graphics mode DOS64 runs in, which cannot change once it has started: the text modes are drawn in "
             "it, scaled. The firmware's own mode, usually the display's native one, is kept unless a size is chosen; "
             "the loader then takes the mode closest to it. A mode the display does not take can leave it blank: "
             "delete LOADER.INI's resolution= from another system then. The mode now is %s.",
             c.now[0] ? c.now : "not known");

    return configure_list_page("Graphics mode", explanation, "The mode:", c.modes, c.mode_count, &c.mode, first);
}

static int runtime_page(bool first)
{
    static const char *const choices[] = {"&Use them (the default)", "&Leave them alone: runtime=off"};

    return configure_choice_page(
        "Firmware's runtime services",
        "The firmware's runtime services read the clock, keep UEFI variables, such as the boot entries SYS makes, "
        "and turn the computer off. Some firmware breaks when the loader moves them, and the computer stops while "
        "starting. Left alone, the kernel reads the clock itself and turns the computer off through ACPI, and UEFI "
        "variables cannot be read or changed.",
        "The firmware's runtime services:", choices, 2, &c.runtime, first);
}

static int edid_page(bool first)
{
    static const char *const choices[] = {"&No (the default)", "&Yes: edid=dump"};

    return configure_choice_page(
        "Display's EDID",
        "The EDID is the display's description of itself: its maker, size and modes. The loader can write each one "
        "the firmware gives to \\EFI\\DOS64 beside LOADER.INI at each start, for finding why a display shows no "
        "picture.",
        "Write the display's EDIDs:", choices, 2, &c.edid, first);
}

static void put(const char *key, const char *value)
{
    config_text *ini = configure_text(FILE_LOADER);

    if(value)
        config_ini_set(ini, NULL, key, value);
    else
        config_ini_remove(ini, NULL, key);
}

static void apply(void)
{
    if(c.log != c.was_log) put("log", c.log == LOG_SERIAL ? NULL : log_values[c.log]);

    if(c.mode != c.was_mode) put("resolution", c.mode ? c.modes[c.mode] : NULL);

    if(c.runtime != c.was_runtime) put("runtime", c.runtime ? "off" : NULL);

    if(c.edid != c.was_edid) put("edid", c.edid ? "dump" : NULL);
}

static const configure_page pages[] = {
    {               "Start-up log",     log_page, NULL},
    {              "Graphics mode",    mode_page, NULL},
    {"Firmware's runtime services", runtime_page, NULL},
    {             "Display's EDID",    edid_page, NULL},
};

const configure_subject configure_loader = {"Loader", read, apply, pages, sizeof(pages) / sizeof(pages[0])};