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
 * @file protocol.h
 * @brief The parts of an FTP client (RFC 959, 2228, 2428) that need no network: replies, passive answers, commands.
 *
 * A server's reply is one line, "123 text", or several: "123-text" up to a line that starts with the same code and a
 * space. PASV's answer names an address and a port as six numbers, "(h1,h2,h3,h4,p1,p2)"; EPSV's only a port,
 * "(|||port|)", with any delimiter. Command lines typed at the "ftp>" prompt are split into words, and words in
 * double quotes keep their spaces.
 */

#ifndef DOS64_FTP_PROTOCOL_H
#define DOS64_FTP_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FTP_LINE_MAX 1024

    /** A reply being read. */
    typedef struct
    {
        int  code;      ///< Its code, once the first line is read; 0 before.
        bool multiple;  ///< It has more lines than one.
        bool complete;
        char first[FTP_LINE_MAX];  ///< Its first line.
        char last[FTP_LINE_MAX];   ///< Its last line, which ends it.
    } ftp_reply;

    /** Starts reading a reply. */
    void ftp_reply_start(ftp_reply *reply);

    /** Reads @p line, without its CR LF: true when it ends the reply. A first line without a code gives code 0. */
    bool ftp_reply_line(ftp_reply *reply, const char *line);

    /** Reads PASV's answer @p text: the address, its first number in the top byte, and the port. */
    bool ftp_parse_pasv(const char *text, uint32_t *address, uint16_t *port);

    /** Reads EPSV's answer @p text: the port. */
    bool ftp_parse_epsv(const char *text, uint16_t *port);

    /**
     * Splits @p line into at most @p max words, in place: their count. A word in double quotes keeps its spaces;
     * the quotes go.
     */
    int ftp_split(char *line, char **words, int max);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_FTP_PROTOCOL_H