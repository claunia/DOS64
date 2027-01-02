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
 * @file mt32test.c
 * @brief libmt32emu on DOS64: a synthesizer opened with stand-in ROMs, which plays a sine wave timbre sent to it.
 *
 * Roland's ROMs cannot be distributed. As Munt's own tests do, this one gives the library empty ROMs that carry the
 * checksums of the MT-32's version 2.07, with only the limits of the system exclusive messages filled in.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MT32EMU_API_TYPE 1
#include <mt32emu/mt32emu.h>

#define CHECK(condition)                                          \
    do                                                            \
    {                                                             \
        if(!(condition))                                          \
        {                                                         \
            printf("mt32test: line %d: %s\n", __LINE__, #condition); \
            exit(1);                                              \
        }                                                         \
    } while(0)

#define CONTROL_SIZE 131072
#define PCM_SIZE     524288

static mt32emu_bit8u control_rom[CONTROL_SIZE];
static mt32emu_bit8u pcm_rom[PCM_SIZE];

static const mt32emu_sha1_digest control_sha1 = "47b52adefedaec475c925e54340e37673c11707c";
static const mt32emu_sha1_digest pcm_sha1     = "f6b1eebc4b2d200ec6d3d21d51325d5b48c60252";

/** A patch that takes a timbre of one synthesized partial, a sine wave, and the timbre. */
static const mt32emu_bit8u patch[]  = {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x19, 0x0C,
                                       0x00, 0x00, 0x00, 0x64, 0x00};
static const mt32emu_bit8u timbre[] = {
    0x02, 0x00, 0x00, 'T',  'e',  's',  't',  '-',  's',  'i',  'n',  'e',  '.',  0x00, 0x00, 0x01, 0x00,
    0x18, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x00, 0x0B, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x32, 0x00, 0x0C, 0x00, 0x0C, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64, 0x64, 0x64, 0x64};

/** The peak of one side of interleaved stereo samples. */
static int peak_of(const mt32emu_bit16s *samples, size_t frames, int side)
{
    int peak = 0;

    for(size_t i = 0; i < frames; i++)
    {
        if(abs(samples[i * 2 + side]) > peak) peak = abs(samples[i * 2 + side]);
    }

    return peak;
}

int main(void)
{
    static mt32emu_bit16s    samples[44100 * 2];
    mt32emu_report_handler_i handler = {NULL};
    mt32emu_rom_info         info;

    CHECK(!strcmp(mt32emu_get_library_version_string(), "2.8.6"));

    /* a ROM's file is read, and is not one it knows */
    FILE *file = fopen("rom-\xC3\xA9.bin", "wb");

    CHECK(file);
    CHECK(fwrite(control_rom, 1, CONTROL_SIZE, file) == CONTROL_SIZE);
    CHECK(fclose(file) == 0);
    CHECK(mt32emu_identify_rom_file(&info, "rom-\xC3\xA9.bin", NULL) == MT32EMU_RC_ROM_NOT_IDENTIFIED);
    CHECK(remove("rom-\xC3\xA9.bin") == 0);
    CHECK(mt32emu_identify_rom_file(&info, "NO.ROM", NULL) == MT32EMU_RC_FILE_NOT_FOUND);

    mt32emu_context context = mt32emu_create_context(handler, NULL);

    CHECK(context);
    CHECK(mt32emu_open_synth(context) == MT32EMU_RC_MISSING_ROMS);

    /* the largest values the system exclusive messages take: for rhythm, patches, the system and timbres */
    memset(control_rom + 0x48B9, 0x7F, 4);
    memset(control_rom + 0x48BD, 0x7F, 16);
    memset(control_rom + 0x48D6, 0x7F, 23);
    memset(control_rom + 0x48ED, 0x7F, 72);
    CHECK(mt32emu_add_rom_data(context, control_rom, CONTROL_SIZE, &control_sha1) == MT32EMU_RC_ADDED_CONTROL_ROM);
    CHECK(mt32emu_add_rom_data(context, pcm_rom, PCM_SIZE, &pcm_sha1) == MT32EMU_RC_ADDED_PCM_ROM);

    /* resampled from the MT-32's own rate */
    mt32emu_set_stereo_output_samplerate(context, 44100);
    CHECK(mt32emu_open_synth(context) == MT32EMU_RC_OK);
    CHECK(mt32emu_get_actual_stereo_output_samplerate(context) == 44100);

    mt32emu_render_bit16s(context, samples, 1024);
    CHECK(peak_of(samples, 1024, 0) == 0 && peak_of(samples, 1024, 1) == 0);

    /* a note on the second channel, which the first part plays, to the right */
    mt32emu_write_sysex(context, 1, patch, sizeof(patch));
    mt32emu_write_sysex(context, 1, timbre, sizeof(timbre));
    CHECK(mt32emu_play_msg(context, 0x91 | 60 << 8 | 127 << 16) == MT32EMU_RC_OK);
    mt32emu_render_bit16s(context, samples, 44100);
    CHECK(mt32emu_is_active(context));
    CHECK(peak_of(samples, 44100, 1) > 1000);
    CHECK(peak_of(samples, 44100, 0) < peak_of(samples, 44100, 1) / 100);

    mt32emu_close_synth(context);
    mt32emu_free_context(context);
    printf("mt32test: ok\n");

    return 0;
}