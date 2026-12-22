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
 * @file main.c
 * @brief JOYSTICK.EXE: the joysticks and gamepads DOS64 knows, their axes, hats and buttons as they move, and their
 * calibration (D349).
 *
 *     JOYSTICK [n] [/C | /R] | /LOAD
 *
 * Alone, it lists the devices; with a number, from 1, it shows that device's axes, hats and buttons until a key is
 * pressed. /C calibrates it: the user lets go of everything, then moves each stick and trigger to its ends; /R puts
 * its driver's calibration back. Both keep the result in JOYSTICK.INI, beside JOYSTICK.EXE in \DOS64, which /LOAD sets
 * again at start-up, from AUTOEXEC.BAT. The kernel keeps a calibration for each kind of device, by its vendor and
 * product, until DOS64 restarts, and applies it to every device of the kind.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "joystick.h"

#define BAR       21  ///< Characters of an axis's bar.
#define FRAME_MS  20  ///< Between the screen's refreshes.
#define LINE_SIZE 80

static char ini_path[260];

static void usage(void)
{
    printf("Shows the joysticks and gamepads, as they move, and calibrates them.\n\n"
           "JOYSTICK [n] [/C | /R]\n"
           "JOYSTICK /LOAD\n\n"
           "  n      The joystick or gamepad, from 1, as JOYSTICK alone lists them.\n"
           "  /C     Calibrates it: let go of it, then move each stick and trigger to its\n"
           "         ends. The calibration is kept in JOYSTICK.INI.\n"
           "  /R     Puts its driver's calibration back, and forgets the one kept.\n"
           "  /LOAD  Sets the calibrations JOYSTICK.INI keeps, as AUTOEXEC.BAT does.\n\n"
           "JOYSTICK alone lists the joysticks and gamepads; with n alone, it shows\n"
           "that one's axes, hats and buttons as they move, until a key is pressed.\n");
}

static const char *axis_name(uint8_t kind)
{
    static const char *const names[] = {"?",      "X",      "Y",        "Z",       "Rx",     "Ry",
                                        "Rz",     "Slider", "Dial",     "Wheel",   "Rudder", "Throttle",
                                        "Accel.", "Brake",  "Steering", "L trig.", "R trig."};

    return kind < sizeof(names) / sizeof(names[0]) ? names[kind] : "?";
}

static const char *kind_name(uint8_t kind)
{
    switch(kind)
    {
        case DOS64_JOYSTICK_HID:
            return "USB HID";
        case DOS64_JOYSTICK_XBOX360:
            return "Xbox 360";
        case DOS64_JOYSTICK_XBOXONE:
            return "Xbox One";
        default:
            return "?";
    }
}

static const char *hat_name(uint8_t hat)
{
    static const char *const names[8] = {"up",   "up and right",  "right", "down and right",
                                         "down", "down and left", "left",  "up and left"};

    return hat < 8 ? names[hat] : "centred";
}

static bool get_info(unsigned index, dos64_joystick_info *info)
{
    memset(info, 0, sizeof(*info));
    info->size = sizeof(*info);
    return dos64_joystick_get_info(index, info) >= 0;
}

static bool get_state(unsigned index, dos64_joystick_state *state)
{
    memset(state, 0, sizeof(*state));
    state->size = sizeof(*state);
    return dos64_joystick_get_state(index, state) >= 0;
}

/** Whether a key was pressed, which is read and forgotten. */
static bool key_pressed(void)
{
    if(dos64_console_status() <= 0) return false;

    // A key without a character comes as 0 and its scan code.
    if(dos64_console_read(0) == 0) dos64_console_read(0);

    return true;
}

static void wait_key(void)
{
    while(!key_pressed()) dos64_sleep(FRAME_MS);
}

static int list(void)
{
    dos64_joystick_info info;
    unsigned            n;

    for(n = 0; get_info(n, &info); n++)
        printf("%u: %s (%04X:%04X), %s, %u %s, %u hat%s, %u button%s\n", n + 1, info.name, info.vendor, info.product,
               kind_name(info.kind), info.axis_count, info.axis_count == 1 ? "axis" : "axes", info.hat_count,
               info.hat_count == 1 ? "" : "s", info.button_count, info.button_count == 1 ? "" : "s");

    if(!n) printf("No joystick or gamepad was found.\n");

    return 0;
}

/** An axis's line: its name, its calibrated value, a bar, and what the device reports. */
static void axis_line(char *line, const char *name, int16_t value, int32_t raw)
{
    char bar[BAR + 1];
    int  at = (value + DOS64_JOYSTICK_AXIS_MAX) * (BAR - 1) / (2 * DOS64_JOYSTICK_AXIS_MAX);

    memset(bar, '-', BAR);
    bar[BAR / 2] = '|';
    bar[at]      = '#';
    bar[BAR]     = '\0';
    snprintf(line, LINE_SIZE, "  %-9s %+6d  [%s]  %ld", name, value, bar, (long)raw);
}

