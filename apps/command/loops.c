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
 * @file loops.c
 * @brief COMMAND.COM's FOR.
 *
 * FOR gets its line unexpanded: its set is expanded once, and its command again for each value, with the FOR variable
 * defined. FOR variables mask environment variables of the same name, and a one-letter one comes before longer names
 * that start with its letter. The set may hold text, file names with wildcards (/R searches subdirectories too), @file
 * for the lines of a file, three numbers with /L, or lines or a string to parse with /F. A GOTO, QUIT or RETURN in the
 * command ends the loop.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/select.h>

#include "command.h"

#define MAX_LOOP_VARIABLES 64
#define MAX_ELEMENTS       256
#define MAX_TOKENS         26

typedef struct
{
    char *name;
    char *value;
} loop_value;

static loop_value variables[MAX_LOOP_VARIABLES];
static int        variable_count;

const char *loop_variable(const char *name, size_t length)
{
    for(int i = variable_count - 1; i >= 0; i--)
        if(strlen(variables[i].name) == length && !dos64_strnicmp(variables[i].name, name, length))
            return variables[i].value;

    return NULL;
}

const char *loop_single(char letter)
{
    for(int i = variable_count - 1; i >= 0; i--)
        if(!variables[i].name[1] && toupper((unsigned char)variables[i].name[0]) == toupper((unsigned char)letter))
            return variables[i].value;

    return NULL;
}

static bool push(const char *name, const char *value)
{
    if(variable_count == MAX_LOOP_VARIABLES) return false;

    variables[variable_count].name  = strdup(name);
    variables[variable_count].value = strdup(value);

    if(!variables[variable_count].name || !variables[variable_count].value)
    {
        free(variables[variable_count].name);
        free(variables[variable_count].value);
        return false;
    }

    variable_count++;
    return true;
}

static void pop_to(int count)
{
    while(variable_count > count)
    {
        variable_count--;
        free(variables[variable_count].name);
        free(variables[variable_count].value);
    }
}

// ----- One FOR

typedef struct
{
    char           variable[81];
    char           command[LINE_MAX_BYTES];  ///< With %%var made %var.
    file_selection selection;
    bool           recurse;
    char           root[PATH_BYTES];  ///< /R's starting directory.
    bool           slash_splits;      ///< / separates elements, unless /D.
    bool           stop;
    unsigned       jumps;
    int            code;

    // /F
    bool         parse;
    unsigned     skip;
    char         eol;
    char         delims[32];
    shell_ranges ranges;

    struct
    {
        unsigned first, last;  ///< last 0: to the end of the line (*).
    } tokens[MAX_TOKENS];

    int token_count;
} for_state;

static bool loop_over(for_state *state)
{ return state->stop || shell.exiting || break_check() || batch_jumps() != state->jumps; }

/** Runs the command once with the variable set to @p value. */
static void iterate(for_state *state, const char *value)
{
    int depth = variable_count;

    if(!push(state->variable, value))
    {
        err_print("Too many FOR variables\n");
        state->stop = true;
        return;
    }

    state->code = run_line(state->command);
    pop_to(depth);

    if(loop_over(state)) state->stop = true;
}

/** /F: splits @p line into tokens and runs the command with them in the variables from the FOR one on. */
static void parse_line(for_state *state, const char *line)
{
    char text[LINE_MAX_BYTES];

    snprintf(text, sizeof(text), "%s", line);

    if(state->eol)
    {
        char *comment = strchr(text, state->eol);

        if(comment) *comment = '\0';
    }

    // Where each token starts and ends.
    size_t starts[256], ends[256];
    int    count = 0;

    for(size_t i = 0; text[i] && count < 256;)
    {
        while(text[i] && strchr(state->delims, text[i])) i++;

        if(!text[i]) break;

        starts[count] = i;

        while(text[i] && !strchr(state->delims, text[i])) i++;

        ends[count++] = i;
    }

    if(!count) return;

    int  depth = variable_count;
    char name[sizeof(state->variable)];

    snprintf(name, sizeof(name), "%s", state->variable);

    for(int t = 0; t < state->token_count; t++)
    {
        unsigned first = state->tokens[t].first, last = state->tokens[t].last;
        char     value[LINE_MAX_BYTES] = "";

        if(first >= 1 && (int)first <= count)
        {
            size_t from = starts[first - 1];
            size_t to   = last == 0 ? strlen(text) : ends[(int)last <= count ? last - 1 : count - 1];

            snprintf(value, sizeof(value), "%.*s", (int)(to - from), text + from);
        }

        push(name, value);

        // The next variable is the next letter.
        name[0] = (char)(name[0] + 1);
    }

    state->code = run_line(state->command);
    pop_to(depth);

    if(loop_over(state)) state->stop = true;
}

