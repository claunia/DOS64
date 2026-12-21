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
 * @file cdaudio.h
 * @brief A CD drive's audio, played on the sound card or by the drive (D267).
 */

#ifndef DOS64_KERNEL_BLOCK_CDAUDIO_H
#define DOS64_KERNEL_BLOCK_CDAUDIO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>

#define CD_AUDIO_SECTOR 2352  ///< Bytes of an audio sector: 588 frames of 16-bit stereo at 44.1 kHz.
#define CD_AUDIO_READ   8     ///< Sectors one READ CD reads at most.
#define CD_MSF_OFFSET   150   ///< Sector 0 is MSF 00:02:00.

/** The drive and the sound card, as the kernel gives them, or the tests. */
typedef struct
{
    /** Runs a 12-byte command, its data from the drive when @p in: 0, or a negated DOS64_E_* code. */
    int64_t (*scsi)(void *context, const uint8_t cdb[12], bool in, void *data, uint32_t length);
    /** Opens the stream the audio sectors play in, 44.1 kHz 16-bit stereo: 0, or a negated code without a card. */
    int64_t (*open)(void *context);
    /** Bytes the stream takes now. */
    uint32_t (*room)(void *context);
    /** Bytes written to the stream that have not played yet. */
    uint32_t (*queued)(void *context);
    /** Writes to the stream: the bytes it took. */
    uint32_t (*write)(void *context, const void *data, uint32_t length);
    /** Closes the stream, dropping what had not played. */
    void (*close)(void *context);
    /** The stream's volume, each channel 0 to 255. */
    void (*volume)(void *context, uint8_t left, uint8_t right);
    void *context;
} cd_audio_ops;

/** One drive's player. */
typedef struct
{
    cd_audio_ops ops;
    uint8_t      state;    ///< DOS64_CD_STOPPED, PLAYING or PAUSED.
    bool         digital;  ///< Played on the sound card, rather than by the drive.
    bool         streaming;
    uint32_t     start, end;  ///< The range playing, end the sector after it.
    uint32_t     next;        ///< On the sound card: the next sector to read.
    uint32_t     paused;      ///< Where it paused.
    uint32_t     stopped;     ///< Where it stopped: the range's end when it played to it, as a drive tells it.
    uint8_t      left, right;
    int32_t      error;
    bool         have_toc;
    dos64_cd_toc toc;
    uint8_t      buffer[CD_AUDIO_SECTOR * CD_AUDIO_READ];
} cd_audio;

/** Sets up a player on @p ops: stopped, full volume. */
void cd_audio_init(cd_audio *cd, const cd_audio_ops *ops);

/** Sector @p lba as minutes, seconds and frames, with the two seconds before sector 0. */
void cd_audio_msf(uint32_t lba, uint8_t msf[3]);

/** Reads READ TOC's answer, format 0 with logical addresses, into @p toc: false when it is not one. */
bool cd_audio_parse_toc(const uint8_t *data, size_t length, dos64_cd_toc *toc);

/** Reads the disc's table of contents: 0, or a negated DOS64_E_* code. */
int64_t cd_audio_read_toc(cd_audio *cd, dos64_cd_toc *toc);

/** Plays @p sectors from @p start: on the sound card when the drive reads them, else by the drive. */
int64_t cd_audio_play(cd_audio *cd, uint32_t start, uint32_t sectors);

int64_t cd_audio_stop(cd_audio *cd);
int64_t cd_audio_pause(cd_audio *cd);
int64_t cd_audio_resume(cd_audio *cd);

/** Each channel's volume, 0 to 255. */
int64_t cd_audio_volume(cd_audio *cd, uint8_t left, uint8_t right);

/** What it plays, and where. */
int64_t cd_audio_status(cd_audio *cd, dos64_cd_audio_status *status);

/** On the sound card: reads what the stream has room for, and notes the end. Called often while it plays. */
void cd_audio_pump(cd_audio *cd);

#endif  // DOS64_KERNEL_BLOCK_CDAUDIO_H