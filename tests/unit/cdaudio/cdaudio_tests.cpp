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
 * @file cdaudio_tests.cpp
 * @brief Tests of the kernel's CD audio: a simulated drive and sound card, played digitally and by the drive.
 */

extern "C"
{
#include "block/cdaudio.h"
}

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

namespace
{

/// A disc: a data track at 0, audio tracks at 1000 and 2000, the lead-out at 3000.
struct Drive
{
    bool                 reads_audio   = true;  ///< READ CD of audio sectors works.
    int64_t              read_error    = 0;     ///< READ CD fails with this from read_fails_at on.
    uint32_t             read_fails_at = UINT32_MAX;
    std::vector<uint8_t> commands;  ///< The opcodes, in order.
    uint8_t              play_msf[6]  = {};
    uint8_t              audio_status = 0x15;
    uint32_t             q_position   = 0;
    uint8_t              volume[2]    = {};
    uint32_t             sectors_read = 0;
};

/// A sound card's stream: what it holds, and how much room it has.
struct Stream
{
    bool     card     = true;
    bool     open     = false;
    uint32_t capacity = 20 * CD_AUDIO_SECTOR;
    uint32_t queued   = 0;
    uint64_t written  = 0;
    uint8_t  left = 0, right = 0;
    uint32_t first_sector = 0;  ///< The sector number the first bytes written carry.
};

Drive  drive;
Stream stream;

uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

void put_track(uint8_t *d, uint8_t number, uint8_t control, uint32_t lba)
{
    d[1] = control;
    d[2] = number;
    d[4] = (uint8_t)(lba >> 24);
    d[5] = (uint8_t)(lba >> 16);
    d[6] = (uint8_t)(lba >> 8);
    d[7] = (uint8_t)lba;
}

int64_t scsi(void *, const uint8_t cdb[12], bool, void *data, uint32_t length)
{
    auto *out = static_cast<uint8_t *>(data);

    drive.commands.push_back(cdb[0]);

    switch(cdb[0])
    {
        case 0x43:  // READ TOC
            std::memset(out, 0, length);
            out[1] = 2 + 4 * 8;
            out[2] = 1;
            out[3] = 3;
            put_track(out + 4, 1, 0x14, 0);
            put_track(out + 12, 2, 0x10, 1000);
            put_track(out + 20, 3, 0x10, 2000);
            put_track(out + 28, 0xAA, 0x10, 3000);
            return 0;
        case 0xBE:  // READ CD
        {
            if(!drive.reads_audio) return -DOS64_E_INVALID_FUNCTION;

            uint32_t lba = be32(cdb + 2);

            if(lba + cdb[8] > drive.read_fails_at) return drive.read_error;

            // Each sector's bytes are its number's low byte, to see which were read.
            for(uint32_t i = 0; i < cdb[8]; i++)
                std::memset(out + i * CD_AUDIO_SECTOR, (uint8_t)(lba + i), CD_AUDIO_SECTOR);

            drive.sectors_read += cdb[8];
            return 0;
        }
        case 0x47:  // PLAY AUDIO MSF
            std::memcpy(drive.play_msf, cdb + 3, 6);
            drive.audio_status = 0x11;
            return 0;
        case 0x4B:  // PAUSE/RESUME
            drive.audio_status = (cdb[8] & 1) ? 0x11 : 0x12;
            return 0;
        case 0x4E:  // STOP PLAY/SCAN
            drive.audio_status = 0x15;
            return 0;
        case 0x42:  // READ SUB-CHANNEL
            std::memset(out, 0, length);
            out[1]  = drive.audio_status;
            out[6]  = 2;
            out[7]  = 1;
            out[8]  = (uint8_t)(drive.q_position >> 24);
            out[9]  = (uint8_t)(drive.q_position >> 16);
            out[10] = (uint8_t)(drive.q_position >> 8);
            out[11] = (uint8_t)drive.q_position;
            return 0;
        case 0x5A:  // MODE SENSE(10)
            std::memset(out, 0, length);
            out[8] = 0x0E;
            out[9] = 0x0E;
            return 0;
        case 0x55:  // MODE SELECT(10)
            drive.volume[0] = out[17];
            drive.volume[1] = out[19];
            return 0;
        default:
            return -DOS64_E_INVALID_FUNCTION;
    }
}

int64_t open(void *)
{
    if(!stream.card) return -DOS64_E_NOT_READY;

    stream.open   = true;
    stream.queued = 0;
    return 0;
}

uint32_t room(void *) { return stream.capacity - stream.queued; }

uint32_t queued(void *) { return stream.queued; }

uint32_t write(void *, const void *data, uint32_t length)
{
    if(!stream.written) stream.first_sector = *static_cast<const uint8_t *>(data);

    stream.queued += length;
    stream.written += length;
    return length;
}

void close(void *) { stream.open = false; }

void volume(void *, uint8_t left, uint8_t right)
{
    stream.left  = left;
    stream.right = right;
}

/** The card plays @p sectors of what waits. */
void played(uint32_t sectors)
{
    uint32_t bytes = sectors * CD_AUDIO_SECTOR;

    stream.queued -= bytes < stream.queued ? bytes : stream.queued;
}

class CdAudio : public ::testing::Test
{
protected:
    cd_audio *cd = new cd_audio;

