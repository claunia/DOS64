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

#include "syntax.h"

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
    char **words;
    size_t count, capacity;
} word_list;

/** The lists of words a definition gives. */
enum
{
    LIST_KEYWORD,
    LIST_TYPE,
    LIST_FUNCTION,
    LIST_OPERATOR,  ///< [Operators]' words; its symbols go to LIST_SYMBOL.
    LIST_SYMBOL,
    LIST_AFTER,         ///< [Label] After: names and numbers after these are labels.
    LIST_NUMBER_AFTER,  ///< [Label] NumberAfter: numbers after these are labels.
    LIST_COUNT
};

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
    char      suffixes[16];
    char     *number_prefixes[MAX_ITEMS];
    unsigned  number_prefix_count;
    char     *directive;  ///< A word starting so, first in a line comment, is a directive.
    char     *label_suffix;
    bool      line_numbers;
    char      delimiters[8];
    prefix    prefixes[MAX_ITEMS];
    unsigned  prefix_count;
    pair      pairs[MAX_ITEMS];  ///< Block comments and regions: state n + 1 is inside pairs[n].
    unsigned  pair_count;
    word_list lists[LIST_COUNT];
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

static const char *const class_names[ED_SYN_COUNT] = {"Normal",   "Keyword", "Type",         "Comment",
                                                      "String",   "Number",  "Preprocessor", "Function",
                                                      "Operator", "Label",   "Name"};

