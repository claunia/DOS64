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
 * @file dbgexprx.cpp
 * @brief A C++ program built with debugging information, on which DEBUG's call stack and expressions are tried.
 *
 * main() measures a rectangle, a class with a base and members, whose area() calls TESTDLL.DLL's testdll_add():
 * stopped there, DEBUG shows the frames, this and its members, the class and a template's instance, and sets an
 * element of the template's array, whose sum main() prints after the call.
 */

#include <stdio.h>

extern "C" __declspec(dllimport) int testdll_add(int a, int b);

namespace shapes
{
enum class kind
{
    square,
    oblong
};

class shape
{
public:
    explicit shape(int number) : id(number) {}

    virtual ~shape() {}

    virtual int area() const = 0;

protected:
    int id;
};

class rectangle : public shape
{
public:
    rectangle(int number, int w, int h) : shape(number), width(w), height(h) {}

    int area() const override { return testdll_add(width * height, id); }

private:
    int                   width, height;
    [[maybe_unused]] kind form = kind::oblong;
};

template <typename T, int N>
struct buffer
{
    T items[N];

    T sum() const
    {
        T total = T();

        for(int i = 0; i < N; i++) total += items[i];

        return total;
    }
};
}  // namespace shapes

shapes::buffer<long, 3> numbers = {
    {10, 20, 30}
};

static __attribute__((noinline)) int measure(const shapes::shape &s) { return s.area(); }

int main()
{
    shapes::rectangle r(7, 2, 3);
    int               a = measure(r);

    printf("DBGEXPRX %d %ld\n", a, numbers.sum());
    return 0;
}