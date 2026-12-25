// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dice.c
 * @brief A game of five dice in text mode, played with the keys and the mouse: the screen drawn as cells of a
 * character and its colours, the mouse's pointer shown on it, and the presses of its button counted.
 *
 * Each of the 13 rounds, the five dice are rolled up to three times, keeping those held between the rolls, and then
 * scored in one of the sheet's 13 rows, each used once. The six first rows score the dice of their face, and 30 more
 * when they reach 60 together; the others score sets: two pairs and three or four alike score their dice, a full house
 * the dice and 10, a run of five 35, five alike 50, and any dice their sum.
 *
 * Space or a click on Roll rolls; 1 to 5 or a click on a die holds it; the arrows or a click choose a row and Enter or
 * a second click scores it; Esc ends. DICE [seed] plays the dice that seed of the C library's random numbers gives,
 * and writes the score when it ends.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#define WIDTH  80
#define HEIGHT 25
#define DICE   5
#define ROWS   13  ///< The sheet's rows to score.
#define UPPER  6   ///< Its first six rows, one for each face.

/// Colours, as a text cell's attribute has them: the background in the high four bits, the character's in the low.
#define SCREEN   0x17  ///< Light grey on blue.
#define TITLE    0x70  ///< Black on light grey.
#define FACE     0x70  ///< A die.
#define HELD     0x60  ///< A held die: black on brown.
#define BUTTON   0x2F  ///< White on green.
#define CHOSEN   0x3F  ///< The row the arrows chose: white on cyan.
#define POSSIBLE 0x13  ///< What a row would score: cyan on blue.
#define SCORED   0x1F  ///< What it scored: white on blue.

/// Where things are, in rows and columns of character cells.
#define DIE_ROW     4
#define DIE_COLUMN  3  ///< Of the first die; each is 9 wide, 11 from the one before.
#define DIE_STEP    11
#define BUTTON_ROW  13
#define SHEET_ROW   2
#define SHEET_LEFT  56
#define SHEET_RIGHT 77

static const char *const names[ROWS] = {"Ones",        "Twos",       "Threes",      "Fours",      "Fives",
                                        "Sixes",       "Two pairs",  "Three alike", "Four alike", "Full house",
                                        "Run of five", "Five alike", "Any dice"};

static uint16_t cells[HEIGHT * WIDTH];  ///< The screen, made here and written at once.

static int dice[DICE], held[DICE];
static int sheet[ROWS];  ///< Each row's score, or -1 while unused.
static int round_number, rolls_left, chosen;

static void put(int row, int column, const char *text, uint8_t attribute)
{
    for(; *text && column < WIDTH; text++, column++)
        cells[row * WIDTH + column] = (uint16_t)(attribute << 8 | (uint8_t)*text);
}

static void put_char(int row, int column, uint8_t character, uint8_t attribute)
{ cells[row * WIDTH + column] = (uint16_t)(attribute << 8 | character); }

/** What the dice would score in row @p row. */
static int score_of(int row)
{
    int counts[7] = {0}, sum = 0, pairs = 0, pair_sum = 0, most = 0, face_of_most = 0, three = 0, two = 0;

    for(int i = 0; i < DICE; i++)
    {
        counts[dice[i]]++;
        sum += dice[i];
    }

    for(int face = 1; face <= 6; face++)
    {
        if(counts[face] >= 2)
        {
            pairs += counts[face] >= 4 ? 2 : 1;
            pair_sum += face * (counts[face] >= 4 ? 4 : 2);
        }

        if(counts[face] >= most)
        {
            most         = counts[face];
            face_of_most = face;
        }

        three |= counts[face] == 3;
        two |= counts[face] == 2;
    }

    if(row < UPPER) return (row + 1) * counts[row + 1];

    switch(row)
    {
        case 6:
            return pairs >= 2 ? pair_sum : 0;
        case 7:
            return most >= 3 ? 3 * face_of_most : 0;
        case 8:
            return most >= 4 ? 4 * face_of_most : 0;
        case 9:
            return three && two ? sum + 10 : 0;
        case 10:
            // Five different faces with no 1 or no 6 among them: 1 to 5, or 2 to 6.
            return most == 1 && (!counts[1] || !counts[6]) ? 35 : 0;
        case 11:
            return most == 5 ? 50 : 0;
        default:
            return sum;
    }
}

/** The sheet's total, the bonus of the first six rows in it; the bonus alone to @p bonus. */
static int total(int *bonus)
{
    int upper = 0, all = 0;

    for(int row = 0; row < ROWS; row++)
        if(sheet[row] > 0)
        {
            all += sheet[row];

            if(row < UPPER) upper += sheet[row];
        }

    *bonus = upper >= 60 ? 30 : 0;

    return all + *bonus;
}

