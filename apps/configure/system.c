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
 * @file system.c
 * @brief CONFIGURE's System category: the kernel's settings that CONFIG.SYS gives as directives.
 *
 * BREAK, BUFFERS, FILES, HOSTNAME, LASTDRIVE, MOUSE (on two pages), NUMLOCK, POWERSAVE, SHELL and SWITCHES, each on a
 * page of its own, with what it does, what it is now and its default; the values are those the kernel takes. DOS= and
 * STACKS=, which DOS64 accepts and ignores, have a page only when CONFIG.SYS has them, to take them out. COUNTRY= is
 * Regional settings', TZ= and RTC= the time's, DEVICE= the drivers'. A setting left at its default has no line.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include "configure.h"

static const char *const power_names[4] = {"DISK", "MONITOR", "SLEEP", "OFF"};

/** The settings, as typed or chosen: "" for a directive that is not there, the kernel's default then. */
typedef struct
{
    char     break_[8];  ///< ON or OFF.
    char     buffers[8], files[8], hostname[64], lastdrive[4], numlock[8], shell[200];
    bool     fast, no_prompt, conventional;  ///< SWITCHES' /F, /N and /K.
    char     mouse[3][4];                    ///< MOUSE='s sensitivities across, down and of the threshold; "" for 50.
    unsigned profile;                        ///< MOUSE='s acceleration profile, 0 to 3 for 1 to 4.
    char     power[4][6];                    ///< POWERSAVE='s DISK, MONITOR, SLEEP and OFF minutes; "" for never.
    bool     remove_ignored;                 ///< DOS= and STACKS= taken out.
} settings;

static settings c, was;

/** What a directive is set to, in upper case for the words of BREAK and NUMLOCK; "" when it is not there. */
static void value_of(const char *name, char *value, size_t size, bool upper)
{
    if(!config_directive_value(configure_original(FILE_CONFIG), name, value, size)) value[0] = 0;

    for(char *p = value; upper && *p; p++) *p = (char)toupper((unsigned char)*p);
}

static void read(void)
{
    char switches[64];

    value_of("BREAK", c.break_, sizeof(c.break_), true);
    value_of("BUFFERS", c.buffers, sizeof(c.buffers), false);
    value_of("FILES", c.files, sizeof(c.files), false);
    value_of("HOSTNAME", c.hostname, sizeof(c.hostname), false);
    value_of("LASTDRIVE", c.lastdrive, sizeof(c.lastdrive), true);
    value_of("NUMLOCK", c.numlock, sizeof(c.numlock), true);

    // MOUSE=across,down,threshold,profile, any of them left out (D272).
    char mouse[32];

    value_of("MOUSE", mouse, sizeof(mouse), false);

    char *field = mouse;

    for(int i = 0; i < 4; i++)
    {
        size_t length = strcspn(field, ",");
        char   value[8];

        snprintf(value, sizeof(value), "%.*s", (int)(length < 7 ? length : 7), field);

        for(char *p = value; *p == ' ';) memmove(p, p + 1, strlen(p));

        value[strcspn(value, " ")] = 0;

        if(i < 3)
            snprintf(c.mouse[i], sizeof(c.mouse[i]), "%s", strcmp(value, "50") ? value : "");
        else
            c.profile = atoi(value) >= 1 && atoi(value) <= 4 ? (unsigned)atoi(value) - 1 : 0;

        field += length;

        if(*field) field++;
    }
    // POWERSAVE=DISK:m,MONITOR:m,SLEEP:m,OFF:m, in any order, commas or blanks between (D406).
    char power[96];

    value_of("POWERSAVE", power, sizeof(power), false);

    for(char *item = strtok(power, ", \t"); item; item = strtok(NULL, ", \t"))
    {
        char *colon = strchr(item, ':');

        if(!colon) continue;

        *colon = 0;

        for(int i = 0; i < 4; i++)
            if(!dos64_stricmp(item, power_names[i]))
                snprintf(c.power[i], sizeof(c.power[i]), "%s",
                         !dos64_stricmp(colon + 1, "OFF") || !strcmp(colon + 1, "0") ? "" : colon + 1);
    }

    value_of("SHELL", c.shell, sizeof(c.shell), false);
    value_of("SWITCHES", switches, sizeof(switches), true);

    // BUFFERS=n,m: the secondary cache's number is ignored; LASTDRIVE=x: without its colon.
    c.buffers[strcspn(c.buffers, ",")]     = 0;
    c.lastdrive[strcspn(c.lastdrive, ":")] = 0;
    c.fast                                 = strstr(switches, "/F") || strstr(switches, "-F");
    c.no_prompt                            = strstr(switches, "/N") || strstr(switches, "-N");
    c.conventional                         = strstr(switches, "/K") || strstr(switches, "-K");
    was                                    = c;
}