/**
 * Writes @p count lines from @p row, each padded to 79 columns. Each line is flushed before the cursor moves to the
 * next, or the lines would all come out after the last move, as one run wrapping at the screen's width.
 */
static void draw(unsigned row, char lines[][LINE_SIZE], unsigned count)
{
    for(unsigned i = 0; i < count; i++)
    {
        dos64_video_set_cursor(row + i, 0, 0);
        printf("%-79s", lines[i]);
        fflush(stdout);
    }
}

/** Room for the lines from the cursor down, scrolling the screen as needed: the first line's row. */
static unsigned make_room(unsigned count)
{
    unsigned row, column;

    for(unsigned i = 0; i < count; i++) printf("\n");

    fflush(stdout);
    dos64_video_get_cursor(0, &row, &column, NULL);
    return row >= count ? row - count : 0;
}

static unsigned state_lines(const dos64_joystick_info *info, const dos64_joystick_state *s, char lines[][LINE_SIZE])
{
    unsigned count = 0;

    for(unsigned i = 0; i < info->axis_count; i++)
        axis_line(lines[count++], axis_name(info->axes[i]), s->axes[i], s->raw[i]);

    for(unsigned i = 0; i < info->hat_count; i++)
        snprintf(lines[count++], LINE_SIZE, "  Hat %u     %s", i + 1, hat_name(s->hats[i]));

    char  *line = lines[count++];
    size_t used = (size_t)snprintf(line, LINE_SIZE, "  Buttons  ");

    for(unsigned i = 0; i < info->button_count && used + 4 < LINE_SIZE; i++)
        used += (size_t)snprintf(line + used, LINE_SIZE - used, s->buttons >> i & 1 ? " %u" : " .", i + 1);

    return count;
}

static int show(unsigned index)
{
    dos64_joystick_info  info;
    dos64_joystick_state s;
    char                 lines[DOS64_JOYSTICK_AXES + DOS64_JOYSTICK_HATS + 2][LINE_SIZE];

    if(!get_info(index, &info))
    {
        printf("There is no joystick %u.\n", index + 1);
        return 1;
    }

    printf("%u: %s (%04X:%04X), %s. Press a key to stop.\n", index + 1, info.name, info.vendor, info.product,
           kind_name(info.kind));

    unsigned count = info.axis_count + info.hat_count + 1;
    unsigned row   = make_room(count);

    do
    {
        if(!get_state(index, &s) || s.id != info.id)
        {
            printf("\nJoystick %u was unplugged.\n", index + 1);
            return 1;
        }

        state_lines(&info, &s, lines);
        draw(row, lines, count);
        dos64_sleep(FRAME_MS);
    } while(!key_pressed());

    dos64_video_set_cursor(row + count, 0, 0);
    return 0;
}

static void read_ini(joystick_ini *ini)
{
    static char text[16384];
    FILE       *file = fopen(ini_path, "rb");

    if(!file)
    {
        joystick_ini_parse("", 0, ini);
        return;
    }

    size_t length = fread(text, 1, sizeof(text), file);

    fclose(file);
    joystick_ini_parse(text, length, ini);
}

static bool write_ini(const joystick_ini *ini)
{
    static char text[16384];
    size_t      length = joystick_ini_write(ini, text, sizeof(text));
    FILE       *file   = length ? fopen(ini_path, "wb") : NULL;
    bool        done   = file && fwrite(text, 1, length, file) == length;

    if(file && fclose(file)) done = false;

    if(!done) printf("%s cannot be written.\n", ini_path);

    return done;
}

static int load(void)
{
    joystick_ini ini;
    int          code = 0;

    read_ini(&ini);

    for(unsigned i = 0; i < ini.count; i++)
        if(dos64_joystick_set_calibration(&ini.devices[i].calibration) < 0)
        {
            printf("The calibration of %04X:%04X cannot be set.\n", ini.devices[i].calibration.vendor,
                   ini.devices[i].calibration.product);
            code = 1;
        }

    return code;
}

static int reset(unsigned index)
{
    dos64_joystick_info        info;
    dos64_joystick_calibration none = {.size = sizeof(none)};
    joystick_ini               ini;

    if(!get_info(index, &info))
    {
        printf("There is no joystick %u.\n", index + 1);
        return 1;
    }

    none.vendor  = info.vendor;
    none.product = info.product;
    dos64_joystick_set_calibration(&none);

    read_ini(&ini);
    joystick_ini_remove(&ini, info.vendor, info.product);

    if(!write_ini(&ini)) return 1;

    printf("%u: %s uses its driver's calibration.\n", index + 1, info.name);
    return 0;
}

