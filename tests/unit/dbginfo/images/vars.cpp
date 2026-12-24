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
 * @file vars.cpp
 * @brief A C++ program of DEBUG's expression and stack tests: a class with a base, members, a static member and
 * methods, a scoped enumeration, a template, and variables in a namespace.
 */

namespace geo
{
int created = 0;

enum class axis : short
{
    x = 1,
    y = 2
};

struct base
{ int id; };

class point : public base
{
public:
    point(int px, int py) : x(px), y(py) { id = ++created; }

    __attribute__((noinline)) int length() const { return x + y + count; }

    static int count;
    int        x, y;
    axis       along = axis::y;
};

int point::count = 3;

template <typename T>
struct pair
{
    T first, second;

    __attribute__((noinline)) T total() const { return first + second; }
};
}  // namespace geo

geo::pair<int> numbers = {4, 5};

static __attribute__((noinline)) int use(const geo::point &p, geo::pair<int> *q) { return p.length() + q->total(); }

extern "C" void dos64_start()
{
    geo::point a(1, 2);
    int        r = use(a, &numbers);

    numbers.first = r;

    for(;;) {}
}