static int break_page(bool first)
{
    static const char *const choices[] = {"O&ff: checked during console input and output (the default)",
                                          "O&n: checked on every system call"};
    unsigned                 chosen    = !strcmp(c.break_, "ON") ? 1 : 0;
    int                      r         = configure_choice_page(
        "Ctrl+C checking",
        "When Ctrl+C or Ctrl+Break is pressed, DOS64 notices it at the running program's next system call that "
        "checks for it, and stops the program unless it handles Ctrl+C itself. Off, only reading the keyboard and "
        "writing to the screen check, so a program that works with files alone may run on for a while; on, every "
        "call checks. BREAK= in CONFIG.SYS sets it at start-up; BREAK changes it later.",
        "Ctrl+C is checked:", choices, 2, &chosen, first);

    if(r != CONFIGURE_CANCEL) strcpy(c.break_, chosen ? "ON" : "OFF");

    return r;
}

/** Whether @p value is empty or a whole number from @p low to @p high; why not in @p why. */
static bool number_in(const char *value, unsigned long low, unsigned long high, const char *what, char *why,
                      size_t why_size)
{
    char *end;

    if(!*value) return true;

    unsigned long n = strtoul(value, &end, 10);

    if(*end || !isdigit((unsigned char)*value) || n < low || n > high)
    {
        snprintf(why, why_size, "%s must be a number from %lu to %lu, or nothing for DOS64's own.", what, low, high);
        return false;
    }

    return true;
}

static bool valid_buffers(const char *value, char *why, size_t size)
{ return number_in(value, 1, 16384, "BUFFERS", why, size); }

static bool valid_files(const char *value, char *why, size_t size)
{ return number_in(value, 8, 4096, "FILES", why, size); }

static int buffers_page(bool first)
{
    return configure_field_page(
        "Disk cache",
        "DOS64 keeps the disk sectors read and written lately in a cache of buffers of up to 4 KB each, so that "
        "reading them again needs no disk. It sizes the cache itself at start-up, a 128th of the memory: at least "
        "256 buffers, 1 MB, and at most 16384, 64 MB. BUFFERS= only makes it larger; MS-DOS's small numbers, such "
        "as 20, change nothing. Leave it empty for DOS64's own size.",
        "Buffers, from 1 to 16384:", c.buffers, sizeof(c.buffers), valid_buffers, first);
}

static int files_page(bool first)
{
    return configure_field_page(
        "Open files",
        "How many files can be open at once, in all programs together: the entries of the system's file table. "
        "DOS64 has 128 until FILES= says otherwise, and FILES= only makes the table larger, so MS-DOS's FILES=20 "
        "or FILES=40 change nothing. Programs that open many files at once, such as databases and compilers, may "
        "need more. Leave it empty for 128.",
        "Files, from 8 to 4096:", c.files, sizeof(c.files), valid_files, first);
}

/** Whether @p value is empty or a name the kernel takes: a DNS label, 1 to 63 letters, digits and hyphens (D390). */
static bool valid_hostname(const char *value, char *why, size_t size)
{
    size_t length = strlen(value);
    bool   ok     = length <= 63 && (!length || (value[0] != '-' && value[length - 1] != '-'));

    for(const char *p = value; ok && *p; p++)
        ok = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-';

    if(!ok)
        snprintf(why, size,
                 "A name has 1 to 63 letters, digits and hyphens, and neither starts nor ends with a hyphen. "
                 "Leave it empty for DOS64.");

    return ok;
}

