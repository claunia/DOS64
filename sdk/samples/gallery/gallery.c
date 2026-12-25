// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file gallery.c
 * @brief A shooting gallery: targets that move across VGA's 320 by 200 mode, shot with the mouse or a joystick, with
 * the shots and the hits sounding together, mixed by the program into one audio stream.
 *
 * Each frame is drawn into memory and copied to the mapped screen at once, so that nothing flickers, and the game moves
 * by the time that passed, read from the microsecond clock. The mouse's position and the presses of its left button,
 * or the first joystick's stick and first button, aim and shoot. The far rail's targets are the fastest and score the
 * most. A round lasts a minute; Enter plays again and Esc ends, and GALLERY writes the score when it ends.
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define WIDTH   320
#define HEIGHT  200
#define RAILS   3
#define TARGETS 4   ///< On each rail.
#define RADIUS  10  ///< A target's.
#define ROUND   60  ///< Seconds a round lasts.

#define RATE   22050        ///< The sound stream's frames a second.
#define VOICES 8            ///< Sounds that play at once.
#define AHEAD  (RATE / 15)  ///< Frames of sound kept queued ahead of what plays: a fifteenth of a second.

/// Colours: the standard VGA palette's first 16, and the sky's ramp of the program's own from 32.
#define BLACK  0
#define RED    4
#define BROWN  6
#define GREY   8
#define YELLOW 14
#define WHITE  15
#define SKY    32

#define KEY_ESCAPE 0x01
#define KEY_ENTER  0x1C

typedef struct
{
    double x;       ///< Its centre's column.
    double hit;     ///< Seconds since it was hit, or 0 while it stands.
    int    hidden;  ///< 1 while it waits to come back after a hit.
} target;

typedef struct
{
    int    y;       ///< The row of its targets' centres.
    double speed;   ///< Pixels a second; negative from right to left.
    int    points;  ///< A hit's.
    target targets[TARGETS];
} rail;

/// What a voice plays.
enum
{
    QUIET,
    SHOT,  ///< A burst of noise, its high sounds filtered out: a low thump.
    HIT,   ///< A tone falling an octave, from 392 to 196 Hz.
    END,   ///< The round's end: a low tone that fades.
};

typedef struct
{
    int    kind;
    int    frame;   ///< Frames played of it.
    double phase;   ///< Along a tone's period, 0 to 1.
    double filter;  ///< The noise's filter's last value.
} voice;

static uint8_t  frame[HEIGHT][WIDTH];  ///< The picture, drawn here and copied to the screen at once.
static rail     rails[RAILS];
static voice    voices[VOICES];
static int64_t  stream = -1;
static uint32_t noise  = 1;  ///< The noise's generator's state.

static void point(int x, int y, uint8_t colour)
{
    if(x >= 0 && y >= 0 && x < WIDTH && y < HEIGHT) frame[y][x] = colour;
}

/** A disc of radius @p r, or with @p squash above 1 an ellipse that many times narrower: a target turning. */
static void disc(int cx, int cy, int r, double squash, uint8_t colour)
{
    for(int y = -r; y <= r; y++)
        for(int x = -r; x <= r; x++)
            if(x * x * squash * squash + y * y <= r * r) point(cx + x, cy + y, colour);
}

/** A target: rings of red and white on a post, turned edge on as it falls after a hit. */
static void draw_target(const rail *r, const target *t)
{
    double squash = t->hit > 0 ? 1 + t->hit * 20 : 1;

    for(int y = r->y + RADIUS; y < r->y + RADIUS + 8; y++) point((int)t->x, y, BROWN);

    disc((int)t->x, r->y, RADIUS, squash, RED);
    disc((int)t->x, r->y, RADIUS * 2 / 3, squash, WHITE);
    disc((int)t->x, r->y, RADIUS / 3, squash, RED);
}

/** Starts sound @p kind in a free voice, or in the oldest one when all are busy. */
static void play(int kind)
{
    int chosen = 0;

    for(int i = 0; i < VOICES; i++)
    {
        if(voices[i].kind == QUIET)
        {
            chosen = i;
            break;
        }

        if(voices[i].frame > voices[chosen].frame) chosen = i;
    }

    voices[chosen] = (voice){kind, 0, 0, 0};
}

/** The next sample of voice @p v, from -1 to 1; it falls quiet when its sound is over. */
static double next_sample(voice *v)
{
    double t = (double)v->frame++ / RATE, value = 0;

    switch(v->kind)
    {
        case SHOT:
            // White noise from a linear congruential generator, through a filter that keeps its low sounds, fading
            // away in a tenth of a second.
            noise = noise * 1664525 + 1013904223;
            v->filter += ((double)(int32_t)noise / 2147483648.0 - v->filter) * 0.08;
            value = v->filter * 3 * (1 - t / 0.12);

            if(t >= 0.12) v->kind = QUIET;
            break;
        case HIT:
            v->phase += 392 * pow(0.5, t / 0.25) / RATE;
            value = sin(2 * 3.14159265358979 * v->phase) * (1 - t / 0.25);

            if(t >= 0.25) v->kind = QUIET;
            break;
        case END:
            v->phase += 196.0 / RATE;
            value = (v->phase - floor(v->phase) < 0.5 ? 0.5 : -0.5) * (1 - t / 0.8);

            if(t >= 0.8) v->kind = QUIET;
            break;
    }

    return value;
}

