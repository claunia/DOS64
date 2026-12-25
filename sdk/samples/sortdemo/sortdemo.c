// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sortdemo.c
 * @brief Six sorting algorithms shown as bars that move, in VGA's 640 by 480 mode of 16 colours, with a tone for each
 * move, after Microsoft C's sorting demonstration.
 *
 * Sixty bars of random lengths are sorted, shortest at the top, by insertion, bubble, heap, exchange, Shell and quick
 * sort, each chosen by its letter; every bar that moves is drawn again at once, and sounds a tone of its length, low
 * for a short bar and higher for a long one, but never shrill. The menu shows how long each sort took. T turns the
 * tones off and on, + and - change the pause after each move, and Esc stops a sort or ends the program.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define BARS     60
#define BAR_HIGH 8    ///< Pixels a bar takes down the screen, the bar itself one less.
#define BAR_UNIT 7    ///< Pixels across for each unit of a bar's length.
#define MENU     61   ///< The menu's first text column.
#define LOW_HZ   150  ///< The shortest bar's tone; the longest's is 150 + 60 * 5 = 450 Hz.

static uint8_t *screen;  ///< The mapped screen: a byte a pixel, pitch bytes a row.
static uint32_t pitch;
static int      bars[BARS];
static int      tones = 1, pause = 2, stopped;

static const struct
{
    char        key;
    const char *name;
} sorts[] = {
    {'I', "Insertion"},
    {'B',    "Bubble"},
    {'H',      "Heap"},
    {'E',  "Exchange"},
    {'S',     "Shell"},
    {'Q',     "Quick"},
};

#define SORTS (int)(sizeof(sorts) / sizeof(sorts[0]))

static double seconds[SORTS];  ///< How long each sort took the last time, or 0.

/** Draws bar @p i at its length, in a colour of its length, and clears the rest of its row. */
static void draw_bar(int i)
{
    int length = bars[i] * BAR_UNIT;

    for(int y = i * BAR_HIGH; y < i * BAR_HIGH + BAR_HIGH - 1; y++)
    {
        uint8_t *row = screen + (size_t)y * pitch;

        memset(row, 1 + bars[i] % 15, (size_t)length);
        memset(row + length, 0, (size_t)(BARS * BAR_UNIT - length));
    }
}

/** Writes a line of the menu at @p row, in @p colour. */
static void menu_line(unsigned row, const char *text, unsigned colour)
{
    char line[20];

    snprintf(line, sizeof(line), "%-19s", text);
    dos64_video_write_string(row, MENU, line, 19, colour, 0);
}

static void draw_menu(void)
{
    char line[32];

    menu_line(1, "SORTDEMO", 15);
    menu_line(2, "Six ways to sort", 7);

    for(int i = 0; i < SORTS; i++)
    {
        if(seconds[i] > 0)
            snprintf(line, sizeof(line), "%c %-9s %6.2fs", sorts[i].key, sorts[i].name, seconds[i]);
        else
            snprintf(line, sizeof(line), "%c %-9s", sorts[i].key, sorts[i].name);

        menu_line(4 + (unsigned)i, line, 14);
    }

    snprintf(line, sizeof(line), "T Tones: %s", tones ? "on" : "off");
    menu_line(11, line, 11);
    snprintf(line, sizeof(line), "+ - Pause: %d ms", pause);
    menu_line(12, line, 11);
    menu_line(13, "Esc Stop or end", 11);
}

/** The keys a sort heeds while it runs: Esc stops it, T and + and - change its tones and pace. */
static void poll_keys(void)
{
    int64_t key;

    while((key = dos64_keyboard_read()) >= 0)
    {
        switch(key & 0xFF)
        {
            case 27:
                stopped = 1;
                break;
            case 't':
            case 'T':
                tones = !tones;
                break;
            case '+':
                pause++;
                break;
            case '-':
                if(pause > 0) pause--;
                break;
            default:
                break;
        }

        draw_menu();
    }
}

/** Shows a bar that moved: drawn again, its tone sounded, then the pause. */
static void moved(int i)
{
    draw_bar(i);

    if(tones) dos64_beep(LOW_HZ + (unsigned)bars[i] * 5, pause + 4);

    if(pause) dos64_sleep((uint64_t)pause);

    poll_keys();
}

static void swap(int a, int b)
{
    int t   = bars[a];
    bars[a] = bars[b];
    bars[b] = t;
    moved(a);
    moved(b);
}

/** Insertion sort: each bar moved up past the longer ones above it. */
static void insertion(void)
{
    for(int i = 1; i < BARS && !stopped; i++)
        for(int j = i; j > 0 && bars[j - 1] > bars[j] && !stopped; j--) swap(j - 1, j);
}

