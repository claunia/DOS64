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
 * @file cursestest.c
 * @brief CURSESTEST.EXE, the check of the SDK's PDCurses: what it draws is read back from the screen.
 *
 * With KEYS it writes the keys and mouse events it gets to its standard output, which the check redirects, until q;
 * with KEYS RAW Ctrl-C is a key too. It then reads a line with the C library, as a program does after endwin().
 */

#include <curses.h>
#include <panel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

static int failures;

#define CHECK(condition) check((condition), #condition, __LINE__)

static void check(bool condition, const char *what, int line)
{
    if(condition) return;

    printf("cursestest: line %d: %s\n", line, what);
    failures++;
}

/* The screen's cell: its character in the low byte, its attribute in the high one. */
static unsigned cell(unsigned row, unsigned column)
{
    uint16_t value = 0;

    dos64_video_read_cells(row, column, &value, 1);

    return value;
}

static void drawing(void)
{
    CHECK(COLS == 80 && LINES == 25);
    CHECK(has_colors() && start_color() == OK && COLORS >= 8);

    init_pair(1, COLOR_YELLOW, COLOR_BLUE);
    attrset(COLOR_PAIR(1));
    mvaddstr(0, 0, "Hi");
    attrset(A_NORMAL);
    // UTF-8, which code page 437 has: e acute, a line and pi.
    mvaddstr(1, 0, "\xC3\xA9\xE2\x94\x80\xCF\x80");
    mvaddch(2, 0, ACS_ULCORNER);
    addch(ACS_HLINE);
    mvaddch(2, 2, 'r' | A_REVERSE);
    mvaddch(2, 3, 'b' | A_BOLD);
    // Not in code page 437: a best fit, and nothing near.
    mvaddstr(3, 0, "\xE2\x80\x9C\xE2\x98\x83");
    CHECK(refresh() == OK);

    // Curses' yellow is the screen's colour 6, its blue colour 1.
    CHECK(cell(0, 0) == ('H' | 0x1600));
    CHECK(cell(0, 1) == ('i' | 0x1600));
    CHECK(cell(1, 0) == (0x82 | 0x0700));
    CHECK(cell(1, 1) == (0xC4 | 0x0700));
    CHECK(cell(1, 2) == (0xE3 | 0x0700));
    CHECK(cell(2, 0) == (0xDA | 0x0700));
    CHECK(cell(2, 1) == (0xC4 | 0x0700));
    CHECK(cell(2, 2) == ('r' | 0x7000));
    CHECK(cell(2, 3) == ('b' | 0x0F00));
    CHECK(cell(3, 0) == ('"' | 0x0700));
    CHECK(cell(3, 1) == ('?' | 0x0700));

    char text[32] = "";

    CHECK(mvinnstr(1, 0, text, 7) != ERR && !strcmp(text, "\xC3\xA9\xE2\x94\x80\xCF\x80"));

    WINDOW *window = newwin(4, 10, 5, 5);

    CHECK(window != NULL);
    box(window, 0, 0);
    mvwprintw(window, 1, 1, "%d", 1234);
    CHECK(wrefresh(window) == OK);
    CHECK((cell(5, 5) & 0xFF) == 0xDA && (cell(8, 14) & 0xFF) == 0xD9 && (cell(6, 6) & 0xFF) == '1');

    // A panel over the window, and the window again once the panel is hidden.
    WINDOW *over  = newwin(1, 4, 6, 6);
    PANEL  *under = new_panel(window), *top = new_panel(over);

    CHECK(under != NULL && top != NULL);
    waddstr(over, "OVER");
    update_panels();
    doupdate();
    CHECK((cell(6, 6) & 0xFF) == 'O');
    hide_panel(top);
    update_panels();
    doupdate();
    CHECK((cell(6, 6) & 0xFF) == '1');
    del_panel(top);
    del_panel(under);
    delwin(over);
    delwin(window);

    WINDOW *pad = newpad(100, 100);

    CHECK(pad != NULL);
    mvwaddstr(pad, 50, 50, "pad");
    CHECK(prefresh(pad, 50, 50, 10, 0, 10, 2) == OK);
    CHECK((cell(10, 0) & 0xFF) == 'p' && (cell(10, 2) & 0xFF) == 'd');
    delwin(pad);
}

static void settings(void)
{
    unsigned row, column, shape = 0;

    move(4, 7);
    refresh();
    CHECK(curs_set(0) != ERR);
    CHECK(curs_set(2) == 0);
    CHECK(curs_set(1) == 2);
    CHECK(dos64_video_get_cursor(0, &row, &column, &shape) >= 0 && row == 4 && column == 7);

    short red, green, blue;

    CHECK(can_change_color());
    CHECK(init_color(COLOR_GREEN, 1000, 600, 0) == OK);
    CHECK(color_content(COLOR_GREEN, &red, &green, &blue) == OK && red == 1000 && green > 590 && green < 610 && !blue);

    CHECK(resize_term(50, 80) == OK && LINES == 50);
    mvaddstr(49, 0, "bottom");
    CHECK(refresh() == OK && (cell(49, 0) & 0xFF) == 'b');
    CHECK(resize_term(25, 80) == OK && LINES == 25);

    CHECK(ungetch('x') == OK && getch() == 'x');
    nodelay(stdscr, TRUE);
    CHECK(getch() == ERR);
    nodelay(stdscr, FALSE);
    timeout(100);
    CHECK(getch() == ERR);
    timeout(-1);

    CHECK(napms(10) == OK);
    CHECK(beep() == OK);
    CHECK(has_mouse() == (dos64_mouse_reset() > 0));

    // After endwin() the next refresh brings curses back.
    CHECK(endwin() == OK && isendwin());
    erase();
    mvaddstr(0, 0, "again");
    CHECK(refresh() == OK && !isendwin() && (cell(0, 0) & 0xFF) == 'a');
}

static void keys(bool raw_mode)
{
    if(raw_mode) raw();

    keypad(stdscr, TRUE);
    mousemask(ALL_MOUSE_EVENTS | REPORT_MOUSE_POSITION, NULL);
    mvaddstr(0, 0, "Press keys; q ends");
    refresh();
    puts("cursestest: ready");
    fflush(stdout);

    int key;

    while((key = getch()) != 'q')
    {
        MEVENT event;

        if(key == KEY_MOUSE && nc_getmouse(&event) == OK)
            printf("mouse %d,%d %08lx\n", event.x, event.y, (unsigned long)event.bstate);
        else
            printf("key %d %s\n", key, keyname(key));

        fflush(stdout);
    }

    endwin();

    char line[64] = "";

    puts("cursestest: a line");
    fflush(stdout);

    if(fgets(line, sizeof(line), stdin)) printf("line %s", line);
}

int main(int argc, char **argv)
{
    if(!initscr())
    {
        puts("cursestest: initscr failed");
        return 1;
    }

    noecho();
    cbreak();

    if(argc > 1 && !strcmp(argv[1], "KEYS"))
    {
        keys(argc > 2);
        return 0;
    }

    drawing();
    settings();
    erase();
    refresh();
    endwin();

    if(!failures) puts("cursestest: ok");

    return failures ? 1 : 0;
}