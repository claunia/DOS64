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
 * @file disks.c
 * @brief CONFIGURE's Disks category: the file system drivers CONFIG.SYS's IFS= lines load (D392); delete protection,
 * UNDELETE.INI's and UNDELETE /LOAD's; MIRROR at start-up; XDF diskettes, when the computer has a floppy controller's
 * drive; and DR-DOS's disk security (D242), its keys set when the changes are written, and LOGIN in CONFIG.SYS.
 *
 * Delete protection is chosen for a set of drives, the Delete Sentry or the Delete Tracker: UNDELETE.INI can give each
 * drive its own, which is kept until the choice here changes. The file system drivers are the .IFS files of \DOS64,
 * each checked when an IFS= line loads it; a driver checked gets a line without parameters, one cleared loses every
 * line that loads it, and the lines of one that stays, with their parameters, are kept. The boot drive's driver, which
 * DOS64 loads before CONFIG.SYS is read, from its line or else from \DOS64, stays checked: clearing it changes nothing.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>

#include "configure.h"

enum
{
    PROTECT_NONE,
    PROTECT_SENTRY,
    PROTECT_TRACKER,
};

#define FSDS 32  ///< The file system drivers offered.

static struct
{
    char     fsd_names[FSDS][13];  ///< As "NAME.IFS".
    char     boot_fsd[13];         ///< The boot drive's file system's driver, "FAT.IFS".
    char     boot_item[48];        ///< What the list shows for it.
    char    *fsd_items[FSDS];
    bool     fsd_checks[FSDS], was_fsd_checks[FSDS];
    unsigned fsd_count;

    unsigned protect, was_protect;
    char     drives[40], was_drives[40];  ///< As typed: "C: D:".
    char     days[8], was_days[8], percent[8], was_percent[8];

    unsigned mirror, was_mirror;  ///< 0 no, 1 at start-up.
    char     mirror_drives[40], was_mirror_drives[40];
    char     mirror_rest[80];  ///< MIRROR's switches, kept.

    bool     floppy;  ///< A drive of the floppy controller, which XDF needs.
    unsigned xdf, was_xdf;

    bool     secured;   ///< Security is on: DOS64 started from a disk with a Master Key.
    unsigned security;  ///< SECURITY_*.
    char     master[16], new_master[16], again_master[16], new_user[16], again_user[16];
    char     done[120];  ///< What the action did, or why it failed.
} c;

/// What the security page chooses: keeping it as it is, whether on or off, is 0.
enum
{
    SECURITY_KEEP,
    SECURITY_ON,  ///< Turn it on, or change the keys when it is on.
    SECURITY_OFF,
};

/** The letters of the drives @p text names, as "C: d", in @p letters: false when it names something else. */
static bool drive_letters(const char *text, char letters[27])
{
    size_t n = 0;

    letters[0] = 0;

    while(*text)
    {
        while(*text == ' ' || *text == ',' || *text == '\t') text++;

        if(!*text) break;

        if(!isalpha((unsigned char)text[0])) return false;

        char letter = (char)toupper((unsigned char)text[0]);

        text++;

        if(*text == ':') text++;

        if(*text && *text != ' ' && *text != ',' && *text != '\t') return false;

        if(!strchr(letters, letter) && n < 26)
        {
            letters[n++] = letter;
            letters[n]   = 0;
        }
    }

    return true;
}

/** @p letters as drives typed: "C: D:". */
static void drives_text(const char *letters, char *text, size_t size)
{
    size_t used = 0;

    text[0] = 0;

    for(const char *l = letters; *l && used + 4 < size; l++)
        used += (size_t)snprintf(text + used, size - used, "%s%c:", used ? " " : "", *l);
}