static void each_value(for_state *state, const char *value)
{
    if(state->parse)
        parse_line(state, value);
    else
        iterate(state, value);
}

/** The lines of a file, or of standard input for CON, each a value. */
static void each_line(for_state *state, const char *path)
{
    FILE *file = !dos64_stricmp(path, "CON") ? stdin : fopen(path, "r");

    if(!file)
    {
        char shown[LISTED_BYTES];

        err_print("Can't open \"%s\"\n", listed_given_path(path, shown, sizeof(shown)));
        state->code = 2;
        return;
    }

    char     line[LINE_MAX_BYTES];
    unsigned skipped = 0;

    while(!state->stop && fgets(line, sizeof(line), file))
    {
        size_t length = strcspn(line, "\r\n\x1A");

        if(line[length] == 0x1A) state->stop = true;

        line[length] = '\0';
        line_to_utf8(line, sizeof(line));

        if(state->parse && skipped < state->skip)
        {
            skipped++;
            continue;
        }

        each_value(state, line);
    }

    if(file != stdin) fclose(file);
}

typedef struct
{
    for_state *state;
    char     **names;
    size_t     count, capacity;
    bool       lines;  ///< /F: each file's lines.
} file_values;

static bool collect(void *context, const char *path, const dos64_find_data *data)
{
    file_values *values = context;
    char         short_path[PATH_BYTES];

    // LFNFOR OFF: the short name in place of the long one.
    if(!shell.lfnfor && data->short_name[0])
    {
        const char *slash  = strrchr(path, '\\');
        int         prefix = slash ? (int)(slash - path + 1) : 0;

        snprintf(short_path, sizeof(short_path), "%.*s%s", prefix, path, data->short_name);
        path = short_path;
    }

    if(values->count == values->capacity)
    {
        size_t capacity = values->capacity ? values->capacity * 2 : 64;
        char **grown    = realloc(values->names, capacity * sizeof(*grown));

        if(!grown) return false;

        values->names    = grown;
        values->capacity = capacity;
    }

    values->names[values->count] = strdup(path);

    if(values->names[values->count]) values->count++;

    return true;
}

/** File names: what @p spec matches, gathered first so that the command may change the directory. */
static void each_file(for_state *state, const char *spec)
{
    file_values values = {state, NULL, 0, 0, state->parse};
    char        path[PATH_BYTES];

    if(state->recurse && state->root[0])
    {
        size_t length = strlen(state->root);

        snprintf(path, sizeof(path), "%s%s%s", state->root, state->root[length - 1] == '\\' ? "" : "\\", spec);
        spec = path;
    }

    files_each(spec, &state->selection, collect, &values);

    for(size_t i = 0; i < values.count; i++)
    {
        if(!state->stop)
        {
            if(state->parse)
                each_line(state, values.names[i]);
            else
                iterate(state, values.names[i]);
        }

        free(values.names[i]);
    }

    free(values.names);
}

static void each_element(for_state *state, const char *element)
{
    char   unquoted[LINE_MAX_BYTES];
    size_t n = 0;

    for(const char *p = element; *p && n + 1 < sizeof(unquoted); p++)
        if(*p != '"') unquoted[n++] = *p;

    unquoted[n] = '\0';

    // @file: its lines, unless a file is named with the @.
    if(unquoted[0] == '@' && unquoted[1] && dos64_get_attributes(unquoted) < 0)
    {
        each_line(state, unquoted + 1);
        return;
    }

    if(state->parse)
    {
        // A quoted string is parsed itself; anything else names files.
        if(element[0] == '"')
            parse_line(state, unquoted);
        else
            each_file(state, unquoted);

        return;
    }

    if(shell_has_wildcards(unquoted) || state->recurse)
        each_file(state, unquoted);
    else
        iterate(state, element);
}

/** Splits the set into its elements: at blanks, commas, and / unless /D, outside quotes. */
static void each_in_set(for_state *state, const char *set)
{
    char element[LINE_MAX_BYTES];

    // /F's quoted string is one element.
    for(const char *p = set; *p && !state->stop;)
    {
        while(*p == ' ' || *p == '\t' || *p == ',' || (*p == '/' && state->slash_splits)) p++;

        if(!*p) break;

        size_t n     = 0;
        char   quote = 0;

        while(*p && (quote || !(*p == ' ' || *p == '\t' || *p == ',' || (*p == '/' && state->slash_splits))))
        {
            if(quote && *p == quote)
                quote = 0;
            else if(!quote && *p == '"')
                quote = '"';

            if(n + 1 < sizeof(element)) element[n++] = *p;

            p++;
        }

        element[n] = '\0';
        each_element(state, element);
    }
}

