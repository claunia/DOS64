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
 * start-up logo (D271), the graphics mode, the firmware's runtime services, the EDID dump and the USB disks' quirks
 * (D346).
 *
 * LOADER.INI's settings may sit under any section; a setting at its default has no line. Where the log goes decides
 * whether the Serial ports category offers COM1.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>
#include <usb/storage_quirks.h>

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

enum
{
    LOGO_DOS64,  ///< C:\LOGO.SYS, the default.
    LOGO_NONE,
    LOGO_OTHER,
};

static struct
{
    unsigned log, was_log;
    char    *modes[MODES];  ///< "keep", then sizes as WIDTHxHEIGHT.
    char     labels[MODES][64];
    unsigned mode_count;
    int      mode, was_mode;
    unsigned runtime, was_runtime;  ///< 0 on, 1 off.
    unsigned edid, was_edid;        ///< 0 no, 1 dump.
    unsigned logo, was_logo;        ///< LOGO_*.
    char     picture[128];          ///< LOGO_OTHER's file, as C:\PATH.
    char     was_picture[128];
    char     now[32];      ///< The mode in use, as the kernel has it.
    char     quirks[256];  ///< usb-storage.quirks=, as written; empty for none.
    char     was_quirks[256];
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

    // logo= is a file on C:, the drive DOS64 starts from, or off; without it, C:\LOGO.SYS.
    char picture[128];

    snprintf(c.picture, sizeof(c.picture), "C:\\LOGO.SYS");

    if(config_ini_value(ini, NULL, "logo", picture, sizeof(picture)))
    {
        const char *path = picture[0] && picture[1] == ':' ? picture + 2 : picture;

        if(!dos64_stricmp(picture, "off"))
            c.logo = LOGO_NONE;
        else if(dos64_stricmp(path, "\\LOGO.SYS"))
        {
            c.logo = LOGO_OTHER;
            snprintf(c.picture, sizeof(c.picture), "C:%s", path);
        }
    }

    // The framebuffer's own mode is the one the loader chose.
    for(int64_t m = dos64_video_next_mode(-1); m >= 0; m = dos64_video_next_mode(m))
    {
        dos64_video_mode info;

        if(dos64_video_mode_info((unsigned)m, &info) >= 0 && info.graphics && info.native)
            snprintf(c.now, sizeof(c.now), "%ux%u", info.width, info.height);
    }

    config_ini_value(ini, NULL, "usb-storage.quirks", c.quirks, sizeof(c.quirks));

