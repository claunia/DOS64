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
 * @file pcretest.c
 * @brief Runtime test of the SDK's PCRE2: its 8-bit and 32-bit libraries match, name, replace, convert and refuse as
 * its manual says; its just-in-time compiler gives the interpreter's results, keeps the registers its callers count on,
 * works on a stack of its own and gives its memory back.
 *
 * Prints "pcretest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define PCRE2_CODE_UNIT_WIDTH 0
#include <dos64.h>
#include <pcre2.h>

#define TEXT(string) ((PCRE2_SPTR8)(string))

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("pcretest: failed: %s\n", what);
    failures++;
}

/** Patterns, what they are matched with, and what the match and its first group are, or NULL. */
static const struct pattern
{
    const char *pattern;
    uint32_t    options;
    const char *subject;
    const char *match;
    const char *group;
} patterns[] = {
    {              "(\\w+)\\.EXE",                                0,"run C:\\TESTS\\ZTEST.EXE now",        "ZTEST.EXE",        "ZTEST"                                                                    },
    {             "^REM\\s+(.*)$", PCRE2_MULTILINE | PCRE2_CASELESS,                                           "@echo off\nrem  hello\n",       "rem  hello",        "hello"},
    {                       "^b$",                  PCRE2_MULTILINE,                                                       "a\r\nb\r\nc",               NULL,           NULL},
    {           "(*ANYCRLF)^(b)$",                  PCRE2_MULTILINE,                                                       "a\r\nb\r\nc",                "b",            "b"},
    {                      "a+?b",                                0,                                                             "aaaab",            "aaaab",           NULL},
    {         "(a|ab)(c|bcd)(d*)",                                0,                                                              "abcd",             "abcd",            "a"},
    {      "(?<=\\$)\\d++(?!\\.)",                                0,                                                        "$12.5 $345",              "345",           NULL},
    {"(\\((?:[^()]++|(?1))*+\\))",                                0,                                                    "f(a(b)(c(d)))e",     "(a(b)(c(d)))", "(a(b)(c(d)))"},
    {                 "(.)\\1{3}",                                0,                                                       "abcccd eeee",             "eeee",            "e"},
    {           "[^\\x00-\\x7f]+",                        PCRE2_UTF,                                           "a\xC3\xB1o \xE2\x82\xAC",         "\xC3\xB1",           NULL},
    {         "\\p{Lu}(\\p{Ll}+)",            PCRE2_UTF | PCRE2_UCP,
     "x \xC3\x91\xC3\xA1"
     "bc",           "\xC3\x91\xC3\xA1"
           "bc",       "\xC3\xA1"
       "bc"                                                                                                                                       },
    {          "STRASSE \xC3\x91",       PCRE2_UTF | PCRE2_CASELESS,                                                  "strasse \xC3\xB1", "strasse \xC3\xB1",           NULL},
    {                     "x*(z)",                                0, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxy",               NULL,           NULL},
};

/** Matches with the interpreter, or with the code just compiled. */
static int match(const struct pattern *p, int jit)
{
    int           error;
    size_t        offset;
    pcre2_code_8 *code = pcre2_compile_8(TEXT(p->pattern), PCRE2_ZERO_TERMINATED, p->options, &error, &offset, NULL);
    pcre2_match_data_8 *data;
    int                 ok = 0;

    if(!code) return 0;

    if(jit && pcre2_jit_compile_8(code, PCRE2_JIT_COMPLETE))
    {
        pcre2_code_free_8(code);
        return 0;
    }

    data = pcre2_match_data_create_from_pattern_8(code, NULL);

    int count = pcre2_match_8(code, TEXT(p->subject), strlen(p->subject), 0, jit ? 0 : PCRE2_NO_JIT, data, NULL);

    if(!p->match)
        ok = count == PCRE2_ERROR_NOMATCH;
    else if(count > 0)
    {
        const size_t *at = pcre2_get_ovector_pointer_8(data);

        ok = at[1] - at[0] == strlen(p->match) && !memcmp(p->subject + at[0], p->match, at[1] - at[0]);

        if(p->group)
            ok = ok && count > 1 && at[3] - at[2] == strlen(p->group) &&
                 !memcmp(p->subject + at[2], p->group, at[3] - at[2]);
    }

    pcre2_match_data_free_8(data);
    pcre2_code_free_8(code);
    return ok;
}

static pcre2_code_8 *compile(const char *pattern, uint32_t options)
{
    int    error;
    size_t offset;

    return pcre2_compile_8(TEXT(pattern), PCRE2_ZERO_TERMINATED, options, &error, &offset, NULL);
}

static void check_library(void)
{
    uint32_t value = 0;
    char     text[256];

    check(pcre2_config_8(PCRE2_CONFIG_VERSION, NULL) < (int)sizeof(text) &&
              pcre2_config_8(PCRE2_CONFIG_VERSION, text) > 0 && !strncmp(text, "10.50 ", 6),
          "the version");
    check(!pcre2_config_8(PCRE2_CONFIG_UNICODE, &value) && value == 1, "Unicode");
    check(!pcre2_config_8(PCRE2_CONFIG_NEWLINE, &value) && value == PCRE2_NEWLINE_LF, "the newline");
    check(!pcre2_config_8(PCRE2_CONFIG_COMPILED_WIDTHS, &value) && value == (1 | 4), "the widths");

    // An error, where it is and what it says.
    int    error;
    size_t offset;

    check(!pcre2_compile_8(TEXT("a(b"), PCRE2_ZERO_TERMINATED, 0, &error, &offset, NULL) && offset == 3 &&
              pcre2_get_error_message_8(error, (PCRE2_UCHAR8 *)text, sizeof(text)) > 0 &&
              !strcmp(text, "missing closing parenthesis"),
          "a wrong pattern");

    // Named groups, replaced.
    pcre2_code_8 *code = compile("(?<drive>[A-Z]):(?<path>\\\\\\S*)", 0);
    size_t        size = sizeof(text);

    check(code && pcre2_substring_number_from_name_8(code, TEXT("path")) == 2, "a name");
    check(code &&
              pcre2_substitute_8(code, TEXT("copy C:\\A.TXT D:\\B"), PCRE2_ZERO_TERMINATED, 0,
                                 PCRE2_SUBSTITUTE_GLOBAL | PCRE2_SUBSTITUTE_EXTENDED, NULL, NULL,
                                 TEXT("\\L${path}\\E on $drive"), PCRE2_ZERO_TERMINATED, (PCRE2_UCHAR8 *)text,
                                 &size) == 2 &&
              !strcmp(text, "copy \\a.txt on C \\b on D"),
          "replacing");
    pcre2_code_free_8(code);

    // Every match, the longest first, by the other algorithm.
    code = compile("a+|a+b", PCRE2_NO_AUTO_POSSESS);

    pcre2_match_data_8 *data = pcre2_match_data_create_8(8, NULL);
    int                 workspace[100];

    check(pcre2_dfa_match_8(code, TEXT("xaab"), 4, 0, 0, data, NULL, workspace, 100) == 3 &&
              pcre2_get_ovector_pointer_8(data)[1] == 4 && pcre2_get_ovector_pointer_8(data)[3] == 3,
          "pcre2_dfa_match()");

    // Kept and read back.
    uint8_t      *bytes = NULL;
    size_t        length;
    pcre2_code_8 *again = NULL;

    check(pcre2_serialize_encode_8((const pcre2_code_8 **)&code, 1, &bytes, &length, NULL) == 1 &&
              pcre2_serialize_decode_8(&again, 1, bytes, NULL) == 1 &&
              pcre2_match_8(again, TEXT("xaab"), 4, 0, 0, data, NULL) == 1 && pcre2_get_ovector_pointer_8(data)[1] == 3,
          "a pattern kept");
    pcre2_serialize_free_8(bytes);
    pcre2_code_free_8(again);
    pcre2_code_free_8(code);

    // DOS's wildcards.
    PCRE2_UCHAR8 *converted = NULL;

    check(!pcre2_pattern_convert_8(TEXT("*.TX?"), 5, PCRE2_CONVERT_GLOB, &converted, &length, NULL) &&
              (code = compile((const char *)converted, PCRE2_CASELESS)) &&
              pcre2_match_8(code, TEXT("readme.txt"), 10, 0, 0, data, NULL) == 1 &&
              pcre2_match_8(code, TEXT("readme.doc"), 10, 0, 0, data, NULL) == PCRE2_ERROR_NOMATCH,
          "wildcards");
    pcre2_converted_pattern_free_8(converted);
    pcre2_code_free_8(code);

    // One that would take for ever.
    pcre2_match_context_8 *context = pcre2_match_context_create_8(NULL);

    pcre2_set_match_limit_8(context, 10000);
    code = compile("(?:a+)+b", PCRE2_NO_START_OPTIMIZE);
    check(pcre2_match_8(code, TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 32, 0, 0, data, context) ==
              PCRE2_ERROR_MATCHLIMIT,
          "a match's limit");
    check(!pcre2_jit_compile_8(code, PCRE2_JIT_COMPLETE) &&
              pcre2_match_8(code, TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 32, 0, 0, data, context) ==
                  PCRE2_ERROR_MATCHLIMIT,
          "a match's limit, compiled");
    pcre2_code_free_8(code);
    pcre2_match_context_free_8(context);
    pcre2_match_data_free_8(data);
}

/** The 32-bit library takes wide strings as they are. */
static void check_wide(void)
{
    static const wchar_t subject[] = L"a\u00F1o 1994, \U0001F4BE \u20AC";
    int                  error;
    size_t               offset;
    pcre2_code_32 *code = pcre2_compile_32((PCRE2_SPTR32)L"(\\p{L}+) (\\d+), (.) \\x{20ac}", PCRE2_ZERO_TERMINATED,
                                           PCRE2_UTF | PCRE2_UCP, &error, &offset, NULL);

    _Static_assert(sizeof(wchar_t) == sizeof(PCRE2_UCHAR32), "a wchar_t has 32 bits");

    if(!code)
    {
        check(0, "a wide pattern");
        return;
    }

    pcre2_match_data_32 *data = pcre2_match_data_create_from_pattern_32(code, NULL);

    for(int jit = 0; jit < 2; jit++)
    {
        if(jit) check(!pcre2_jit_compile_32(code, PCRE2_JIT_COMPLETE), "compiling a wide pattern");

        const size_t *at = pcre2_get_ovector_pointer_32(data);

        check(pcre2_match_32(code, (PCRE2_SPTR32)subject, wcslen(subject), 0, 0, data, NULL) == 4 && at[0] == 0 &&
                  at[1] == 13 && at[3] == 3 && at[4] == 4 && at[5] == 8 && at[7] - at[6] == 1 &&
                  subject[at[6]] == L'\U0001F4BE',
              jit ? "a wide string, compiled" : "a wide string");
    }

    pcre2_match_data_free_32(data);
    pcre2_code_free_32(code);
}

/** The registers XMM6 to XMM15, and the others the calling convention keeps, over a match. */
static int registers_kept(pcre2_code_8 *code, const char *subject, size_t size, pcre2_match_data_8 *data)
{
    double   real[10];
    uint64_t whole[6];

    for(int i = 0; i < 10; i++) real[i] = i + 0.5;

    for(int i = 0; i < 6; i++) whole[i] = 0x1111111111111111ULL * (uint64_t)(i + 1);

    // With more values in use over the call than the other registers can hold, the compiler keeps these in them.
    register double   a = real[0], b = real[1], c = real[2], d = real[3], e = real[4], f = real[5], g = real[6];
    register double   h = real[7], j = real[8], k = real[9];
    register uint64_t l = whole[0], m = whole[1], n = whole[2], o = whole[3], p = whole[4], q = whole[5];

    __asm__ volatile("" : "+x"(a), "+x"(b), "+x"(c), "+x"(d), "+x"(e), "+x"(f), "+x"(g), "+x"(h), "+x"(j), "+x"(k));
    __asm__ volatile("" : "+r"(l), "+r"(m), "+r"(n), "+r"(o), "+r"(p), "+r"(q));

    int count = pcre2_jit_match_8(code, TEXT(subject), size, 0, 0, data, NULL);

    __asm__ volatile("" : "+x"(a), "+x"(b), "+x"(c), "+x"(d), "+x"(e), "+x"(f), "+x"(g), "+x"(h), "+x"(j), "+x"(k));
    __asm__ volatile("" : "+r"(l), "+r"(m), "+r"(n), "+r"(o), "+r"(p), "+r"(q));

    return count > 0 && a == 0.5 && b == 1.5 && c == 2.5 && d == 3.5 && e == 4.5 && f == 5.5 && g == 6.5 && h == 7.5 &&
           j == 8.5 && k == 9.5 && l == whole[0] && m == whole[1] && n == whole[2] && o == whole[3] && p == whole[4] &&
           q == whole[5];
}

static void check_jit(void)
{
    uint32_t value = 0;
    char     target[64];

    check(!pcre2_config_8(PCRE2_CONFIG_JIT, &value) && value == 1 &&
              pcre2_config_8(PCRE2_CONFIG_JITTARGET, target) > 0 && !strncmp(target, "x86 64bit", 9),
          "the just-in-time compiler");

    // A large text, whose end the vector instructions look for.
    enum
    {
        size = 1 << 20
    };

    char               *large = malloc(size);
    pcre2_match_data_8 *data  = pcre2_match_data_create_8(8, NULL);
    pcre2_code_8       *code  = compile("(nee)dle|[0-9]{3}", 0);

    if(!large) return check(0, "memory");

    memset(large, 'n', size);
    memcpy(large + size - 10, "needle", 6);
    check(!pcre2_jit_compile_8(code, PCRE2_JIT_COMPLETE) && registers_kept(code, large, size, data) &&
              pcre2_get_ovector_pointer_8(data)[0] == size - 10,
          "the registers over a match");
    pcre2_code_free_8(code);

    // One that needs more than the 32 KiB of the program's own stack it is given.
    memset(large, 'a', size);
    code = compile("(?:(a)|b)*+c|(?:(a)|b)*a$", 0);
    check(!pcre2_jit_compile_8(code, PCRE2_JIT_COMPLETE) &&
              pcre2_match_8(code, TEXT(large), size, 0, 0, data, NULL) == PCRE2_ERROR_JIT_STACKLIMIT,
          "the end of the stack");

    pcre2_match_context_8 *context = pcre2_match_context_create_8(NULL);
    pcre2_jit_stack_8     *stack   = pcre2_jit_stack_create_8(32 * 1024, 64 * size, NULL);

    pcre2_jit_stack_assign_8(context, NULL, stack);
    check(stack && pcre2_match_8(code, TEXT(large), size, 0, 0, data, context) > 0 &&
              pcre2_get_ovector_pointer_8(data)[1] == size,
          "a stack of its own");
    pcre2_jit_stack_free_8(stack);
    pcre2_match_context_free_8(context);
    pcre2_code_free_8(code);
    pcre2_match_data_free_8(data);
    free(large);

    // Its memory for code goes back to DOS64.
    enum
    {
        many = 500
    };

    static pcre2_code_8 *codes[many];
    int64_t              before = 0, during = 0;

    for(int round = 0; round < 5; round++)
    {
        // The first round is the C library's, whose heap stays as large as it grew.
        if(round == 1) before = dos64_query(NULL);

        for(int i = 0; i < many; i++)
        {
            codes[i] = compile("(?i)(alpha|beta|gamma)+\\s*(\\d{1,3}(?:\\.\\d+)?)", 0);

            if(!codes[i] || pcre2_jit_compile_8(codes[i], PCRE2_JIT_COMPLETE)) check(0, "compiling many");
        }

        during = dos64_query(NULL);

        for(int i = 0; i < many; i++) pcre2_code_free_8(codes[i]);

        pcre2_jit_free_unused_memory_8(NULL);
    }

    check(during < before && dos64_query(NULL) >= before, "giving its memory back");
}

int main(void)
{
    char what[256];

    for(size_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++)
        for(int jit = 0; jit < 2; jit++)
        {
            snprintf(what, sizeof(what), "%s%s", patterns[i].pattern, jit ? ", compiled" : "");
            check(match(&patterns[i], jit), what);
        }

    check_library();
    check_wide();
    check_jit();

    if(!failures) puts("pcretest: ok");

    return failures;
}