/**
 * The mixer: tops the stream up to AHEAD frames queued, each sample the sum of every voice's, scaled and kept within
 * 16 bits. It runs each frame of the picture; the stream does not wait, so a frame never stops for sound.
 */
static void mix(void)
{
    dos64_audio_status status;

    if(stream < 0 || dos64_audio_get_status(stream, &status) < 0) return;

    int16_t samples[AHEAD];
    int     count = AHEAD - (int)(status.queued / sizeof(int16_t));

    if(count > (int)(status.room / sizeof(int16_t))) count = (int)(status.room / sizeof(int16_t));

    for(int i = 0; i < count; i++)
    {
        double sum = 0;

        for(int v = 0; v < VOICES; v++)
            if(voices[v].kind != QUIET) sum += next_sample(&voices[v]);

        sum *= 9000;
        samples[i] = (int16_t)(sum > 32767 ? 32767 : sum < -32767 ? -32767 : sum);
    }

    if(count > 0) dos64_audio_write(stream, samples, (size_t)count * sizeof(int16_t));
}

static void new_round(void)
{
    for(int r = 0; r < RAILS; r++)
    {
        // The far rail the fastest, and each rail the other way from the one in front.
        rails[r].y      = 48 + r * 50;
        rails[r].speed  = (r % 2 ? -1 : 1) * (110 - r * 30);
        rails[r].points = 30 - r * 10;

        for(int t = 0; t < TARGETS; t++) rails[r].targets[t] = (target){t * (WIDTH + 2 * RADIUS) / TARGETS, 0, 0};
    }
}

/** A shot at @p x, @p y: the first standing target under it falls. Returns the points it scored. */
static int shoot(int x, int y)
{
    play(SHOT);

    for(int r = 0; r < RAILS; r++)
        for(int t = 0; t < TARGETS; t++)
        {
            target *g  = &rails[r].targets[t];
            int     dx = x - (int)g->x, dy = y - rails[r].y;

            if(!g->hit && !g->hidden && dx * dx + dy * dy <= RADIUS * RADIUS)
            {
                g->hit = 1e-6;
                play(HIT);
                return rails[r].points;
            }
        }

    return 0;
}

/** Moves every target by the @p seconds that passed; one that leaves the screen comes back at the other side. */
static void move(double seconds)
{
    for(int r = 0; r < RAILS; r++)
        for(int t = 0; t < TARGETS; t++)
        {
            target *g = &rails[r].targets[t];

            g->x += rails[r].speed * seconds;

            if(g->x > WIDTH + RADIUS)
                g->x -= WIDTH + 2 * RADIUS;
            else if(g->x < -RADIUS)
                g->x += WIDTH + 2 * RADIUS;

            // A target hit turns for a fifth of a second, then is gone until it goes round once.
            if(g->hit > 0 && (g->hit += seconds) > 0.2)
            {
                g->hit    = 0;
                g->hidden = 1;
            }
            else if(g->hidden && (g->x < 0 || g->x > WIDTH))
                g->hidden = 0;
        }
}

