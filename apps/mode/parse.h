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
 * @file parse.h
 * @brief MODE's command line: what device it names and what it asks of it.
 *
 * The forms are MS-DOS's, PC-DOS's and DR-DOS's:
 *   MODE [device] [/STATUS]
 *   MODE [40|80|BW40|BW80|CO40|CO80|MONO][,lines][,R|L][,T]
 *   MODE CON[:] [COLS=c] [LINES=n] [RATE=r] [DELAY=d]
 *   MODE CON[:] CP|CODEPAGE PREPARE|PREP=((cp[,cp...]) [drive:][path]file.CPI)
 *   MODE CON[:] CP|CODEPAGE SELECT|SEL=cp
 *   MODE CON[:] CP|CODEPAGE REFRESH|REF
 *   MODE CON[:] CP|CODEPAGE [/STATUS|/STA]
 *   MODE COMn[:] baud[,parity[,data[,stop[,retry]]]]
 *   MODE COMn[:] [BAUD=b] [PARITY=p] [DATA=d] [STOP=s] [RETRY=r] [TO=OFF|s] [XON=ON|OFF] [ODSR=ON|OFF]
 *                [OCTS=ON|OFF] [DTR=ON|OFF|HS] [RTS=ON|OFF|HS] [IDSR=ON|OFF] [BREAK[=ms]]
 *   MODE LPTn[:] [cols][,[lines][,retry]]
 *   MODE LPTn[:] [COLS=c] [LINES=l] [RETRY=r]
 *   MODE LPTn[:]=COMm[:]
 * TO= to IDSR= are Windows NT's, TO= taking seconds rather than ON; BREAK, DOS64's, sends a break (250 ms by
 * default). Commas and blanks both separate positional values; an empty one between commas is left as it is. What the
 * command line does not give is left as it is, too: a zero, or '\0' for letters.
 */

#ifndef DOS64_MODE_PARSE_H
#define DOS64_MODE_PARSE_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        MODE_STATUS_ALL,  ///< No device: the status of every one.
        MODE_DISPLAY,     ///< MODE CO80,43 and the like, or MODE CON with COLS=, LINES=, RATE= or DELAY=.
        MODE_CON_STATUS,  ///< MODE CON alone.
        MODE_CODEPAGE,    ///< MODE device CP ...
        MODE_SERIAL,      ///< MODE COMn with settings, or alone for its status.
        MODE_PARALLEL,    ///< MODE LPTn with settings; alone it ends a redirection.
        MODE_REDIRECT,    ///< MODE LPTn=COMm.
    } mode_action;

    typedef enum
    {
        MODE_OK,
        MODE_INVALID_PARAMETER,  ///< mode_request.bad is the value.
        MODE_INVALID_DEVICE,     ///< An unknown device, or a port number out of range; bad is its name.
        MODE_INVALID_BAUD,
        MODE_TOO_MANY,  ///< More values than the form takes; bad is the first one too many.
    } mode_error;

    typedef enum
    {
        MODE_ADAPTER_KEEP,
        MODE_ADAPTER_40,  ///< 40 and 80 keep colour or black and white as it is.
        MODE_ADAPTER_80,
        MODE_ADAPTER_BW40,
        MODE_ADAPTER_BW80,
        MODE_ADAPTER_CO40,
        MODE_ADAPTER_CO80,
        MODE_ADAPTER_MONO,
    } mode_adapter;

    typedef enum
    {
        MODE_CP_STATUS,   ///< CP alone, or CP /STATUS.
        MODE_CP_PREPARE,  ///< codepages[] from cp_file.
        MODE_CP_SELECT,   ///< codepages[0].
        MODE_CP_REFRESH,
    } mode_cp_operation;

/// The most code pages one PREPARE takes, as many as DISPLAY.SYS had room for.
#define MODE_CP_MAX 12

    typedef struct
    {
        mode_action action;
        bool        status;  ///< /STATUS was given.
        unsigned    port;    ///< COM or LPT number, from 1.

        // The console.
        mode_adapter adapter;
        unsigned     columns;   ///< 40 or 80.
        unsigned     lines;     ///< 25, 43 or 50.
        char         shift;     ///< 'R' or 'L'.
        bool         test;      ///< T: the test pattern for aligning the screen.
        unsigned     rate;      ///< 1 to 32.
        unsigned     delay;     ///< 1 to 4.
        const char  *codepage;  ///< What follows CP or CODEPAGE.

        // MODE device CP.
        mode_cp_operation cp_operation;
        unsigned          codepages[MODE_CP_MAX];  ///< PREPARE's, empty places left out; SELECT's one.
        unsigned          codepage_count;
        char              cp_file[260];  ///< PREPARE's font file.

        // Serial and parallel ports.
        unsigned long baud;
        char          parity;           ///< 'N', 'E', 'O', 'M' or 'S'.
        unsigned      data_bits;        ///< 5 to 8.
        unsigned      stop_halves;      ///< Stop bits times two: 2, 3 or 4.
        char          retry;            ///< 'N', 'E', 'B', 'P' or 'R'.
        unsigned      printer_columns;  ///< 80 or 132.
        unsigned      printer_lines;    ///< Lines an inch: 6 or 8.
        unsigned      redirect;         ///< MODE LPTn=COMm: m.
        char          xon;              ///< XON=: 'Y' for ON, 'N' for OFF.
        char          octs;             ///< OCTS=, the same.
        char          odsr;             ///< ODSR=, the same.
        char          idsr;             ///< IDSR=, the same.
        char          dtr;              ///< DTR=: 'Y', 'N', or 'H' for HS.
        char          rts;              ///< RTS=, the same.
        bool          timeout_given;    ///< TO= was given.
        unsigned      timeout;          ///< TO=: seconds, 1 to 3600, or 0 for OFF.
        unsigned      break_ms;         ///< BREAK: milliseconds, 1 to 10000.

        char bad[32];  ///< The value an error is about.
    } mode_request;

    /**
     * Reads MODE's arguments, all of them as one string, into @p request. The string is changed (upper-cased);
     * codepage points into it.
     */
    mode_error mode_parse(char *arguments, mode_request *request);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MODE_PARSE_H