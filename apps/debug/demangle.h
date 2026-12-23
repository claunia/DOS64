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
 * @file demangle.h
 * @brief C++ names demangled for DEBUG, by LLVM's Itanium demangler.
 */

#ifndef DOS64_DEBUG_DEMANGLE_H
#define DOS64_DEBUG_DEMANGLE_H

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * The demangled form of the Itanium C++ name @p mangled ("_ZN6shapes9rectangle4areaEv" gives
     * "shapes::rectangle::area()"), in memory the caller frees with free(); NULL when it is not a mangled name or
     * there is no memory.
     */
    char *dbg_demangle(const char *mangled);

#ifdef __cplusplus
}
#endif

#endif