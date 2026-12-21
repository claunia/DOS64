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
 * @file cdaudio.c
 * @brief A CD drive's audio, played on the sound card or by the drive (D267).
 *
 * MSCDEX's audio requests asked the drive to play, and its sound came out of the drive's own analog output, which a
 * cable took to the sound card. Drives on USB, and most machines now, have no such cable, so the audio sectors are read
 * instead, with READ CD, and played in a stream of the kernel's on the sound card: 2352 bytes a sector, 16-bit stereo
 * at 44.1 kHz, 75 sectors a second. The stream is kept full by cd_audio_pump(), called often while it plays; where
 * the sound is is the sector read last less what waits in the stream. Pausing closes the stream, dropping what waited,
 * and resuming opens it again from the sector paused at. A drive that cannot read audio sectors, or a computer without
 * a sound card, gets the drive's own commands instead: PLAY AUDIO MSF, PAUSE/RESUME, STOP PLAY/SCAN, READ SUB-CHANNEL
 * for where it is, and the audio control mode page for the volume.
 *
 * The drive and the stream come as calls, so that the tests can stand in for both.
 */

#include "block/cdaudio.h"

#include <base/string.h>

#define TOC_BYTES (4 + 100 * 8)

#define READ_SUB_CHANNEL 0x42
#define READ_TOC         0x43
#define PLAY_AUDIO_MSF   0x47
#define PAUSE_RESUME     0x4B
#define STOP_PLAY_SCAN   0x4E
#define MODE_SELECT_10   0x55
#define MODE_SENSE_10    0x5A
#define READ_CD          0xBE

/// READ SUB-CHANNEL's audio status.
#define AUDIO_PLAYING   0x11
#define AUDIO_PAUSED    0x12
#define AUDIO_COMPLETED 0x13
#define AUDIO_ERROR     0x14

#define AUDIO_PAGE 0x0E  ///< The CD audio control mode page.

static uint32_t be32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

void cd_audio_msf(uint32_t lba, uint8_t msf[3])
{
    lba += CD_MSF_OFFSET;
    msf[0] = (uint8_t)(lba / (60 * 75));
    msf[1] = (uint8_t)(lba / 75 % 60);
    msf[2] = (uint8_t)(lba % 75);
}

void cd_audio_init(cd_audio *cd, const cd_audio_ops *ops)
{
    base_memset(cd, 0, sizeof(*cd));
    cd->ops   = *ops;
    cd->state = DOS64_CD_STOPPED;
    cd->left = cd->right = 255;
}

static int64_t command(cd_audio *cd, const uint8_t cdb[12], bool in, void *data, uint32_t length)
{ return cd->ops.scsi(cd->ops.context, cdb, in, data, length); }

bool cd_audio_parse_toc(const uint8_t *data, size_t length, dos64_cd_toc *toc)
{
    if(length < 4) return false;

    size_t  total = ((size_t)data[0] << 8 | data[1]) + 2;
    uint8_t first = data[2], last = data[3];
    bool    lead_out = false;

    if(total > length) total = length;

    if(!first || first > last || last > 99) return false;

    base_memset(toc->tracks, 0, sizeof(toc->tracks));
    toc->first = first;
    toc->last  = last;

    for(size_t at = 4; at + 8 <= total; at += 8)
    {
        const uint8_t *d      = data + at;
        uint8_t        number = d[2];

        if(number == 0xAA)
        {
            toc->lead_out = be32(d + 4);
            lead_out      = true;
        }
        else if(number >= first && number <= last)
        {
            dos64_cd_track *t = &toc->tracks[number - first];

            t->number  = number;
            t->control = d[1] & 0x0F;
            t->start   = be32(d + 4);
        }
    }

    // Every track, in order, and the lead-out after them.
    for(unsigned i = 0; i <= (unsigned)(last - first); i++)
        if(toc->tracks[i].number != first + i || (i && toc->tracks[i].start < toc->tracks[i - 1].start)) return false;

    return lead_out && toc->lead_out > toc->tracks[last - first].start;
}

int64_t cd_audio_read_toc(cd_audio *cd, dos64_cd_toc *toc)
{
    uint8_t cdb[12] = {READ_TOC, 0, 0, 0, 0, 0, 0, TOC_BYTES >> 8, TOC_BYTES & 0xFF};
    int64_t r       = command(cd, cdb, true, cd->buffer, TOC_BYTES);

    cd->have_toc = false;

    if(r < 0) return r;

    if(!cd_audio_parse_toc(cd->buffer, TOC_BYTES, &cd->toc)) return -DOS64_E_NOT_READY;

    cd->have_toc = true;

    if(toc)
    {
        uint32_t size = toc->size;

        *toc      = cd->toc;
        toc->size = size;
    }

    return 0;
}

/** Reads @p count audio sectors from @p lba into the buffer. */
static int64_t read_audio(cd_audio *cd, uint32_t lba, uint32_t count)
{
    uint8_t cdb[12] = {READ_CD, 0x04, 0, 0, 0, 0, 0, 0, (uint8_t)count, 0x10, 0, 0};

    put_be32(cdb + 2, lba);
    return command(cd, cdb, true, cd->buffer, count * CD_AUDIO_SECTOR);
}

