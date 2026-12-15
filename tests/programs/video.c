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
 * @file video.c
 * @brief Checks the text video syscalls by reading the cells back; the failure mask goes to AUX.
 *
 * With "40", "mono", "page" or "colours" on its command line it shows that mode for five seconds instead, for a
 * screenshot.
 */

#include "dos64.h"

static int64_t put(int row, int column, const char *text, int attribute)
{ return dos64_call(DOS64_SYS_VIDEO_WRITE_STRING, row, column, (uint64_t)text, test_strlen(text), attribute, 0); }

static int cells_are(int row, int column, const char *text, int attribute)
{
    uint16_t cells[80];
    int      n = (int)test_strlen(text);

    if(DOS64_CALL4(DOS64_SYS_VIDEO_READ_CELLS, row, column, cells, n) != n) return 0;

    for(int i = 0; i < n; i++)
        if((cells[i] & 0xFF) != (uint8_t)text[i] || (attribute >= 0 && (cells[i] >> 8) != attribute)) return 0;

    return 1;
}

static void show(const char *what)
{
    if(!test_strcmp(what, "40"))
    {
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_40X25, 0);
        put(0, 0, "Forty columns, wide cells", 0x1F);
        put(2, 0, "VIDEO.EXE in mode 1", 0x0E);
    }
    else if(!test_strcmp(what, "mono"))
    {
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_MONO, 0);
        put(0, 0, "Normal", 0x07);
        put(1, 0, "Intense", 0x0F);
        put(2, 0, "Underlined", 0x01);
        put(3, 0, "Reverse", 0x70);
        put(4, 0, "Invisible:[", 0x07);
        put(4, 11, "hidden", 0x00);
        put(4, 17, "]", 0x07);
    }
    else if(!test_strcmp(what, "colours"))
    {
        // Bright backgrounds, a blue border, colour 1 turned orange and the letter A drawn as a box.
        static const uint8_t box[16] = {0, 0, 0xFF, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0x81, 0xFF};
        uint8_t              registers[17];
        dos64_rgb            orange = {0xFF, 0x80, 0x00};

        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);
        DOS64_CALL1(DOS64_SYS_VIDEO_GET_PALETTE, registers);
        registers[16] = 0x01;
        DOS64_CALL1(DOS64_SYS_VIDEO_SET_PALETTE, registers);
        DOS64_CALL3(DOS64_SYS_VIDEO_SET_DAC, 0x3F, 1, &orange);
        DOS64_CALL1(DOS64_SYS_VIDEO_BLINK, 0);
        DOS64_CALL4(DOS64_SYS_VIDEO_LOAD_FONT, 16, 'A', 1, box);
        put(0, 0, "Bright background", 0xE0);
        put(1, 0, "White is orange", 0x0F);
        put(2, 0, "A is a box: A", 0x07);
    }
    else
    {
        DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);
        put(0, 0, "This is page 0", 0x07);
        DOS64_CALL1(DOS64_SYS_VIDEO_SET_PAGE, 1);
        put(0, 0, "This is page 1, shown", 0x2F);
    }

    DOS64_CALL1(DOS64_SYS_SLEEP, 5000);
    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);
}

