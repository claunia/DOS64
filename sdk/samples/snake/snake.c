// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file snake.c
 * @brief A simplified Snake, to show what a game uses: the keyboard's events as keys are pressed and let go, a
 * graphics mode drawn into, the clock pacing the game, and beeps and an audio stream for its sounds.
 *
 * An arrow starts the game. The arrows turn the snake, which grows by eating the red squares; it runs faster while
 * Space is held, and slows down again when Space is let go. Running into a wall or into itself ends the game: Enter
 * plays again and Esc ends. SNAKE writes the score of the last game and the best one when it ends.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <dos64.h>

/// The keys, as dos64_key_event's key gives them: scan code set 1, with 0x80 added for keys sent with E0, as arrows.
#define KEY_ESCAPE 0x01
#define KEY_ENTER  0x1C
#define KEY_SPACE  0x39
#define KEY_UP     (0x80 | 0x48)
#define KEY_LEFT   (0x80 | 0x4B)
#define KEY_RIGHT  (0x80 | 0x4D)
#define KEY_DOWN   (0x80 | 0x50)

/// The field, in cells of 8 by 8 pixels: 40 by 25 of them fill the 320 by 200 screen, the first row the score's.
#define CELL    8
#define COLUMNS 40
#define ROWS    25
#define TOP     1  ///< The field's first row, below the score.

/// Colours of the standard VGA palette.
#define BLACK       0
#define GREEN       2
#define BROWN       6
#define LIGHT_GREEN 10
#define LIGHT_RED   12
#define WHITE       15

#define SLOW 140  ///< Milliseconds a step takes.
#define FAST 60   ///< While Space is held.

#define RATE 22050  ///< The sound stream's frames a second.

typedef struct
{
    int8_t x, y;
} cell;

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t pitch;
static int64_t  stream = -1;  ///< The audio stream, or negative without one.

/// The snake: a ring of cells from its tail to its head, which only ever moves on.
static cell snake[COLUMNS * ROWS];
static int  head, length;
static cell food;

/** Fills field cell @p c with @p colour, leaving a pixel's gap at its right and bottom so that each cell shows. */
static void fill(cell c, uint8_t colour)
{
    uint8_t *row = screen + (size_t)(c.y * CELL) * pitch + c.x * CELL;

    for(int y = 0; y < CELL - 1; y++, row += pitch)
        for(int x = 0; x < CELL - 1; x++) row[x] = colour;
}

static int is_wall(cell c) { return c.x == 0 || c.x == COLUMNS - 1 || c.y == TOP || c.y == ROWS - 1; }

static int on_snake(cell c)
{
    for(int i = 0; i < length; i++)
    {
        cell s = snake[(head - i + COLUMNS * ROWS) % (COLUMNS * ROWS)];

        if(s.x == c.x && s.y == c.y) return 1;
    }

    return 0;
}

/** Puts the food in a free cell, chosen at random. */
static void place_food(void)
{
    do
    {
        food.x = (int8_t)(1 + rand() % (COLUMNS - 2));
        food.y = (int8_t)(TOP + 1 + rand() % (ROWS - TOP - 2));
    } while(on_snake(food));

    fill(food, LIGHT_RED);
}

static void show_score(int score, int best)
{
    char text[41];
    int  n = snprintf(text, sizeof(text), " SNAKE  Score %-5d Best %-5d Esc ends", score, best);

    // Text in a graphics mode is written in the mode's font, by rows and columns of 8 by 8 cells, as INT 10h did.
    dos64_video_write_string(0, 0, text, (size_t)(n < COLUMNS ? n : COLUMNS), WHITE, 0);
}

/**
 * The sound of the end: a tone that falls from 330 to 110 Hz in half a second, made here and given to the stream, which
 * plays it while the game goes on. The stream does not wait, so a game never stops for its sound.
 */
static void sound_end(void)
{
    if(stream < 0)
    {
        dos64_beep(196, 300);  // Without a sound card's stream, the PC speaker.
        return;
    }

    static int16_t samples[RATE / 2];
    double         phase = 0;
    int            count = (int)(sizeof(samples) / sizeof(samples[0]));

    for(int i = 0; i < count; i++)
    {
        double t  = (double)i / count;
        double hz = 330 * pow(110.0 / 330, t);

        // A square wave softened by fading, at a quarter of the loudest.
        samples[i] = (int16_t)((phase < 0.5 ? 8000 : -8000) * (1 - t));
        phase += hz / RATE;

        if(phase >= 1) phase -= 1;
    }

    dos64_audio_write(stream, samples, sizeof(samples));
}

