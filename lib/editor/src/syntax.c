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
 * @file syntax.c
 * @brief EDIT's syntax highlighting: reading definitions and colouring lines.
 */

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <editor/syntax.h>

#define MAX_ITEMS 16

/** A pair of a start and an end: a block comment, or a region. */
typedef struct
{
    char   *start, *end;
    uint8_t cls;
} pair;

/** Text that colours the rest of the line: a line comment, or a [Line] class. */
typedef struct
{
    char   *text;
    bool    word;      ///< Must be followed by a blank or the line's end.
    bool    at_start;  ///< Only at the start of the line, after blanks.
    uint8_t cls;
} prefix;

typedef struct
{
    char  **words;
    size_t  count, capacity;
    uint8_t cls;
} word_list;

struct ed_syntax
{
    char     *name;
    char     *files[MAX_ITEMS];
    unsigned  file_count;
    char     *first_lines[MAX_ITEMS];
    unsigned  first_line_count;
    bool      ignore_case, numbers;
    char      escape;
    char      word_characters[32];
    char      delimiters[8];
    prefix    prefixes[MAX_ITEMS];
    unsigned  prefix_count;
    pair      pairs[MAX_ITEMS];  ///< Block comments and regions: state n + 1 is inside pairs[n].
    unsigned  pair_count;
    word_list lists[2];  ///< Keywords and types.
};

static char *copy(const char *text, size_t length)
{
    char *s = malloc(length + 1);

    if(s)
    {
        memcpy(s, text, length);
        s[length] = '\0';
    }

    return s;
}

static int compare_case(const char *a, const char *b, size_t n, bool ignore)
{
    for(size_t i = 0; i < n; i++)
    {
        int x = (unsigned char)a[i], y = (unsigned char)b[i];

        if(ignore)
        {
            x = tolower(x);
            y = tolower(y);
        }

        if(x != y) return x - y;
    }

    return 0;
}

static const char *const class_names[ED_SYN_COUNT] = {"Normal", "Keyword", "Type",        "Comment",
                                                      "String", "Number",  "Preprocessor"};

static int class_of(const char *name)
{
    for(int i = 0; i < ED_SYN_COUNT; i++)
    {
        size_t n = strlen(class_names[i]);

        if(strlen(name) == n && !compare_case(name, class_names[i], n, true)) return i;
    }

    return -1;
}

/** The next blank-separated item of @p *text; false at the end. */
static bool next_item(const char **text, const char *end, const char **item, size_t *length)
{
    const char *p = *text;

    while(p < end && (*p == ' ' || *p == '\t')) p++;

    if(p >= end) return false;

    *item = p;

    while(p < end && *p != ' ' && *p != '\t') p++;

    *length = (size_t)(p - *item);
    *text   = p;
    return true;
}

static bool add_word(word_list *list, const char *word, size_t length)
{
    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 64;
        char **bigger   = realloc(list->words, capacity * sizeof(char *));

        if(!bigger) return false;

        list->words    = bigger;
        list->capacity = capacity;
    }

    char *w = copy(word, length);

    if(!w) return false;

    list->words[list->count++] = w;
    return true;
}

static bool ignore_case_flag;

static int sort_words(const void *a, const void *b)
{
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    size_t      n = strlen(x) > strlen(y) ? strlen(x) + 1 : strlen(y) + 1;

    return compare_case(x, y, n, ignore_case_flag);
}

/** Where the definition line holding @p from ends, before its line ending. */
static const char *line_end(const char *from, const char *end)
{
    while(from < end && *from != '\n' && *from != '\r') from++;

    return from;
}

static bool yes(const char *value, size_t length) { return length && (value[0] == 'Y' || value[0] == 'y'); }

/** A [Comment] Line= or a [Line] class: a trailing blank makes it a word. */
static void add_prefix(ed_syntax *s, const char *value, size_t length, uint8_t cls, bool at_start)
{
    if(!length || s->prefix_count >= MAX_ITEMS) return;

    bool word = value[length - 1] == ' ';

    while(length && value[length - 1] == ' ') length--;

    if(!length) return;

    prefix *p = &s->prefixes[s->prefix_count];

    p->text = copy(value, length);

    if(!p->text) return;

    p->word     = word;
    p->at_start = at_start;
    p->cls      = cls;
    s->prefix_count++;
}