static void read_protection(void)
{
    const config_text *ini        = configure_original(FILE_UNDELETE);
    char               sentry[27] = "", tracker[27] = "", value[16];

    for(char letter = 'A'; letter <= 'Z'; letter++)
    {
        char key[2] = {letter, 0};

        if(config_ini_value(ini, "sentry.drives", key, value, sizeof(value)))
            strncat(sentry, key, 1);
        else if(config_ini_value(ini, "mirror.drives", key, value, sizeof(value)))
            strncat(tracker, key, 1);
    }

    // UNDELETE /LOAD in AUTOEXEC.BAT is what turns it on at start-up.
    if(config_find_command_for(configure_original(FILE_AUTOEXEC), "UNDELETE", "/LOAD") < 0)
        c.protect = PROTECT_NONE;
    else if(sentry[0])
        c.protect = PROTECT_SENTRY;
    else if(tracker[0])
        c.protect = PROTECT_TRACKER;

    drives_text(c.protect == PROTECT_TRACKER ? tracker : sentry[0] ? sentry : "C", c.drives, sizeof(c.drives));

    if(!config_ini_value(ini, "configuration", "days", c.days, sizeof(c.days))) strcpy(c.days, "7");

    if(!config_ini_value(ini, "configuration", "percentage", c.percent, sizeof(c.percent))) strcpy(c.percent, "20");
}

static void read_mirror(void)
{
    long line        = config_find_command(configure_original(FILE_AUTOEXEC), "MIRROR");
    char letters[27] = "";

    if(line >= 0)
    {
        char        copy[200];
        const char *l = configure_original(FILE_AUTOEXEC)->lines[line];

        // MIRROR's own word, then its drives and its switches.
        while(*l == ' ' || *l == '\t' || *l == '@') l++;

        l += strcspn(l, " \t/");
        snprintf(copy, sizeof(copy), "%s", l);
        c.mirror = 1;

        for(char *token = strtok(copy, " \t"); token; token = strtok(NULL, " \t"))
        {
            char one[27];

            if(strlen(token) == 2 && drive_letters(token, one))
                strncat(letters, one, 1);
            else
            {
                size_t used = strlen(c.mirror_rest);

                snprintf(c.mirror_rest + used, sizeof(c.mirror_rest) - used, "%s%s", used ? " " : "", token);
            }
        }
    }

    drives_text(letters[0] ? letters : "C", c.mirror_drives, sizeof(c.mirror_drives));
}

static int compare_names(const void *a, const void *b) { return dos64_stricmp((const char *)a, (const char *)b); }

/** The .IFS files of \DOS64, in the order of their names, each checked when an IFS= line loads it. */
static void read_fsds(void)
{
    char            pattern[300];
    dos64_find_data found;

    snprintf(pattern, sizeof(pattern), "%s\\*.IFS", configure.directory);

    int64_t search = dos64_find_first(pattern, 0, &found);

    if(search >= 0)
    {
        do
        {
            // The network client is the Network category's to offer, with the network.
            if(!dos64_stricmp(found.name, "SMB.IFS")) continue;

            if(c.fsd_count < FSDS && strlen(found.name) < sizeof(c.fsd_names[0]))
                snprintf(c.fsd_names[c.fsd_count++], sizeof(c.fsd_names[0]), "%s", found.name);
        } while(dos64_find_next(search, &found) >= 0);

        dos64_find_close(search);
    }

    qsort(c.fsd_names, c.fsd_count, sizeof(c.fsd_names[0]), compare_names);

    // The boot drive's file system, which its mini driver starts DOS64 from: CDs are CDFS's.
    dos64_drive_info boot;

    if(dos64_get_drive_info(toupper((unsigned char)configure.directory[0]) - 'A' + 1, &boot) >= 0)
        snprintf(c.boot_fsd, sizeof(c.boot_fsd), "%s.IFS",
                 !dos64_strnicmp(boot.filesystem, "FAT", 3) ? "FAT"
                 : !dos64_stricmp(boot.filesystem, "exFAT") ? "EXFAT"
                                                            : "CDFS");

    for(unsigned i = 0; i < c.fsd_count; i++)
    {
        char name[13];

        snprintf(name, sizeof(name), "%.*s", (int)strcspn(c.fsd_names[i], "."), c.fsd_names[i]);
        c.fsd_items[i]  = c.fsd_names[i];
        c.fsd_checks[i] = c.was_fsd_checks[i] = config_find_ifs(configure_original(FILE_CONFIG), name) >= 0;

        if(!dos64_stricmp(c.fsd_names[i], c.boot_fsd))
        {
            snprintf(c.boot_item, sizeof(c.boot_item), "%s (the boot drive's)", c.fsd_names[i]);
            c.fsd_items[i]  = c.boot_item;
            c.fsd_checks[i] = c.was_fsd_checks[i] = true;
        }
    }
}

