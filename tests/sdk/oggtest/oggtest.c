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
 * @file oggtest.c
 * @brief Checks the SDK's libogg: packets packed into pages come back from a file, a damaged page is left out, and
 * bits are packed both ways round.
 */

#include <ogg/ogg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if(!(condition))                                                       \
        {                                                                      \
            printf("oggtest: line %d: %s\n", __LINE__, #condition);            \
            exit(1);                                                           \
        }                                                                      \
    } while(0)

#define PACKETS 40
#define SERIAL  0x646f73

/* The sizes go past a page's, and past a segment's 255 bytes. */
static long size_of(int packet)
{
    return packet == 7 ? 100000 : packet == 8 ? 0 : packet == 9 ? 255 : 300 + packet * 37;
}

static unsigned char byte_of(int packet, long at)
{
    return (unsigned char)(packet * 31 + at * 7 + (at >> 8));
}

static void put_page(FILE *file, const ogg_page *page)
{
    CHECK(fwrite(page->header, 1, (size_t)page->header_len, file) == (size_t)page->header_len);
    CHECK(fwrite(page->body, 1, (size_t)page->body_len, file) == (size_t)page->body_len);
}

static void write_file(const char *name)
{
    static unsigned char data[100000];
    ogg_stream_state     stream;
    ogg_page             page;
    FILE                *file = fopen(name, "wb");

    CHECK(file != NULL && ogg_stream_init(&stream, SERIAL) == 0);

    for(int i = 0; i < PACKETS; i++)
    {
        ogg_packet packet = {data, size_of(i), i == 0, i == PACKETS - 1, (i + 1) * 1000, i};

        for(long at = 0; at < packet.bytes; at++)
            data[at] = byte_of(i, at);

        CHECK(ogg_stream_packetin(&stream, &packet) == 0);

        while(ogg_stream_pageout(&stream, &page) != 0)
            put_page(file, &page);
    }

    while(ogg_stream_flush(&stream, &page) != 0)
        put_page(file, &page);

    ogg_stream_clear(&stream);
    CHECK(fclose(file) == 0);
}

/* Reads the packets of a file, in pieces of a size that cuts pages; @p damaged changes a byte of a page on the way.
 * Returns how many came back, each as it was written. */
static int read_file(const char *name, long damaged)
{
    ogg_sync_state   sync;
    ogg_stream_state stream;
    ogg_page         page;
    ogg_packet       packet;
    FILE            *file  = fopen(name, "rb");
    long             total = 0;
    int              count = 0, last = 0;
    size_t           got;

    CHECK(file != NULL && ogg_sync_init(&sync) == 0 && ogg_stream_init(&stream, SERIAL) == 0);

    do
    {
        char *buffer = ogg_sync_buffer(&sync, 1000);

        CHECK(buffer != NULL);
        got = fread(buffer, 1, 1000, file);

        if(damaged >= total && damaged < total + (long)got)
            buffer[damaged - total] ^= 0x40;

        total += (long)got;
        CHECK(ogg_sync_wrote(&sync, (long)got) == 0);

        /* A negative result says that bytes were passed over, looking for a page. */
        int result;

        while((result = ogg_sync_pageout(&sync, &page)) != 0)
        {
            if(result < 0)
                continue;

            CHECK(ogg_page_serialno(&page) == SERIAL && ogg_stream_pagein(&stream, &page) == 0);

            while((result = ogg_stream_packetout(&stream, &packet)) != 0)
            {
                if(result < 0)
                    continue; /* Packets are missing before the next one. */

                /* The packet says which one it is, by its first byte, or is the empty one. */
                int number = count;

                while(number < PACKETS &&
                      (packet.bytes != size_of(number) || (packet.bytes > 0 && packet.packet[0] != byte_of(number, 0))))
                    number++;

                CHECK(number < PACKETS && number >= last);

                for(long at = 0; at < packet.bytes; at++)
                    CHECK(packet.packet[at] == byte_of(number, at));

                last = number + 1;
                count++;
            }
        }
    } while(got > 0);

    ogg_stream_clear(&stream);
    ogg_sync_clear(&sync);
    CHECK(fclose(file) == 0);
    return count;
}

/* Values of every width, packed from the least significant bit, and from the most. */
static void bits(void)
{
    oggpack_buffer pack, read;

    oggpack_writeinit(&pack);

    for(int width = 1; width <= 32; width++)
        oggpack_write(&pack, 0x9d64f1a3u >> (32 - width), width);

    CHECK(oggpack_bits(&pack) == 528 && oggpack_bytes(&pack) == 66);
    oggpack_readinit(&read, oggpack_get_buffer(&pack), (int)oggpack_bytes(&pack));

    for(int width = 1; width <= 32; width++)
        CHECK((ogg_uint32_t)oggpack_read(&read, width) == 0x9d64f1a3u >> (32 - width));

    oggpack_writeclear(&pack);
    oggpackB_writeinit(&pack);
    oggpackB_write(&pack, 5, 3);
    oggpackB_write(&pack, 1, 5);
    CHECK(oggpackB_bytes(&pack) == 1 && oggpackB_get_buffer(&pack)[0] == 0xa1);
    oggpackB_writeclear(&pack);
}

int main(void)
{
    CHECK(sizeof(ogg_int16_t) == 2 && sizeof(ogg_int32_t) == 4 && sizeof(ogg_int64_t) == 8);
    bits();
    write_file("OGGTEST.OGG");
    CHECK(read_file("OGGTEST.OGG", -1) == PACKETS);

    /* A byte of the big packet's second page, which the three short packets after it share: its checksum is wrong, and
     * the four are lost. */
    CHECK(read_file("OGGTEST.OGG", 90000) == PACKETS - 4);
    CHECK(remove("OGGTEST.OGG") == 0);
    puts("oggtest: ok");
    return 0;
}