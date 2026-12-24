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
 * @file edit.h
 * @brief CONFIGURE's edits of CONFIG.SYS and AUTOEXEC.BAT: one directive or command set, added or removed, every
 * other line kept as it was.
 *
 * Makes no system call, so that the host's unit tests check it. CONFIG.SYS's directives are looked for in its common
 * part: the lines before its first block, [name], and those of its [COMMON] blocks; one that is not there is added
 * at the end of that part. AUTOEXEC.BAT's commands are found by the program they run, however it is written.
 */

#ifndef DOS64_CONFIGURE_EDIT_H
#define DOS64_CONFIGURE_EDIT_H

#include <stdbool.h>
#include <stddef.h>

/** The file in the root of the drive DOS64 was installed on, until its first start has run CONFIGURE. */
#define CONFIG_FIRST_BOOT "1STBOOT"

#ifdef __cplusplus
extern "C"
{
#endif

    /** A text file's lines, without their ends, and whether they ended with CR LF. */
    typedef struct
    {
        char **lines;
        size_t count, capacity;
        bool   crlf;
    } config_text;

    /** Splits @p length bytes into lines; an empty text has none. False when memory ran out. */
    bool config_text_read(config_text *text, const char *data, size_t length);

    /** The lines joined again, each ended as they were, CR LF for a text that had none: malloc()'s, or NULL. */
    char *config_text_write(const config_text *text, size_t *length);

    void config_text_free(config_text *text);

    /** A copy of @p from in @p to: false when memory ran out, @p to then empty. */
    bool config_text_copy(config_text *to, const config_text *from);

    /** Called for each line a text gains, @p kind '+', or loses, '-', in the order of the texts. */
    typedef void (*config_diff_line)(void *context, char kind, const char *line);

    /**
     * The lines @p after gains and loses against @p before, the fewest that make one the other (their longest common
     * lines kept), each given to @p out: a line changed is a line lost and a line gained. False when memory ran out.
     */
    bool config_text_diff(const config_text *before, const config_text *after, config_diff_line out, void *context);

    /** The line of CONFIG.SYS's common part that sets @p name, NAME=value or NAME?=value, or -1. */
    long config_find_directive(const config_text *text, const char *name);

    /** The value @p name is set to, trimmed, in @p value: false when the common part does not set it. */
    bool config_directive_value(const config_text *text, const char *name, char *value, size_t size);

    /** Sets NAME=value, on the line that sets it already, or a new one at the end of the common part. */
    bool config_set_directive(config_text *text, const char *name, const char *value);

    /** Removes every line of the common part that sets @p name. */
    void config_remove_directive(config_text *text, const char *name);

    /**
     * The line of CONFIG.SYS's common part that loads driver @p driver, given as its name without extension, such as
     * ANSI: DEVICE=, DEVICEHIGH= or HIDEVICE=, the driver written with or without its path and extension. -1 when none
     * does.
     */
    long config_find_device(const config_text *text, const char *driver);

    /** What follows the driver on its line, trimmed, in @p arguments: false when no line loads it. */
    bool config_device_arguments(const config_text *text, const char *driver, char *arguments, size_t size);

    /** Puts @p line in the place of the line that loads @p driver, or adds it at the end of the common part. */
    bool config_set_device(config_text *text, const char *driver, const char *line);

    /** Removes every line of the common part that loads @p driver. */
    void config_remove_device(config_text *text, const char *driver);

    /**
     * As config_find_device(), for IFS=, which loads a file system driver: its first line, as several may name the
     * same driver, each an instance of it with other parameters.
     */
    long config_find_ifs(const config_text *text, const char *driver);

    /** Puts @p line in the place of the first line that loads @p driver, or adds it at the end of the common part. */
    bool config_set_ifs(config_text *text, const char *driver, const char *line);

    /**
     * As config_set_ifs(), but a line added goes before the first that loads @p before, when there is one: UDF.IFS's
     * before CDFS.IFS's, so that it takes the discs both read.
     */
    bool config_set_ifs_before(config_text *text, const char *driver, const char *line, const char *before);

    /** Removes every IFS= line of the common part that loads @p driver. */
    void config_remove_ifs(config_text *text, const char *driver);

    /** As config_find_device(), for INSTALL= and INSTALLHIGH=, which start a program: as LOGIN. */
    long config_find_install(const config_text *text, const char *program);

    /** Puts @p line in the place of the line that starts @p program, or adds it at the end of the common part. */
    bool config_set_install(config_text *text, const char *program, const char *line);

    /** Removes every line of the common part that starts @p program. */
    void config_remove_install(config_text *text, const char *program);

    /**
     * The line of AUTOEXEC.BAT that runs @p program, given as its name without extension, such as KEYB: whether it
     * is written KEYB, keyb.exe or C:\\DOS64\\KEYB.EXE, after @, LH or LOADHIGH. -1 when none does.
     */
    long config_find_command(const config_text *text, const char *program);

    /** Puts @p line in the place of the line that runs @p program, or adds it at the end. */
    bool config_set_command(config_text *text, const char *program, const char *line);

    /** Removes every line that runs @p program. */
    void config_remove_command(config_text *text, const char *program);

    /**
     * As config_find_command(), for a line whose first argument is @p argument too, without regard to case and with
     * or without a colon after it: MODE CON, MODE COM2:.
     */
    long config_find_command_for(const config_text *text, const char *program, const char *argument);

    /** Puts @p line in the place of the line that runs @p program for @p argument, or adds it at the end. */
    bool config_set_command_for(config_text *text, const char *program, const char *argument, const char *line);

    /** Removes every line that runs @p program for @p argument. */
    void config_remove_command_for(config_text *text, const char *program, const char *argument);

    /**
     * Removes the lines of AUTOEXEC.BAT that run @p program at the first start only, IF EXIST C:\\1STBOOT CONFIGURE as
     * SETUP writes it, the marker's drive and directory whatever they are: whether there was one.
     */
    bool config_remove_first_boot(config_text *text, const char *program);

    /** Adds @p line at the end of the text. */
    bool config_text_append(config_text *text, const char *line);

    /** Whether the two texts have the same lines. */
    bool config_text_equal(const config_text *a, const config_text *b);

    /** Puts @p line before line @p index, or at the end when @p index is the number of lines. */
    bool config_text_insert(config_text *text, size_t index, const char *line);

    /** Puts @p line in the place of line @p index. */
    bool config_text_replace(config_text *text, size_t index, const char *line);

    /** Removes the lines from @p from to before @p to. */
    void config_text_remove(config_text *text, size_t from, size_t to);

    /// INI files, as NET.CFG, UNDELETE.INI and COMMAND.INI: [section] lines, then key=value lines.

    /**
     * The value of @p key in [@p section], trimmed, in @p value: false when the section does not set it. A NULL section
     * is the whole file, for files whose settings may sit anywhere, as LOADER.INI: a key set in it goes at the end.
     */
    bool config_ini_value(const config_text *text, const char *section, const char *key, char *value, size_t size);

    /**
     * Sets key=value in [@p section]: on the line that sets it already, or a new one after the section's last line
     * that is not blank, the section added at the end when there is none.
     */
    bool config_ini_set(config_text *text, const char *section, const char *key, const char *value);

    /** Removes the lines of [@p section] that set @p key. */
    void config_ini_remove(config_text *text, const char *section, const char *key);

#ifdef __cplusplus
}
#endif

#endif