/** Die @p index: a box of CP437's lines, with its pips in a 7 by 3 inside. */
static void draw_die(int index)
{
    // Which of the seven places of a pip each face fills: top left, top right, middle left, centre, middle right,
    // bottom left and bottom right.
    static const uint8_t pips[7]     = {0, 0x08, 0x41, 0x49, 0x63, 0x6B, 0x77};
    static const int     where[7][2] = {
        {0, 1},
        {0, 5},
        {1, 1},
        {1, 3},
        {1, 5},
        {2, 1},
        {2, 5}
    };

    int     column    = DIE_COLUMN + index * DIE_STEP;
    uint8_t attribute = held[index] ? HELD : FACE;

    put(DIE_ROW, column, "\xDA\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xBF", attribute);

    for(int r = 1; r <= 3; r++) put(DIE_ROW + r, column, "\xB3       \xB3", attribute);

    put(DIE_ROW + 4, column, "\xC0\xC4\xC4\xC4\xC4\xC4\xC4\xC4\xD9", attribute);

    // Bit 6 is the top left place, down to bit 0 the bottom right: 0x08, the centre alone, is a one.
    if(dice[index])
        for(int place = 0; place < 7; place++)
            if(pips[dice[index]] & 0x40 >> place)
                put_char(DIE_ROW + 1 + where[place][0], column + 1 + where[place][1], 0x07, attribute);

    char label[16];

    snprintf(label, sizeof(label), "   %d   ", index + 1);
    put(DIE_ROW + 6, column + 1, held[index] ? " HELD  " : label, SCREEN);
}

static void draw(void)
{
    char text[WIDTH + 1];

    for(int i = 0; i < HEIGHT * WIDTH; i++) cells[i] = SCREEN << 8 | ' ';

    snprintf(text, sizeof(text), " DICE - a game of five dice%*s", WIDTH - 27, "");
    put(0, 0, text, TITLE);

    if(round_number <= ROWS)
    {
        snprintf(text, sizeof(text), "Round %d of %d", round_number, ROWS);
        put(0, 48, text, TITLE);
    }

    for(int i = 0; i < DICE; i++) draw_die(i);

    if(rolls_left > 0 && round_number <= ROWS)
    {
        snprintf(text, sizeof(text), "  Roll (%d left)  ", rolls_left);
        put(BUTTON_ROW, DIE_COLUMN, text, BUTTON);
    }

    // The sheet: what each row scored, or once the dice are rolled, what it would score, in another colour.
    int rolled = rolls_left < 3, bonus, sum = total(&bonus);

    for(int row = 0; row < ROWS; row++)
    {
        int line = SHEET_ROW + row + (row >= UPPER ? 2 : 0);

        uint8_t attribute = row == chosen && rolled && sheet[row] < 0 ? CHOSEN : SCREEN;

        snprintf(text, sizeof(text), " %-14s", names[row]);
        put(line, SHEET_LEFT, text, attribute);

        if(sheet[row] >= 0)
            snprintf(text, sizeof(text), "%5d ", sheet[row]);
        else if(rolled)
            snprintf(text, sizeof(text), "%5d ", score_of(row));
        else
            snprintf(text, sizeof(text), "%6s", "");

        put(line, SHEET_RIGHT - 6, text, sheet[row] >= 0 ? SCORED : attribute == CHOSEN ? CHOSEN : POSSIBLE);
    }

    snprintf(text, sizeof(text), " Bonus at 60   %5d ", bonus);
    put(SHEET_ROW + UPPER, SHEET_LEFT, text, SCREEN);
    snprintf(text, sizeof(text), " Total         %5d ", sum);
    put(SHEET_ROW + ROWS + 3, SHEET_LEFT, text, SCORED);

    if(round_number > ROWS)
    {
        snprintf(text, sizeof(text), " The game is over: %d points. Enter plays again, Esc ends. ", sum);
        put(BUTTON_ROW + 3, DIE_COLUMN, text, CHOSEN);
    }

    put(21, DIE_COLUMN, "Space or Roll: roll the dice not held.  1-5 or a click: hold a die.", SCREEN);
    put(22, DIE_COLUMN, "Arrows or a click: choose a row of the sheet.  Enter: score it.  Esc: end.", SCREEN);

    // The pointer is hidden while the cells under it change, as INT 33h's programs did, and shown again.
    dos64_mouse_hide();
    dos64_video_write_cells(0, 0, cells, HEIGHT * WIDTH);
    dos64_mouse_show();
}

static void new_game(void)
{
    for(int row = 0; row < ROWS; row++) sheet[row] = -1;

    memset(dice, 0, sizeof(dice));
    memset(held, 0, sizeof(held));
    round_number = 1;
    rolls_left   = 3;
    chosen       = 0;
}