static void close_stream(cd_audio *cd)
{
    if(cd->streaming) cd->ops.close(cd->ops.context);

    cd->streaming = false;
}

static int64_t open_stream(cd_audio *cd)
{
    int64_t r = cd->ops.open(cd->ops.context);

    if(r < 0) return r;

    cd->streaming = true;
    cd->ops.volume(cd->ops.context, cd->left, cd->right);
    return 0;
}

/** Where the sound is, on the sound card: the sector read last, less what waits in the stream. */
static uint32_t digital_position(cd_audio *cd)
{
    uint32_t waiting = cd->streaming ? (cd->ops.queued(cd->ops.context) + CD_AUDIO_SECTOR - 1) / CD_AUDIO_SECTOR : 0;
    uint32_t at      = cd->next - (waiting < cd->next - cd->start ? waiting : cd->next - cd->start);

    return at < cd->end ? at : cd->end;
}

/** Fills the stream from the disc, as far as it has room. */
static int64_t fill(cd_audio *cd)
{
    while(cd->next < cd->end)
    {
        uint32_t room  = cd->ops.room(cd->ops.context) / CD_AUDIO_SECTOR;
        uint32_t count = cd->end - cd->next;

        if(count > CD_AUDIO_READ) count = CD_AUDIO_READ;

        if(count > room) count = room;

        if(!count) break;

        int64_t r = read_audio(cd, cd->next, count);

        if(r < 0) return r;

        cd->ops.write(cd->ops.context, cd->buffer, count * CD_AUDIO_SECTOR);
        cd->next += count;
    }

    return 0;
}

void cd_audio_pump(cd_audio *cd)
{
    if(!cd->digital || cd->state != DOS64_CD_PLAYING) return;

    int64_t r = fill(cd);

    if(r < 0)
    {
        cd->error   = (int32_t)r;
        cd->stopped = digital_position(cd);
        close_stream(cd);
        cd->state = DOS64_CD_STOPPED;
        return;
    }

    // All read and all played: the range is done.
    if(cd->next >= cd->end && !cd->ops.queued(cd->ops.context))
    {
        close_stream(cd);
        cd->stopped = cd->end;
        cd->state   = DOS64_CD_STOPPED;
    }
}

/** READ SUB-CHANNEL's current position: the drive's audio status, or a negated DOS64_E_* code. */
static int64_t sub_channel(cd_audio *cd, uint32_t *position, uint8_t *track, uint8_t *index)
{
    uint8_t cdb[12] = {READ_SUB_CHANNEL, 0, 0x40, 0x01, 0, 0, 0, 0, 16};
    uint8_t q[16]   = {0};
    int64_t r       = command(cd, cdb, true, q, sizeof(q));

    if(r < 0) return r;

    if(position) *position = be32(q + 8);

    if(track) *track = q[6];

    if(index) *index = q[7];

    return q[1];
}

int64_t cd_audio_stop(cd_audio *cd)
{
    // Where it was, for the position a stopped drive tells.
    if(cd->state == DOS64_CD_PAUSED)
        cd->stopped = cd->paused;
    else if(cd->state == DOS64_CD_PLAYING && cd->digital)
        cd->stopped = digital_position(cd);
    else if(cd->state == DOS64_CD_PLAYING && sub_channel(cd, &cd->stopped, NULL, NULL) < 0)
        cd->stopped = cd->start;

    if(cd->state != DOS64_CD_STOPPED && !cd->digital)
    {
        uint8_t stop[12]  = {STOP_PLAY_SCAN};
        uint8_t pause[12] = {PAUSE_RESUME};

        // Drives that have no STOP PLAY/SCAN pause.
        if(command(cd, stop, false, NULL, 0) < 0) command(cd, pause, false, NULL, 0);
    }

    close_stream(cd);
    cd->state = DOS64_CD_STOPPED;
    return 0;
}

int64_t cd_audio_play(cd_audio *cd, uint32_t start, uint32_t sectors)
{
    // The table of contents again: the disc may have changed.
    int64_t r = cd_audio_read_toc(cd, NULL);

    if(r < 0) return r;

    if(!sectors || start >= cd->toc.lead_out || sectors > cd->toc.lead_out - start) return -DOS64_E_INVALID_PARAMETER;

    cd_audio_stop(cd);
    cd->start = cd->next = start;
    cd->end              = start + sectors;
    cd->error            = 0;

    // On the sound card, when the drive reads audio sectors.
    if(open_stream(cd) == 0)
    {
        if(fill(cd) == 0 && cd->next > start)
        {
            cd->digital = true;
            cd->state   = DOS64_CD_PLAYING;
            return 0;
        }

        close_stream(cd);
    }

    // The drive plays it, to its own output.
    uint8_t cdb[12] = {PLAY_AUDIO_MSF};

    cd_audio_msf(start, cdb + 3);
    cd_audio_msf(cd->end, cdb + 6);

    if((r = command(cd, cdb, false, NULL, 0)) < 0) return r;

    cd->digital = false;
    cd->state   = DOS64_CD_PLAYING;
    return 0;
}