static int hostname_page(bool first)
{
    return configure_field_page(
        "Computer name",
        "The computer's name on networks: NET shows it, SMB.SYS gives it to the servers it connects to, and each "
        "network card sends it to DHCP, whose server may then answer for it by name; Bluetooth shows it while the "
        "computer is visible. A Host_Name in a card's section "
        "of NET.CFG changes only what that card sends to DHCP. Windows networks take at most 15 characters of a "
        "name, so keep it that short to share one, and give each computer a name of its own. Leave it empty for "
        "DOS64.",
        "The name, letters, digits and hyphens:", c.hostname, sizeof(c.hostname), valid_hostname, first);
}

static int lastdrive_page(bool first)
{
    static char  letters[27][48];
    static char *items[27];
    int          selected = 0;

    for(int i = 0; i < 26; i++)
    {
        char letter = (char)('Z' - i);

        if(i == 0)
            snprintf(letters[i], sizeof(letters[i]), "Z:  every letter (the default)");
        else
            snprintf(letters[i], sizeof(letters[i]), "%c:", letter);

        items[i] = letters[i];

        if(c.lastdrive[0] == letter) selected = i;
    }

    int r = configure_list_page(
        "Last drive",
        "The last drive letter DOS64 makes available: the letters drivers such as RAMDRIVE.SYS and commands such "
        "as SUBST can give new drives stop there, and programs are told that many. Without LASTDRIVE= every letter "
        "is available, up to Z:. It never takes a letter away from a drive that exists.",
        "The last drive:", items, 26, &selected, first);

    if(r != CONFIGURE_CANCEL)
    {
        if(selected == 0)
            c.lastdrive[0] = 0;
        else
            snprintf(c.lastdrive, sizeof(c.lastdrive), "%c", 'Z' - selected);
    }

    return r;
}

static int numlock_page(bool first)
{
    static const char *const choices[] = {"&Leave it as the firmware set it (the default)", "O&n", "O&ff"};
    unsigned                 chosen    = !strcmp(c.numlock, "ON") ? 1 : !strcmp(c.numlock, "OFF") ? 2 : 0;
    int                      r         = configure_choice_page(
        "Num Lock",
        "Whether Num Lock is on when DOS64 starts, so that the keypad gives numbers, or off, so that it moves the "
        "cursor. Without NUMLOCK=, DOS64 leaves it as the computer's firmware set it. In a start-up menu's block "
        "it is set before the menu shows, for choosing with the keypad.",
        "Num Lock at start-up:", choices, 3, &chosen, first);

    if(r != CONFIGURE_CANCEL) strcpy(c.numlock, chosen == 1 ? "ON" : chosen == 2 ? "OFF" : "");

    return r;
}

static bool valid_mouse(char **values, char *why, size_t size)
{
    static const char *const names[] = {"The speed across", "The speed down", "The double speed threshold"};

    for(int i = 0; i < 3; i++)
    {
        char *end;
        long  n = strtol(values[i], &end, 10);

        // Empty is the default, 50.
        if(*values[i] && (*end || !isdigit((unsigned char)*values[i]) || n < 1 || n > 100))
        {
            snprintf(why, size, "%s must be from 1 to 100, or empty for 50.", names[i]);
            return false;
        }
    }

    return true;
}

static int mouse_page(bool first)
{
    static const char *const labels[] = {"&Across:", "&Down:", "Double speed &threshold:"};
    char                    *values[] = {c.mouse[0], c.mouse[1], c.mouse[2]};

    return configure_fields_page(
        "Mouse speed",
        "How far the pointer goes as the mouse moves, from 1 to 100 across and down: 50, the default, as the mouse "
        "counts, 100 twice as far, 25 half. Movement faster than a threshold counts twice; its sensitivity, also 1 "
        "to 100, makes that happen sooner when higher. Programs may change them while they run; MOUSE= in "
        "CONFIG.SYS sets them at start-up, for DOS64's programs and the VDM's. Leave a value empty for 50.",
        labels, values, sizeof(c.mouse[0]), 3, valid_mouse, false, first);
}

static int acceleration_page(bool first)
{
    static const char *const choices[] = {"&Normal: no acceleration (the default)", "&Moderate", "&Fast", "F&astest"};

    return configure_choice_page(
        "Mouse acceleration",
        "An acceleration profile speeds the pointer up more the faster the mouse moves, so that a quick flick "
        "crosses the screen and a slow move stays precise. Normal adds nothing; Moderate, Fast and Fastest add ever "
        "more. Programs that set their own profiles, as MS Mouse 7's could, change it while they run. MOUSE= in "
        "CONFIG.SYS keeps it.",
        "The profile:", choices, 4, &c.profile, first);
}