static void add_pair(ed_syntax *s, const char *value, const char *end, uint8_t cls)
{
    const char *a, *b;
    size_t      na, nb;

    if(s->pair_count >= MAX_ITEMS || !next_item(&value, end, &a, &na) || !next_item(&value, end, &b, &nb)) return;

    pair *p  = &s->pairs[s->pair_count];
    p->start = copy(a, na);
    p->end   = copy(b, nb);
    p->cls   = cls;

    if(p->start && p->end)
        s->pair_count++;
    else
    {
        free(p->start);
        free(p->end);
    }
}

ed_syntax *ed_syntax_parse(const char *text, size_t length)
{
    ed_syntax *s = calloc(1, sizeof(ed_syntax));

    if(!s) return NULL;

    s->numbers            = true;
    s->lists[0].cls       = ED_SYN_KEYWORD;
    s->lists[1].cls       = ED_SYN_TYPE;
    s->word_characters[0] = '_';

    char        section[32] = "";
    const char *p = text, *end = text + length;

    while(p < end)
    {
        const char *line = p, *eol = p;

        while(eol < end && *eol != '\n' && *eol != '\r') eol++;

        p = eol;

        while(p < end && (*p == '\n' || *p == '\r')) p++;

        while(line < eol && (*line == ' ' || *line == '\t')) line++;
        while(eol > line && (eol[-1] == ' ' || eol[-1] == '\t')) eol--;

        // Comments only start lines: patterns may hold ';'.
        if(line == eol || *line == ';') continue;

        if(*line == '[')
        {
            const char *close = memchr(line, ']', (size_t)(eol - line));
            size_t      n     = close ? (size_t)(close - line - 1) : 0;

            if(n >= sizeof(section)) n = sizeof(section) - 1;

            memcpy(section, line + 1, n);
            section[n] = '\0';
            continue;
        }

        bool keywords = !compare_case(section, "Keywords", 9, true);
        bool types    = !compare_case(section, "Types", 6, true);

        if(keywords || types)
        {
            word_list  *list = &s->lists[types];
            const char *item;
            size_t      n;

            while(next_item(&line, eol, &item, &n)) add_word(list, item, n);

            continue;
        }

        const char *equals = memchr(line, '=', (size_t)(eol - line));

        if(!equals) continue;

        size_t      key_length = (size_t)(equals - line);
        const char *value      = equals + 1;
        size_t      n          = (size_t)(eol - value);

        while(key_length && (line[key_length - 1] == ' ' || line[key_length - 1] == '\t')) key_length--;

        // A value keeps a trailing blank only where it matters, after text; leading blanks go.
        while(n && (*value == ' ' || *value == '\t'))
        {
            value++;
            n--;
        }

        char key[32];

        if(key_length >= sizeof(key)) continue;

        memcpy(key, line, key_length);
        key[key_length] = '\0';

#define IS(k) (!compare_case(key, k, strlen(k) + 1, true))
#define IN(k) (!compare_case(section, k, strlen(k) + 1, true))

        if(IN("Syntax"))
        {
            if(IS("Name"))
            {
                free(s->name);
                s->name = copy(value, n);
            }
            else if(IS("Files") || IS("FirstLine"))
            {
                bool        files = IS("Files");
                const char *item;
                size_t      in;

                if(files)
                    while(next_item(&value, eol, &item, &in) && s->file_count < MAX_ITEMS)
                        s->files[s->file_count++] = copy(item, in);
                else if(s->first_line_count < MAX_ITEMS)
                    s->first_lines[s->first_line_count++] = copy(value, n);
            }
            else if(IS("IgnoreCase"))
                s->ignore_case = yes(value, n);
            else if(IS("Numbers"))
                s->numbers = yes(value, n);
            else if(IS("Escape"))
                s->escape = n ? value[0] : 0;
            else if(IS("WordCharacters"))
            {
                if(n >= sizeof(s->word_characters)) n = sizeof(s->word_characters) - 1;

                memcpy(s->word_characters, value, n);
                s->word_characters[n] = '\0';
            }
        }
        else if(IN("Comment"))
        {
            // The raw line keeps a trailing blank: "Line=REM " is a word.
            const char *raw_end = line_end(equals, end);

            if(IS("Line"))
                add_prefix(s, value, (size_t)(raw_end - value), ED_SYN_COMMENT, false);
            else if(IS("LineStart"))
                add_prefix(s, value, (size_t)(raw_end - value), ED_SYN_COMMENT, true);
            else if(IS("Block"))
                add_pair(s, value, eol, ED_SYN_COMMENT);
        }
        else if(IN("String"))
        {
            if(IS("Delimiters"))
            {
                size_t d = 0;

                for(size_t i = 0; i < n && d + 1 < sizeof(s->delimiters); i++)
                    if(value[i] != ' ') s->delimiters[d++] = value[i];

                s->delimiters[d] = '\0';
            }
        }
        else if(IN("Line"))
        {
            int cls = class_of(key);

            if(cls > 0)
            {
                const char *raw_end = line_end(equals, end);

                add_prefix(s, value, (size_t)(raw_end - value), (uint8_t)cls, true);
            }
        }
        else if(IN("Region"))
        {
            int cls = class_of(key);

            if(cls > 0) add_pair(s, value, eol, (uint8_t)cls);
        }

#undef IS
#undef IN
    }

    if(!s->name)
    {
        ed_syntax_free(s);
        return NULL;
    }

    ignore_case_flag = s->ignore_case;

    for(int i = 0; i < 2; i++)
        if(s->lists[i].count) qsort(s->lists[i].words, s->lists[i].count, sizeof(char *), sort_words);

    return s;
}