int64_t cd_audio_pause(cd_audio *cd)
{
    if(cd->state != DOS64_CD_PLAYING) return cd->state == DOS64_CD_PAUSED ? 0 : -DOS64_E_INVALID_FUNCTION;

    if(cd->digital)
    {
        cd->paused = digital_position(cd);
        close_stream(cd);
    }
    else
    {
        uint8_t cdb[12] = {PAUSE_RESUME};
        int64_t r       = command(cd, cdb, false, NULL, 0);

        if(r < 0) return r;

        if(sub_channel(cd, &cd->paused, NULL, NULL) < 0) cd->paused = cd->start;
    }

    cd->state = DOS64_CD_PAUSED;
    return 0;
}

int64_t cd_audio_resume(cd_audio *cd)
{
    if(cd->state != DOS64_CD_PAUSED) return -DOS64_E_INVALID_FUNCTION;

    if(cd->digital)
    {
        int64_t r = open_stream(cd);

        if(r < 0) return r;

        cd->next  = cd->paused;
        cd->state = DOS64_CD_PLAYING;
        cd_audio_pump(cd);
        return 0;
    }

    uint8_t cdb[12] = {PAUSE_RESUME, 0, 0, 0, 0, 0, 0, 0, 0x01};
    int64_t r       = command(cd, cdb, false, NULL, 0);

    if(r < 0) return r;

    cd->state = DOS64_CD_PLAYING;
    return 0;
}

int64_t cd_audio_volume(cd_audio *cd, uint8_t left, uint8_t right)
{
    cd->left  = left;
    cd->right = right;

    if(cd->streaming) cd->ops.volume(cd->ops.context, left, right);

    // The drive's own output too, through the audio control page, where the drive has it.
    uint8_t sense[12] = {MODE_SENSE_10, 0x08, AUDIO_PAGE, 0, 0, 0, 0, 0, 24};
    uint8_t page[24]  = {0};

    if(command(cd, sense, true, page, sizeof(page)) == 0 && (page[8] & 0x3F) == AUDIO_PAGE)
    {
        uint8_t select[12] = {MODE_SELECT_10, 0x10, 0, 0, 0, 0, 0, 0, 24};

        page[0] = page[1] = 0;
        page[8] &= 0x3F;
        page[17] = left;
        page[19] = right;
        command(cd, select, false, page, sizeof(page));
    }

    return 0;
}

/** The track of sector @p lba, from the table of contents. */
static const dos64_cd_track *track_of(const cd_audio *cd, uint32_t lba)
{
    const dos64_cd_track *found = NULL;

    for(unsigned i = 0; cd->have_toc && i <= (unsigned)(cd->toc.last - cd->toc.first); i++)
        if(cd->toc.tracks[i].start <= lba) found = &cd->toc.tracks[i];

    return found;
}

int64_t cd_audio_status(cd_audio *cd, dos64_cd_audio_status *status)
{
    uint32_t position = cd->state == DOS64_CD_PAUSED ? cd->paused : cd->stopped;
    uint8_t  track = 0, index = 0;

    if(cd->digital && cd->state == DOS64_CD_PLAYING)
    {
        position = digital_position(cd);

        if(cd->next >= cd->end && !cd->ops.queued(cd->ops.context))
        {
            close_stream(cd);
            cd->stopped = position = cd->end;
            cd->state              = DOS64_CD_STOPPED;
        }
    }
    else if(!cd->digital && cd->state != DOS64_CD_STOPPED)
    {
        int64_t audio = sub_channel(cd, &position, &track, &index);

        if(audio == AUDIO_COMPLETED || audio == AUDIO_ERROR || audio < 0)
        {
            if(audio == AUDIO_ERROR) cd->error = -DOS64_E_READ_FAULT;

            if(audio < 0) cd->error = (int32_t)audio;

            cd->stopped = position = audio == AUDIO_COMPLETED ? cd->end : position;
            cd->state              = DOS64_CD_STOPPED;
        }
        else if(audio == AUDIO_PAUSED)
            cd->state = DOS64_CD_PAUSED;
    }

    const dos64_cd_track *t = track_of(cd, position);

    if(!track && t)
    {
        track = t->number;
        index = 1;
    }

    uint32_t size = status->size;

    base_memset(status, 0, sizeof(*status) < size ? sizeof(*status) : size);
    status->size     = size;
    status->state    = cd->state;
    status->track    = track;
    status->index    = index;
    status->digital  = cd->digital;
    status->position = position;
    status->relative = t && position >= t->start ? position - t->start : 0;
    status->start    = cd->start;
    status->end      = cd->end;
    status->left     = cd->left;
    status->right    = cd->right;
    status->error    = cd->error;
    return 0;
}