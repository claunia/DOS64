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
 * @file pipes.c
 * @brief Runs two roles of one program joined by pipes (D253), as a port of a program that forks does: a sender that
 * reads a file and a receiver that sums it, each a thread, with a pipe each way.
 *
 * Built with the SDK, as a user would build it. The sender reads C:\\DOS64.SYS and writes it to the receiver in pieces
 * larger than the pipe, so each waits for the other again and again; the receiver sends back the bytes it counted and
 * their sum, which the sender compares with its own. It reports on AUX: "PIPES.EXE: all passed" or the mask of failed
 * checks, which is also its exit code.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <threads.h>

#include <dos64/dos64.h>
#include <dos64/pipe.h>

#define AUX 3

typedef struct
{
    dos64_pipe *in, *out;
    uint64_t    switches;  ///< Times the role found nothing to read at once: the other had to run first.
} role;

typedef struct
{
    uint64_t bytes, sum;
} answer;

/** The receiver: reads until the sender closes, then answers with what it saw. */
static int receiver(void *argument)
{
    role          *r = argument;
    answer         a = {0, 0};
    static uint8_t piece[5000];
    int64_t        n;

    for(;;)
    {
        if(!dos64_pipe_waiting(r->in)) r->switches++;

        if((n = dos64_pipe_read(r->in, piece, sizeof(piece))) <= 0) break;

        a.bytes += (uint64_t)n;

        for(int64_t i = 0; i < n; i++) a.sum += piece[i];
    }

    dos64_pipe_close_read(r->in);
    dos64_pipe_write(r->out, &a, sizeof(a));
    dos64_pipe_close_write(r->out);

    return 7;
}

int main(void)
{
    int            failed = 0, result = 0;
    role           there = {dos64_pipe_open(8192), dos64_pipe_open(64), 0};
    answer         mine = {0, 0}, theirs = {0, 0};
    static uint8_t block[30000];
    thrd_t         other;
    char           line[96];

    // The receiver's pipes are the sender's, the other way round.
    role back = {there.in, there.out, 0};

    if(!there.in || !there.out) failed |= 1 << 0;

    FILE *file = fopen("C:\\DOS64.SYS", "rb");

    if(!file) failed |= 1 << 1;

    if(!failed && thrd_create(&other, receiver, &back) != thrd_success) failed |= 1 << 2;

    if(!failed)
    {
        size_t n;

        while((n = fread(block, 1, sizeof(block), file)) > 0)
        {
            mine.bytes += n;

            for(size_t i = 0; i < n; i++) mine.sum += block[i];

            // More than the pipe holds: the write lets the receiver run until all of it went.
            if(dos64_pipe_write(there.in, block, n) != (int64_t)n) failed |= 1 << 3;
        }

        dos64_pipe_close_write(there.in);

        if(dos64_pipe_read_all(there.out, &theirs, sizeof(theirs)) != (int64_t)sizeof(theirs)) failed |= 1 << 4;
        if(dos64_pipe_read(there.out, block, 1) != 0) failed |= 1 << 5;

        dos64_pipe_close_read(there.out);

        if(thrd_join(other, &result) != thrd_success || result != 7) failed |= 1 << 6;
        if(theirs.bytes != mine.bytes || theirs.sum != mine.sum) failed |= 1 << 7;
        if(mine.bytes < 1024 * 1024) failed |= 1 << 8;               // The kernel is larger than that.
        if(back.switches < mine.bytes / 8192 / 2) failed |= 1 << 9;  // The roles took turns, not one after the other.
    }

    if(file) fclose(file);

    int n = failed ? snprintf(line, sizeof(line), "PIPES.EXE: failed 0x%08x\r\n", failed)
                   : snprintf(line, sizeof(line), "PIPES.EXE: all passed, %llu bytes in %llu turns\r\n",
                              (unsigned long long)mine.bytes, (unsigned long long)back.switches);

    dos64_write(AUX, line, (size_t)n);

    return failed;
}