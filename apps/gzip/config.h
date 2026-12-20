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
 * @file config.h
 * @brief GNU gzip's configuration for DOS64.
 *
 * What configure finds on other systems, written for DOS64's SDK, as GNU make's port does: gzip's own names, and what
 * gnulib's headers and modules expect of a configure, the attributes Clang has among them. None of gnulib's
 * replacements of the system's headers are used: gzip's files are on DOS64's API, in DOS64's sections of its patch
 * (D111), and the rest is ISO C.
 */

#ifndef DOS64_GZIP_CONFIG_H
#define DOS64_GZIP_CONFIG_H

#define _GL_CONFIG_H_INCLUDED 1

#define PACKAGE           "gzip"
#define PACKAGE_BUGREPORT "bug-gzip@gnu.org"
#define PACKAGE_NAME      "gzip"
#define VERSION           "1.15"

// GUNZIP.EXE and ZCAT.EXE are copies of GZIP.EXE that tell what to do by their name, as gzip does when built so: on
// Unix they are scripts that run gzip -d and gzip -cd.
#define GNU_STANDARD 0

// gnulib's reallocarray() (lib/reallocarray.c), for its xmalloc: realloc() of n * s bytes, failing when that
// overflows. gnulib's <stdlib.h> would declare it.
#include <stddef.h>
void *reallocarray(void *ptr, size_t n, size_t s);

// The gnulib modules built, and the text domain their messages would be translated in.
#define GNULIB_XALLOC      1
#define GNULIB_XALLOC_DIE  1
#define GNULIB_TEXT_DOMAIN "gzip"

// gnulib's attributes, as Clang has them.
#define _GL_GNUC_PREREQ(major, minor) ((major) < __GNUC__ + ((minor) <= __GNUC_MINOR__))
#define _GL_INLINE_HEADER_BEGIN
#define _GL_INLINE_HEADER_END
#define _GL_INLINE           static inline
#define _GL_EXTERN_INLINE    static inline
#define _GL_ATTRIBUTE_PURE   __attribute__((__pure__))
#define _GL_ATTRIBUTE_CONST  __attribute__((__const__))
#define _GL_ATTRIBUTE_MALLOC __attribute__((__malloc__))
#define _GL_ATTRIBUTE_DEALLOC(f, i)
#define _GL_ATTRIBUTE_DEALLOC_FREE
#define _GL_ATTRIBUTE_RETURNS_NONNULL  __attribute__((__returns_nonnull__))
#define _GL_ATTRIBUTE_ALLOC_SIZE(args) __attribute__((__alloc_size__ args))
#define _GL_ATTRIBUTE_NODISCARD        [[__nodiscard__]]
#define _GL_ATTRIBUTE_FORMAT(spec)     __attribute__((__format__ spec))
#define _GL_ATTRIBUTE_MAYBE_UNUSED     [[__maybe_unused__]]
#define _GL_ATTRIBUTE_NONNULL(args)    __attribute__((__nonnull__ args))
#define _GL_ATTRIBUTE_COLD             __attribute__((__cold__))
#define _GL_ATTRIBUTE_NOTHROW
#define _GL_ATTRIBUTE_FALLTHROUGH [[__fallthrough__]]
#define _GL_UNUSED                __attribute__((__unused__))
#define _GL_ARG_NONNULL(params)   __attribute__((__nonnull__ params))
#define _GL_CMP(n1, n2)           (((n1) > (n2)) - ((n1) < (n2)))

#endif