void ed_syntax_free(ed_syntax *syntax)
{
    if(!syntax) return;

    free(syntax->name);

    for(unsigned i = 0; i < syntax->file_count; i++) free(syntax->files[i]);
    for(unsigned i = 0; i < syntax->first_line_count; i++) free(syntax->first_lines[i]);
    for(unsigned i = 0; i < syntax->prefix_count; i++) free(syntax->prefixes[i].text);

    for(unsigned i = 0; i < syntax->pair_count; i++)
    {
        free(syntax->pairs[i].start);
        free(syntax->pairs[i].end);
    }

    for(int l = 0; l < 2; l++)
    {
        for(size_t i = 0; i < syntax->lists[l].count; i++) free(syntax->lists[l].words[i]);

        free(syntax->lists[l].words);
    }

    free(syntax);
}

const char *ed_syntax_name(const ed_syntax *syntax) { return syntax->name; }

static bool wild(const char *pattern, const char *name, const char *name_end)
{
    for(; *pattern; pattern++, name++)
    {
        if(*pattern == '*')
        {
            for(const char *rest = name;; rest++)
            {
                if(wild(pattern + 1, rest, name_end)) return true;
                if(rest >= name_end) return false;
            }
        }

        if(name >= name_end || (*pattern != '?' && tolower((unsigned char)*pattern) != tolower((unsigned char)*name)))
            return false;
    }

    return name == name_end;
}

bool ed_wildcard(const char *pattern, const char *name) { return wild(pattern, name, name + strlen(name)); }

bool ed_syntax_matches(const ed_syntax *syntax, const char *name, const char *first_line, size_t length)
{
    for(unsigned i = 0; name && i < syntax->file_count; i++)
        if(syntax->files[i] && ed_wildcard(syntax->files[i], name)) return true;

    for(unsigned i = 0; first_line && i < syntax->first_line_count; i++)
        if(syntax->first_lines[i] && wild(syntax->first_lines[i], first_line, first_line + length)) return true;

    return false;
}

// ----- Colouring

static bool is_word_char(const ed_syntax *s, unsigned char c)
{ return isalnum(c) || c >= 0x80 || (c && strchr(s->word_characters, c)); }

static bool starts(const ed_syntax *s, const char *text, size_t length, size_t at, const char *what)
{
    size_t n = strlen(what);

    return at + n <= length && !compare_case(text + at, what, n, s->ignore_case);
}

