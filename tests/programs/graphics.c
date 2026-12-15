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
 * @file graphics.c
 * @brief Checks the graphics video syscalls; the failure mask goes to AUX.
 *
 * With "13", "12", "cga" or "native" on its command line it draws in that mode for five seconds instead, for a
 * screenshot.
 */

#include "dos64.h"

static int64_t put(int row, int column, const char *text, int colour)
{ return dos64_call(DOS64_SYS_VIDEO_WRITE_STRING, row, column, (uint64_t)text, test_strlen(text), colour, 0); }

static void show(const char *what)
{
    dos64_video_map map;

    if(!test_strcmp(what, "13"))
    {
        // The 256 default colours as 16 by 16 squares, drawn through the mapped surface.
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_VGA_320X200, 0);
        DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map);

        uint8_t *pixels = map.address;

        for(int y = 0; y < 192; y++)
            for(int x = 0; x < 192; x++) pixels[(y + 8) * map.pitch + x + 64] = (uint8_t)(y / 12 * 16 + x / 12);

        put(0, 8, "Mode 13h: 256 colours", 15);
    }
    else if(!test_strcmp(what, "12"))
    {
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_VGA_640X480, 0);

        for(int c = 0; c < 16; c++)
            for(int y = 40; y < 440; y++)
                for(int x = 0; x < 40; x++) DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, c * 40 + x, y, c, 0);

        for(int i = 0; i < 480; i++) DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, i * 4 / 3, i, 15, DOS64_PIXEL_XOR);

        put(0, 0, "Mode 12h: 16 colours, a line drawn with XOR", 14);
    }
    else if(!test_strcmp(what, "cga"))
    {
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_CGA_320X200, 0);

        for(int c = 0; c < 4; c++)
            for(int y = 20; y < 180; y++)
                for(int x = 0; x < 80; x++) DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, c * 80 + x, y, c, 0);

        put(0, 0, "Mode 4: CGA palette 1", 3);
    }
    else
    {
        // A gradient across the whole display, written straight into the framebuffer.
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_NATIVE, 0);
        DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map);

        for(uint32_t y = 0; y < map.height; y++)
        {
            uint32_t *line = (uint32_t *)((uint8_t *)map.address + (uint64_t)y * map.pitch);

            for(uint32_t x = 0; x < map.width; x++)
                line[x] = (x * 255 / map.width) << map.red_shift | (y * 255 / map.height) << map.green_shift |
                          128U << map.blue_shift;
        }

        put(1, 1, "The native mode", 15);
    }

    DOS64_CALL1(DOS64_SYS_SLEEP, 5000);
    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);
}

int main(dos64_pib *pib)
{
    int              failed = 0;
    dos64_video_mode mode;
    dos64_video_map  map;
    uint16_t         cells[2];

    if(pib->command_line[0])
    {
        show(pib->command_line);
        return 0;
    }

    // The modes there are include 13h and the native one.
    int64_t number = -1;
    int     seen   = 0;

    while((number = DOS64_CALL1(DOS64_SYS_VIDEO_NEXT_MODE, number)) >= 0)
        seen |= (number == DOS64_VIDEO_VGA_320X200) | (number == DOS64_VIDEO_NATIVE) << 1;

    if(seen != 3) failed |= 1 << 0;

    // Mode 13h: pixels, through the syscalls and through the mapped surface.
    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_VGA_320X200, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 || !mode.graphics || mode.width != 320 || mode.height != 200 ||
       mode.columns != 40 || mode.rows != 25 || mode.colours != 256)
        failed |= 1 << 1;
    if(DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, 10, 20, 0x9C, 0) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 10, 20) != 0x9C ||
       DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, 10, 20, 0xFF, DOS64_PIXEL_XOR) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 10, 20) != 0x63 || DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 320, 0) >= 0)
        failed |= 1 << 2;
    if(DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map) != 0 || map.pitch != 320 || map.width != 320 || map.bits_per_pixel != 8 ||
       ((uint8_t *)map.address)[20 * 320 + 10] != 0x63)
        failed |= 1 << 3;
    else
    {
        ((uint8_t *)map.address)[199 * 320 + 319] = 42;

        if(DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 319, 199) != 42) failed |= 1 << 4;
    }

    // Text is drawn into the pixels and read back from them.
    if(put(3, 5, "Hi", 14) != 0 || DOS64_CALL4(DOS64_SYS_VIDEO_READ_CELLS, 3, 5, cells, 2) != 2 ||
       cells[0] != ('H' | 14 << 8) || cells[1] != ('i' | 14 << 8))
        failed |= 1 << 5;

    dos64_rect window = {0, 0, 24, 39};

    if(DOS64_CALL3(DOS64_SYS_VIDEO_SCROLL, &window, 1, 0) != 0 ||
       DOS64_CALL4(DOS64_SYS_VIDEO_READ_CELLS, 2, 5, cells, 1) != 1 || cells[0] != ('H' | 14 << 8))
        failed |= 1 << 6;
    if(DOS64_CALL1(DOS64_SYS_VIDEO_SET_PAGE, 1) >= 0 || DOS64_CALL1(DOS64_SYS_VIDEO_WAIT_RETRACE, 0) != 0)
        failed |= 1 << 7;

    // The video state brings mode 13h back.
    static dos64_video_state state;

    if(DOS64_CALL2(DOS64_SYS_VIDEO_STATE, &state, 1) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_STATE, &state, 0) != 0 || DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 ||
       mode.number != DOS64_VIDEO_VGA_320X200)
        failed |= 1 << 8;

    // 16 colours: pixels keep 4 bits. CGA mode 4 has palette 1.
    uint8_t registers[17];

    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_VGA_640X480, 0) != 0 ||
       DOS64_CALL4(DOS64_SYS_VIDEO_SET_PIXEL, 639, 479, 0x1F, 0) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 639, 479) != 0x0F || DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 ||
       mode.rows != 30)
        failed |= 1 << 9;
    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_CGA_320X200, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_PALETTE, registers) != 0 || registers[1] != 0x3B || registers[3] != 0x3F)
        failed |= 1 << 10;

    // The native mode is the framebuffer.
    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_NATIVE, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map) != 0 || map.bits_per_pixel != 32 || map.width < 640)
        failed |= 1 << 11;
    else
    {
        uint32_t *pixel = (uint32_t *)((uint8_t *)map.address + 7 * map.pitch) + 3;

        *pixel = 0xFFU << map.green_shift;

        if(DOS64_CALL2(DOS64_SYS_VIDEO_GET_PIXEL, 3, 7) != (int64_t)(0xFFU << map.green_shift)) failed |= 1 << 12;
    }

    // Text modes map their cells.
    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);

    if(DOS64_CALL1(DOS64_SYS_VIDEO_MAP, &map) != 0 || map.bits_per_pixel != 16 || map.pitch != 160)
        failed |= 1 << 13;
    else
    {
        ((uint16_t *)map.address)[2 * 80 + 1] = 'Q' | 0x1E00;

        if(DOS64_CALL4(DOS64_SYS_VIDEO_READ_CELLS, 2, 1, cells, 1) != 1 || cells[0] != ('Q' | 0x1E00))
            failed |= 1 << 14;
    }

    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);

    return test_report("GRAPHICS.EXE", failed);
}