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
 * @file screen_helpers.h
 * @brief What the console's tests share: a console with a keyboard, a clock and a font of their own, and its screen
 * as text.
 *
 * The expected screens were measured on QBasic 1.1 (MS-DOS 6.22) by the programs in qbasic/SCREEN*.BAS, which read
 * every cell back with SCREEN(row, col) and SCREEN(row, col, 1) and wrote them to a file: a row as its characters, the
 * spaces at its end left out and the characters below 32 and above 126 as {n}; its attributes, when one of them is not
 * 7, as runs ("1Ex80").
 */

#ifndef RBASIC_TESTS_SCREEN_HELPERS_H
#define RBASIC_TESTS_SCREEN_HELPERS_H

#include <cstring>
#include <deque>
#include <initializer_list>
#include <string>
#include <vector>

extern "C"
{
#include "graphics/gfx.h"
#include "screen/text.h"
}

/** A font whose glyphs all differ: a code's first line is the code, its others patterns of it; 0 and 32 blank, 219
 * full, as the PC's fonts have them. */
struct TestFont
{
    std::vector<uint8_t> f8, f14, f16;

    static void fill(std::vector<uint8_t> &f, int h)
    {
        f.assign((size_t)256 * (size_t)h, 0);
        for(int ch = 1; ch < 256; ch++)
        {
            if(ch == 32 || ch == 255) continue;
            for(int y = 0; y < h; y++)
                f[(size_t)ch * (size_t)h + (size_t)y] = ch == 219 ? 0xFF
                                                        : y == 0  ? (uint8_t)ch
                                                                  : (uint8_t)(ch * (y + 3));
        }
    }

    TestFont()
    {
        fill(f8, 8);
        fill(f14, 14);
        fill(f16, 16);
    }
};

/** A console whose keyboard types what the test queues and whose clock says what the test sets. */
struct Console
{
    rbg_screen        g{};
    rbs_console       c{};
    TestFont          font;
    std::deque<int>   keys;
    std::vector<long> sleeps;
    int               beeps = 0;
    rbs_datetime      now{1995, 6, 15, 10, 20, 30, 0};
    int               set_dates = 0, set_times = 0;
    std::vector<int>  waits;  ///< Where the cursor was, as row * 100 + column, each time a key was waited for.

    static bool read(void *ctx, int *key)
    {
        auto *t = static_cast<Console *>(ctx);
        if(t->keys.empty()) return false;
        *key = t->keys.front();
        t->keys.pop_front();
        return true;
    }

    /** Enter when the test typed nothing more, so that an editor always ends. */
    static int wait(void *ctx)
    {
        auto *t = static_cast<Console *>(ctx);
        t->waits.push_back(rbs_csrlin(&t->c) * 100 + rbs_pos(&t->c));
        int key;
        return read(ctx, &key) ? key : 13;
    }

    /** Queues characters to be typed. */
    Console &type(const std::string &s)
    {
        for(unsigned char ch : s) keys.push_back(ch == '\n' ? 13 : ch);
        return *this;
    }

    Console &press(std::initializer_list<int> k)
    {
        keys.insert(keys.end(), k);
        return *this;
    }

    static void sleep(void *ctx, long ms) { static_cast<Console *>(ctx)->sleeps.push_back(ms); }

    static void beep(void *ctx) { static_cast<Console *>(ctx)->beeps++; }

    static void clock_now(void *ctx, rbs_datetime *t) { *t = static_cast<Console *>(ctx)->now; }

    static int set_date(void *ctx, const rbs_datetime *d)
    {
        auto *t      = static_cast<Console *>(ctx);
        t->now.year  = d->year;
        t->now.month = d->month;
        t->now.day   = d->day;
        t->set_dates++;
        return 0;
    }

    static int set_time(void *ctx, const rbs_datetime *d)
    {
        auto *t          = static_cast<Console *>(ctx);
        t->now.hour      = d->hour;
        t->now.minute    = d->minute;
        t->now.second    = d->second;
        t->now.hundredth = 0;
        t->set_times++;
        return 0;
    }