/** Plays one game, its score going to @p score; returns 1 when Enter asks for another, 0 when Esc ends. */
static int play(int best, int *score)
{
    // A clean field with its walls, and a snake of four cells in the middle, going right.
    for(int y = 0; y < ROWS * CELL; y++)
        for(int x = 0; x < COLUMNS * CELL; x++) screen[(size_t)y * pitch + x] = BLACK;

    for(int8_t y = TOP; y < ROWS; y++)
        for(int8_t x = 0; x < COLUMNS; x++)
            if(is_wall((cell){x, y})) fill((cell){x, y}, BROWN);

    length = 4;
    head   = length - 1;

    for(int i = 0; i < length; i++)
    {
        snake[i] = (cell){(int8_t)(COLUMNS / 2 - length + 1 + i), ROWS / 2};
        fill(snake[i], i == head ? LIGHT_GREEN : GREEN);
    }

    place_food();

    int               fast = 0, over      = 0;
    // The turns asked for and not taken yet: two quick presses between steps both count.
    cell              turns[2], direction = {1, 0};
    int               pending = 0, started = 0;
    static const char hint[] = "An arrow starts";

    *score = 0;
    show_score(0, best);
    dos64_video_write_string(18, (COLUMNS - (sizeof(hint) - 1)) / 2, hint, sizeof(hint) - 1, WHITE, 0);
    dos64_video_present(NULL);

    // The clock paces the game: each step is due a fixed time after the one before, whatever the drawing took.
    int64_t next = dos64_microseconds() + SLOW * 1000;

    for(;;)
    {
        // Waits for keys until the next step is due: dos64_keyboard_keys() returns when one comes, or at the time;
        // before the game starts and once it is over, until a key comes.
        int64_t wait = (next - dos64_microseconds()) / 1000;

        dos64_key_event events[16];
        uint64_t        until = !started || over ? DOS64_KEYBOARD_WAIT : wait > 0 ? (uint64_t)wait : 0;
        int64_t         count = dos64_keyboard_keys(events, 16, until);

        for(int64_t i = 0; i < count; i++)
        {
            int released = events[i].flags & DOS64_KEY_EVENT_RELEASED;

            switch(events[i].key)
            {
                case KEY_ESCAPE:
                    if(!released) return 0;
                    break;
                case KEY_SPACE:
                    // Pressed, the snake runs; let go, it slows down. The key's repeats change nothing.
                    fast = !released;
                    break;
                case KEY_ENTER:
                    if(over && !released) return 1;
                    break;
                case KEY_UP:
                case KEY_DOWN:
                case KEY_LEFT:
                case KEY_RIGHT:
                    if(!released && pending < 2)
                    {
                        uint8_t k    = events[i].key;
                        cell    turn = {(int8_t)(k == KEY_LEFT    ? -1
                                                 : k == KEY_RIGHT ? 1
                                                                  : 0),
                                        (int8_t)(k == KEY_UP     ? -1
                                                 : k == KEY_DOWN ? 1
                                                                 : 0)};
                        cell    last = pending ? turns[pending - 1] : direction;

                        // Turning back on itself is not a turn.
                        if(turn.x != -last.x || turn.y != -last.y) turns[pending++] = turn;

                        // The first arrow starts the game, its hint written over with blanks.
                        if(!started)
                        {
                            static const char blanks[sizeof(hint)] = "               ";

                            started = 1;
                            next    = dos64_microseconds();
                            dos64_video_write_string(18, (COLUMNS - (sizeof(hint) - 1)) / 2, blanks, sizeof(hint) - 1,
                                                     BLACK, 0);
                        }
                    }
                    break;
            }
        }

        if(over || !started || dos64_microseconds() < next) continue;

        next += (fast ? FAST : SLOW) * 1000;

        if(pending)
        {
            direction = turns[0];
            turns[0]  = turns[1];
            pending--;
        }

        cell to = {(int8_t)(snake[head].x + direction.x), (int8_t)(snake[head].y + direction.y)};

        if(is_wall(to) || on_snake(to))
        {
            static const char text[] = "GAME OVER - Enter plays again";

            over = 1;
            dos64_video_write_string(12, (COLUMNS - (sizeof(text) - 1)) / 2, text, sizeof(text) - 1, LIGHT_RED, 0);
            sound_end();
            dos64_video_present(NULL);
            continue;
        }

        fill(snake[head], GREEN);
        head        = (head + 1) % (COLUMNS * ROWS);
        snake[head] = to;

        if(to.x == food.x && to.y == food.y)
        {
            // Eaten: the snake grows by keeping its tail, and a short low beep sounds without stopping the game.
            length++;
            *score += 10;
            dos64_beep(392, 40);
            show_score(*score, best > *score ? best : *score);
            place_food();
        }
        else
            fill(snake[(head - length + COLUMNS * ROWS) % (COLUMNS * ROWS)], BLACK);

        fill(to, LIGHT_GREEN);

        // What was drawn into the mapped screen shows at the next frame; dos64_video_present() shows it now.
        dos64_video_present(NULL);
    }
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0)
    {
        printf("SNAKE needs VGA's 320 by 200 mode.\n");
        return 1;
    }

    dos64_video_map map;

    dos64_video_map_screen(&map);
    screen = map.address;
    pitch  = map.pitch;

    // A stream of 16-bit mono sound, which never waits: a write takes what fits, so that the game goes on.
    dos64_audio_format format = {RATE, 1, 16, 0, RATE * 2};

    stream = dos64_audio_open(-1, &format);

    if(stream >= 0) dos64_audio_set_option(stream, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    // In key event mode every press and release comes to the game, the shift keys' too, and no key reaches the
    // type-ahead buffer, which would beep when full.
    int64_t mode = dos64_keyboard_raw(DOS64_KEYBOARD_MODE_KEYS);

    srand((unsigned)dos64_microseconds());

    int best = 0, score, again;

    do
    {
        again = play(best, &score);

        if(score > best) best = score;
    } while(again);

    dos64_keyboard_raw((int)mode);

    if(stream >= 0) dos64_audio_close(stream, 0);

    dos64_video_set_mode(old.number, 0);
    printf("SNAKE: last score %d, best %d\n", score, best);

    return 0;
}