// SPDX-License-Identifier: BSD-2-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the 2-clause BSD license, as NASM is; see third_party/nasm/LICENSE.
 */
/**
 * @file config.h
 * @brief NASM's configuration for DOS64.
 *
 * What NASM's configure finds on other systems, written for DOS64's SDK (D118): ISO C's headers and functions only,
 * and the compiler's builtins and attributes, which are clang's. Without POSIX's stat(), fileno(), mmap() and
 * realpath(), NASM takes its portable ways: file sizes by seeking, files read rather than mapped. Paths are DOS's.
 */

#ifndef DOS64_NASM_CONFIG_H
#define DOS64_NASM_CONFIG_H

#define PACKAGE_VERSION "3.02"

#define STDC_HEADERS                1
#define HAVE_INTTYPES_H             1
#define HAVE_STDARG_H               1
#define HAVE_STDBOOL_H              1
#define HAVE_STDINT_H               1
#define HAVE_STDIO_H                1
#define HAVE_STDLIB_H               1
#define HAVE_STDNORETURN_H          1
#define HAVE_STRING_H               1
#define HAVE_WCHAR_H                1
#define HAVE_ISCNTRL                1
#define HAVE_SNPRINTF               1
#define HAVE_VSNPRINTF              1
#define HAVE_UINTMAX_T              1
#define HAVE_UINTPTR_T              1
#define HAVE_UNSIGNED_LONG_LONG_INT 1

#define HAVE__BOOL           1
#define HAVE_FUNC_NAME       1
#define HAVE_STDC_INLINE     1
#define HAVE_TYPEOF          1
#define HAVE_VARIADIC_MACROS 1
#define WORDS_LITTLEENDIAN   1
#define typeof               __typeof__

#define HAVE___BUILTIN_BSWAP16     1
#define HAVE___BUILTIN_BSWAP32     1
#define HAVE___BUILTIN_BSWAP64     1
#define HAVE___BUILTIN_CHOOSE_EXPR 1
#define HAVE___BUILTIN_CLZ         1
#define HAVE___BUILTIN_CLZLL       1
#define HAVE___BUILTIN_CONSTANT_P  1
#define HAVE___BUILTIN_EXPECT      1
#define HAVE___BUILTIN_PREFETCH    1
#define HAVE___BUILTIN_UNREACHABLE 1

#define HAVE_FUNC_ATTRIBUTE_1_ALLOC_SIZE    1
#define HAVE_FUNC_ATTRIBUTE_2_ALLOC_SIZE    1
#define HAVE_FUNC_ATTRIBUTE_3_FORMAT        1
#define HAVE_FUNC_ATTRIBUTE_COLD            1
#define HAVE_FUNC_ATTRIBUTE_CONST           1
#define HAVE_FUNC_ATTRIBUTE_MALLOC          1
#define HAVE_FUNC_ATTRIBUTE_NORETURN        1
#define HAVE_FUNC_ATTRIBUTE_PURE            1
#define HAVE_FUNC_ATTRIBUTE_RETURNS_NONNULL 1
#define HAVE_FUNC_ATTRIBUTE_SENTINEL        1
#define HAVE_FUNC_ATTRIBUTE_UNUSED          1

/* DOS's paths: '\\', '/' and a drive's ':' separate. */
#define PATHSTYLE PATH_MSDOS

/* NASM's headers take time_t from POSIX's <sys/types.h> elsewhere. */
#include <time.h>

/* The attributes' macros, from the release, as its configure would write them. */
#include "config/unconfig.h"

#endif