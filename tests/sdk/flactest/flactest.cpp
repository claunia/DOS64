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
 * @file flactest.cpp
 * @brief Checks the SDK's libFLAC and libFLAC++: sound encoded on several threads into FLAC and Ogg FLAC files,
 * decoded bit for bit, seeked in and tagged.
 *
 * With "KEEP" the files, FLAC.FLA and FLAC.OGA, stay, for other programs to read.
 */

#include <FLAC++/decoder.h>
#include <FLAC++/metadata.h>
#include <FLAC/metadata.h>
#include <FLAC/stream_encoder.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#define CHECK(condition)                                                \
    do                                                                  \
    {                                                                   \
        if(!(condition))                                                \
        {                                                               \
            std::printf("flactest: line %d: %s\n", __LINE__, #condition); \
            std::exit(1);                                               \
        }                                                               \
    } while(0)

namespace
{
constexpr unsigned SAMPLES = 200000;

/* A saw in one channel, and noise that does not repeat in the other. */
FLAC__int32 sample_of(unsigned channel, unsigned at)
{
    if(channel == 0) return static_cast<FLAC__int32>(at % 400) * 100 - 20000;

    unsigned noise = at * 2654435761u;

    return static_cast<FLAC__int32>((noise ^ (noise >> 15)) % 2000) - 1000;
}

void encode(const char *name, bool ogg)
{
    FLAC__StreamEncoder *encoder = FLAC__stream_encoder_new();

    CHECK(encoder != nullptr);
    CHECK(FLAC__stream_encoder_set_channels(encoder, 2) && FLAC__stream_encoder_set_bits_per_sample(encoder, 16));
    CHECK(FLAC__stream_encoder_set_sample_rate(encoder, 44100));
    CHECK(FLAC__stream_encoder_set_compression_level(encoder, 8) && FLAC__stream_encoder_set_verify(encoder, true));
    CHECK(FLAC__stream_encoder_set_num_threads(encoder, 4) == FLAC__STREAM_ENCODER_SET_NUM_THREADS_OK);
    CHECK((ogg ? FLAC__stream_encoder_init_ogg_file(encoder, name, nullptr, nullptr)
               : FLAC__stream_encoder_init_file(encoder, name, nullptr, nullptr)) ==
          FLAC__STREAM_ENCODER_INIT_STATUS_OK);

    std::vector<FLAC__int32> block(2 * 1000);

    for(unsigned done = 0; done < SAMPLES; done += 1000)
    {
        for(unsigned i = 0; i < 1000; i++)
            for(unsigned channel = 0; channel < 2; channel++)
                block[2 * i + channel] = sample_of(channel, done + i);

        CHECK(FLAC__stream_encoder_process_interleaved(encoder, block.data(), 1000));
    }

    CHECK(FLAC__stream_encoder_finish(encoder));
    FLAC__stream_encoder_delete(encoder);
}

class Decoder : public FLAC::Decoder::File
{
  public:
    unsigned at    = 0;
    bool     wrong = false;

  protected:
    FLAC__StreamDecoderWriteStatus write_callback(const FLAC__Frame *frame, const FLAC__int32 *const buffer[]) override
    {
        for(unsigned i = 0; i < frame->header.blocksize; i++, at++)
            wrong = wrong || buffer[0][i] != sample_of(0, at) || buffer[1][i] != sample_of(1, at);

        return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
    }

    void error_callback(FLAC__StreamDecoderErrorStatus) override { wrong = true; }
};

void decode(const char *name, bool ogg)
{
    Decoder decoder;

    CHECK(decoder.set_md5_checking(true));
    CHECK((ogg ? decoder.init_ogg(name) : decoder.init(name)) == FLAC__STREAM_DECODER_INIT_STATUS_OK);
    CHECK(decoder.process_until_end_of_stream() && decoder.at == SAMPLES && !decoder.wrong);
    CHECK(decoder.finish()); /* false when the MD5 sum differs */

    CHECK((ogg ? decoder.init_ogg(name) : decoder.init(name)) == FLAC__STREAM_DECODER_INIT_STATUS_OK);
    CHECK(decoder.process_until_end_of_metadata());
    decoder.at = 123456;
    CHECK(decoder.seek_absolute(123456) && decoder.process_until_end_of_stream());
    CHECK(decoder.at == SAMPLES && !decoder.wrong);
}

void tag(const char *name)
{
    FLAC::Metadata::Chain chain;

    CHECK(chain.is_valid() && chain.read(name));

    FLAC::Metadata::Iterator iterator;

    iterator.init(chain);

    auto *comment = new FLAC::Metadata::VorbisComment;

    CHECK(comment->append_comment(FLAC::Metadata::VorbisComment::Entry("TITLE", "Dos ondas")));
    CHECK(iterator.insert_block_after(comment));
    /* Without padding, so that the file is written again through a temporary one. */
    CHECK(chain.write(false, true));

    FLAC__StreamMetadata *tags = nullptr;

    CHECK(FLAC__metadata_get_tags(name, &tags));
    CHECK(FLAC__metadata_object_vorbiscomment_find_entry_from(tags, 0, "title") >= 0);
    FLAC__metadata_object_delete(tags);
}
}  // namespace

int main(int argc, char **argv)
{
    CHECK(std::strcmp(FLAC__VERSION_STRING, "1.5.0") == 0);
    encode("FLAC.FLA", false);
    encode("FLAC.OGA", true);
    decode("FLAC.FLA", false);
    decode("FLAC.OGA", true);
    tag("FLAC.FLA");
    decode("FLAC.FLA", false);

    if(argc < 2 || std::strcmp(argv[1], "KEEP") != 0) CHECK(std::remove("FLAC.FLA") == 0 && std::remove("FLAC.OGA") == 0);

    std::puts("flactest: ok");
    return 0;
}