static void read(void)
{
    read_fsds();
    read_protection();
    read_mirror();

    // The floppy controller's drives are A: and B:, and have a CMOS drive type; USB floppy drives have none.
    for(int drive = 1; drive <= 2; drive++)
    {
        dos64_floppy_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_FLOPPY_INFO, (uint64_t)&info) >= 0 && info.drive_type) c.floppy = true;
    }

    c.xdf = config_find_command(configure_original(FILE_AUTOEXEC), "XDF") >= 0;

    dos64_security_info security;

    c.secured = dos64_security_get(&security) >= 0 && security.on;

    c.was_protect = c.protect;
    strcpy(c.was_drives, c.drives);
    strcpy(c.was_days, c.days);
    strcpy(c.was_percent, c.percent);
    c.was_mirror = c.mirror;
    strcpy(c.was_mirror_drives, c.mirror_drives);
    c.was_xdf = c.xdf;
}

static bool have_fsds(void) { return c.fsd_count > 0; }

static int fsds_page(bool first)
{
    return configure_check_list_page(
        "File systems",
        "File systems are read by drivers, .IFS files, which CONFIG.SYS loads with IFS= lines: FAT.IFS, EXFAT.IFS and "
        "CDFS.IFS for FAT, exFAT and CDs. A disk whose file system no driver loaded reads is not readable, as DOS64 "
        "loads none by itself, but for the boot drive's, which DOS64 starts with and is always loaded. Checked are "
        "those CONFIG.SYS loads now. A driver checked is loaded without parameters; its topic in HELP tells them, "
        "which an IFS= line written by hand gives it.",
        "File system drivers to load:", c.fsd_items, c.fsd_checks, c.fsd_count, first);
}

static int protection_page(bool first)
{
    static const char *const choices[] = {"&None: deleted files only while nothing is written over them",
                                          "Delete &Sentry: deleted files kept in \\SENTRY",
                                          "Delete &Tracker: where deleted files were, in PCTRACKR.DEL"};

    return configure_choice_page(
        "Delete protection",
        "UNDELETE puts deleted files back. Without protection, a file comes back only while nothing has been "
        "written over its data. The Delete Sentry keeps deleted files whole, hidden in each drive's \\SENTRY, for "
        "some days and in some part of the drive. The Delete Tracker remembers where their data was, which costs "
        "no space. UNDELETE /LOAD in AUTOEXEC.BAT turns it on, as UNDELETE.INI says.",
        "Protect deleted files with:", choices, 3, &c.protect, first);
}

static bool protected(void) { return c.protect != PROTECT_NONE; }

static bool sentry(void) { return c.protect == PROTECT_SENTRY; }

static bool valid_drives(const char *value, char *why, size_t size)
{
    char letters[27];

    if(drive_letters(value, letters) && letters[0]) return true;

    snprintf(why, size, "Give the drives by their letters, as C: D:.");
    return false;
}

static int protected_drives_page(bool first)
{
    return configure_field_page(
        "Protected drives",
        "The drives whose deleted files are protected, by their letters. Fixed disks are the ones that matter; a "
        "diskette's protection is lost when it is taken out.",
        "Drives, as C: D:", c.drives, sizeof(c.drives), valid_drives, first);
}

static bool valid_days(const char *value, char *why, size_t size)
{
    char *end;
    long  days = strtol(value, &end, 10);

    if(*value && !*end && days >= 0 && days <= 999) return true;

    snprintf(why, size, "The days must be a number from 0 to 999.");
    return false;
}

static bool valid_percent(const char *value, char *why, size_t size)
{
    char *end;
    long  percent = strtol(value, &end, 10);

    if(*value && !*end && percent >= 1 && percent <= 100) return true;

    snprintf(why, size, "The percentage must be a number from 1 to 100.");
    return false;
}

