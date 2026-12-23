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
 * @file demangle.cpp
 * @brief C++ names demangled for DEBUG, by LLVM's Itanium demangler (D379).
 *
 * DEBUG's one C++ file: the demangler, imported in third_party/llvm-demangle, is C++, so this gives DEBUG, which is C,
 * a C function over it.
 */

#include "demangle.h"

#include <cstdlib>
#include <cstring>
#include <new>
#include <string_view>

#include "llvm/Demangle/Demangle.h"

#ifdef DOS64_DEBUG_NO_CXX_LIBRARY

// DEBUG links without the C++ libraries: the demangler's allocator takes nothing else of them.

void *operator new(std::size_t size)
{
    void *memory = std::malloc(size ? size : 1);

    if(!memory) std::abort();

    return memory;
}

void operator delete(void *memory) noexcept { std::free(memory); }

void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }

namespace std
{
[[noreturn]] void terminate() noexcept { std::abort(); }
}  // namespace std

#endif

extern "C" char *dbg_demangle(const char *mangled)
{
    // Only symbols' names: the demangler would also take "i" for the type int.
    if(!mangled || std::strncmp(mangled, "_Z", 2)) return nullptr;

    return llvm::itaniumDemangle(std::string_view(mangled));
}