/** Reads /F's options: skip=n, eol=c, delims=xxx (last) and tokens=n,m-o,*. */
static bool parse_options(for_state *state, const char *options)
{
    state->token_count     = 1;
    state->tokens[0].first = 1;
    state->tokens[0].last  = 1;
    snprintf(state->delims, sizeof(state->delims), " \t");

    for(const char *p = options; *p;)
    {
        while(*p == ' ') p++;

        if(!dos64_strnicmp(p, "skip=", 5)) { state->skip = (unsigned)strtoul(p + 5, (char **)&p, 10); }
        else if(!dos64_strnicmp(p, "eol=", 4) && p[4])
        {
            state->eol = p[4];
            p += 5;
        }
        else if(!dos64_strnicmp(p, "delims=", 7))
        {
            // The delimiters go to the end of the options.
            snprintf(state->delims, sizeof(state->delims), "%s", p + 7);
            break;
        }
        else if(!dos64_strnicmp(p, "tokens=", 7))
        {
            state->token_count = 0;
            p += 7;

            while(*p && *p != ' ' && state->token_count < MAX_TOKENS)
            {
                if(*p == '*')
                {
                    // The rest of the line after the last token named.
                    unsigned after = state->token_count ? (state->tokens[state->token_count - 1].last
                                                               ? state->tokens[state->token_count - 1].last
                                                               : state->tokens[state->token_count - 1].first) +
                                                              1
                                                        : 1;

                    state->tokens[state->token_count].first = after;
                    state->tokens[state->token_count].last  = 0;
                    state->token_count++;
                    p++;
                }
                else if(isdigit((unsigned char)*p))
                {
                    unsigned first = (unsigned)strtoul(p, (char **)&p, 10), last = first;

                    if(*p == '-') last = (unsigned)strtoul(p + 1, (char **)&p, 10);

                    state->tokens[state->token_count].first = first;
                    state->tokens[state->token_count].last  = last;
                    state->token_count++;
                }
                else
                    p++;

                if(*p == ',') p++;
            }

            if(!state->token_count)
            {
                err_print("Syntax error \"%s\"\n", options);
                return false;
            }
        }
        else if(*p)
        {
            err_print("Syntax error \"%s\"\n", options);
            return false;
        }

        while(*p && *p != ' ') p++;
    }

    return true;
}

/** Copies the next blank-separated word of @p text, quotes kept, into @p out; where the text goes on. */
static const char *next_word(const char *text, char *out, size_t size)
{
    size_t n     = 0;
    bool   quote = false;

    while(*text == ' ' || *text == '\t') text++;

    while(*text && (quote || (*text != ' ' && *text != '\t')))
    {
        if(*text == '"') quote = !quote;

        if(n + 1 < size) out[n++] = *text;

        text++;
    }

    out[n] = '\0';

    return text;
}

/** Turns %%name into %name for the FOR variable, as either may be written. */
static void single_percents(const char *variable, const char *command, char *out, size_t size)
{
    size_t length = strlen(variable), n = 0;

    while(*command && n + 1 < size)
    {
        if(command[0] == '%' && command[1] == '%' && !dos64_strnicmp(command + 2, variable, length))
        {
            command++;
            continue;
        }

        out[n++] = *command++;
    }

    out[n] = '\0';
}