    c.was_log     = c.log;
    c.was_mode    = c.mode;
    c.was_runtime = c.runtime;
    c.was_edid    = c.edid;
    c.was_logo    = c.logo;
    snprintf(c.was_picture, sizeof(c.was_picture), "%s", c.picture);
    snprintf(c.was_quirks, sizeof(c.was_quirks), "%s", c.quirks);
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

static int logo_page(bool first)
{
    static const char *const choices[] = {"&DOS64's, C:\\LOGO.SYS (the default)", "&No logo: logo=off",
                                          "&Another picture, chosen next"};

    return configure_choice_page(
        "Start-up logo",
        "While DOS64 starts, a logo covers the screen until the first prompt, a program that needs the screen, or "
        "Esc, which shows what was written behind it. It is a BMP picture on C:, the drive DOS64 starts from: "
        "DOS64's own, C:\\LOGO.SYS, unless another is chosen. With the start-up log on the screen there is no logo. "
        "LOADER.INI's logo= keeps it.",
        "The logo:", choices, 3, &c.logo, first);
}

static bool other_logo(void) { return c.logo == LOGO_OTHER; }

/** A picture on C:, the drive DOS64 starts from, which is there. */
static bool valid_picture(const char *value, char *why, size_t why_size)
{
    const char *path = value[0] && value[1] == ':' ? value + 2 : value;
    char        here[160];

    if((value[1] == ':' && (value[0] | 0x20) != 'c') || path[0] != '\\')
    {
        snprintf(why, why_size, "Type the picture's whole path on C:, such as C:\\PICTURES\\LOGO.BMP.");
        return false;
    }

    // C: is the drive DOS64 started from, whichever letter it has now.
    snprintf(here, sizeof(here), "%c:%s", configure.boot, path);

    if(dos64_get_attributes(here) < 0)
    {
        snprintf(why, why_size, "%s is not there.", here);
        return false;
    }

    return true;
}

static int picture_page(bool first)
{
    return configure_field_page(
        "Start-up logo's picture",
        "The picture covering the screen while DOS64 starts: a BMP file, not compressed, of 1, 4, 8, 24 or 32 bits a "
        "pixel, up to 4096 pixels each way, which most paint programs write. It is shown centred on black, made "
        "smaller when it is wider than two thirds of the screen or taller than half of it. It has to be on C:, the "
        "drive DOS64 starts from.",
        "The picture:", c.picture, sizeof(c.picture), valid_picture, first);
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

/** USB disks' quirks the kernel reads: each device right, as many as it takes. */
static bool valid_quirks(const char *value, char *why, size_t why_size)
{
    usb_quirk_user entries[USB_QUIRK_USER_MAX];
    char           error[72];  // The message's one line on the screen.

    usb_quirk_parse(value, entries, USB_QUIRK_USER_MAX, error, sizeof(error));

    if(!error[0]) return true;

    // What the kernel would log, as a sentence.
    error[0] = (char)(error[0] >= 'a' && error[0] <= 'z' ? error[0] - 'a' + 'A' : error[0]);
    snprintf(why, why_size, "%s", error);
    return false;
}

static int quirks_page(bool first)
{
    return configure_field_page(
        "USB disks' quirks",
        "Some USB disks, flash drives and card readers do not follow the standards. DOS64 knows several hundred of "
        "them and drives each as it needs; another one can be given its quirks here, as Linux's usb-storage.quirks= "
        "gives them: VID:PID:QUIRKS, the maker's and model's numbers in hexadecimal, as SYSINFO shows them, and "
        "Linux's letters (u: no UAS, c: a sector too many, s: one unit...) or DOS64's names, such as SLOW, joined "
        "by +. They take the place of those DOS64 knows for the device; with a + first they are added to them. "
        "HELP LOADER.INI lists them. Empty for none.",
        "The quirks:", c.quirks, sizeof(c.quirks), valid_quirks, first);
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

    if(c.logo != c.was_logo || (c.logo == LOGO_OTHER && dos64_stricmp(c.picture, c.was_picture)))
    {
        char picture[sizeof(c.picture) + 2];

        // Always on C:, the only drive the loader knows; DOS64's own, C:\LOGO.SYS, is the default, which needs no line.
        snprintf(picture, sizeof(picture), "C:%s", c.picture[1] == ':' ? c.picture + 2 : c.picture);

        bool other = c.logo == LOGO_OTHER && dos64_stricmp(picture, "C:\\LOGO.SYS");

        put("logo", c.logo == LOGO_NONE ? "off" : other ? picture : NULL);
    }

    if(strcmp(c.quirks, c.was_quirks)) put("usb-storage.quirks", c.quirks[0] ? c.quirks : NULL);
}

static const configure_page pages[] = {
    {               "Start-up log",     log_page,       NULL},
    {              "Start-up logo",    logo_page,       NULL},
    {    "Start-up logo's picture", picture_page, other_logo},
    {              "Graphics mode",    mode_page,       NULL},
    {"Firmware's runtime services", runtime_page,       NULL},
    {             "Display's EDID",    edid_page,       NULL},
    {          "USB disks' quirks",  quirks_page,       NULL},
};

const configure_subject configure_loader = {"Loader", read, apply, pages, sizeof(pages) / sizeof(pages[0])};