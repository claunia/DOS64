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
 * @file exitcxx.cpp
 * @brief The C++ program of M29's exit scenario, which calls EXITDLL.DLL, built with debugging information.
 *
 * A class with a base, whose method area() is written on one line, and whose method mixed() calls area() and the DLL;
 * a loop over an array of them writes a global with what they return. DEBUG stops at area(), shows this and the call
 * stack, steps out and into the DLL and out, stops at a line when a condition holds and when the global is written.
 * Built as EXITCXX.EXE with DWARF and as EXITCXXP.EXE with a PDB file. The runtime test finds the lines it stops at by
 * the "L:" marks at their ends.
 */

#include <stdio.h>

extern "C" __declspec(dllimport) int exitdll_mix(int a, int b);

namespace figures
{
class figure
{
public:
    explicit figure(int number) : id(number) {}

    virtual ~figure() {}

    virtual int area() const = 0;

protected:
    int id;
};

class box : public figure
{
public:
    box(int number, int w, int h) : figure(number), width(w), height(h) {}

    int area() const override { return width * height; }  // L:cxx-area

    int mixed() const
    {
        int a = area();             // L:cxx-mixed
        return exitdll_mix(a, id);  // L:cxx-mix
    }

private:
    int width, height;
};
}  // namespace figures

volatile int exitcxx_total;

int main()
{
    figures::box boxes[3] = {
        {1, 2, 3},
        {2, 3, 4},
        {3, 4, 5}
    };
    int result = 0;

    for(int i = 0; i < 3; i++)  // L:cxx-loop
    {
        result += boxes[i].mixed();  // L:cxx-call
        exitcxx_total = result;      // L:cxx-total
    }

    printf("EXITCXX %d %d\n", result, exitcxx_total);
    return result == 88 ? 0 : 1;
}