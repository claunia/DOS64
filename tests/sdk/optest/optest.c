// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file optest.c
 * @brief Checks the SDK's libopus and opusfile: two seconds of a tone encoded into an Ogg Opus file, which opusfile
 * decodes and seeks in.
 *
 * With "KEEP" the file, TONE.OPS, stays, for other programs to read.
 */

#include <math.h>
#include <ogg/ogg.h>
#include <opus.h>
#include <opusfile.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                             \
    do                                                               \
    {                                                                \
        if(!(condition))                                             \
        {                                                            \
            printf("optest: line %d: %s\n", __LINE__, #condition);   \
            exit(1);                                                 \
        }                                                            \
    } while(0)

#define FRAME   960 /* 20 ms at 48 kHz, which is what Opus in Ogg counts in. */
#define FRAMES  100
#define SAMPLES (FRAME * FRAMES)

static void put_page(FILE *file, const ogg_page *page)
{
    CHECK(fwrite(page->header, 1, (size_t)page->header_len, file) == (size_t)page->header_len);
    CHECK(fwrite(page->body, 1, (size_t)page->body_len, file) == (size_t)page->body_len);
}

static void put_packet(FILE *file, ogg_stream_state *stream, unsigned char *data, long bytes, long number,
                       ogg_int64_t granule, int last, int flush)
{
    ogg_packet packet = {data, bytes, number == 0, last, granule, number};
    ogg_page   page;

    CHECK(ogg_stream_packetin(stream, &packet) == 0);

    while(flush || last ? ogg_stream_flush(stream, &page) != 0 : ogg_stream_pageout(stream, &page) != 0)
        put_page(file, &page);
}

/* The headers of RFC 7845, and the sound. */
static void encode(const char *name)
{
    int              error;
    OpusEncoder     *encoder = opus_encoder_create(48000, 1, OPUS_APPLICATION_AUDIO, &error);
    opus_int32       skip    = 0;
    ogg_stream_state stream;
    unsigned char    head[19] = "OpusHead\1\1";
    unsigned char    tags[]   = "OpusTags\5\0\0\0DOS64\1\0\0\0\x0A\0\0\0TITLE=Tono";
    unsigned char    data[4000];
    float            pcm[FRAME];
    FILE            *file = fopen(name, "wb");

    CHECK(encoder != NULL && error == OPUS_OK && file != NULL);
    CHECK(opus_encoder_ctl(encoder, OPUS_GET_LOOKAHEAD(&skip)) == OPUS_OK);
    CHECK(opus_encoder_ctl(encoder, OPUS_SET_BITRATE(96000)) == OPUS_OK);
    CHECK(ogg_stream_init(&stream, 0x646f73) == 0);
    head[10] = (unsigned char)skip;
    head[11] = (unsigned char)(skip >> 8);
    head[12] = 0x80; /* 48000 */
    head[13] = 0xBB;
    put_packet(file, &stream, head, sizeof(head), 0, 0, 0, 1);
    put_packet(file, &stream, tags, sizeof(tags) - 1, 1, 0, 0, 1);

    for(long frame = 0; frame < FRAMES; frame++)
    {
        for(int i = 0; i < FRAME; i++)
            pcm[i] = 0.5f * sinf(6.2831853f * 400.0f * (float)(frame * FRAME + i) / 48000.0f);

        opus_int32 bytes = opus_encode_float(encoder, pcm, FRAME, data, sizeof(data));

        CHECK(bytes > 0);
        put_packet(file, &stream, data, bytes, frame + 2, (frame + 1) * FRAME, frame == FRAMES - 1, 0);
    }

    ogg_stream_clear(&stream);
    opus_encoder_destroy(encoder);
    CHECK(fclose(file) == 0);
}

/* Reads to the end, comparing the tone's level with what is there. */
static long decode(OggOpusFile *file)
{
    float  pcm[5760];
    double sum = 0;
    long   total = 0;
    int    got;

    while((got = op_read_float(file, pcm, 5760, NULL)) != 0)
    {
        CHECK(got > 0);

        for(int i = 0; i < got; i++)
            sum += (double)pcm[i] * pcm[i];

        total += got;
    }

    /* The mean square of a sine of amplitude 0.5 is 0.125. */
    CHECK(total > 0 && fabs(sum / total - 0.125) < 0.0125);
    return total;
}

int main(int argc, char **argv)
{
    int error;

    CHECK(strstr(opus_get_version_string(), "1.6.1") != NULL);
    encode("TONE.OPS");

    OggOpusFile *file = op_open_file("TONE.OPS", &error);

    CHECK(file != NULL && op_channel_count(file, -1) == 1 && op_seekable(file));

    const char *title = opus_tags_query(op_tags(file, -1), "title", 0);

    CHECK(title != NULL && strcmp(title, "Tono") == 0);

    long total = (long)op_pcm_total(file, -1);

    CHECK(total > SAMPLES - FRAME && total <= SAMPLES);
    CHECK(decode(file) == total);
    CHECK(op_pcm_seek(file, 40000) == 0 && op_pcm_tell(file) == 40000);
    CHECK(decode(file) == total - 40000);
    op_free(file);

    if(argc < 2 || strcmp(argv[1], "KEEP") != 0)
        CHECK(remove("TONE.OPS") == 0);

    puts("optest: ok");
    return 0;
}