static int days_page(bool first)
{
    return configure_field_page(
        "Delete Sentry's days",
        "The Delete Sentry deletes for good the files it has kept longer than these days, when a file is deleted. 0 "
        "keeps them until the space runs out. UNDELETE's default is 7.",
        "Days, from 0 to 999:", c.days, sizeof(c.days), valid_days, first);
}

static int percent_page(bool first)
{
    return configure_field_page(
        "Delete Sentry's space",
        "The most of each drive the files the Delete Sentry keeps can take, as a percentage: past it, the oldest "
        "are deleted for good, and a file larger than that is not kept at all. UNDELETE's default is 20.",
        "Percentage of the drive, from 1 to 100:", c.percent, sizeof(c.percent), valid_percent, first);
}

static int mirror_page(bool first)
{
    static const char *const choices[] = {"&No", "&Yes: MIRROR in AUTOEXEC.BAT"};

    return configure_choice_page(
        "MIRROR at start-up",
        "MIRROR saves a copy of a drive's system area, its FATs and its root directory, in MIRROR.FIL, so that "
        "UNFORMAT can put the drive back after it is formatted by mistake or its FAT is damaged. The copy is as "
        "good as it is recent: run at each start, it is never older than the last one.",
        "Save the drives' system area at start-up:", choices, 2, &c.mirror, first);
}

static bool mirrored(void) { return c.mirror != 0; }

static int mirror_drives_page(bool first)
{
    return configure_field_page(
        "Drives MIRROR saves",
        "The FAT or exFAT drives whose system area MIRROR saves at each start, by their letters.",
        "Drives, as C: D:", c.mirror_drives, sizeof(c.mirror_drives), valid_drives, first);
}

static bool have_floppy(void) { return c.floppy; }

static int xdf_page(bool first)
{
    static const char *const choices[] = {"&No", "&Yes: XDF in AUTOEXEC.BAT"};

    return configure_choice_page(
        "XDF diskettes",
        "IBM's eXtended Density Format holds 1.86 MB on a 3.5\" high density diskette, 3.68 MB on a 3.5\" extra-high "
        "density one, and 1.52 MB on a 5.25\" one. With XDF on, the floppy controller's drives read and write them as "
        "any other diskette; each diskette "
        "is looked at for XDF's boot sector first. USB floppy drives cannot. XDFCOPY copies them either way.",
        "Use XDF diskettes from start-up:", choices, 2, &c.xdf, first);
}

static int security_page(bool first)
{
    static const char *const off[] = {"&Leave it off", "&Turn it on, with the keys typed next"};
    static const char *const on[]  = {"&Keep it as it is", "&Change its keys", "&Turn it off"};

    return configure_choice_page(
        "Disk security",
        "DR-DOS's system security locks the disk DOS64 starts from with two keys of up to 12 letters, digits, "
        "apostrophes, underscores or hyphens: the User Key, asked for by LOGIN at each start, and the Master Key, "
        "which also turns security on and off. "
        "Started from another disk or a diskette, DOS64 reaches nothing on the secured disk without its Master Key, "
        "and other systems leave its partitions alone. A key forgotten cannot be found again: keep the Master Key "
        "safe. It is set as soon as the changes are written.",
        c.secured ? "Security is on:" : "Security is off:", c.secured ? on : off, c.secured ? 3 : 2, &c.security,
        first);
}

static bool valid_master(char **values, char *why, size_t size)
{
    if(dos64_security_key(values[0]) == DOS64_SECURITY_MASTER) return true;

    snprintf(why, size, "That is not the Master Key.");
    return false;
}

static int master_page(bool first)
{
    static const char *const labels[] = {"&Master Key now:"};
    char                    *values[] = {c.master};

    return configure_fields_page("Master Key", "Changing the keys, or turning security off, needs the Master Key.",
                                 labels, values, sizeof(c.master), 1, valid_master, true, first);
}

static bool needs_master(void) { return c.secured && c.security != SECURITY_KEEP; }