static int class_of(const char *name)
{
    if(strlen(name) == 9 && !compare_case(name, "Directive", 9, true)) return ED_SYN_PREPROCESSOR;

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

static bool is_word_char(const ed_syntax *s, unsigned char c)
{ return isalnum(c) || c >= 0x80 || (c && strchr(s->word_characters, c)); }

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

        static const char *const word_sections[] = {"Keywords", "Types", "Functions", "Operators"};
        int                      words           = -1;

        for(int i = 0; i < 4; i++)
            if(!compare_case(section, word_sections[i], strlen(word_sections[i]) + 1, true)) words = i;

        if(words >= 0)
        {
            const char *item;
            size_t      n;

            while(next_item(&line, eol, &item, &n)) add_word(&s->lists[words], item, n);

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
            else if(IS("WordCharacters") || IS("Suffixes"))
            {
                char  *to   = IS("Suffixes") ? s->suffixes : s->word_characters;
                size_t size = IS("Suffixes") ? sizeof(s->suffixes) : sizeof(s->word_characters);

                if(n >= size) n = size - 1;

                memcpy(to, value, n);
                to[n] = '\0';
            }
            else if(IS("NumberPrefixes"))
            {
                const char *item;
                size_t      in;

                while(next_item(&value, eol, &item, &in) && s->number_prefix_count < MAX_ITEMS)
                    s->number_prefixes[s->number_prefix_count++] = copy(item, in);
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
            else if(IS("Directive") && n)
            {
                free(s->directive);
                s->directive = copy(value, n);
            }
        }
        else if(IN("Label"))
        {
            if(IS("Suffix") && n)
            {
                free(s->label_suffix);
                s->label_suffix = copy(value, n);
            }
            else if(IS("LineNumbers"))
                s->line_numbers = yes(value, n);
            else if(IS("After") || IS("NumberAfter"))
            {
                word_list  *list = &s->lists[IS("After") ? LIST_AFTER : LIST_NUMBER_AFTER];
                const char *item;
                size_t      in;

                while(next_item(&value, eol, &item, &in)) add_word(list, item, in);
            }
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

    // [Operators]' symbols are matched as text, not as words.
    word_list *operators = &s->lists[LIST_OPERATOR];
    size_t     kept      = 0;

    for(size_t i = 0; i < operators->count; i++)
    {
        char *w = operators->words[i];

        if(is_word_char(s, (unsigned char)w[0]))
            operators->words[kept++] = w;
        else
        {
            add_word(&s->lists[LIST_SYMBOL], w, strlen(w));
            free(w);
        }
    }

    operators->count = kept;
    ignore_case_flag = s->ignore_case;

    for(int i = 0; i < LIST_COUNT; i++)
        if(s->lists[i].count) qsort(s->lists[i].words, s->lists[i].count, sizeof(char *), sort_words);

    return s;
}

void ed_syntax_free(ed_syntax *syntax)
{
    if(!syntax) return;

    free(syntax->name);
    free(syntax->directive);
    free(syntax->label_suffix);

    for(unsigned i = 0; i < syntax->number_prefix_count; i++) free(syntax->number_prefixes[i]);

    for(unsigned i = 0; i < syntax->file_count; i++) free(syntax->files[i]);
    for(unsigned i = 0; i < syntax->first_line_count; i++) free(syntax->first_lines[i]);
    for(unsigned i = 0; i < syntax->prefix_count; i++) free(syntax->prefixes[i].text);

    for(unsigned i = 0; i < syntax->pair_count; i++)
    {
        free(syntax->pairs[i].start);
        free(syntax->pairs[i].end);
    }

    for(int l = 0; l < LIST_COUNT; l++)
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

/** Where the number at @p at ends, or @p at when none starts there: digits, a prefix before a letter or a digit, or a
 *  point before a digit; then what follows in a word (0x1F, 10h), a decimal exponent's sign (1.5E+3) and a suffix. */
static size_t number_end(const ed_syntax *s, const char *text, size_t length, size_t at)
{
    unsigned char c        = (unsigned char)text[at];
    size_t        j        = at;
    bool          prefixed = false;

    if(!isdigit(c))
    {
        for(unsigned k = 0; k < s->number_prefix_count && j == at; k++)
        {
            size_t n = strlen(s->number_prefixes[k]);

            if(starts(s, text, length, at, s->number_prefixes[k]) && at + n < length &&
               isalnum((unsigned char)text[at + n]))
                j = at + n;
        }

        prefixed = j > at;

        if(!prefixed && !(c == '.' && at + 1 < length && isdigit((unsigned char)text[at + 1]))) return at;
    }

    unsigned letters = 0;

    while(j < length)
    {
        unsigned char d = (unsigned char)text[j];

        if(is_word_char(s, d) || d == '.')
        {
            letters += isalpha(d) != 0;
            j++;
        }
        else if((d == '+' || d == '-') && !prefixed && letters == 1 && strchr("EeDd", text[j - 1]) && j + 1 < length &&
                isdigit((unsigned char)text[j + 1]))
            j++;
        else
            break;
    }

    if(j < length && text[j] && strchr(s->suffixes, text[j])) j++;

    return j;
}

/** The class of the word from @p from to @p to: an operator, a keyword, a type, a function, or a name. */
static uint8_t word_class(const ed_syntax *s, const char *text, size_t length, size_t from, size_t to)
{
    const char *w = text + from;
    size_t      n = to - from;

    if(in_list(s, &s->lists[LIST_OPERATOR], w, n)) return ED_SYN_OPERATOR;

    if(in_list(s, &s->lists[LIST_KEYWORD], w, n))
    {
        if(!in_list(s, &s->lists[LIST_FUNCTION], w, n)) return ED_SYN_KEYWORD;

        // Both: a function before its arguments, a statement otherwise.
        while(to < length && (text[to] == ' ' || text[to] == '\t')) to++;

        return to < length && text[to] == '(' ? ED_SYN_FUNCTION : ED_SYN_KEYWORD;
    }

    if(in_list(s, &s->lists[LIST_TYPE], w, n)) return ED_SYN_TYPE;
    if(in_list(s, &s->lists[LIST_FUNCTION], w, n)) return ED_SYN_FUNCTION;

    return ED_SYN_NAME;
}

/** Whether the label suffix is at @p at, and not twice (C++'s std::). */
static bool label_suffix_at(const ed_syntax *s, const char *text, size_t length, size_t at)
{
    size_t n = strlen(s->label_suffix);

    return starts(s, text, length, at, s->label_suffix) && !starts(s, text, length, at + n, s->label_suffix);
}

/** The length of the longest operator symbol at @p at, or 0. */
static size_t symbol_length(const ed_syntax *s, const char *text, size_t length, size_t at)
{
    const word_list *symbols = &s->lists[LIST_SYMBOL];
    size_t           best    = 0;

    for(size_t k = 0; k < symbols->count; k++)
    {
        size_t n = strlen(symbols->words[k]);

        if(n > best && starts(s, text, length, at, symbols->words[k])) best = n;
    }

    return best;
}

/** A directive first in the comment whose text starts at @p at, as BASIC's REM $STATIC. */
static void directive(const ed_syntax *s, const char *text, size_t length, size_t at, uint8_t *classes)
{
    if(!s->directive) return;

    while(at < length && (text[at] == ' ' || text[at] == '\t')) at++;

    if(!starts(s, text, length, at, s->directive)) return;

    size_t start = at + strlen(s->directive), end = start;

    while(end < length && is_word_char(s, (unsigned char)text[end])) end++;

    if(end > start) fill(classes, at, end, ED_SYN_PREPROCESSOR);
}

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

    // After a [Label] After word, names and numbers are labels (1); after a NumberAfter word, numbers alone (2).
    int label_next = 0;
    int label_list = 0;  ///< After a label there: a comma makes the next one a label too ("ON x GOTO a, b").

    while(i < length)
    {
        unsigned char c = (unsigned char)text[i];

        if(c == ' ' || c == '\t')
        {
            i++;
            continue;
        }

        int after = label_next, listed = label_list;

        label_next = label_list = 0;

        // Comments and whole-line classes.
        for(unsigned k = 0; k < s->prefix_count; k++)
        {
            const prefix *p = &s->prefixes[k];
            size_t        n = strlen(p->text);

            if(p->at_start && i != first) continue;
            if(!starts(s, text, length, i, p->text)) continue;
            if(p->word && i + n < length && text[i + n] != ' ' && text[i + n] != '\t') continue;

            // A comment text inside a word is no comment ("REM" in "PREMIUM").
            if(!p->at_start && i && is_word_char(s, (unsigned char)text[i - 1]) && is_word_char(s, c)) continue;

            fill(classes, i, length, p->cls);

            if(p->cls == ED_SYN_COMMENT) directive(s, text, length, i + n, classes);

            return 0;
        }

        // Block comments and regions.
        bool matched = false;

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

        // Numbers, which are labels first on a line with LineNumbers, and after the [Label] words.
        size_t end =
            s->numbers && (!i || !is_word_char(s, (unsigned char)text[i - 1])) ? number_end(s, text, length, i) : i;

        if(end > i)
        {
            bool label = after || (s->line_numbers && i == first);

            fill(classes, i, end, label ? ED_SYN_LABEL : ED_SYN_NUMBER);
            label_list = after;
            i          = end;
            continue;
        }

        // Words: those of the lists, labels, and names.
        if(is_word_char(s, c))
        {
            size_t from = i;

            while(i < length && is_word_char(s, (unsigned char)text[i])) i++;

            if(i < length && text[i] && strchr(s->suffixes, text[i])) i++;

            uint8_t cls = word_class(s, text, length, from, i);

            if(cls == ED_SYN_NAME && from == first && s->label_suffix && label_suffix_at(s, text, length, i))
            {
                i += strlen(s->label_suffix);
                cls = ED_SYN_LABEL;
            }
            else if(cls == ED_SYN_NAME && after == 1)
            {
                cls        = ED_SYN_LABEL;
                label_list = after;
            }
            else if(in_list(s, &s->lists[LIST_AFTER], text + from, i - from))
                label_next = 1;
            else if(in_list(s, &s->lists[LIST_NUMBER_AFTER], text + from, i - from))
                label_next = 2;

            fill(classes, from, i, cls);
            continue;
        }

        // Symbols: operators, and the commas between labels.
        size_t n = symbol_length(s, text, length, i);

        if(c == ',') label_next = listed;

        fill(classes, i, i + (n ? n : 1), n ? ED_SYN_OPERATOR : ED_SYN_NORMAL);
        i += n ? n : 1;
    }

    return 0;
}