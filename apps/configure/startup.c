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
 * @file startup.c
 * @brief CONFIGURE's Start-up category, the last: MIXER /LOAD, when a sound card's driver is chosen, JOYSTICK /LOAD,
 * and Sapphire at the end of AUTOEXEC.BAT.
 *
 * Sapphire stays until it is left, so it must be AUTOEXEC.BAT's last line: the lines after it would wait for it. The
 * category comes last so that it applies last, after every other category has added its lines.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

#include "configure.h"

static struct
{
    unsigned mixer, was_mixer;
    unsigned joystick, was_joystick;
    unsigned sapphire, was_sapphire;
} c;

static void read(void)
{
    c.mixer = config_find_command_for(configure_original(FILE_AUTOEXEC), "MIXER", "/LOAD") >= 0;

    // A legacy MAXVIEW line counts too: MAXVIEW.EXE starts SAPPHIRE with MAXVIEW.APP.
    c.sapphire = config_find_command(configure_original(FILE_AUTOEXEC), "SAPPHIRE") >= 0 ||
                 config_find_command(configure_original(FILE_AUTOEXEC), "MAXVIEW") >= 0;

    c.joystick     = config_find_command_for(configure_original(FILE_AUTOEXEC), "JOYSTICK", "/LOAD") >= 0;
    c.was_joystick = c.joystick;

    c.was_mixer    = c.mixer;
    c.was_sapphire = c.sapphire;
}

static int mixer_page(bool first)
{
    static const char *const choices[] = {"&No: every card starts at a volume of 80",
                                          "&Yes: MIXER /LOAD in AUTOEXEC.BAT"};

    return configure_choice_page(
        "Sound volumes",
        "DOS64 starts every sound card at a volume of 80 of 100, playing and recording on its first devices. MIXER "
        "sets the volumes and the devices, and F2 saves them in \\DOS64\\MIXER.INI; MIXER /LOAD, run at each start, "
        "sets them again from there, matching cards by name.",
        "Set the saved volumes at start-up:", choices, 2, &c.mixer, first);
}

static int joystick_page(bool first)
{
    static const char *const choices[] = {"&No: each device's driver calibrates it",
                                          "&Yes: JOYSTICK /LOAD in AUTOEXEC.BAT"};

    return configure_choice_page(
        "Joystick calibrations",
        "JOYSTICK calibrates a joystick or a gamepad: where each stick rests and how far it goes. DOS64 keeps the "
        "calibration until it restarts, and JOYSTICK keeps it in \\DOS64\\JOYSTICK.INI; JOYSTICK /LOAD, run at each "
        "start, sets it again from there, for every device of the same vendor and product.",
        "Set the saved calibrations at start-up:", choices, 2, &c.joystick, first);
}

static int sapphire_page(bool first)
{
    static const char *const choices[] = {"&No: the command prompt", "&Yes: SAPPHIRE at the end of AUTOEXEC.BAT"};

    return configure_choice_page(
        "Sapphire at start-up",
        "Sapphire is DOS64's graphical environment, after DR DOS 6's ViewMAX: SAPPHIRE starts it, with MAXVIEW's "
        "desktop of the drives, folders and files, which runs programs with the keyboard or the mouse. Started at "
        "the end of AUTOEXEC.BAT, it is what DOS64 shows once it has started; File's Exit to DOS goes to the "
        "command prompt. It needs a VGA display.",
        "Start Sapphire at start-up:", choices, 2, &c.sapphire, first);
}

static void apply(void)
{
    config_text *autoexec = configure_text(FILE_AUTOEXEC);

    if(c.mixer != c.was_mixer)
    {
        if(c.mixer)
            config_set_command_for(autoexec, "MIXER", "/LOAD", "MIXER /LOAD");
        else
            config_remove_command_for(autoexec, "MIXER", "/LOAD");
    }

    if(c.joystick != c.was_joystick)
    {
        if(c.joystick)
            config_set_command_for(autoexec, "JOYSTICK", "/LOAD", "JOYSTICK /LOAD");
        else
            config_remove_command_for(autoexec, "JOYSTICK", "/LOAD");
    }

    // Sapphire goes last, after what the other categories added; a line of its own as the user wrote it is kept.
    long line = config_find_command(autoexec, "SAPPHIRE");

    if(line < 0) line = config_find_command(autoexec, "MAXVIEW");

    if(!c.sapphire)
    {
        if(c.was_sapphire)
        {
            config_remove_command(autoexec, "SAPPHIRE");
            config_remove_command(autoexec, "MAXVIEW");
        }

        return;
    }

    if(line >= 0 && (size_t)line == autoexec->count - 1) return;

    char kept[200] = "SAPPHIRE";

    if(line >= 0)
    {
        snprintf(kept, sizeof(kept), "%s", autoexec->lines[line]);
        config_text_remove(autoexec, (size_t)line, (size_t)line + 1);
    }

    config_text_append(autoexec, kept);
}

static const configure_page pages[] = {
    {        "Sound volumes",    mixer_page, configure_sound},
    {"Joystick calibrations", joystick_page,            NULL},
    { "Sapphire at start-up", sapphire_page,            NULL},
};

const configure_subject configure_startup = {"Start-up", read, apply, pages, sizeof(pages) / sizeof(pages[0])};