/** Whether @p key is one: 1 to 12 letters, digits, apostrophes, underscores or hyphens. */
static bool valid_key(const char *key)
{
    size_t length = strlen(key);

    if(!length || length > 12) return false;

    for(const char *k = key; *k; k++)
        if(!isalnum((unsigned char)*k) && *k != '\'' && *k != '_' && *k != '-') return false;

    return true;
}

static bool valid_keys(char **values, char *why, size_t size)
{
    if(!valid_key(values[0]) || !valid_key(values[2]))
        snprintf(why, size, "Keys are 1 to 12 letters, digits, apostrophes, underscores or hyphens.");
    else if(dos64_stricmp(values[0], values[1]))
        snprintf(why, size, "The Master Key typed again is not the same.");
    else if(dos64_stricmp(values[2], values[3]))
        snprintf(why, size, "The User Key typed again is not the same.");
    else if(!dos64_stricmp(values[0], values[2]))
        snprintf(why, size, "The User Key must not be the Master Key.");
    else
        return true;

    return false;
}

static int keys_page(bool first)
{
    static const char *const labels[] = {
        "New &Master Key:", "Master Key &again:", "New &User Key:", "User Key a&gain:"};
    char *values[] = {c.new_master, c.again_master, c.new_user, c.again_user};

    return configure_fields_page(
        "Security keys",
        "The Master Key and the User Key, each typed twice, as they are shown as stars. Either case of a letter "
        "is the same. The disk keeps the Master Key, \\DOS64\\USER.SYS the User Key.",
        labels, values, sizeof(c.new_master), 4, valid_keys, true, first);
}

static bool new_keys(void) { return c.security == SECURITY_ON; }

static const char *security_action(void)
{
    if(c.security == SECURITY_KEEP) return NULL;

    // The partitions' types change with it: DR-DOS's secured ones on an MBR disk, DOS64's GUID on a GPT one.
    if(c.security == SECURITY_OFF) return "Disk security turned off, the partitions' types back to plain";

    return c.secured ? "Disk security's keys changed" : "Disk security turned on, the partitions' types secured";
}

static bool security_act(char *why, size_t size)
{
    int64_t r = dos64_security_set(c.secured ? c.master : NULL, c.security == SECURITY_ON ? c.new_master : NULL,
                                   c.security == SECURITY_ON ? c.new_user : NULL);

    if(r >= 0) return true;

    snprintf(why, size, "%s",
             r == DOS64_E_NOT_SUPPORTED      ? "Disk security needs DOS64 started from a partitioned disk."
             : r == DOS64_E_INVALID_PASSWORD ? "The Master Key was not right; security is as it was."
             : r == DOS64_E_INVALID_NAME     ? "A key was not valid; security is as it was."
                                             : "The disk could not be written; security may be as it was.");
    return false;
}

static void apply_protection(void)
{
    if(c.protect == c.was_protect && !dos64_stricmp(c.drives, c.was_drives) && !strcmp(c.days, c.was_days) &&
       !strcmp(c.percent, c.was_percent))
        return;

    config_text *ini = configure_text(FILE_UNDELETE);
    char         letters[27];

    drive_letters(c.drives, letters);

    if(c.protect != c.was_protect || dos64_stricmp(c.drives, c.was_drives))
        for(char letter = 'A'; letter <= 'Z'; letter++)
        {
            char key[2] = {letter, 0}, entries[16] = "";
            bool chosen = c.protect != PROTECT_NONE && strchr(letters, letter);

            // The Tracker's entries of a drive it had already are kept.
            config_ini_value(configure_original(FILE_UNDELETE), "mirror.drives", key, entries, sizeof(entries));
            config_ini_remove(ini, "sentry.drives", key);
            config_ini_remove(ini, "mirror.drives", key);

            if(chosen)
                config_ini_set(ini, c.protect == PROTECT_SENTRY ? "sentry.drives" : "mirror.drives", key,
                               c.protect == PROTECT_TRACKER ? entries : "");
        }

    if(strcmp(c.days, c.was_days)) config_ini_set(ini, "configuration", "days", c.days);

    if(strcmp(c.percent, c.was_percent)) config_ini_set(ini, "configuration", "percentage", c.percent);

    if(c.protect == PROTECT_NONE)
        config_remove_command_for(configure_text(FILE_AUTOEXEC), "UNDELETE", "/LOAD");
    else
        config_set_command_for(configure_text(FILE_AUTOEXEC), "UNDELETE", "/LOAD", "UNDELETE /LOAD");
}

