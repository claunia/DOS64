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
 * @file graphics_scene.h
 * @brief What RBASIC's graphics tests share: a screen, statements as QBasic programs write them, and dumps.
 *
 * The scenes the tests draw are those of the QBasic programs in qbasic/, run on QBasic 1.1. Those programs wrote
 * each scene's rectangle with POINT, after VIEW and WINDOW without arguments, as rows of runs; the tests compare a
 * hash of the same rows. With RBG_DUMP_DIR set, the tests also write their rows there, in the programs' format, to
 * compare them with a run of the programs.
 */

#ifndef RBASIC_TESTS_GRAPHICS_SCENE_H
#define RBASIC_TESTS_GRAPHICS_SCENE_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "graphics/gfx.h"

/** A screen in a mode, freed at the end. */
struct Screen
{
    rbg_screen s;

    explicit Screen(int mode)
    {
        rbg_init(&s);
        rbg_screen_set(&s, mode, -1, -1);
    }

    ~Screen() { rbg_free(&s); }

    Screen(const Screen &)            = delete;
    Screen &operator=(const Screen &) = delete;

    rbg_screen *operator->() { return &s; }
};

inline rbg_coord At(double x, double y) { return rbg_coord{x, y, false}; }

inline rbg_coord Step(double x, double y) { return rbg_coord{x, y, true}; }

inline int Line(rbg_screen *s, double x1, double y1, double x2, double y2, long c, rbg_line_shape shape = RBG_LINE,
                long style = -1)
{
    rbg_coord from = At(x1, y1);
    return rbg_line(s, &from, At(x2, y2), c >= 0, c, shape, style != -1, style);
}

inline int LineTo(rbg_screen *s, double x2, double y2, long c, rbg_line_shape shape = RBG_LINE, long style = -1)
{ return rbg_line(s, nullptr, At(x2, y2), c >= 0, c, shape, style != -1, style); }

inline int Circle(rbg_screen *s, double x, double y, double r, long c)
{ return rbg_circle(s, At(x, y), r, true, c, false, 0, false, 0, false, 0); }

inline int Arc(rbg_screen *s, double x, double y, double r, long c, double start, double end)
{ return rbg_circle(s, At(x, y), r, true, c, true, start, true, end, false, 0); }

inline int Ellipse(rbg_screen *s, double x, double y, double r, long c, double aspect)
{ return rbg_circle(s, At(x, y), r, true, c, false, 0, false, 0, true, aspect); }

inline int Paint(rbg_screen *s, double x, double y, long c, long border = -1)
{ return rbg_paint(s, At(x, y), true, c, nullptr, 0, border >= 0, border, nullptr, 0); }

inline int PaintTile(rbg_screen *s, double x, double y, const std::string &tile, long border = -1,
                     const std::string *background = nullptr)
{
    return rbg_paint(s, At(x, y), false, 0, reinterpret_cast<const uint8_t *>(tile.data()), tile.size(), border >= 0,
                     border, background ? reinterpret_cast<const uint8_t *>(background->data()) : nullptr,
                     background ? background->size() : 0);
}

inline int Draw(rbg_screen *s, const std::string &commands, const rbg_draw_env *env = nullptr)
{ return rbg_draw(s, commands.data(), commands.size(), env); }

inline long Point(rbg_screen *s, double x, double y)
{
    long v = -2;
    rbg_point(s, x, y, &v);
    return v;
}

inline double Cursor(rbg_screen *s, long n)
{
    double v = -9999;
    rbg_point_cursor(s, n, &v);
    return v;
}

/** STR$ of a number that is not negative: a space, then its digits. */
inline std::string Str(long v) { return " " + std::to_string(v); }

/** A rectangle read back with POINT after VIEW and WINDOW without arguments, as the programs' DUMP did. */
struct Dump
{
    int               x1, y1, x2, y2;
    std::vector<long> pixels;

    /** The rows as the programs wrote them. */
    std::string Text() const
    {
        std::string out = "R " + std::to_string(x1) + " " + std::to_string(y1) + " " + std::to_string(x2) + " " +
                          std::to_string(y2) + "\n";
        size_t      w   = (size_t)(x2 - x1 + 1);
        for(size_t y = 0; y < (size_t)(y2 - y1 + 1); y++)
        {
            long c = pixels[y * w], n = 0;
            for(size_t x = 0; x < w; x++)
            {
                long p = pixels[y * w + x];
                if(p == c)
                    n++;
                else
                {
                    out += " " + std::to_string(c) + " " + std::to_string(n);
                    c = p;
                    n = 1;
                }
            }
            out += " " + std::to_string(c) + " " + std::to_string(n) + "\n";
        }
        return out;
    }

    /** FNV-1a over the rows' text, which the expected values were computed from. */
    uint64_t Hash() const
    {
        uint64_t h = 0xcbf29ce484222325ull;
        for(char ch : Text())
        {
            h ^= (uint8_t)ch;
            h *= 0x100000001b3ull;
        }
        return h;
    }
};

inline Dump TakeDump(rbg_screen *s, int x1, int y1, int x2, int y2, const char *name = nullptr)
{
    rbg_view(s, false, false, 0, 0, 0, 0, false, 0, false, 0);
    rbg_window(s, false, false, 0, 0, 0, 0);
    Dump d{x1, y1, x2, y2, {}};
    for(int y = y1; y <= y2; y++)
        for(int x = x1; x <= x2; x++) d.pixels.push_back(Point(s, x, y));
    const char *dir = std::getenv("RBG_DUMP_DIR");
    if(dir != nullptr && name != nullptr)
    {
        std::string path = std::string(dir) + "/" + name + ".txt";
        if(FILE *f = std::fopen(path.c_str(), "w"))
        {
            std::fputs(d.Text().c_str(), f);
            std::fclose(f);
        }
    }
    return d;
}

#endif