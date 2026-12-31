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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file settings.h
 * @brief The files CPANEL edits, with the exact key semantics their readers use (D409).
 */

#ifndef CPANEL_SETTINGS_H
#define CPANEL_SETTINGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../configure/edit.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CP_SAPPHIRE_INI "C:\\DOS64\\SAPPHIRE.INI"
#define CP_LOADER_INI   "\\EFI\\DOS64\\LOADER.INI"
#define CP_LOADER_BAK   "\\EFI\\DOS64\\LOADER.BAK"

    /** A line-edited system file and the original its changes are compared with. Zero-initialize before first use. */
    typedef struct
    {
        char        path[300];
        char        backup[300];
        bool        exists;
        config_text original;
        config_text text;
    } cp_text_file;

    /** SAPPHIRE.INI's Scale key, with SAPPHIRE.EXE's exact recognition and atoi() value semantics. */
    int cp_settings_scale_read(const char *path);

    /** Writes one canonical Scale key, removing every key SAPPHIRE.EXE would recognize and preserving all other
     *  bytes. The complete output is built before the original file is replaced. */
    bool cp_settings_scale_write(const char *path, int scale);

    /** The last valid resolution= LOADER.INI gives, as "keep" or canonical WIDTHxHEIGHT; false when none does. */
    bool cp_settings_resolution_read(const uint8_t *data, size_t size, char *value, size_t value_size);

    /** Builds LOADER.INI without every resolution= key, plus one canonical WIDTHxHEIGHT when @p resolution is not
     *  NULL or empty. Every other byte and the existing line-ending style are kept. Returns malloc()'s output,
     *  including for an empty result, or NULL when the size is invalid or memory ran out. */
    uint8_t *cp_settings_resolution_write(const uint8_t *data, size_t size, const char *resolution,
                                          size_t *output_size);

    /** Reads a whole file, returning NULL when it is absent, empty or memory is short; @p size is always set. */
    void *cp_settings_read_file(const char *path, size_t *size);

    /** Opens a line-edited file and its backup path, with empty texts when the file does not exist. */
    bool cp_settings_text_open(cp_text_file *file, const char *path, const char *backup);

    /** Frees a line-edited file's two texts. */
    void cp_settings_text_close(cp_text_file *file);

    /** Whether the edited text differs from the original. */
    bool cp_settings_text_changed(const cp_text_file *file);

    /** Writes a changed file, keeping the old one as its backup; an unchanged file is not touched. */
    /** Keeps AUTOEXEC.BAT's line that starts Sapphire last when it was last as read: the lines the categories
     *  added after it go before it, as they would otherwise run only once Sapphire is left. */
    void cp_settings_keep_sapphire_last(cp_text_file *file);

    bool cp_settings_text_write(cp_text_file *file);

    /** Makes a changed AUTOEXEC.BAT start with @ECHO OFF, as CONFIGURE does. */
    bool cp_settings_autoexec_echo_off(cp_text_file *file);

#ifdef __cplusplus
}
#endif

#endif