/** Bubble sort: passes down the bars swapping neighbours out of order, until a pass swaps none. */
static void bubble(void)
{
    for(int limit = BARS - 1, swapped = 1; swapped && !stopped; limit--)
    {
        swapped = 0;

        for(int i = 0; i < limit && !stopped; i++)
            if(bars[i] > bars[i + 1])
            {
                swap(i, i + 1);
                swapped = 1;
            }
    }
}

/** Moves bar @p i down the heap of the first @p count bars until it is longer than both of its children. */
static void sift(int i, int count)
{
    for(int child; (child = 2 * i + 1) < count && !stopped; i = child)
    {
        if(child + 1 < count && bars[child + 1] > bars[child]) child++;

        if(bars[i] >= bars[child]) break;

        swap(i, child);
    }
}

/** Heap sort: the bars made a heap, its longest at the top, then the top swapped to the end, again and again. */
static void heap(void)
{
    for(int i = BARS / 2 - 1; i >= 0 && !stopped; i--) sift(i, BARS);

    for(int end = BARS - 1; end > 0 && !stopped; end--)
    {
        swap(0, end);
        sift(0, end);
    }
}

/** Exchange sort: the shortest of the bars left swapped into each place in turn. */
static void exchange(void)
{
    for(int i = 0; i < BARS - 1 && !stopped; i++)
    {
        int shortest = i;

        for(int j = i + 1; j < BARS; j++)
            if(bars[j] < bars[shortest]) shortest = j;

        if(shortest != i) swap(i, shortest);
    }
}

/** Shell sort: insertion sorts of the bars a gap apart, the gap halved each time down to one. */
static void shell(void)
{
    for(int gap = BARS / 2; gap > 0 && !stopped; gap /= 2)
        for(int i = gap; i < BARS && !stopped; i++)
            for(int j = i; j >= gap && bars[j - gap] > bars[j] && !stopped; j -= gap) swap(j - gap, j);
}

/** Quick sort: the bars split about the last one's length, the shorter ones before it, then each side sorted. */
static void quick(int low, int high)
{
    if(low >= high || stopped) return;

    int pivot = bars[high], i = low;

    for(int j = low; j < high && !stopped; j++)
        if(bars[j] < pivot)
        {
            if(i != j) swap(i, j);

            i++;
        }

    if(i != high) swap(i, high);

    quick(low, i - 1);
    quick(i + 1, high);
}

/** New random lengths, 1 to 60 each once, shuffled, and every bar drawn. */
static void shuffle(void)
{
    for(int i = 0; i < BARS; i++) bars[i] = i + 1;

    for(int i = BARS - 1; i > 0; i--)
    {
        int j = rand() % (i + 1), t = bars[i];

        bars[i] = bars[j];
        bars[j] = t;
    }

    for(int i = 0; i < BARS; i++) draw_bar(i);
}

int main(void)
{
    dos64_video_mode old;

    dos64_video_get_mode(&old);

    if(dos64_video_set_mode(DOS64_VIDEO_VGA_640X480, 0) < 0)
    {
        printf("VGA's 640x480 mode cannot be set.\n");
        return 1;
    }

    dos64_video_map map;

    dos64_video_map_screen(&map);
    screen = map.address;
    pitch  = map.pitch;
    srand((unsigned)dos64_microseconds());
    shuffle();
    draw_menu();

    for(;;)
    {
        int64_t key = dos64_keyboard_read();

        if(key < 0)
        {
            dos64_video_wait_retrace();
            continue;
        }

        int c = key & 0xFF;

        if(c == 27) break;

        if(c == 't' || c == 'T') tones = !tones;

        if(c == '+') pause++;

        if(c == '-' && pause > 0) pause--;

        // A sort's letter: the bars shuffled again, then sorted, timed with the microsecond clock.
        for(int i = 0; i < SORTS; i++)
            if(c == sorts[i].key || c == sorts[i].key + 'a' - 'A')
            {
                shuffle();
                menu_line(15, "Sorting...", 10);
                stopped = 0;

                int64_t start = dos64_microseconds();

                switch(i)
                {
                    case 0:
                        insertion();
                        break;
                    case 1:
                        bubble();
                        break;
                    case 2:
                        heap();
                        break;
                    case 3:
                        exchange();
                        break;
                    case 4:
                        shell();
                        break;
                    default:
                        quick(0, BARS - 1);
                        break;
                }

                seconds[i] = (dos64_microseconds() - start) / 1e6;
                menu_line(15, stopped ? "Stopped" : "Sorted", 10);
            }

        draw_menu();
    }

    dos64_beep(0, 0);
    dos64_video_set_mode(old.number, 0);

    return 0;
}