/** The IFS= lines of each driver whose check changed: a line added, or every line taken out. */
static void apply_fsds(void)
{
    for(unsigned i = 0; i < c.fsd_count; i++)
    {
        char name[13], line[300];

        if(c.fsd_checks[i] == c.was_fsd_checks[i]) continue;

        // The boot drive's driver is loaded with or without its line, whose parameters stay.
        if(!c.fsd_checks[i] && !dos64_stricmp(c.fsd_names[i], c.boot_fsd)) continue;

        snprintf(name, sizeof(name), "%.*s", (int)strcspn(c.fsd_names[i], "."), c.fsd_names[i]);

        if(!c.fsd_checks[i])
        {
            config_remove_ifs(configure_text(FILE_CONFIG), name);
            continue;
        }

        snprintf(line, sizeof(line), "IFS=%s\\%s", configure.directory, c.fsd_names[i]);

        // UDF.IFS goes before CDFS.IFS, so that it takes the discs with both file systems (D396).
        if(!dos64_stricmp(name, "UDF"))
            config_set_ifs_before(configure_text(FILE_CONFIG), name, line, "CDFS");
        else
            config_set_ifs(configure_text(FILE_CONFIG), name, line);
    }
}

static void apply(void)
{
    config_text *autoexec = configure_text(FILE_AUTOEXEC);

    apply_fsds();
    apply_protection();

    // LOGIN asks for a key at each start while security is on.
    if(c.security == SECURITY_ON && config_find_install(configure_original(FILE_CONFIG), "LOGIN") < 0)
    {
        char line[600];

        snprintf(line, sizeof(line), "INSTALL=%s\\LOGIN.EXE %s", configure.directory, configure.directory);
        config_set_install(configure_text(FILE_CONFIG), "LOGIN", line);
    }
    else if(c.security == SECURITY_OFF)
        config_remove_install(configure_text(FILE_CONFIG), "LOGIN");

    if(c.mirror != c.was_mirror || dos64_stricmp(c.mirror_drives, c.was_mirror_drives))
    {
        if(!c.mirror)
            config_remove_command(autoexec, "MIRROR");
        else
        {
            char letters[27], line[200];

            drive_letters(c.mirror_drives, letters);
            drives_text(letters, line + 7, sizeof(line) - 7);
            memcpy(line, "MIRROR ", 7);

            if(c.mirror_rest[0]) snprintf(line + strlen(line), sizeof(line) - strlen(line), " %s", c.mirror_rest);

            config_set_command(autoexec, "MIRROR", line);
        }
    }

    if(c.xdf != c.was_xdf)
    {
        if(c.xdf)
            config_set_command(autoexec, "XDF", "XDF");
        else
            config_remove_command(autoexec, "XDF");
    }
}

static const configure_page pages[] = {
    {         "File systems",             fsds_page,    have_fsds},
    {    "Delete protection",       protection_page,         NULL},
    {     "Protected drives", protected_drives_page,    protected},
    { "Delete Sentry's days",             days_page,       sentry},
    {"Delete Sentry's space",          percent_page,       sentry},
    {   "MIRROR at start-up",           mirror_page,         NULL},
    {  "Drives MIRROR saves",    mirror_drives_page,     mirrored},
    {        "XDF diskettes",              xdf_page,  have_floppy},
    {        "Disk security",         security_page,         NULL},
    {           "Master Key",           master_page, needs_master},
    {        "Security keys",             keys_page,     new_keys},
};

const configure_subject configure_disks = {"Disks",         read,        apply, pages, sizeof(pages) / sizeof(pages[0]),
                                           security_action, security_act};