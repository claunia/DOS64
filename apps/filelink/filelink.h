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
 * @file filelink.h
 * @brief FILELINK's session: what the master and the slave share, and their parts.
 */

#ifndef FILELINK_FILELINK_H
#define FILELINK_FILELINK_H

#include <setjmp.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "link.h"
#include "wire.h"

#define FL_PATH_BYTES 1024

typedef struct
{
    fl_link  link;
    bool     slave;
    bool     keep;      ///< SLAVE /X: no file on the slave is overwritten.
    uint16_t switches;  ///< The request's FL_SWITCH_*.
    uint16_t date;      ///< /D's date.
    long     transferred;
    long     found;  ///< Files the request matched.
    uint16_t peer;   ///< The other end's FL_HELLO version, or 0 for DR DOS's FILELINK.
    jmp_buf  loop;   ///< The slave's: where an abandoned request goes back to.

    // What an abandoned request leaves behind: the file being written is deleted.
    int64_t file;
    char    partial[FL_PATH_BYTES];

    // How the country writes dates, times and numbers.
    int  date_order;
    char date_separator, time_separator, thousands;
    bool clock24;
} fl_session;

/** Sends a frame; a link that fails ends the request, or FILELINK. */
void fl_put(fl_session *s, uint8_t command, const void *data, uint16_t length);

/** Sends FL_REPLY. */
void fl_reply(fl_session *s, uint16_t value);

/**
 * Waits for a frame whose command is in @p wanted (a bit for each command). The master answers the slave's
 * questions, password requests and messages on the way; anything else unexpected is the link lost.
 */
uint8_t fl_expect(fl_session *s, uint32_t wanted);

#define FL_WANT(command) (1u << (command))

/** Waits for FL_REPLY and gives its value. */
uint16_t fl_wait_reply(fl_session *s);

/** A message about a file: shown on the master, sent to it by the slave. Ends the request unless it is a notice. */
void fl_problem(fl_session *s, unsigned message, int64_t error, const char *name);

/** An error that ends the request: the slave tells the master and waits for the next; the master ends. */
_Noreturn void fl_fatal(fl_session *s, unsigned code);

/** Shows the text of a message or an error, for the master; true when it ends the request. */
bool fl_show(const fl_session *s, unsigned kind, unsigned message, int error, const char *name);

/** Ends FILELINK: tells the other end, closes the port. */
_Noreturn void fl_exit(fl_session *s, int code);

/** Sends the files @p spec names, with the session's switches: the master for TRANSMIT, the slave for RECEIVE. */
void fl_send_files(fl_session *s, const char *spec);

/** Takes the files the other end sends into @p spec: the master for RECEIVE, the slave for TRANSMIT. */
void fl_receive_files(fl_session *s, const char *spec, bool list);

/** The slave's half of DIRECTORY. */
void fl_list_files(fl_session *s, const char *spec);

/** The master's half of DIRECTORY. */
void fl_show_files(fl_session *s, const char *spec);

/** The master's question after connecting: which FILELINK the slave is (D246). */
void fl_probe(fl_session *s);

/** SLAVE: answers the master's requests until QUIT or Ctrl-C. */
_Noreturn void fl_serve(fl_session *s);

/** Asks the master's user a question whose answer is one of two keys; true for @p yes. */
bool fl_ask(const char *question, char yes, char no);

/** Reads a password without showing it, as ";PASSWORD", for FL_PASSWORD. */
void fl_read_password(const char *prompt, char *out, size_t size);

/** Formats a packed date and time as the country writes them. */
void fl_format_date(const fl_session *s, uint16_t date, char *out, size_t size);
void fl_format_time(const fl_session *s, uint16_t time, char *out, size_t size);

#endif