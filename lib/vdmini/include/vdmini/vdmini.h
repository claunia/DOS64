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
 * @file vdmini.h
 * @brief VDM.INI's memory settings, and HIMEM's, EMM386's and DPMS's command lines that change them.
 *
 * VDM.INI is in DOSBox Staging's configuration format: [section] lines, then name = value lines, with # and ;
 * starting comments. Reading takes the last value of a name in its section; changing one keeps the rest of the file
 * as it is, comments and line ends included.
 *
 * HIMEM, EMM386 and DPMS do not stay in memory: they set what the VDM gives its programs, from the next program on.
 *   HIMEM [/switch[:value]...]     MS-DOS's HIMEM.SYS switches, which concern hardware and are accepted; XMS is on,
 *                                  or off with /OFF (DOS64's)
 *   EMM386 [ON|OFF|AUTO] [W=ON|OFF] [memory] [NOEMS] [NOVCPI] [RAM[=range]] [option=value...]
 *                                  MS-DOS's command and device forms: without a word, only the state is shown
 *   DPMS [ON|OFF]                  the native DPMI host, on unless OFF
 */

#ifndef DOS64_VDMINI_VDMINI_H
#define DOS64_VDMINI_VDMINI_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Finds @p name in @p section of the @p length bytes at @p text, both without regard to case, and copies its value,
     * without blanks around it, to @p value (@p size bytes, NUL-terminated, cut to fit). The last one counts.
     */
    bool vdmini_get(const char *text, size_t length, const char *section, const char *name, char *value, size_t size);

    /**
     * Writes the @p length bytes at @p text to @p out (@p size bytes) with @p name set to @p value in @p section: each
     * line that has it gets the value; without one, a line is added after the section's last setting, or the section is
     * added at the end of the file. Returns the length written, or 0 when @p out is too small.
     */
    size_t vdmini_set(const char *text, size_t length, const char *section, const char *name, const char *value,
                      char *out, size_t size);

    /** What the VDM gives its programs, as VDM.INI says, or DOSBox's and DOS64's defaults where it says nothing. */
    typedef struct vdmini_state
    {
        bool xms;        ///< [dos] xms: XMS and the HMA.
        bool umb;        ///< [dos] umb: upper memory blocks.
        bool ems;        ///< [dos] ems is not off.
        bool vcpi;       ///< [dos] ems = emm386: EMS as EMM386 gives it, VCPI included.
        bool dpmi_host;  ///< [dpmi] host is not off: DOS64's native DPMI host.
    } vdmini_state;

    /** Reads the state from VDM.INI's @p length bytes at @p text. */
    void vdmini_read(const char *text, size_t length, vdmini_state *state);

    /** A setting a command line changes: left as it is, off or on. */
    typedef enum vdmini_change
    {
        VDMINI_SAME = -1,
        VDMINI_OFF  = 0,
        VDMINI_ON   = 1,
    } vdmini_change;

    /** What a command line asks for. */
    typedef struct vdmini_changes
    {
        vdmini_change xms, umb, ems, vcpi, dpmi_host;
        bool          weitek;  ///< EMM386 W=ON: a Weitek coprocessor, which there is not.
    } vdmini_changes;

    /** How a command line was read. */
    typedef enum vdmini_result
    {
        VDMINI_RUN,   ///< Make the changes, then show the state.
        VDMINI_HELP,  ///< /? was given.
        VDMINI_BAD,   ///< A word was not understood: it is in the caller's buffer.
    } vdmini_result;

    /**
     * Reads HIMEM's, EMM386's or DPMS's @p arguments into @p changes. On VDMINI_BAD, the word not understood is copied
     * to
     * @p bad (@p size bytes).
     */
    vdmini_result vdmini_himem(const char *arguments, vdmini_changes *changes, char *bad, size_t size);
    vdmini_result vdmini_emm386(const char *arguments, vdmini_changes *changes, char *bad, size_t size);
    vdmini_result vdmini_dpms(const char *arguments, vdmini_changes *changes, char *bad, size_t size);

    /**
     * Writes VDM.INI's @p length bytes at @p text to @p out (@p size bytes) with @p changes made, using @p scratch (as
     * big as @p out) on the way. Returns the length written, or 0 when the buffers are too small.
     */
    size_t vdmini_apply(const char *text, size_t length, const vdmini_changes *changes, char *out, char *scratch,
                        size_t size);

    /**
     * VDM.INI's path, in @p path (@p size bytes): in the VDM directory beside the program, whose path is @p program, or
     * else in \DOS64\VDM on the drive of @p comspec, or C:.
     */
    void vdmini_path(const char *program, const char *comspec, char *path, size_t size);

    /** How vdmini_update went. */
    typedef enum vdmini_file
    {
        VDMINI_FILE_OK,
        VDMINI_FILE_UNREADABLE,  ///< VDM.INI could not be read, or is too big.
        VDMINI_FILE_UNWRITABLE,  ///< VDM.INI could not be written: it is as it was, or was not there.
    } vdmini_file;

    /**
     * Reads VDM.INI at @p path, makes @p changes, and writes it back when they change it. @p state gets the settings as
     * they are after. A missing file is an empty one.
     */
    vdmini_file vdmini_update(const char *path, const vdmini_changes *changes, vdmini_state *state);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VDMINI_VDMINI_H