static int cmd_for(const char *arguments)
{
    for_state  *state = calloc(1, sizeof(for_state));
    char        word[LINE_MAX_BYTES], options[LINE_MAX_BYTES] = "";
    const char *at    = arguments;
    bool        count = false;

    if(!state) return 1;

    // Ranges come straight after FOR, and apply to the files of its set.
    for(;;)
    {
        while(*at == ' ' || *at == '\t') at++;

        if(at[0] != '/' || at[1] != '[') break;

        dos64_time  t = {0};
        size_t      used;
        shell_stamp now;

        dos64_get_time(&t);
        now = (shell_stamp){t.year, t.month, t.day, t.hour, t.minute, t.second};

        if(!shell_range_parse(at, &now, &state->ranges, &used))
        {
            err_print("Invalid range \"%.*s\"\n", (int)strcspn(at, "] \t"), at);
            free(state);
            return 1;
        }

        state->selection.ranges = &state->ranges;
        at += used;
    }

    state->slash_splits = true;
    state->jumps        = batch_jumps();

    // The switches.
    for(;;)
    {
        const char *next = next_word(at, word, sizeof(word));

        if(word[0] != '/') break;

        at = next;

        if(word[1] == '[') continue;  // Taken out with the others before.

        switch(toupper((unsigned char)word[1]))
        {
            case 'A':
            {
                switches found = {0};

                found.has_attributes = true;
                snprintf(found.attributes, sizeof(found.attributes), "%s", word + 2 + (word[2] == ':'));

                if(!selection_from_switches(&found, &state->selection)) goto fail;

                break;
            }
            case 'D':
                state->slash_splits = false;
                break;
            case 'H':
                break;
            case 'I':
                break;
            case 'L':
                count = true;
                break;
            case 'F':
                state->parse = true;

                // Its options, quoted, may follow.
                next = next_word(at, word, sizeof(word));

                if(word[0] == '"')
                {
                    snprintf(options, sizeof(options), "%.*s", (int)strlen(word) - 2, word + 1);
                    at = next;
                }
                break;
            case 'R':
                state->recurse           = true;
                state->selection.recurse = true;
                next                     = next_word(at, word, sizeof(word));

                if(word[0] && word[0] != '%')
                {
                    char root[PATH_BYTES];

                    snprintf(root, sizeof(root), "%s", word);

                    if(!expand_text(root, state->root, sizeof(state->root))) goto fail;

                    at = next;
                }
                break;
            default:
                err_print("Invalid parameter \"%s\"\n", word);
                goto fail;
        }
    }

    // %var IN (set) [DO] command
    at = next_word(at, word, sizeof(word));

    const char *name = word;

    while(*name == '%') name++;

    if(!*name || word[0] != '%' || strlen(name) >= sizeof(state->variable))
    {
        err_print("Syntax error\n");
        goto fail;
    }

    snprintf(state->variable, sizeof(state->variable), "%s", name);
    at = next_word(at, word, sizeof(word));

    while(*at == ' ' || *at == '\t') at++;

    if(dos64_stricmp(word, "IN") || *at != '(')
    {
        err_print("Syntax error\n");
        goto fail;
    }

    // The set, to its closing parenthesis.
    const char *close = at + 1;
    int         level = 1;
    char        quote = 0;

    for(; *close; close++)
    {
        if(quote)
        {
            if(*close == quote) quote = 0;
        }
        else if(*close == '"')
            quote = '"';
        else if(*close == '(')
            level++;
        else if(*close == ')' && --level == 0)
            break;
    }

    if(!*close)
    {
        err_print("Unbalanced parentheses\n");
        goto fail;
    }

    char raw_set[LINE_MAX_BYTES], set[LINE_MAX_BYTES];

    snprintf(raw_set, sizeof(raw_set), "%.*s", (int)(close - at - 1), at + 1);

    const char *command = close + 1;

    while(*command == ' ' || *command == '\t') command++;

    if(!dos64_strnicmp(command, "DO", 2) && (command[2] == ' ' || command[2] == '\t'))
        for(command += 2; *command == ' ' || *command == '\t';) command++;

    if(!*command)
    {
        err_print("Syntax error\n");
        goto fail;
    }

    single_percents(state->variable, command, state->command, sizeof(state->command));

    if(!expand_text(raw_set, set, sizeof(set))) goto fail;

    if(state->parse && !parse_options(state, options)) goto fail;

    if(count)
    {
        // /L: start, step and end.
        long long values[3] = {0, 1, 0};
        int       n         = 0;

        for(char *p = set; *p && n < 3;)
        {
            while(*p == ' ' || *p == ',' || *p == '\t') p++;

            if(!*p) break;

            values[n++] = strtoll(p, &p, 10);
        }

        if(n != 3 || !values[1])
        {
            err_print("Syntax error \"%s\"\n", set);
            goto fail;
        }

        for(long long v = values[0]; !state->stop && (values[1] > 0 ? v <= values[2] : v >= values[2]); v += values[1])
        {
            char text[32];

            snprintf(text, sizeof(text), "%lld", v);
            iterate(state, text);
        }
    }
    else
        each_in_set(state, set);

    int code = state->code;

    free(state);
    return code;

fail:
    free(state);
    return 1;
}

const builtin loop_builtins[] = {
    {"FOR", cmd_for,  true},
    { NULL,    NULL, false},
};