    Console()
    {
        rbs_env env{};
        env.keyboard = {this, read, wait, sleep};
        env.clock    = {this, clock_now, set_date, set_time};
        env.beep_ctx = this;
        env.beep     = beep;
        env.font8    = font.f8.data();
        env.font14   = font.f14.data();
        env.font16   = font.f16.data();
        rbs_init(&c, &g, &env);
    }

    ~Console() { rbs_free(&c); }

    Console(const Console &)            = delete;
    Console &operator=(const Console &) = delete;

    /* PRINT's parts. */
    Console &item(const std::string &s)
    {
        rbs_print_item(&c, reinterpret_cast<const uint8_t *>(s.data()), s.size());
        return *this;
    }

    Console &comma()
    {
        rbs_print_comma(&c);
        return *this;
    }

    Console &tab(long n)
    {
        rbs_print_tab(&c, n);
        return *this;
    }

    Console &spc(long n)
    {
        rbs_print_spc(&c, n);
        return *this;
    }

    Console &end()
    {
        rbs_print_end(&c);
        return *this;
    }

    /** PRINT text: the item and the newline. */
    Console &line(const std::string &s) { return item(s).end(); }

    int locate(long row, long col) { return rbs_locate(&c, true, row, true, col, false, 0, false, 0, false, 0); }

    int color(long fg, long bg) { return rbs_color(&c, true, fg, true, bg, false, 0); }

    int key(long n, const std::string &s)
    { return rbs_key_set(&c, n, reinterpret_cast<const uint8_t *>(s.data()), s.size()); }

    /** SCREEN(row, col) or SCREEN(row, col, 1), -1 for an error. */
    int scr(int row, int col, bool attribute = false) const
    {
        int v;
        return rbs_screen_fn(&c, row, col, attribute, 1, &v) ? -1 : v;
    }

    /** A row as the measuring programs wrote it: "", or "r:text" and, when an attribute is not 7, "Ar:runs". */
    std::string row(int r) const
    {
        std::string text, runs;
        bool        plain = true;
        int         last = -1, count = 0;
        char        buf[16];
        for(int col = 1; col <= c.cols; col++)
        {
            int ch = scr(r, col), a = scr(r, col, true);
            if(ch < 32 || ch > 126)
                text += "{" + std::to_string(ch) + "}";
            else
                text += (char)ch;
            if(a != 7) plain = false;
            if(a != last && count > 0)
            {
                snprintf(buf, sizeof(buf), "%s%02Xx%d", runs.empty() ? "" : " ", last, count);
                runs += buf;
                count = 0;
            }
            last = a;
            count++;
        }
        snprintf(buf, sizeof(buf), "%s%02Xx%d", runs.empty() ? "" : " ", last, count);
        runs += buf;
        while(!text.empty() && text.back() == ' ') text.pop_back();
        std::string out;
        if(!text.empty()) out = std::to_string(r) + ":" + text;
        if(!plain) out += (out.empty() ? "" : "\n") + ("A" + std::to_string(r) + ":" + runs);
        return out;
    }

    /** The whole screen, its rows with something to show, one a line. */
    std::string dump() const
    {
        std::string out;
        for(int r = 1; r <= c.rows; r++)
        {
            std::string s = row(r);
            if(s.empty()) continue;
            if(!out.empty()) out += "\n";
            out += s;
        }
        return out;
    }

    /** The screen filled as the measuring programs filled it: "R n" on each row, after VIEW PRINT and CLS. */
    void fill(bool view_all = true)
    {
        if(view_all) rbs_view_print(&c, false, 0, 0);
        rbs_cls(&c, -1);
        for(int r = 1; r <= 25; r++)
        {
            locate(r, 1);
            item("R").item(" " + std::to_string(r) + " ");
        }
    }
};

#endif