static bool in_list(const ed_syntax *s, const word_list *list, const char *word, size_t length)
{
    size_t low = 0, high = list->count;

    while(low < high)
    {
        size_t      middle = (low + high) / 2;
        const char *w      = list->words[middle];
        size_t      wn     = strlen(w);
        int         c      = compare_case(word, w, length < wn ? length : wn, s->ignore_case);

        if(!c) c = length < wn ? -1 : length > wn ? 1 : 0;
        if(!c) return true;

        if(c < 0)
            high = middle;
        else
            low = middle + 1;
    }

    return false;
}

static void fill(uint8_t *classes, size_t from, size_t to, uint8_t cls) { memset(classes + from, cls, to - from); }

unsigned ed_syntax_line(const ed_syntax *syntax, unsigned state, const char *text, size_t length, uint8_t *classes)
{
    const ed_syntax *s = syntax;
    size_t           i = 0;

    fill(classes, 0, length, ED_SYN_NORMAL);

    // Inside a block comment or a region from the line before: to its end.
    if(state && state <= s->pair_count)
    {
        const pair *p     = &s->pairs[state - 1];
        size_t      end   = length;
        bool        found = false;

        for(size_t j = 0; j < length && !found; j++)
            if(starts(s, text, length, j, p->end))
            {
                end   = j + strlen(p->end);
                found = true;
            }

        fill(classes, 0, end, p->cls);

        if(!found) return state;

        i = end;
    }

    // The first text of the line, after blanks.
    size_t first = 0;

    while(first < length && (text[first] == ' ' || text[first] == '\t')) first++;

    while(i < length)
    {
        unsigned char c = (unsigned char)text[i];

        // Comments and whole-line classes.
        bool matched = false;

        for(unsigned k = 0; k < s->prefix_count && !matched; k++)
        {
            const prefix *p = &s->prefixes[k];
            size_t        n = strlen(p->text);

            if(p->at_start && i != first) continue;
            if(!starts(s, text, length, i, p->text)) continue;
            if(p->word && i + n < length && text[i + n] != ' ' && text[i + n] != '\t') continue;

            // A comment text inside a word is no comment ("REM" in "PREMIUM").
            if(!p->at_start && i && is_word_char(s, (unsigned char)text[i - 1]) && is_word_char(s, c)) continue;

            fill(classes, i, length, p->cls);
            return 0;
        }

        // Block comments and regions.
        for(unsigned k = 0; k < s->pair_count; k++)
        {
            const pair *p = &s->pairs[k];

            if(!starts(s, text, length, i, p->start)) continue;

            size_t from = i, j = i + strlen(p->start);

            for(; j < length; j++)
                if(starts(s, text, length, j, p->end)) break;

            if(j >= length)
            {
                fill(classes, from, length, p->cls);
                return k + 1;
            }

            i = j + strlen(p->end);
            fill(classes, from, i, p->cls);
            matched = true;
            break;
        }

        if(matched) continue;

        // Strings, to their delimiter or the line's end.
        if(c && strchr(s->delimiters, c))
        {
            size_t from = i++;

            while(i < length && (unsigned char)text[i] != c)
                i += s->escape && text[i] == s->escape && i + 1 < length ? 2 : 1;

            if(i < length) i++;

            fill(classes, from, i, ED_SYN_STRING);
            continue;
        }

        // Numbers: digits, and what follows them in a word (0x1F, 1.5e3, 10h).
        if(s->numbers && isdigit(c) && (!i || !is_word_char(s, (unsigned char)text[i - 1])))
        {
            size_t from = i;

            while(i < length && (is_word_char(s, (unsigned char)text[i]) || text[i] == '.')) i++;

            fill(classes, from, i, ED_SYN_NUMBER);
            continue;
        }

        // Words: keywords and types.
        if(is_word_char(s, c))
        {
            size_t from = i;

            while(i < length && is_word_char(s, (unsigned char)text[i])) i++;

            for(int l = 0; l < 2; l++)
                if(in_list(s, &s->lists[l], text + from, i - from))
                {
                    fill(classes, from, i, s->lists[l].cls);
                    break;
                }

            continue;
        }

        i++;
    }

    return 0;
}