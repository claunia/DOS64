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
 * @file vorbistest.c
 * @brief Checks the SDK's libvorbis: a second of sound encoded into an Ogg file and decoded from it again.
 *
 * With "KEEP" the file, VORBIS.OGG, stays, for other programs to read.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisenc.h>
#include <vorbis/vorbisfile.h>

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if(!(condition))                                                       \
        {                                                                      \
            printf("vorbistest: line %d: %s\n", __LINE__, #condition);         \
            exit(1);                                                           \
        }                                                                      \
    } while(0)

#define RATE    44100
#define SAMPLES 44100

/* Two tones, one in each channel. */
static float sample_of(int channel, long at)
{
    return 0.5f * sinf(6.2831853f * (channel == 0 ? 400.0f : 250.0f) * (float)at / RATE);
}

static void put_page(FILE *file, const ogg_page *page)
{
    CHECK(fwrite(page->header, 1, (size_t)page->header_len, file) == (size_t)page->header_len);
    CHECK(fwrite(page->body, 1, (size_t)page->body_len, file) == (size_t)page->body_len);
}

static void encode(const char *name)
{
    vorbis_info      info;
    vorbis_comment   comment;
    vorbis_dsp_state dsp;
    vorbis_block     block;
    ogg_stream_state stream;
    ogg_page         page;
    ogg_packet       packet, codes, books;
    FILE            *file = fopen(name, "wb");

    CHECK(file != NULL);
    vorbis_info_init(&info);
    CHECK(vorbis_encode_init_vbr(&info, 2, RATE, 0.5f) == 0);
    vorbis_comment_init(&comment);
    vorbis_comment_add_tag(&comment, "TITLE", "Dos tonos");
    CHECK(vorbis_analysis_init(&dsp, &info) == 0 && vorbis_block_init(&dsp, &block) == 0);
    CHECK(ogg_stream_init(&stream, 0x646f73) == 0);
    CHECK(vorbis_analysis_headerout(&dsp, &comment, &packet, &codes, &books) == 0);
    ogg_stream_packetin(&stream, &packet);
    ogg_stream_packetin(&stream, &codes);
    ogg_stream_packetin(&stream, &books);

    while(ogg_stream_flush(&stream, &page) != 0)
        put_page(file, &page);

    for(long done = 0, end = 0; !end;)
    {
        long count = SAMPLES - done < 1024 ? SAMPLES - done : 1024;

        if(count > 0)
        {
            float **buffer = vorbis_analysis_buffer(&dsp, (int)count);

            for(int channel = 0; channel < 2; channel++)
                for(long i = 0; i < count; i++)
                    buffer[channel][i] = sample_of(channel, done + i);
        }

        /* No samples say that the sound is over. */
        CHECK(vorbis_analysis_wrote(&dsp, (int)count) == 0);
        done += count;

        while(vorbis_analysis_blockout(&dsp, &block) == 1)
        {
            CHECK(vorbis_analysis(&block, NULL) == 0 && vorbis_bitrate_addblock(&block) == 0);

            while(vorbis_bitrate_flushpacket(&dsp, &packet) == 1)
            {
                ogg_stream_packetin(&stream, &packet);

                while(ogg_stream_pageout(&stream, &page) != 0)
                {
                    put_page(file, &page);
                    end |= ogg_page_eos(&page);
                }
            }
        }
    }

    ogg_stream_clear(&stream);
    vorbis_block_clear(&block);
    vorbis_dsp_clear(&dsp);
    vorbis_comment_clear(&comment);
    vorbis_info_clear(&info);
    CHECK(fclose(file) == 0);
}

/* Reads from where the file is to its end, and adds the error against what was encoded, from @p at. */
static long decode_from(OggVorbis_File *file, long at, double *signal, double *noise)
{
    float **pcm;
    int     section;
    long    total = 0, got;

    while((got = ov_read_float(file, &pcm, 1024, &section)) != 0)
    {
        CHECK(got > 0);

        for(int channel = 0; channel < 2; channel++)
            for(long i = 0; i < got; i++)
            {
                double wanted = sample_of(channel, at + total + i), error = pcm[channel][i] - wanted;

                *signal += wanted * wanted;
                *noise += error * error;
            }

        total += got;
    }

    return total;
}

int main(int argc, char **argv)
{
    OggVorbis_File file;
    double         signal = 0, noise = 0;

    CHECK(strstr(vorbis_version_string(), "1.3.7") != NULL);
    encode("VORBIS.OGG");

    CHECK(ov_fopen("VORBIS.OGG", &file) == 0);
    CHECK(ov_info(&file, -1)->channels == 2 && ov_info(&file, -1)->rate == RATE);
    CHECK(strcmp(vorbis_comment_query(ov_comment(&file, -1), "title", 0), "Dos tonos") == 0);
    CHECK(ov_seekable(&file) && ov_pcm_total(&file, -1) == SAMPLES);
    CHECK(decode_from(&file, 0, &signal, &noise) == SAMPLES);
    CHECK(signal > 0 && noise < signal / 100); /* 20 dB under the sound, at the least. */

    signal = noise = 0;
    CHECK(ov_pcm_seek(&file, 30000) == 0 && ov_pcm_tell(&file) == 30000);
    CHECK(decode_from(&file, 30000, &signal, &noise) == SAMPLES - 30000);
    CHECK(signal > 0 && noise < signal / 100);
    CHECK(ov_clear(&file) == 0);

    if(argc < 2 || strcmp(argv[1], "KEEP") != 0)
        CHECK(remove("VORBIS.OGG") == 0);

    puts("vorbistest: ok");
    return 0;
}