    void SetUp() override
    {
        drive  = Drive();
        stream = Stream();

        const cd_audio_ops ops = {scsi, open, room, queued, write, close, volume, nullptr};

        cd_audio_init(cd, &ops);
    }

    void TearDown() override { delete cd; }

    dos64_cd_audio_status status()
    {
        dos64_cd_audio_status s = {};

        s.size = sizeof(s);
        cd_audio_status(cd, &s);
        return s;
    }
};

}  // namespace

TEST_F(CdAudio, SectorsAreMinutesSecondsAndFramesTwoSecondsOn)
{
    uint8_t msf[3];

    cd_audio_msf(0, msf);
    EXPECT_EQ(msf[0], 0);
    EXPECT_EQ(msf[1], 2);
    EXPECT_EQ(msf[2], 0);
    cd_audio_msf(4500 + 74, msf);
    EXPECT_EQ(msf[0], 1);
    EXPECT_EQ(msf[1], 2);
    EXPECT_EQ(msf[2], 74);
}

TEST_F(CdAudio, TheTableOfContentsIsTheDiscs)
{
    dos64_cd_toc toc = {};

    toc.size = sizeof(toc);
    ASSERT_EQ(cd_audio_read_toc(cd, &toc), 0);
    EXPECT_EQ(toc.size, sizeof(toc));
    EXPECT_EQ(toc.first, 1);
    EXPECT_EQ(toc.last, 3);
    EXPECT_EQ(toc.lead_out, 3000u);
    EXPECT_EQ(toc.tracks[0].control & DOS64_CD_TRACK_DATA, DOS64_CD_TRACK_DATA);
    EXPECT_EQ(toc.tracks[1].start, 1000u);
    EXPECT_EQ(toc.tracks[2].number, 3);
    EXPECT_EQ(toc.tracks[2].control & DOS64_CD_TRACK_DATA, 0);
}

TEST_F(CdAudio, ARangeOffTheDiscIsRefused)
{
    EXPECT_EQ(cd_audio_play(cd, 3000, 1), -DOS64_E_INVALID_PARAMETER);
    EXPECT_EQ(cd_audio_play(cd, 2990, 20), -DOS64_E_INVALID_PARAMETER);
    EXPECT_EQ(cd_audio_play(cd, 1000, 0), -DOS64_E_INVALID_PARAMETER);
}

TEST_F(CdAudio, TheSoundCardPlaysWhatIsReadAndTheEndStopsIt)
{
    ASSERT_EQ(cd_audio_play(cd, 1000, 50), 0);
    EXPECT_TRUE(stream.open);
    EXPECT_EQ(stream.first_sector, (uint8_t)1000);
    EXPECT_EQ(stream.queued, 20u * CD_AUDIO_SECTOR);  // As much as the stream takes.

    dos64_cd_audio_status s = status();

    EXPECT_EQ(s.state, DOS64_CD_PLAYING);
    EXPECT_EQ(s.digital, 1);
    EXPECT_EQ(s.position, 1000u);
    EXPECT_EQ(s.track, 2);
    EXPECT_EQ(s.relative, 0u);

    played(12);
    s = status();
    EXPECT_EQ(s.position, 1012u);
    EXPECT_EQ(s.relative, 12u);

    // The rest, read as the card makes room.
    for(int i = 0; i < 10; i++)
    {
        cd_audio_pump(cd);
        played(20);
    }

    cd_audio_pump(cd);
    EXPECT_EQ(drive.sectors_read, 50u);
    s = status();
    EXPECT_EQ(s.state, DOS64_CD_STOPPED);
    EXPECT_EQ(s.position, 1050u);  // Where it stopped, as a drive tells it.
    EXPECT_FALSE(stream.open);
}