/** The dice not held tumble for a moment, each frame a soft low tick, and come to rest. */
static void roll(void)
{
    if(rolls_left == 0 || round_number > ROWS) return;

    for(int frame = 0; frame < 8; frame++)
    {
        for(int i = 0; i < DICE; i++)
            if(!held[i]) dice[i] = 1 + rand() % 6;

        dos64_beep(165, 15);
        draw();

        for(int wait = 0; wait < 3; wait++) dos64_video_wait_retrace();
    }

    rolls_left--;

    // The arrows start at the first row still unused.
    while(sheet[chosen] >= 0) chosen = (chosen + 1) % ROWS;
}

/** Scores the dice in row @p row, if they were rolled and the row is unused, and starts the next round. */
static void score(int row)
{
    if(rolls_left == 3 || round_number > ROWS || sheet[row] >= 0) return;

    sheet[row] = score_of(row);
    memset(held, 0, sizeof(held));
    round_number++;
    rolls_left = 3;
    dos64_beep(sheet[row] ? 330 : 131, 80);
}

/** Moves the chosen row by @p step, over the rows used. */
static void choose(int step)
{
    for(int i = 0; i < ROWS; i++)
    {
        chosen = (chosen + step + ROWS) % ROWS;

        if(sheet[chosen] < 0) return;
    }
}

/** A click at character cell @p row, @p column: on a die, on Roll or on a row of the sheet. */
static void click(int row, int column)
{
    if(row >= DIE_ROW && row <= DIE_ROW + 6 && column >= DIE_COLUMN && (column - DIE_COLUMN) % DIE_STEP < 9)
    {
        int die = (column - DIE_COLUMN) / DIE_STEP;

        if(die < DICE && rolls_left > 0 && rolls_left < 3) held[die] = !held[die];
    }
    else if(row == BUTTON_ROW && column >= DIE_COLUMN && column < DIE_COLUMN + 18)
        roll();
    else if(column >= SHEET_LEFT && column <= SHEET_RIGHT)
    {
        int line = row - SHEET_ROW, sheet_row = line < UPPER ? line : line - 2;

        if(line < 0 || line == UPPER || line == UPPER + 1 || sheet_row >= ROWS || sheet[sheet_row] >= 0) return;

        // A first click chooses the row, a second scores it.
        if(sheet_row == chosen)
            score(sheet_row);
        else
            chosen = sheet_row;
    }
}

int main(int argc, char **argv)
{
    srand(argc > 1 ? (unsigned)atoi(argv[1]) : (unsigned)dos64_microseconds());

    dos64_video_mode mode;

    dos64_video_get_mode(&mode);

    // A text mode of 80 by 25, and the cursor hidden: the game draws its own screen.
    if(mode.columns != WIDTH || mode.rows != HEIGHT) dos64_video_set_mode(3, 0);

    unsigned row, column, shape;

    dos64_video_get_cursor(0, &row, &column, &shape);
    dos64_video_cursor_shape(0, 0, 1);

    // The mouse, when there is one: its pointer an inverted cell, as in text modes, over the screen.
    int mouse = dos64_mouse_reset() > 0;

    new_game();
    draw();

    if(mouse) dos64_mouse_show();

    int ended = 0;

    while(!ended)
    {
        int changed = 0;

        // The keys typed, without waiting for them: the key word, scan code << 8 | character.
        int64_t key;

        while((key = dos64_keyboard_read()) >= 0)
        {
            changed = 1;

            switch(key >> 8)
            {
                case 0x01:  // Esc
                    ended = 1;
                    break;
                case 0x39:  // Space
                    roll();
                    break;
                case 0x48:  // Up
                    choose(-1);
                    break;
                case 0x50:  // Down
                    choose(1);
                    break;
                case 0x1C:  // Enter
                    if(round_number > ROWS)
                        new_game();
                    else
                        score(chosen);
                    break;
                default:
                    if((key & 0xFF) >= '1' && (key & 0xFF) <= '5' && rolls_left > 0 && rolls_left < 3)
                        held[(key & 0xFF) - '1'] ^= 1;
                    else
                        changed = 0;
            }
        }

        // The left button's presses since the last time asked, and where the pointer was at the last of them; the
        // pointer moves in pixels, 8 to a character cell.
        dos64_mouse_count presses;

        if(mouse && dos64_mouse_presses(0, &presses) >= 0 && presses.count > 0)
        {
            click(presses.y / 8, presses.x / 8);
            changed = 1;
        }

        if(changed && !ended) draw();

        // A frame's wait leaves the computer to others between looks at the keys and the mouse.
        dos64_video_wait_retrace();
    }

    int bonus, points = total(&bonus);

    dos64_mouse_hide();
    dos64_mouse_reset();

    // The screen cleared, and the cursor back.
    dos64_rect all = {0, 0, HEIGHT - 1, WIDTH - 1};

    dos64_video_scroll(&all, 0, 0x07);
    dos64_video_set_cursor(0, 0, 0);
    dos64_video_cursor_shape(shape >> 8, shape & 0xFF, 0);
    printf("DICE: %d points after %d rounds\n", points, round_number > ROWS ? ROWS : round_number - 1);

    return 0;
}