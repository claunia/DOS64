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
 * @brief GNU Wget's configuration for DOS64.
 *
 * What configure finds on other systems, written for DOS64's SDK, as GZIP's is: Wget's names, its features, built as
 * MSDOS as DJGPP's was, and what gnulib's headers and modules expect of a configure. None of gnulib's replacements of
 * the system's headers are used: Wget's files and connections are on DOS64's API, in DOS64's sections of its patch
 * (D111), and the rest is ISO C.
 */

#ifndef DOS64_WGET_CONFIG_H
#define DOS64_WGET_CONFIG_H

#define _GL_CONFIG_H_INCLUDED 1

#define PACKAGE           "wget"
#define PACKAGE_BUGREPORT "bug-wget@gnu.org"
#define PACKAGE_NAME      "wget"
#define PACKAGE_STRING    "wget 1.25.0"
#define PACKAGE_VERSION   "1.25.0"
#define VERSION           "1.25.0"
#define OS_TYPE           "dos64"

// DOS's ways, as Wget had them for DJGPP: Windows' file names, _listing, wget.ini beside WGET.EXE.
#define MSDOS 1

// Features: HTTPS and FTPS on DOS64's TLS client (tls.c), with HSTS, HTTP's digest authentication and FTP's
// one-time passwords; no IPv6, IRI, NLS, NTLM or compression.
#define HAVE_SSL      1
#define HAVE_HSTS     1
#define ENABLE_DIGEST 1
#define ENABLE_OPIE   1

// Debugging output, -d, as upstream builds have it.
#define ENABLE_DEBUG 1

// What ISO C gives.
#define HAVE_INTPTR_T 1
#define HAVE_MBTOWC   1

// gnulib's portable modules of what ISO C has not, which its replacements of <time.h>, <stdlib.h>, <string.h> and
// <stdio.h> would declare: strptime(), reallocarray() (realloc() of n * s bytes, failing when that overflows),
// memrchr(), strchrnul(), strtok_r(), and getdelim() and getline(), which read a line of any length with getc().
// ssize_t is their count or -1.
#include <stddef.h>
#include <stdio.h>
typedef ptrdiff_t ssize_t;
struct tm;
char   *strptime(const char *text, const char *format, struct tm *fields);
void   *reallocarray(void *ptr, size_t n, size_t s);
void   *memrchr(const void *s, int c, size_t n);
char   *strchrnul(const char *s, int c);
char   *strtok_r(char *s, const char *delimiters, char **save);
ssize_t getdelim(char **line, size_t *size, int delimiter, FILE *stream);
ssize_t getline(char **line, size_t *size, FILE *stream);

// gnulib's modules: which are built, their messages' text domain, and regex's settings.
#define GNULIB_DIRNAME          1
#define GNULIB_XALLOC           1
#define GNULIB_XALLOC_DIE       1
#define GNULIB_TEXT_DOMAIN      "wget"
#define _REGEX_INCLUDE_LIMITS_H 1
#define _REGEX_LARGE_OFFSETS    1

// strptime.c is C17, as its definitions are K&R's.
#if __STDC_VERSION__ < 202311L
#include <stdbool.h>
#endif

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
#define _GL_ATTRIBUTE_RETURNS_NONNULL              __attribute__((__returns_nonnull__))
#define _GL_ATTRIBUTE_ALLOC_SIZE(args)             __attribute__((__alloc_size__ args))
#define _GL_ATTRIBUTE_NODISCARD                    [[__nodiscard__]]
#define _GL_ATTRIBUTE_FORMAT(spec)                 __attribute__((__format__ spec))
#define _GL_ATTRIBUTE_FORMAT_PRINTF_STANDARD(a, b) __attribute__((__format__(__printf__, a, b)))
#define _GL_ATTRIBUTE_MAYBE_UNUSED                 [[__maybe_unused__]]
#define _GL_ATTRIBUTE_NONNULL(args)                __attribute__((__nonnull__ args))
#define _GL_ATTRIBUTE_COLD                         __attribute__((__cold__))
#define _GL_ATTRIBUTE_NOTHROW
#define _GL_ATTRIBUTE_FALLTHROUGH [[__fallthrough__]]
#define _GL_ATTRIBUTE_UNUSED      __attribute__((__unused__))
#define _GL_UNUSED                __attribute__((__unused__))
#define _GL_ARG_NONNULL(params)   __attribute__((__nonnull__ params))
#define _GL_CMP(n1, n2)           (((n1) > (n2)) - ((n1) < (n2)))
#define _GL_UNUSED_LABEL
#define _UNUSED_PARAMETER_ __attribute__((__unused__))
#define _GL_ASYNC_SAFE

#endif