TEST_F(CdAudio, PausingOnTheSoundCardResumesWhereItWas)
{
    ASSERT_EQ(cd_audio_play(cd, 2000, 100), 0);
    played(7);
    ASSERT_EQ(cd_audio_pause(cd), 0);
    EXPECT_FALSE(stream.open);

    dos64_cd_audio_status s = status();

    EXPECT_EQ(s.state, DOS64_CD_PAUSED);
    EXPECT_EQ(s.position, 2007u);
    EXPECT_EQ(s.track, 3);

    stream.written = 0;
    ASSERT_EQ(cd_audio_resume(cd), 0);
    EXPECT_TRUE(stream.open);
    EXPECT_EQ(stream.first_sector, (uint8_t)2007);
    EXPECT_EQ(status().state, DOS64_CD_PLAYING);
    EXPECT_EQ(cd_audio_resume(cd), -DOS64_E_INVALID_FUNCTION);

    // Stopped, it is where it stopped.
    played(5);
    ASSERT_EQ(cd_audio_stop(cd), 0);
    EXPECT_EQ(status().position, 2012u);
}

TEST_F(CdAudio, ADriveThatReadsNoAudioPlaysItself)
{
    drive.reads_audio = false;
    ASSERT_EQ(cd_audio_play(cd, 1000, 75 * 20), 0);
    EXPECT_FALSE(stream.open);

    // 00:02:00 + 1000 sectors is 00:15:25; 20 s more, 00:35:25.
    const uint8_t expected[6] = {0, 15, 25, 0, 35, 25};

    EXPECT_EQ(std::memcmp(drive.play_msf, expected, 6), 0);

    drive.q_position        = 1300;
    dos64_cd_audio_status s = status();

    EXPECT_EQ(s.state, DOS64_CD_PLAYING);
    EXPECT_EQ(s.digital, 0);
    EXPECT_EQ(s.position, 1300u);
    EXPECT_EQ(s.track, 2);

    ASSERT_EQ(cd_audio_pause(cd), 0);
    EXPECT_EQ(status().state, DOS64_CD_PAUSED);
    ASSERT_EQ(cd_audio_resume(cd), 0);
    EXPECT_EQ(status().state, DOS64_CD_PLAYING);

    drive.audio_status         = 0x13;  // Completed.
    dos64_cd_audio_status done = status();

    EXPECT_EQ(done.state, DOS64_CD_STOPPED);
    EXPECT_EQ(done.position, 2500u);
}

TEST_F(CdAudio, WithoutASoundCardTheDrivePlays)
{
    stream.card = false;
    ASSERT_EQ(cd_audio_play(cd, 1000, 10), 0);
    EXPECT_EQ(drive.commands.back(), 0x47);
    EXPECT_EQ(status().digital, 0);
    ASSERT_EQ(cd_audio_stop(cd), 0);
    EXPECT_EQ(drive.commands.back(), 0x4E);
}

TEST_F(CdAudio, TheVolumeGoesToTheStreamAndTheDrive)
{
    ASSERT_EQ(cd_audio_play(cd, 1000, 10), 0);
    EXPECT_EQ(stream.left, 255);
    ASSERT_EQ(cd_audio_volume(cd, 128, 64), 0);
    EXPECT_EQ(stream.left, 128);
    EXPECT_EQ(stream.right, 64);
    EXPECT_EQ(drive.volume[0], 128);
    EXPECT_EQ(drive.volume[1], 64);
    EXPECT_EQ(status().right, 64);
}

TEST_F(CdAudio, AReadErrorStopsItAndIsTold)
{
    drive.read_fails_at = 1030;
    drive.read_error    = -DOS64_E_READ_FAULT;
    ASSERT_EQ(cd_audio_play(cd, 1000, 60), 0);
    played(20);
    cd_audio_pump(cd);
    played(20);
    cd_audio_pump(cd);

    dos64_cd_audio_status s = status();

    EXPECT_EQ(s.state, DOS64_CD_STOPPED);
    EXPECT_EQ(s.error, -DOS64_E_READ_FAULT);
}