static int calibrate(unsigned index)
{
    dos64_joystick_info        info;
    dos64_joystick_state       s;
    dos64_joystick_calibration before = {.size = sizeof(before)}, after = {.size = sizeof(after)};
    char                       lines[DOS64_JOYSTICK_AXES + 1][LINE_SIZE];

    if(!get_info(index, &info) || dos64_joystick_get_calibration(index, &before) < 0)
    {
        printf("There is no joystick %u.\n", index + 1);
        return 1;
    }

    if(!info.axis_count)
    {
        printf("%u: %s has no axes to calibrate.\n", index + 1, info.name);
        return 0;
    }

    printf("Calibrating %u: %s.\n\nLet go of every stick and trigger, then press a key.\n", index + 1, info.name);
    wait_key();

    if(!get_state(index, &s) || s.id != info.id)
    {
        printf("Joystick %u was unplugged.\n", index + 1);
        return 1;
    }

    int32_t rest[DOS64_JOYSTICK_AXES], least[DOS64_JOYSTICK_AXES], most[DOS64_JOYSTICK_AXES];

    for(unsigned i = 0; i < info.axis_count; i++) rest[i] = least[i] = most[i] = s.raw[i];

    printf("\nMove each stick to its ends, all round, and press each trigger fully, a few times.\n"
           "Then press a key.\n");

    unsigned count = info.axis_count;
    unsigned row   = make_room(count);

    do
    {
        if(!get_state(index, &s) || s.id != info.id)
        {
            printf("\nJoystick %u was unplugged.\n", index + 1);
            return 1;
        }

        for(unsigned i = 0; i < count; i++)
        {
            if(s.raw[i] < least[i]) least[i] = s.raw[i];
            if(s.raw[i] > most[i]) most[i] = s.raw[i];

            snprintf(lines[i], LINE_SIZE, "  %-9s from %ld to %ld, at rest %ld; now %ld", axis_name(info.axes[i]),
                     (long)least[i], (long)most[i], (long)rest[i], (long)s.raw[i]);
        }

        draw(row, lines, count);
        dos64_sleep(FRAME_MS);
    } while(!key_pressed());

    dos64_video_set_cursor(row + count, 0, 0);

    after.vendor  = info.vendor;
    after.product = info.product;

    unsigned calibrated = 0;

    for(unsigned i = 0; i < count; i++)
        if(joystick_compute_axis(rest[i], least[i], most[i], &before.axes[i], &after.axes[i]))
            calibrated++;
        else
            printf("  %s did not move: it keeps its driver's calibration.\n", axis_name(info.axes[i]));

    if(dos64_joystick_set_calibration(&after) < 0)
    {
        printf("The calibration cannot be set: DOS64 keeps those of too many devices.\n");
        return 1;
    }

    joystick_ini ini;

    read_ini(&ini);

    if(calibrated)
        joystick_ini_set(&ini, &after, info.name);
    else
        joystick_ini_remove(&ini, info.vendor, info.product);

    if(!write_ini(&ini)) return 1;

    printf("%u of %u axes calibrated, and kept in %s.\n", calibrated, count, ini_path);
    return 0;
}

/** JOYSTICK.INI's path: beside JOYSTICK.EXE, or in \DOS64 of COMSPEC's drive. */
static void ini_location(const char *program)
{
    const char *slash = program ? strrchr(program, '\\') : NULL;

    if(slash)
    {
        snprintf(ini_path, sizeof(ini_path), "%.*s\\JOYSTICK.INI", (int)(slash - program), program);
        return;
    }

    const char *comspec = getenv("COMSPEC");
    char        drive   = comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? comspec[0] : 'C';

    snprintf(ini_path, sizeof(ini_path), "%c:\\DOS64\\JOYSTICK.INI", drive);
}

int main(int argc, char **argv)
{
    bool     do_calibrate = false, do_reset = false, do_load = false, have_number = false;
    unsigned number = 1;

    ini_location(argc ? argv[0] : NULL);

    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return 0;
        }

        if(!dos64_stricmp(a, "/C"))
            do_calibrate = true;
        else if(!dos64_stricmp(a, "/R"))
            do_reset = true;
        else if(!dos64_stricmp(a, "/LOAD"))
            do_load = true;
        else if(isdigit((unsigned char)a[0]) && !have_number)
        {
            char         *end;
            unsigned long n = strtoul(a, &end, 10);

            if(*end || n < 1 || n > 99)
            {
                printf("Invalid parameter - %s\n", a);
                return 1;
            }

            number      = (unsigned)n;
            have_number = true;
        }
        else
        {
            printf("Invalid parameter - %s\n", a);
            return 1;
        }
    }

    if((do_calibrate && do_reset) || (do_load && (do_calibrate || do_reset || have_number)))
    {
        printf("Invalid combination of parameters\n");
        return 1;
    }

    if(do_load) return load();
    if(do_calibrate) return calibrate(number - 1);
    if(do_reset) return reset(number - 1);
    if(have_number) return show(number - 1);

    return list();
}