int main(dos64_pib *pib)
{
    int              failed = 0;
    dos64_video_mode mode;

    if(pib->command_line[0])
    {
        show(pib->command_line);
        return 0;
    }

    if(DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 || mode.number != 3 || mode.columns != 80 || mode.rows != 25)
        failed |= 1 << 0;

    // The modes there are.
    if(DOS64_CALL1(DOS64_SYS_VIDEO_NEXT_MODE, -1) != 1 || DOS64_CALL1(DOS64_SYS_VIDEO_NEXT_MODE, 1) != 3 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_NEXT_MODE, 3) != 7 || DOS64_CALL1(DOS64_SYS_VIDEO_NEXT_MODE, 7) >= 0)
        failed |= 1 << 1;

    // 40 columns.
    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_40X25, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 || mode.columns != 40)
        failed |= 1 << 2;

    put(0, 38, "wrap", 0x1E);

    if(!cells_are(0, 38, "wr", 0x1E) || !cells_are(1, 0, "ap", 0x1E)) failed |= 1 << 3;

    // Back to 80 columns: cells, the cursor, teletype and repeated characters.
    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);

    uint16_t cells[3] = {'X' | 0x4F00, 'Y' | 0x4F00, 'Z' | 0x4F00};

    if(DOS64_CALL4(DOS64_SYS_VIDEO_WRITE_CELLS, 3, 78, cells, 3) != 3 || !cells_are(3, 78, "XY", 0x4F) ||
       !cells_are(4, 0, "Z", 0x4F))
        failed |= 1 << 4;
    if(DOS64_CALL3(DOS64_SYS_VIDEO_SET_CURSOR, 5, 10, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_CURSOR, 0) != (5 << 8 | 10))
        failed |= 1 << 5;
    if(DOS64_CALL1(DOS64_SYS_VIDEO_TELETYPE, 'A') != 0 || DOS64_CALL1(DOS64_SYS_VIDEO_GET_CURSOR, 0) != (5 << 8 | 11) ||
       !cells_are(5, 10, "A", 0x07))
        failed |= 1 << 6;
    if(DOS64_CALL3(DOS64_SYS_VIDEO_WRITE_CHAR, '*', 0x4E, 5) != 5 || !cells_are(5, 11, "*****", 0x4E) ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_CURSOR, 0) != (5 << 8 | 11))
        failed |= 1 << 7;

    // Scrolling a window up by one.
    dos64_rect window = {4, 10, 5, 20};

    if(DOS64_CALL3(DOS64_SYS_VIDEO_SCROLL, &window, 1, 0x07) != 0 || !cells_are(4, 10, "A*****", -1) ||
       !cells_are(5, 10, "      ", 0x07))
        failed |= 1 << 8;

    // Pages: each keeps its cells.
    put(0, 0, "page 0", 0x07);

    if(DOS64_CALL1(DOS64_SYS_VIDEO_SET_PAGE, 1) != 0 || !cells_are(0, 0, "      ", -1)) failed |= 1 << 9;

    put(0, 0, "page 1", 0x07);

    if(DOS64_CALL1(DOS64_SYS_VIDEO_SET_PAGE, 0) != 0 || !cells_are(0, 0, "page 0", 0x07)) failed |= 1 << 10;
    if(DOS64_CALL1(DOS64_SYS_VIDEO_SET_PAGE, 8) != -DOS64_E_INVALID_PARAMETER) failed |= 1 << 11;

    // 50 rows, then 25 again.
    if(DOS64_CALL1(DOS64_SYS_VIDEO_TEXT_ROWS, 50) != 0 || DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 ||
       mode.rows != 50 || mode.pages != 4)
        failed |= 1 << 12;
    if(DOS64_CALL1(DOS64_SYS_VIDEO_TEXT_ROWS, 25) != 0) failed |= 1 << 13;

    // Monochrome, and a graphics mode, which comes later.
    if(DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_MONO, 0) != 0 ||
       DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 || mode.colours != 2)
        failed |= 1 << 14;

    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);

    // The palette registers and the DAC of text modes: brown is EGA colour 14h, AAh red and 55h green.
    uint8_t   registers[17];
    dos64_rgb rgb[2];

    if(DOS64_CALL1(DOS64_SYS_VIDEO_GET_PALETTE, registers) != 0 || registers[6] != 0x14 || registers[15] != 0x3F ||
       registers[16] != 0)
        failed |= 1 << 15;
    if(DOS64_CALL3(DOS64_SYS_VIDEO_GET_DAC, 0x14, 1, rgb) != 0 || rgb[0].red != 0xAA || rgb[0].green != 0x55 ||
       rgb[0].blue != 0)
        failed |= 1 << 16;

    rgb[0] = (dos64_rgb){1, 2, 3};
    rgb[1] = (dos64_rgb){4, 5, 6};

    if(DOS64_CALL3(DOS64_SYS_VIDEO_SET_DAC, 200, 2, rgb) != 0 ||
       DOS64_CALL3(DOS64_SYS_VIDEO_GET_DAC, 201, 1, rgb) != 0 || rgb[0].red != 4 || rgb[0].blue != 6 ||
       DOS64_CALL3(DOS64_SYS_VIDEO_SET_DAC, 255, 2, rgb) >= 0)
        failed |= 1 << 17;

    // The state: save it, change the palette, the font and the mode, then put it back.
    static dos64_video_state state;
    static uint8_t           font[256 * 16];
    static const uint8_t     glyph[8] = {0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55};

    registers[1] = 0x20;

    if(DOS64_CALL2(DOS64_SYS_VIDEO_STATE, &state, 1) != 0 || DOS64_CALL1(DOS64_SYS_VIDEO_SET_PALETTE, registers) != 0 ||
       DOS64_CALL4(DOS64_SYS_VIDEO_LOAD_FONT, 8, 'x', 1, glyph) != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_GET_FONT, 16, font) != 0 || font['x' * 16] != 0xAA || font['x' * 16 + 7] != 0x55 ||
       font['x' * 16 + 8] != 0)
        failed |= 1 << 18;
    if(DOS64_CALL4(DOS64_SYS_VIDEO_LOAD_FONT, 17, 'x', 1, font) >= 0) failed |= 1 << 19;

    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_MONO, 0);

    if(DOS64_CALL2(DOS64_SYS_VIDEO_STATE, &state, 0) != 0 || DOS64_CALL1(DOS64_SYS_VIDEO_GET_MODE, &mode) != 0 ||
       mode.number != 3 || DOS64_CALL1(DOS64_SYS_VIDEO_GET_PALETTE, registers) != 0 || registers[1] != 0x01 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_GET_FONT, 16, font) != 0 || font['x' * 16] == 0xAA ||
       DOS64_CALL3(DOS64_SYS_VIDEO_GET_DAC, 201, 1, rgb) != 0 || rgb[0].red != 4)
        failed |= 1 << 20;

    // Setting a mode puts the colours back; a damaged state is refused.
    DOS64_CALL2(DOS64_SYS_VIDEO_SET_MODE, DOS64_VIDEO_TEXT_80X25, 0);
    state.data[0] ^= 0xFF;

    if(DOS64_CALL3(DOS64_SYS_VIDEO_GET_DAC, 201, 1, rgb) != 0 || rgb[0].red != 0 ||
       DOS64_CALL2(DOS64_SYS_VIDEO_STATE, &state, 0) != -DOS64_E_INVALID_PARAMETER)
        failed |= 1 << 21;

    return test_report("VIDEO.EXE", failed);
}