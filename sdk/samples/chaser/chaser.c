// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file chaser.c
 * @brief A cat that chases the mouse's cursor across the screen: sprites drawn into VGA's 320 by 200 mode of 256
 * colours, a graphics cursor of the program's own shaped as a mouse, and the frames paced by the display's.
 *
 * CHASER runs until a key is pressed. The cat runs to the mouse, sits when it has caught it, and falls asleep when the
 * mouse stays still; moving the mouse wakes it.
 */

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define SPRITE 16  ///< The sprites' and the cursor's size.
#define SCALE  2   ///< The cat's pixels are drawn as squares of SCALE by SCALE.
#define CAT    (SPRITE * SCALE)

/// The colours the program sets in the DAC's first entries: the cat's and the background. The cursor's are 0, black,
/// where its screen mask clears the screen, and 15, white, where its cursor mask then flips those bits.
enum
{
    BLACK,
    ORANGE,
    PINK,
    WHITE,
    BACKGROUND,
    COLOURS
};

static const dos64_rgb palette[COLOURS] = {
    {  0,   0,   0}, // 8 bits a component.
    {255, 144,  32},
    {255, 160, 192},
    {255, 255, 255},
    {  0,  32,  80},
};

/**
 * The cat facing right, one string a row, a character a pixel: '.' is not drawn, 'o' orange, 'k' black, 'p' pink.
 * Two frames run, one sits, and one sleeps; the sprites are drawn mirrored for the cat facing left.
 */
// clang-format off
static const char *const cat[4][SPRITE] = {
    {   // Running, legs apart.
        "................",
        "................",
        "...........o...o",
        "o..........ooooo",
        ".o.........okoko",
        ".o.........ooopo",
        "..ooooooooooooo.",
        "..ooooooooooo...",
        "..ooooooooooo...",
        "..ooooooooooo...",
        "..o..o....o..o..",
        ".o....o..o....o.",
        "................",
        "................",
        "................",
        "................",
    },
    {   // Running, legs together.
        "................",
        "................",
        "...........o...o",
        "...........ooooo",
        "o..........okoko",
        ".o.........ooopo",
        "..ooooooooooooo.",
        "..ooooooooooo...",
        "..ooooooooooo...",
        "..ooooooooooo...",
        "...o.o....o.o...",
        "...o.o....o.o...",
        "................",
        "................",
        "................",
        "................",
    },
    {   // Sitting.
        "................",
        "................",
        "...........o...o",
        "...........ooooo",
        "...........okoko",
        "...........ooopo",
        "..........ooooo.",
        ".........oooooo.",
        "........ooooooo.",
        "........ooooooo.",
        "o.......ooooooo.",
        ".oooooooo.o..o..",
        "................",
        "................",
        "................",
        "................",
    },
    {   // Sleeping, its eyes shut.
        "................",
        "................",
        "...........o...o",
        "...........ooooo",
        "...........ooooo",
        "...........kokko",
        "..........ooopo.",
        ".........oooooo.",
        "........ooooooo.",
        "........ooooooo.",
        "o.......ooooooo.",
        ".oooooooo.o..o..",
        "................",
        "................",
        "................",
        "................",
    },
};
// clang-format on

enum
{
    RUN1,
    RUN2,
    SIT,
    SLEEP
};

/**
 * The mouse cursor, a mouse facing left, its nose the hot spot: 'w' is white and 'k' black, and '.' leaves the screen
 * as it is. make_cursor() makes the screen and cursor masks of dos64_mouse_graphics_cursor() from it.
 */
// clang-format off
static const char *const mouse_shape[SPRITE] = {
    "................",
    "................",
    "................",
    "................",
    "......kk.kk.....",
    "....kkwwkwwk....",
    "..kkwwwwwwwwk...",
    ".kwkwwwwwwwwwk..",
    "kwwwwwwwwwwwwwk.",
    ".kkwwwwwwwwwwk.k",
    "...kkkkkkkkkk.k.",
    ".............k..",
    "..............k.",
    "................",
    "................",
    "................",
};
// clang-format on

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t pitch;
static int      width, height;

/** The cursor's masks: the screen mask, ANDed with the screen, 0 where the mouse is; the cursor mask, XORed, 1 on
 * white.
 */
static void make_cursor(uint16_t masks[32])
{
    for(int row = 0; row < SPRITE; row++)
    {
        masks[row] = masks[SPRITE + row] = 0;

        for(int x = 0; x < SPRITE; x++)
        {
            char     c   = mouse_shape[row][x];
            uint16_t bit = (uint16_t)(0x8000 >> x);

            if(c == '.') masks[row] |= bit;

            if(c == 'w') masks[SPRITE + row] |= bit;
        }
    }
}

