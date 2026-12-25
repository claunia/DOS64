// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file normalize.h
 * @brief Unicode's canonical decomposition and composition of the characters DOS64's code pages hold.
 *
 * Mac OS X and macOS keep names decomposed, as HFS Plus does: every character with a canonical decomposition split
 * into its letter and combining marks, except U+2000 to U+2FFF, U+F900 to U+FAFF and U+2F800 to U+2FAFF, which stay
 * whole; DOS64's code pages give names precomposed (NFC). The tables hold the decompositions of every character of
 * DOS64's code pages, single bytes and pairs, and Hangul syllables are decomposed by Unicode's algorithm, so a name
 * DOS can write decomposes as Apple's systems spell it and composes back to the code page's characters. Characters
 * outside those tables are left as they are.
 */

#ifndef DOS64_NLS_NORMALIZE_H
#define DOS64_NLS_NORMALIZE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// The most characters one character decomposes into.
#define NLS_DECOMPOSE_MAX 4

    /**
     * The canonical decomposition of a character, as HFS Plus makes it: the character itself when it has none, or
     * when it is in one of the ranges HFS Plus leaves whole.
     * @return Characters put in @p out, from 1 to NLS_DECOMPOSE_MAX.
     */
    size_t nls_decompose(uint32_t character, uint32_t out[NLS_DECOMPOSE_MAX]);

    /** The character NFC composes @p first and @p second into, or 0 when there is none. */
    uint32_t nls_compose(uint32_t first, uint32_t second);

    /** A character's canonical combining class: 0 for letters and for marks the tables do not hold. */
    uint8_t nls_combining_class(uint32_t character);

    /**
     * Decomposes @p length bytes of UTF-8 as HFS Plus decomposes names, the combining marks put in canonical order,
     * into a terminated string.
     * @return The decomposed length, or (size_t)-1 when the text is malformed or the result does not fit in @p size
     *         bytes with its terminator.
     */
    size_t nls_utf8_decompose(const char *text, size_t length, char *out, size_t size);

    /**
     * Composes @p length bytes of UTF-8 as NFC does, the marks first put in canonical order, into a terminated string.
     * @return The composed length, or (size_t)-1 when the text is malformed or the result does not fit in @p size
     *         bytes with its terminator.
     */
    size_t nls_utf8_compose(const char *text, size_t length, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_NLS_NORMALIZE_H