/** Whether this computer can sleep, as the kernel says. */
static bool can_sleep(void)
{
    dos64_power_timers t = {.size = sizeof(t)};

    return dos64_set_power_timers(NULL, &t) >= 0 && (t.flags & DOS64_POWER_CAN_SLEEP);
}

static bool valid_power(char **values, char *why, size_t size)
{
    static const char *const names[] = {"The disks' time", "The monitor's time", "The time to sleep",
                                        "The time to switch off"};

    for(int i = 0; i < 4; i++)
    {
        char *end;
        long  n = strtol(values[i], &end, 10);

        // Empty is never.
        if(*values[i] && (*end || !isdigit((unsigned char)*values[i]) || n < 1 || n > 1440))
        {
            snprintf(why, size, "%s must be from 1 to 1440 minutes, or empty for never.", names[i]);
            return false;
        }
    }

    if(*values[2] && !can_sleep())
    {
        snprintf(why, size, "This computer cannot sleep: leave the time to sleep empty.");
        return false;
    }

    return true;
}

static int power_page(bool first)
{
    static const char *const labels[] = {
        "Stop the &disks after:", "Turn the &monitor off after:", "&Sleep after:", "Switch &off after:"};
    char *values[] = {c.power[0], c.power[1], c.power[2], c.power[3]};

    return configure_fields_page(
        "Power management",
        "Minutes without use, from 1 to 1440, after which DOS64 stops the disks' motors (counted from each disk's "
        "last read or write), turns the screen black (from the last key or mouse movement), puts the computer to "
        "sleep, and switches it off, closing the files and ending the programs (from the last key, mouse or disk). "
        "Leave a time empty for never, as without POWERSAVE= in CONFIG.SYS. PMSET changes them while DOS64 runs.",
        labels, values, sizeof(c.power[0]), 4, valid_power, false, first);
}

static int shell_page(bool first)
{
    return configure_field_page(
        "Command interpreter",
        "The program DOS64 runs once CONFIG.SYS is read: the command interpreter, with the switches it is given. "
        "Without SHELL=, it is C:\\COMMAND.COM /P, which runs AUTOEXEC.BAT and stays. COMMAND.COM's own switches "
        "help here: /P:file runs another file in place of AUTOEXEC.BAT, /D none, and @file reads another "
        "COMMAND.INI. F5 at start-up runs the default shell whatever this says. Leave it empty for the default.",
        "The shell and its switches:", c.shell, sizeof(c.shell), NULL, first);
}

static int switches_page(bool first)
{
    static const char *const labels[]  = {"/&F  Does not wait two seconds after \"Starting DOS64...\"",
                                          "/&N  Shows no \"Starting DOS64...\", and turns F5 and F8 off",
                                          "/&K  Asks that an enhanced keyboard act as a conventional one"};
    bool                     checked[] = {c.fast, c.no_prompt, c.conventional};
    int                      r         = configure_check_page(
        "Start-up switches",
        "SWITCHES= changes how DOS64 starts. Without /F it waits two seconds after \"Starting DOS64...\", while F5 "
        "starts it without CONFIG.SYS and AUTOEXEC.BAT and F8 asks about each line; /N takes the message and both "
        "keys away. /K is kept for programs that ask for it; DOS64 itself does not change the keyboard.",
        "The switches:", labels, checked, 3, first);

    if(r != CONFIGURE_CANCEL)
    {
        c.fast         = checked[0];
        c.no_prompt    = checked[1];
        c.conventional = checked[2];
    }

    return r;
}

/** DOS= and STACKS= have their page only when CONFIG.SYS has them. */
static bool ignored_applies(void)
{
    return config_find_directive(configure_original(FILE_CONFIG), "DOS") >= 0 ||
           config_find_directive(configure_original(FILE_CONFIG), "STACKS") >= 0;
}

