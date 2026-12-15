// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file hellocpp.cpp
 * @brief The C++ sample of the DOS64 SDK: iostreams, containers, strings, static objects and an exception.
 *
 * It throws an exception through several frames and catches it, which checks the unwinder, and ends with code 0 when
 * everything worked.
 */

#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

/** A static object: its constructor runs before main and its destructor after. */
struct Greeter
{
    std::string name = "DOS64";

    Greeter() { std::cout << "Static constructor ran\n"; }
};

Greeter greeter;

int depth(int n)
{
    if(n == 0) throw std::runtime_error("thrown five frames down");

    return depth(n - 1) + 1;
}

}  // namespace

int main()
{
    std::cout << "Hello from C++ on " << greeter.name << "!\n";

    std::vector<int> numbers{5, 3, 8, 1};
    std::sort(numbers.begin(), numbers.end());

    std::cout << "Sorted:";

    for(int n : numbers) std::cout << ' ' << n;

    std::cout << '\n';

    std::map<std::string, int> counts;

    for(const char *word : {"dos", "64", "dos"}) counts[word]++;

    std::cout << "dos appears " << counts["dos"] << " times\n";

    auto owned = std::make_unique<std::string>(std::string(3, '*'));
    std::cout << "Owned " << *owned << '\n';

    try
    {
        depth(5);
        std::cout << "No exception\n";
        return 1;
    }
    catch(const std::exception &e)
    {
        std::cout << "Caught: " << e.what() << '\n';
    }

    return 0;
}