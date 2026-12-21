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
 * @file printers.c
 * @brief Network printers: LPTn's output in print jobs on a server's printer share (D266).
 *
 * NET USE LPTn: makes a printer share LPTn's: what LPTn prints goes into a job on the share, which the redirector
 * begins with the printing program's name, the printer's setup string first, and which prints when it ends. As DOS's
 * redirector ended its jobs: when the handle that printed is closed for good, when the program that printed ends while
 * jobs are separate (DOS's default; combined, they go on until flushed), or when it is flushed, by a program or as the
 * printer is disconnected. A job also ends when the redirector fails to take what is printed, so that the next write
 * begins a new one. In text mode, DOS's default, tabs become blanks to the next column of eight, as the printer's
 * column is counted from the last carriage return, line feed or form feed.
 */

#include "core/printers.h"

#include <base/string.h>
#include <dos64/syscalls.h>

typedef struct
{
    bool            used;
    char            unc[260];
    printer_job_ops ops;
    bool            in_job;  ///< A job is begun on the server.
    uint64_t        writer;  ///< The process that printed last into it.
    unsigned        column;  ///< Where the print head is, for tabs.
    unsigned        mode;    ///< DOS64_PRINTER_TEXT or DOS64_PRINTER_BINARY.
    char            setup[DOS64_PRINTER_SETUP_MAX];
    size_t          setup_length;
} printer;

static printer  printers[PRINTERS];
static unsigned jobs = DOS64_PRINTER_SEPARATE;

static printer *printer_of(int index)
{ return index >= 0 && index < PRINTERS && printers[index].used ? &printers[index] : NULL; }

int64_t printers_add(int index, const char *unc, const printer_job_ops *ops)
{
    if(index < 0 || index >= PRINTERS || !unc || !ops || !ops->begin || !ops->write || !ops->end ||
       base_strlen(unc) >= sizeof(printers[index].unc))
        return -DOS64_E_INVALID_PARAMETER;

    printer *p = &printers[index];

    if(p->used) return -DOS64_E_ALREADY_ASSIGNED;

    // The setup string and the mode stay what programs set, as they belong to the printer's name.
    p->used   = true;
    p->ops    = *ops;
    p->in_job = false;
    p->column = 0;
    base_strlcpy(p->unc, unc, sizeof(p->unc));
    return 0;
}

static void end_job(printer *p)
{
    if(!p->in_job) return;

    p->in_job = false;
    p->column = 0;
    p->ops.end(p->ops.context);
}

int64_t printers_remove(int index)
{
    printer *p = printer_of(index);

    if(!p) return -DOS64_E_INVALID_DRIVE;

    end_job(p);
    p->used = false;
    return 0;
}

bool printers_network(int index, char *unc, size_t size)
{
    const printer *p = printer_of(index);

    if(p && unc) base_strlcpy(unc, p->unc, size);

    return p != NULL;
}

/**
 * Writes all of @p data into the job: false when the redirector fails, with its error in @p error. The job then ends,
 * with what the server took, so that the next write begins a new one and does not go on a job the server may have
 * lost.
 */
static bool send(printer *p, const void *data, size_t length, int64_t *error)
{
    const uint8_t *at = data;

    while(length)
    {
        int64_t n = p->ops.write(p->ops.context, at, length);

        if(n <= 0)
        {
            *error = n < 0 ? n : -DOS64_E_WRITE_FAULT;
            end_job(p);
            return false;
        }

        at += n;
        length -= (size_t)n;
    }

    return true;
}

int64_t printers_write(int index, uint64_t process, const char *program, const void *data, size_t length)
{
    printer *p = printer_of(index);
    int64_t  error;

    if(!p) return -DOS64_E_INVALID_DRIVE;

    if(!length) return 0;

    if(!p->in_job)
    {
        int64_t r = p->ops.begin(p->ops.context, program && *program ? program : "DOS64");

        if(r < 0) return r;

        p->in_job = true;
        p->column = 0;

        if(p->setup_length && !send(p, p->setup, p->setup_length, &error)) return error;
    }

    p->writer = process;

    if(p->mode == DOS64_PRINTER_BINARY) return send(p, data, length, &error) ? (int64_t)length : error;

    // Text: tabs become blanks; the rest goes in runs as it is.
    const uint8_t *in = data;
    uint8_t        out[512];
    size_t         used = 0;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t c = in[i];

        if(used + 8 > sizeof(out))
        {
            if(!send(p, out, used, &error)) return error;

            used = 0;
        }

        if(c == '\t')
        {
            do out[used++] = ' ';
            while(++p->column % 8);

            continue;
        }

        out[used++] = c;

        if(c == '\r' || c == '\n' || c == '\f')
            p->column = 0;
        else if(c == '\b')
            p->column -= p->column ? 1 : 0;
        else if(c >= ' ')
            p->column++;
    }

    return used && !send(p, out, used, &error) ? error : (int64_t)length;
}

void printers_closed(int index, uint64_t process)
{
    printer *p = printer_of(index);

    if(p && p->in_job && p->writer == process) end_job(p);
}

void printers_process_ended(uint64_t process)
{
    if(jobs != DOS64_PRINTER_SEPARATE) return;

    for(int i = 0; i < PRINTERS; i++)
        if(printers[i].used && printers[i].in_job && printers[i].writer == process) end_job(&printers[i]);
}

void printers_flush(int index)
{
    for(int i = 0; i < PRINTERS; i++)
        if((index < 0 || i == index) && printers[i].used) end_job(&printers[i]);
}

unsigned printers_jobs(void) { return jobs; }

void printers_set_jobs(unsigned mode)
{
    jobs = mode == DOS64_PRINTER_COMBINED ? DOS64_PRINTER_COMBINED : DOS64_PRINTER_SEPARATE;

    // Separate jobs start now: what was printed before is a job of its own.
    if(jobs == DOS64_PRINTER_SEPARATE) printers_flush(-1);
}

size_t printers_setup(int index, char *out, size_t size)
{
    const printer *p = index >= 0 && index < PRINTERS ? &printers[index] : NULL;
    size_t         n = p ? p->setup_length : 0;

    if(n > size) n = size;

    if(n) base_memcpy(out, p->setup, n);

    return p ? p->setup_length : 0;
}

int64_t printers_set_setup(int index, const char *setup, size_t length)
{
    if(index < 0 || index >= PRINTERS) return -DOS64_E_INVALID_DRIVE;

    if(length > DOS64_PRINTER_SETUP_MAX) return -DOS64_E_INVALID_PARAMETER;

    if(length) base_memcpy(printers[index].setup, setup, length);

    printers[index].setup_length = length;
    return 0;
}

unsigned printers_mode(int index) { return index >= 0 && index < PRINTERS ? printers[index].mode : DOS64_PRINTER_TEXT; }

int64_t printers_set_mode(int index, unsigned mode)
{
    if(index < 0 || index >= PRINTERS) return -DOS64_E_INVALID_DRIVE;

    if(mode > DOS64_PRINTER_BINARY) return -DOS64_E_INVALID_PARAMETER;

    printers[index].mode = mode;
    return 0;
}

void printers_reset(void)
{
    base_memset(printers, 0, sizeof(printers));
    jobs = DOS64_PRINTER_SEPARATE;
}