static void draw(int aim_x, int aim_y)
{
    // The sky, a band of the ramp's colours a row, the status line above it and the grass below.
    for(int y = 0; y < HEIGHT; y++) memset(frame[y], y < 9 ? BLACK : y >= 180 ? 2 : SKY + (y - 9) * 32 / 171, WIDTH);

    for(int r = 0; r < RAILS; r++)
    {
        for(int x = 0; x < WIDTH; x++) frame[rails[r].y + RADIUS + 8][x] = GREY;

        for(int t = 0; t < TARGETS; t++)
            if(!rails[r].targets[t].hidden) draw_target(&rails[r], &rails[r].targets[t]);
    }

    // The sight, drawn last so that it is over everything.
    for(int d = 3; d <= 8; d++)
    {
        point(aim_x - d, aim_y, YELLOW);
        point(aim_x + d, aim_y, YELLOW);
        point(aim_x, aim_y - d, YELLOW);
        point(aim_x, aim_y + d, YELLOW);
    }

    point(aim_x, aim_y, YELLOW);
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_320X200, 0) < 0)
    {
        printf("GALLERY needs VGA's 320 by 200 mode.\n");
        return 1;
    }

    dos64_video_map map;

    dos64_video_map_screen(&map);

    // The sky's colours: 32 of them, from deep blue at the top to pale blue at the horizon, 8 bits a component.
    dos64_rgb sky[32];

    for(int i = 0; i < 32; i++)
        sky[i] = (dos64_rgb){(uint8_t)(32 + i * 4), (uint8_t)(64 + i * 4), (uint8_t)(160 + i * 3)};

    dos64_video_set_dac(SKY, 32, sky);

    // The mouse, its pointer kept to the screen's pixels and not shown: the game draws its own sight.
    int mouse = dos64_mouse_reset() > 0;

    dos64_mouse_range_x(0, WIDTH - 1);
    dos64_mouse_range_y(0, HEIGHT - 1);
    dos64_mouse_set_position(WIDTH / 2, HEIGHT / 2);

    // The first joystick or gamepad, when there is one.
    dos64_joystick_info joystick = {.size = sizeof(joystick)};
    int                 stick    = dos64_joystick_get_info(0, &joystick) >= 0;

    // A stream of 16-bit mono sound that never waits, with room for a little more than the mixer keeps in it.
    dos64_audio_format format = {RATE, 1, 16, 0, AHEAD * 4};

    stream = dos64_audio_open(-1, &format);

    if(stream >= 0) dos64_audio_set_option(stream, DOS64_AUDIO_OPTION_NONBLOCKING, 1);

    int     score = 0, hits = 0, shots = 0, best = 0, ended = 0, over = 0, buttons = 0;
    double  aim_x = WIDTH / 2, aim_y = HEIGHT / 2;
    int64_t start = dos64_microseconds(), last = start;

    new_round();

    while(!ended)
    {
        int64_t now     = dos64_microseconds();
        double  seconds = (now - last) / 1e6;
        int     left    = ROUND - (int)((now - start) / 1000000);

        last = now;

        int64_t key;

        while((key = dos64_keyboard_read()) >= 0)
            if(key >> 8 == KEY_ESCAPE)
                ended = 1;
            else if(key >> 8 == KEY_ENTER && over)
            {
                over  = 0;
                score = hits = shots = 0;
                start                = now;
                left                 = ROUND;
                new_round();
            }

        if(!over && left <= 0)
        {
            over = 1;
            play(END);
        }

        if(mouse)
        {
            // Where the pointer is, and the left button's presses since the last frame, each a shot where the pointer
            // was at the last of them.
            dos64_mouse_status status;
            dos64_mouse_count  presses;

            dos64_mouse_get_status(&status);
            dos64_mouse_presses(0, &presses);

            if(status.x != (int)aim_x || status.y != (int)aim_y || presses.count)
            {
                aim_x = status.x;
                aim_y = status.y;
            }

            for(int i = 0; i < presses.count && !over; i++)
            {
                int points = shoot(presses.x, presses.y);

                shots++;
                hits += points > 0;
                score += points;
            }
        }

        if(stick)
        {
            // The stick moves the sight, 200 pixels a second at its furthest; the first button's press shoots.
            dos64_joystick_state state = {.size = sizeof(state)};

            if(dos64_joystick_get_state(0, &state) >= 0)
            {
                aim_x += state.axes[0] * 200.0 / DOS64_JOYSTICK_AXIS_MAX * seconds;
                aim_y += state.axes[1] * 200.0 / DOS64_JOYSTICK_AXIS_MAX * seconds;
                aim_x = aim_x < 0 ? 0 : aim_x > WIDTH - 1 ? WIDTH - 1 : aim_x;
                aim_y = aim_y < 0 ? 0 : aim_y > HEIGHT - 1 ? HEIGHT - 1 : aim_y;

                if(mouse) dos64_mouse_set_position((int)aim_x, (int)aim_y);

                if(state.buttons & ~buttons & 1 && !over)
                {
                    int points = shoot((int)aim_x, (int)aim_y);

                    shots++;
                    hits += points > 0;
                    score += points;
                }

                buttons = (int)state.buttons;
            }
        }

        if(score > best) best = score;

        if(!over) move(seconds);

        draw((int)aim_x, (int)aim_y);

        // The picture copied to the screen a row at a time, as its rows may be further apart than 320 bytes, just after
        // a frame began: the system shows the mapped screen at each frame, and a copy made then is never caught half
        // done.
        dos64_video_wait_retrace();

        for(int y = 0; y < HEIGHT; y++) memcpy((uint8_t *)map.address + (size_t)y * map.pitch, frame[y], WIDTH);

        // Text in the mode's font, on the screen itself, over the picture.
        char text[64];
        int  n;

        if(over)
            n = snprintf(text, sizeof(text), " Time up: %d points. Enter or Esc", score);
        else
            n = snprintf(text, sizeof(text), " Score %-5d Hits %d/%-3d Time %2d Best %d", score, hits, shots, left,
                         best);

        dos64_video_write_string(0, 0, text, (size_t)(n < 40 ? n : 40), WHITE, 0);

        if(stick)
        {
            n = snprintf(text, sizeof(text), "%.39s", joystick.name);
            dos64_video_write_string(24, 0, text, (size_t)n, YELLOW, 0);
        }

        mix();

        // Shown now; the wait for the next frame, above, keeps the game to the display's pace.
        dos64_video_present(NULL);
    }

    if(stream >= 0) dos64_audio_close(stream, 0);

    dos64_mouse_reset();
    dos64_video_set_mode(old.number, 0);
    printf("GALLERY: %d points, %d hits of %d shots, best %d\n", score, hits, shots, best);

    return 0;
}