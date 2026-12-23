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
 * @file cxx.cpp
 * @brief A C++ program for DEBUG's readers' tests: namespaces, classes with bases, methods, templates and operators.
 *
 * Built without the C++ library by make-images.sh, without exceptions or RTTI.
 */

namespace shapes
{
class shape
{
public:
    virtual ~shape() {}

    virtual int area() const = 0;

protected:
    int id = 0;
};

class rectangle : public shape
{
public:
    rectangle(int w, int h) : width(w), height(h) {}

    int area() const override { return width * height; }

    rectangle operator+(const rectangle &other) const { return rectangle(width + other.width, height); }

private:
    int width, height;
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

shapes::buffer<long, 4> numbers = {
    {1, 2, 3, 4}
};

static __attribute__((noinline)) int measure(const shapes::shape &s) { return s.area(); }

extern "C" void dos64_start()
{
    shapes::rectangle a(2, 3), b(4, 5);
    shapes::rectangle c      = a + b;
    volatile long     result = measure(c) + numbers.sum();

    (void)result;
    for(;;) {}
}

// A virtual destructor's deleting form calls operator delete; nothing deletes a shape here.
void operator delete(void *, decltype(sizeof 0)) noexcept {}

extern "C" void __cxa_pure_virtual() {}