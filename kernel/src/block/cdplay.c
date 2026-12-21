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
 * @file cdplay.c
 * @brief DOS64_SYS_CD_AUDIO: CD drives' audio for programs (D267).
 *
 * Each CD drive letter gets a player (cdaudio.c) the first time it is asked for, on its block device's SCSI commands
 * and a stream of the kernel's on the default sound card, a second long. While one plays on the card, the timer asks
 * for the streams to be filled every 50 ms: the deferred work fills them when no disk operation waits halfway, and
 * waits for the next tick when one does, so that a CD's reads never come in the middle of another command to a drive.
 * Playing goes on when the program that started it ends, as MSCDEX's did.
 */

#include "block/cdplay.h"

#include <base/string.h>
#include <dos64/syscalls.h>

#include "audio/audio.h"
#include "block/block.h"
#include "block/cdaudio.h"
#include "core/syscall.h"
#include "core/work.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "mm/kheap.h"

#define LETTERS    26
#define STREAM     (CD_AUDIO_SECTOR * 75)  ///< A second of a CD's audio.
#define PUMP_TICKS 50

typedef struct
{
    cd_audio      cd;
    block_device *device;
    int           stream;
} player;

static player       *players[LETTERS];
static volatile bool pump_queued, playing, hooked;

static int64_t scsi(void *context, const uint8_t cdb[12], bool in, void *data, uint32_t length)
{
    player            *p = context;
    block_scsi_request r;

    base_memset(&r, 0, sizeof(r));
    base_memcpy(r.cdb, cdb, 12);
    r.cdb_length = 12;
    r.direction  = !length ? BLOCK_SCSI_NONE : in ? BLOCK_SCSI_IN : BLOCK_SCSI_OUT;
    r.buffer     = data;
    r.length     = length;
    r.timeout    = 10000;

    block_status status = block_scsi(p->device, &r);

    if(status == BLOCK_NO_MEDIA || status == BLOCK_MEDIA_CHANGED) return -DOS64_E_NOT_READY;

    if(status == BLOCK_UNSUPPORTED) return -DOS64_E_INVALID_FUNCTION;

    if(status == BLOCK_OK && r.status == 0) return 0;

    // The sense key: not ready, an illegal request (a command the drive does not have), or another failure.
    switch(r.sense[2] & 0x0F)
    {
        case 0x02:
            return -DOS64_E_NOT_READY;
        case 0x05:
            return -DOS64_E_INVALID_FUNCTION;
        default:
            return -DOS64_E_READ_FAULT;
    }
}

static int64_t open(void *context)
{
    player            *p      = context;
    const audio_format format = {44100, 2, 16};
    int                n      = audio_kernel_open(&format, STREAM, true);

    if(n < 0) return n;

    p->stream = n;
    return 0;
}

static uint32_t room(void *context) { return audio_kernel_room(((player *)context)->stream); }

static uint32_t queued(void *context) { return audio_kernel_queued(((player *)context)->stream); }

static uint32_t write(void *context, const void *data, uint32_t length)
{ return audio_kernel_write(((player *)context)->stream, data, length); }

static void close(void *context)
{
    player *p = context;

    audio_kernel_close(p->stream);
    p->stream = -1;
}

static void volume(void *context, uint8_t left, uint8_t right)
{ audio_kernel_volume(((player *)context)->stream, left, right); }

/** Whether a player plays on the sound card: the timer then fills the streams. */
static void note_playing(void)
{
    bool any = false;

    for(int i = 0; i < LETTERS; i++)
        if(players[i] && players[i]->cd.digital && players[i]->cd.state == DOS64_CD_PLAYING) any = true;

    playing = any;
}

static void pump(void *argument)
{
    (void)argument;

    // Not in the middle of another command to a drive: the next tick tries again.
    if(!work_is_busy())
    {
        for(int i = 0; i < LETTERS; i++)
            if(players[i]) cd_audio_pump(&players[i]->cd);

        note_playing();
    }

    pump_queued = false;
}

static void tick(uint64_t ticks)
{
    if(playing && !pump_queued && ticks % PUMP_TICKS == 0)
    {
        pump_queued = true;

        if(!work_defer(pump, NULL)) pump_queued = false;
    }
}

/** The player of drive @p index, 0 for A:: NULL, with @p error set, when it is not a CD drive or has no memory. */
static player *player_of(int index, int64_t *error)
{
    const drive *d = index >= 0 && index < LETTERS ? drives_get(index) : NULL;

    if(!d || d->kind != DRIVE_CDROM || !d->device)
    {
        *error = SYSCALL_ERROR(DOS64_E_INVALID_DRIVE);
        return NULL;
    }

    player *p = players[index];

    // A drive that came again, as a USB drive plugged in once more, is another device.
    if(p && p->device != d->device)
    {
        cd_audio_stop(&p->cd);
        kfree(p);
        p = players[index] = NULL;
    }

    if(!p)
    {
        if(!(p = kmalloc(sizeof(*p))))
        {
            *error = SYSCALL_ERROR(DOS64_E_NO_MEMORY);
            return NULL;
        }

        const cd_audio_ops ops = {scsi, open, room, queued, write, close, volume, p};

        p->device = d->device;
        p->stream = -1;
        cd_audio_init(&p->cd, &ops);
        players[index] = p;
    }

    return p;
}

static int64_t sys_cd_audio(syscall_frame *frame)
{
    int64_t  error;
    player  *p  = player_of((int)SYSCALL_ARG0(frame) - 1, &error);
    uint64_t op = SYSCALL_ARG1(frame), a = SYSCALL_ARG2(frame), b = SYSCALL_ARG3(frame);
    int64_t  r;

    if(!p) return error;

    if(!hooked) hooked = timer_on_tick(tick);

    switch(op)
    {
        case DOS64_CD_TOC:
        case DOS64_CD_STATUS:
        {
            uint32_t size;

            if((r = user_read(&size, (const void *)a, sizeof(size))) < 0) return r;

            if(size < sizeof(size)) return SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER);

            if(op == DOS64_CD_TOC)
            {
                dos64_cd_toc *toc = kmalloc(sizeof(*toc));

                if(!toc) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

                toc->size = size;
                r         = cd_audio_read_toc(&p->cd, toc);

                if(r >= 0) r = user_write((void *)a, toc, size < sizeof(*toc) ? size : sizeof(*toc));

                kfree(toc);
            }
            else
            {
                dos64_cd_audio_status status = {.size = size};

                r = cd_audio_status(&p->cd, &status);

                if(r >= 0) r = user_write((void *)a, &status, size < sizeof(status) ? size : sizeof(status));
            }

            break;
        }
        case DOS64_CD_PLAY:
            r = a > UINT32_MAX || b > UINT32_MAX ? SYSCALL_ERROR(DOS64_E_INVALID_PARAMETER)
                                                 : cd_audio_play(&p->cd, (uint32_t)a, (uint32_t)b);
            break;
        case DOS64_CD_STOP:
            r = cd_audio_stop(&p->cd);
            break;
        case DOS64_CD_PAUSE:
            r = cd_audio_pause(&p->cd);
            break;
        case DOS64_CD_RESUME:
            r = cd_audio_resume(&p->cd);
            break;
        case DOS64_CD_VOLUME:
            r = cd_audio_volume(&p->cd, (uint8_t)a, (uint8_t)(a >> 8));
            break;
        default:
            r = SYSCALL_ERROR(DOS64_E_INVALID_FUNCTION);
            break;
    }

    note_playing();
    return r;
}

void cd_audio_syscalls_init(void) { syscall_register(DOS64_SYS_CD_AUDIO, sys_cd_audio); }