static int ignored_page(bool first)
{
    static const char *const labels[]  = {"&Take DOS= and STACKS= out of CONFIG.SYS"};
    bool                     checked[] = {c.remove_ignored};
    int                      r         = configure_check_page(
        "Settings DOS64 ignores",
        "CONFIG.SYS has DOS= or STACKS=, which MS-DOS used to load itself into high memory and to set aside stacks "
        "for hardware interrupts. DOS64 is a 64-bit system with no memory below 1 MB to save, and it handles "
        "interrupts on stacks of its own: it accepts the lines and ignores them. They can stay, or go.",
        "These lines:", labels, checked, 1, first);

    if(r != CONFIGURE_CANCEL) c.remove_ignored = checked[0];

    return r;
}

/** Sets @p name to @p value when it changed, or takes its line out for its default, an empty value. */
static void put(const char *name, const char *value, const char *old)
{
    if(!strcmp(value, old)) return;

    if(*value)
        config_set_directive(configure_text(FILE_CONFIG), name, value);
    else
        config_remove_directive(configure_text(FILE_CONFIG), name);
}

static void apply(void)
{
    // BREAK=OFF is the default: no line for it.
    put("BREAK", strcmp(c.break_, "ON") ? "" : "ON", strcmp(was.break_, "ON") ? "" : "ON");
    put("BUFFERS", c.buffers, was.buffers);
    put("FILES", c.files, was.files);
    put("HOSTNAME", c.hostname, was.hostname);
    put("LASTDRIVE", c.lastdrive, was.lastdrive);
    put("NUMLOCK", c.numlock, was.numlock);

    // MOUSE=, without the trailing fields left at their defaults, or no line at all.
    if(memcmp(c.mouse, was.mouse, sizeof(c.mouse)) || c.profile != was.profile)
    {
        char mouse[32];
        int  last = c.profile ? 3 : c.mouse[2][0] ? 2 : c.mouse[1][0] ? 1 : c.mouse[0][0] ? 0 : -1;

        mouse[0] = 0;

        for(int i = 0; i <= last; i++)
        {
            char field[8];

            if(i < 3)
                snprintf(field, sizeof(field), "%s", c.mouse[i]);
            else
                snprintf(field, sizeof(field), "%u", c.profile + 1);

            snprintf(mouse + strlen(mouse), sizeof(mouse) - strlen(mouse), "%s%s", i ? "," : "", field);
        }

        put("MOUSE", mouse, "-");
    }

    // POWERSAVE=, with only the times set, or no line at all.
    if(memcmp(c.power, was.power, sizeof(c.power)))
    {
        char power[96] = "";

        for(int i = 0; i < 4; i++)
            if(c.power[i][0])
                snprintf(power + strlen(power), sizeof(power) - strlen(power), "%s%s:%s", power[0] ? "," : "",
                         power_names[i], c.power[i]);

        put("POWERSAVE", power, "-");
    }

    put("SHELL", c.shell, was.shell);

    if(c.fast != was.fast || c.no_prompt != was.no_prompt || c.conventional != was.conventional)
    {
        char switches[16] = "";

        if(c.fast) strcat(switches, " /F");

        if(c.no_prompt) strcat(switches, " /N");

        if(c.conventional) strcat(switches, " /K");

        put("SWITCHES", switches[0] ? switches + 1 : "", "-");
    }

    if(c.remove_ignored)
    {
        config_remove_directive(configure_text(FILE_CONFIG), "DOS");
        config_remove_directive(configure_text(FILE_CONFIG), "STACKS");
    }
}

static const configure_page pages[] = {
    {       "Ctrl+C checking",        break_page,            NULL},
    {            "Disk cache",      buffers_page,            NULL},
    {            "Open files",        files_page,            NULL},
    {         "Computer name",     hostname_page,            NULL},
    {            "Last drive",    lastdrive_page,            NULL},
    {           "Mouse speed",        mouse_page,            NULL},
    {    "Mouse acceleration", acceleration_page,            NULL},
    {              "Num Lock",      numlock_page,            NULL},
    {      "Power management",        power_page,            NULL},
    {   "Command interpreter",        shell_page,            NULL},
    {     "Start-up switches",     switches_page,            NULL},
    {"Settings DOS64 ignores",      ignored_page, ignored_applies},
};

const configure_subject configure_system = {"System", read, apply, pages, sizeof(pages) / sizeof(pages[0])};