/** Fills the cat's square at @p x, @p y with the background, where the cat was. */
static void erase(int x, int y)
{
    for(int row = 0; row < CAT; row++)
        for(int column = 0; column < CAT; column++)
            if(x + column >= 0 && x + column < width && y + row >= 16 && y + row < height)
                screen[(y + row) * pitch + x + column] = BACKGROUND;
}

/** Draws frame @p frame of the cat at @p x, @p y, mirrored when it faces left, each of its pixels SCALE times. */
static void draw(int x, int y, int frame, bool left)
{
    for(int row = 0; row < CAT; row++)
        for(int column = 0; column < CAT; column++)
        {
            char c  = cat[frame][row / SCALE][left ? SPRITE - 1 - column / SCALE : column / SCALE];
            int  px = x + column, py = y + row;

            if(c == '.' || px < 0 || px >= width || py < 16 || py >= height) continue;

            screen[py * pitch + px] = c == 'o' ? ORANGE : c == 'k' ? BLACK : PINK;
        }
}

/** Writes @p text in the mode's own font, at a row and a column of its character cells. */
static void text(unsigned row, unsigned column, const char *text, unsigned colour)
{ dos64_video_write_string(row, column, text, strlen(text), colour, 0); }

int main(void)
{
    dos64_video_mode old;
    dos64_video_map  map;

    dos64_video_get_mode(&old);

    if(dos64_mouse_reset() <= 0)
    {
        dos64_console_write("CHASER needs a mouse.\r\n", 23);
        return 1;
    }

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0 || dos64_video_map_screen(&map) < 0) return 1;

    screen = map.address;
    pitch  = map.pitch;
    width  = map.width;
    height = map.height;

    // The program's own colours in the DAC's first entries; setting the text mode again at the end puts back VGA's.
    dos64_video_set_dac(0, COLOURS, palette);
    memset(screen, BACKGROUND, (size_t)pitch * (size_t)height);
    text(0, 0, "CHASER: the cat chases the mouse.", WHITE);
    text(1, 0, "A key ends.", WHITE);

    // The cursor: a mouse whose nose, at 0,8, is the point the pointer is at. Resetting after the mode was set made the
    // virtual screen 640 by 200 in this mode, as Microsoft's driver had it: x is halved to give the pixel.
    uint16_t         masks[32];
    dos64_mouse_info info;

    make_cursor(masks);
    dos64_mouse_reset();
    dos64_mouse_get_info(&info);
    dos64_mouse_graphics_cursor(0, 8, masks);
    dos64_mouse_set_position(info.width / 4, info.height / 2);
    dos64_mouse_show();

    // The cat, in fixed point of 1/16 pixel, starting at the other side of the screen.
    int  cat_x = (width * 3 / 4) * 16, cat_y = (height / 2) * 16, frame = SIT, still = 0, tick = 0;
    int  drawn_x = cat_x / 16, drawn_y = cat_y / 16;
    bool left = true;

    while(!dos64_console_status())
    {
        dos64_mouse_status mouse;

        dos64_mouse_get_status(&mouse);

        // Where the cat wants its nose: at the mouse's nose, its sprite's top right corner left of it and above.
        int target_x = (mouse.x * width / info.width - (left ? 0 : CAT - 1)) * 16;
        int target_y = (mouse.y * height / info.height - 5 * SCALE) * 16;
        int dx = target_x - cat_x, dy = target_y - cat_y;
        int distance = abs(dx) + abs(dy);

        if(distance > 4 * 16)
        {
            // Running: two pixels a frame towards the mouse, the legs changing every sixth frame.
            int step = distance > 32 * 2 ? 32 : distance / 2;

            cat_x += dx * step / distance;
            cat_y += dy * step / distance;
            left  = dx < 0;
            frame = (++tick / 6) % 2 ? RUN2 : RUN1;
            still = 0;
        }
        else if(++still > 3 * 60)
            frame = SLEEP;  // Three seconds sitting by a mouse that does not move: asleep.
        else
            frame = SIT;

        // The cat drawn again where it is now, at the start of the frame, which shows it all at once.
        dos64_video_wait_retrace();
        erase(drawn_x, drawn_y);
        drawn_x = cat_x / 16;
        drawn_y = cat_y / 16;
        draw(drawn_x, drawn_y, frame, left);
        text(1, 14, frame == SLEEP ? "The cat sleeps: Zzz..." : "                      ", WHITE);
        dos64_video_present(NULL);
    }

    dos64_console_read(0);
    dos64_mouse_hide();
    dos64_mouse_reset();
    dos64_video_set_mode(old.number, 0);

    return 0;
}