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
 * @file syntax.h
 * @brief EDIT's syntax highlighting, from definition files that users can add to.
 *
 * A definition (.SYN) is a text file in sections, as an INI file:
 *
 *     [Syntax]
 *     Name=C                    ; shown in EDIT
 *     Files=*.c *.h             ; the file names it is for, with wildcards
 *     FirstLine=#!*sh*          ; or the first lines, with wildcards
 *     IgnoreCase=No             ; keywords in any case
 *     Numbers=Yes               ; numbers have their colour
 *     NumberPrefixes=&          ; texts that start a number before a letter or a digit (BASIC's &H1F)
 *     Escape=\                  ; in strings, the next character is the string's
 *     WordCharacters=_          ; what words are made of besides letters and digits
 *     Suffixes=$%!#&            ; characters that may end a word or a number, one of them (BASIC's A$, 10#)
 *     [Comment]
 *     Line=//                   ; to the end of the line; may be given more than once
 *     LineStart=REM             ; the same, only as the line's first text
 *     Block={ }                 ; from the first to the second, over lines (C's is slash star, star slash)
 *     Directive=$               ; a word starting so, first in a Line or LineStart comment, is a directive
 *     [String]
 *     Delimiters=" '
 *     [Line]
 *     Preprocessor=#            ; a line starting so (after blanks) is all of that class
 *     [Region]
 *     Keyword=< >               ; from the first to the second, over lines
 *     [Label]
 *     Suffix=:                  ; a line's first word followed at once by this (and not by it twice) is a label
 *     LineNumbers=Yes           ; a number first on a line is a label
 *     After=GOTO GOSUB          ; the names and numbers after these words, apart by commas, are labels
 *     NumberAfter=THEN ELSE     ; the numbers after these words are labels
 *     [Keywords]
 *     if else while             ; words of the keyword class, any number of lines
 *     [Types]
 *     int char void
 *     [Functions]
 *     abs strlen
 *     [Operators]
 *     MOD AND <= <> + -         ; words, as keywords are, and symbols, the longest first, anywhere but in words
 *
 * A Line or LineStart comment, or a [Line] class, that ends in a blank is a word: the text must be followed by a
 * blank or the line's end. Classes are Keyword, Type, Function, Operator, Comment, String, Number, Preprocessor (or
 * Directive), Label and Name. A word in no list is a name. A word both in [Keywords] and in [Functions] is a function
 * when '(' follows it, and a keyword otherwise (BASIC's SCREEN 12 and SCREEN(1, 1)). ';' starts a comment only at
 * the start of a definition line, so that patterns may hold it.
 */

#ifndef DOS64_EDITOR_SYNTAX_H
#define DOS64_EDITOR_SYNTAX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a character is, for its colour. */
    typedef enum
    {
        ED_SYN_NORMAL,
        ED_SYN_KEYWORD,
        ED_SYN_TYPE,
        ED_SYN_COMMENT,
        ED_SYN_STRING,
        ED_SYN_NUMBER,
        ED_SYN_PREPROCESSOR,
        ED_SYN_FUNCTION,
        ED_SYN_OPERATOR,
        ED_SYN_LABEL,
        ED_SYN_NAME,
        ED_SYN_COUNT
    } ed_syn_class;

    typedef struct ed_syntax ed_syntax;

    /** Reads a definition; NULL when it has no [Syntax] Name, or without memory. */
    ed_syntax *ed_syntax_parse(const char *text, size_t length);
    void       ed_syntax_free(ed_syntax *syntax);

    const char *ed_syntax_name(const ed_syntax *syntax);

    /** Whether the definition is for a file of this name (without its directory), or whose first line is this. */
    bool ed_syntax_matches(const ed_syntax *syntax, const char *name, const char *first_line, size_t length);

    /**
     * Gives each byte of a line its class in @p classes. @p state is what the line starts in: 0, or what the line
     * before returned, when a block comment or a region goes on past its end.
     */
    unsigned ed_syntax_line(const ed_syntax *syntax, unsigned state, const char *text, size_t length, uint8_t *classes);

    /** Whether a name matches a DOS wildcard pattern, without regard to case: '*' any characters, '?' one. */
    bool ed_wildcard(const char *pattern, const char *name);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_EDITOR_SYNTAX_H