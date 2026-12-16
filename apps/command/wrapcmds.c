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
 * @file wrapcmds.c
 * @brief COMMAND.COM's EXCEPT, GLOBAL and SELECT: commands that run another command over files or directories.
 *
 * EXCEPT hides the files it is given while the command runs, as 4DOS does. GLOBAL runs the command in the current
 * directory and in each directory under it. SELECT lists files full screen for the user to mark, and runs the command
 * with each, or with all together. All three get their text unexpanded, and expand the parts they take themselves.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <dos64/dos64.h>

#include "command.h"

#define MAX_NAMES 64

// ----- Helpers

static const char *skip_blanks(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** The ) closing the ( at @p open, past quotes and nested groups; NULL when there is none. */
static const char *group_end(const char *open)
{
    int  depth = 0;
    char quote = 0;

    for(const char *p = open; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"')
            quote = '"';
        else if(*p == '(')
            depth++;
        else if(*p == ')' && --depth == 0)
            return p;
    }

    return NULL;
}

/** The first ( outside quotes and ranges in @p text, or [ too with @p brackets; NULL when there is none. */
static const char *group_start(const char *text, bool brackets)
{
    char quote = 0;

    for(const char *p = text; *p; p++)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"')
            quote = '"';
        else if(p[0] == '/' && p[1] == '[')
        {
            // A range, such as /[s0,1k].
            const char *end = strchr(p, ']');

            if(!end) return NULL;

            p = end;
        }
        else if(*p == '(' || (brackets && *p == '['))
            return p;
    }

    return NULL;
}

/**
 * Reads the switches before the file list: ranges, /I"text" and the one-letter switches in @p letters, which are set
 * in @p on. False, with an error shown, for any other switch.
 */
static bool leading_switches(const char *text, const char *letters, char *on, size_t on_size, shell_ranges *ranges,
                             bool *has_ranges, char *description, size_t description_size, bool *has_description)
{
    char rest[LINE_MAX_BYTES];

    if(!ranges_strip(text, rest, sizeof(rest), ranges, has_ranges)) return false;

    size_t count = 0;

    for(const char *p = skip_blanks(rest); *p; p = skip_blanks(p))
    {
        if(*p != '/' && *p != '-')
        {
            err_print("Invalid parameter \"%s\"\n", p);
            return false;
        }

        char letter = (char)toupper((unsigned char)p[1]);

        if(letter == 'I' && description)
        {
            p += 2;

            const char *start = p, *end;

            if(*p == '"')
            {
                start = p + 1;
                end   = strchr(start, '"');

                if(!end) end = start + strlen(start);

                p = *end ? end + 1 : end;
            }
            else
                p = end = p + strcspn(p, " \t");

            snprintf(description, description_size, "%.*s", (int)(end - start), start);
            *has_description = true;
            continue;
        }

        // Switches can come together: /HQ.
        for(p++; *p && *p != ' ' && *p != '\t' && *p != '/'; p++)
        {
            letter = (char)toupper((unsigned char)*p);

            if(*p == ':' || !strchr(letters, letter))
            {
                err_print("Invalid option: /%c\n", *p);
                return false;
            }

            if(count + 1 < on_size && !strchr(on, letter))
            {
                on[count++] = letter;
                on[count]   = '\0';
            }
        }
    }

    return true;
}

/** Calls @p visit for each name in @p list, blank separated, @file meaning the names in a file, one per line. */
static bool each_listed(const char *list, bool (*visit)(void *context, const char *name), void *context)
{
    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(list, storage, sizeof(storage), argv, MAX_NAMES, true);

    for(int i = 0; i < argc; i++)
    {
        if(argv[i][0] != '@' || !argv[i][1])
        {
            if(!visit(context, argv[i])) return false;

            continue;
        }

        FILE *file = fopen(argv[i] + 1, "r");

        if(!file)
        {
            err_print("File not found \"%s\"\n", argv[i] + 1);
            return false;
        }

        char line[LINE_MAX_BYTES];
        bool going = true;

        while(going && fgets(line, sizeof(line), file))
        {
            line[strcspn(line, "\r\n")] = '\0';

            const char *name = skip_blanks(line);

            if(*name) going = visit(context, name);
        }

        fclose(file);

        if(!going) return false;
    }

    return true;
}

// ----- EXCEPT

typedef struct
{
    char     path[PATH_BYTES];
    uint32_t attributes;
} hidden_file;

typedef struct
{
    file_selection selection;
    hidden_file   *files;
    size_t         count, capacity;
} except_state;

static bool except_hide(void *context, const char *path, const dos64_find_data *data)
{
    except_state *state = context;

    // Hidden already: the command passes it over anyway, and it stays hidden.
    if(data->info.attributes & DOS64_ATTR_HIDDEN) return true;

    if(state->count == state->capacity)
    {
        size_t       capacity = state->capacity ? state->capacity * 2 : 16;
        hidden_file *files    = realloc(state->files, capacity * sizeof(*files));

        if(!files)
        {
            err_print("Not enough memory\n");
            return false;
        }

        state->files    = files;
        state->capacity = capacity;
    }

    hidden_file *file = &state->files[state->count];

    snprintf(file->path, sizeof(file->path), "%s", path);
    file->attributes = data->info.attributes & ~(uint32_t)DOS64_ATTR_DIRECTORY;

    if(dos64_set_attributes(path, file->attributes | DOS64_ATTR_HIDDEN) >= 0) state->count++;

    return true;
}

static bool except_name(void *context, const char *name)
{
    except_state *state = context;

    files_each(name, &state->selection, except_hide, state);
    return !shell.interrupted;
}

static int cmd_except(const char *arguments)
{
    except_state state = {0};
    shell_ranges ranges;
    char         description[128] = "", on[8] = "", list[LINE_MAX_BYTES], expanded[LINE_MAX_BYTES];
    bool         has_ranges = false, has_description = false;
    const char  *open = group_start(arguments, false), *close = open && *open == '(' ? group_end(open) : NULL;

    if(!close || !*skip_blanks(close + 1))
    {
        err_print("Usage: EXCEPT [/I\"text\"] (file...) command\n");
        return 1;
    }

    char head[LINE_MAX_BYTES];

    snprintf(head, sizeof(head), "%.*s", (int)(open - arguments), arguments);

    if(!leading_switches(head, "", on, sizeof(on), &ranges, &has_ranges, description, sizeof(description),
                         &has_description))
        return 1;

    snprintf(list, sizeof(list), "%.*s", (int)(close - open - 1), open + 1);

    if(!expand_text(list, expanded, sizeof(expanded))) return 1;

    state.selection.directories = true;
    state.selection.ranges      = has_ranges ? &ranges : NULL;
    state.selection.description = has_description ? description : NULL;

    int code = 1;

    if(each_listed(expanded, except_name, &state) && !shell.interrupted) code = run_line(skip_blanks(close + 1));

    // What was hidden is shown again, however the command ended.
    for(size_t i = 0; i < state.count; i++) dos64_set_attributes(state.files[i].path, state.files[i].attributes);

    free(state.files);
    return code;
}

// ----- GLOBAL

typedef struct
{
    const char *command;
    char       *on;
    int         code;
    bool        stop;
} global_state;

static bool global_on(const global_state *state, char letter) { return strchr(state->on, letter) != NULL; }

/** Runs the command in @p directory and then in the directories under it. */
static void global_in(global_state *state, const char *directory, int depth)
{
    if(state->stop || depth > 64) return;

    if(chdir(directory) != 0)
    {
        err_print("Invalid directory \"%s\"\n", directory);
        return;
    }

    char here[PATH_BYTES];

    if(!getcwd(here, sizeof(here))) snprintf(here, sizeof(here), "%s", directory);

    bool run = true;

    // With /P the prompt follows the name.
    bool ask = global_on(state, 'P');

    if(!global_on(state, 'Q')) out_print("\nGLOBAL: %s%s", here, ask ? "" : "\n");

    if(ask)
    {
        switch(prompt_choice(global_on(state, 'Q') ? here : "", "YNR"))
        {
            case 'Y':
                break;
            case 'R':
                // The rest without asking.
                memmove(strchr(state->on, 'P'), strchr(state->on, 'P') + 1, strlen(strchr(state->on, 'P')));
                break;
            case 'N':
                run = false;
                break;
            default:
                state->stop = true;
                return;
        }
    }

    if(run)
    {
        state->code = run_line(state->command);

        // Back where it was, should the command have gone elsewhere.
        chdir(here);

        if(shell.interrupted || break_check() || shell.exiting || (state->code && !global_on(state, 'I')))
        {
            state->stop = true;
            return;
        }
    }

    // The directories under it, found before any is entered.
    dos64_find_data data;
    char          **names = NULL;
    size_t          count = 0, capacity = 0;
    unsigned        mask   = DOS64_ATTR_DIRECTORY | (global_on(state, 'H') ? DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM : 0);
    int64_t         handle = dos64_find_first("*", mask, &data);

    if(handle >= 0)
    {
        do
        {
            if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, ".."))
                continue;

            if(count == capacity)
            {
                capacity      = capacity ? capacity * 2 : 16;
                char **bigger = realloc(names, capacity * sizeof(*names));

                if(!bigger) break;

                names = bigger;
            }

            names[count] = strdup(data.name);

            if(names[count]) count++;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    for(size_t i = 0; i < count; i++)
    {
        if(!state->stop)
        {
            char path[PATH_BYTES];

            snprintf(path, sizeof(path), "%s%s%s", here, here[strlen(here) - 1] == '\\' ? "" : "\\", names[i]);
            global_in(state, path, depth + 1);
        }

        free(names[i]);
    }

    free(names);
}

static int cmd_global(const char *arguments)
{
    char on[8] = "", head[LINE_MAX_BYTES], start[PATH_BYTES];

    // The switches come first; the command is what follows them.
    const char *command = skip_blanks(arguments);

    while(*command == '/') command = skip_blanks(command + strcspn(command, " \t"));

    snprintf(head, sizeof(head), "%.*s", (int)(command - arguments), arguments);

    shell_ranges ranges;
    bool         has_ranges = false;

    if(!leading_switches(head, "HIPQ", on, sizeof(on), &ranges, &has_ranges, NULL, 0, NULL)) return 1;

    if(!*command)
    {
        err_print("Usage: GLOBAL [/H /I /P /Q] command\n");
        return 1;
    }

    if(!getcwd(start, sizeof(start)))
    {
        err_print("Invalid directory\n");
        return 1;
    }

    global_state state = {command, on, 0, false};

    global_in(&state, start, 0);
    chdir(start);

    return state.code;
}

// ----- SELECT

typedef struct
{
    dos64_find_data data;
    char            path[PATH_BYTES];
    char            description[128];
    unsigned        mark;  ///< The order it was marked in, from 1; 0 when it is not.
} select_entry;

typedef struct
{
    bool           one, no_colours, upper, lower, justify, short_names;
    char           order[16];
    bool           reverse_all, ascii;
    char           time;  ///< 'w'rite, 'c'reation or 'a'ccess.
    file_selection selection;
    shell_ranges   ranges;
    char           attributes[16];
    char           description[128];
    dir_colours    colours;
    select_entry  *entries;
    size_t         count, capacity;
} select_state;

static const select_state *sorting;

static const dos64_time *select_time(const select_state *state, const dos64_find_data *data)
{ return state->time == 'c' ? &data->info.created : state->time == 'a' ? &data->info.accessed : &data->info.modified; }

static long long time_value(const dos64_time *t)
{ return (((((long long)t->year * 13 + t->month) * 32 + t->day) * 24 + t->hour) * 60 + t->minute) * 60 + t->second; }

static const char *name_extension(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && dot != name ? dot + 1 : "";
}

static int compare_selected(const void *left, const void *right)
{
    const select_entry *x = left, *y = right;

    for(const char *key = sorting->order; *key; key++)
    {
        int       order = 0;
        long long a, b;

        switch(tolower((unsigned char)*key))
        {
            case 'g':
                order = (int)((y->data.info.attributes & DOS64_ATTR_DIRECTORY) != 0) -
                        (int)((x->data.info.attributes & DOS64_ATTR_DIRECTORY) != 0);
                break;
            case 'n':
                order = compare_file_names(x->data.name, y->data.name, sorting->ascii);
                break;
            case 'e':
                order = compare_file_names(name_extension(x->data.name), name_extension(y->data.name), sorting->ascii);
                break;
            case 'i':
                order = strcasecmp(x->description, y->description);
                break;
            case 's':
                order = x->data.info.size < y->data.info.size ? -1 : x->data.info.size > y->data.info.size;
                break;
            case 'd':
                a     = time_value(select_time(sorting, &x->data));
                b     = time_value(select_time(sorting, &y->data));
                order = a < b ? -1 : a > b;
                break;
            default:
                break;
        }

        if(isupper((unsigned char)*key)) order = -order;
        if(sorting->reverse_all) order = -order;
        if(order) return order;
    }

    return 0;
}

static bool select_add(void *context, const char *path, const dos64_find_data *data)
{
    select_state *state = context;

    if(state->count == state->capacity)
    {
        size_t        capacity = state->capacity ? state->capacity * 2 : 64;
        select_entry *bigger   = realloc(state->entries, capacity * sizeof(*bigger));

        if(!bigger) return false;

        state->entries  = bigger;
        state->capacity = capacity;
    }

    select_entry *e = &state->entries[state->count++];

    e->data = *data;
    e->mark = 0;
    snprintf(e->path, sizeof(e->path), "%s", path);

    if(!description_get(path, e->description, sizeof(e->description))) e->description[0] = '\0';

    return true;
}

/** Reads SELECT's switches, after ranges, from @p text; the text after them, the command, in @p rest. */
static bool select_switches(const char *text, select_state *state, const char **rest)
{
    const char *p = skip_blanks(text);

    snprintf(state->order, sizeof(state->order), "n");
    state->time = 'w';

    while(*p == '/')
    {
        if(p[1] == '[')
        {
            // A range: only right after SELECT.
            const char *end = strchr(p, ']');
            char        range[LINE_MAX_BYTES], left[8];
            bool        found = false;

            if(!end) end = p + strlen(p) - 1;

            snprintf(range, sizeof(range), "%.*s", (int)(end - p + 1), p);

            if(!ranges_strip(range, left, sizeof(left), &state->ranges, &found)) return false;

            state->selection.ranges = &state->ranges;
            p                       = skip_blanks(end + 1);
            continue;
        }

        char letter = (char)toupper((unsigned char)p[1]);

        p += 2;

        switch(letter)
        {
            case '1':
                state->one = true;
                break;
            case 'D':
                state->no_colours = true;
                break;
            case 'E':
                state->upper = true;
                break;
            case 'L':
                state->lower = true;
                break;
            case 'J':
                state->justify = true;
                break;
            case 'X':
            case 'Z':
                state->short_names = true;
                break;
            case 'H':
                // The . and .. directories are never listed.
                break;
            case 'C':
                // Compression ratios: DOS64 has no compressed drives.
                while(toupper((unsigned char)*p) == 'H' || toupper((unsigned char)*p) == 'P') p++;
                break;
            case 'A':
            {
                if(*p == ':') p++;

                size_t n = strspn(p, "-+rhsdaRHSDA");

                snprintf(state->attributes, sizeof(state->attributes), "%.*s", (int)n, p);
                p += n;

                if(!n)
                {
                    // /A alone: every file, hidden and system ones too.
                    state->selection.hidden = true;
                    break;
                }

                if(!shell_attribute_select(state->attributes, &state->selection.attributes))
                {
                    err_print("Invalid attribute \"%s\"\n", state->attributes);
                    return false;
                }

                state->selection.selected = true;
                break;
            }
            case 'O':
            {
                size_t k     = 0;
                bool   minus = false;

                if(*p == ':') p++;

                for(; *p && *p != ' ' && *p != '\t' && *p != '/'; p++)
                {
                    char key = (char)tolower((unsigned char)*p);

                    if(key == '-')
                        minus = true;
                    else if(key == 'r')
                        state->reverse_all = true;
                    else if(key == 'a')
                        state->ascii = true;
                    else if(key == 'u')
                        k = 0, state->order[0] = 'u';
                    else if(strchr("degins", key) && k + 2 < sizeof(state->order))
                    {
                        state->order[k++] = minus ? (char)toupper((unsigned char)key) : key;
                        minus             = false;
                    }
                    else if(key != 'c')
                    {
                        err_print("Invalid option: /O:%c\n", *p);
                        return false;
                    }
                }

                if(state->order[0] == 'u')
                    state->order[0] = '\0';
                else if(k)
                    state->order[k] = '\0';

                break;
            }
            case 'T':
                if(*p == ':') p++;

                if(*p && strchr("acwACW", *p)) state->time = (char)tolower((unsigned char)*p++);

                break;
            case 'I':
            {
                const char *start = p, *end;

                if(*p == '"')
                {
                    start = p + 1;
                    end   = strchr(start, '"');

                    if(!end) end = start + strlen(start);

                    p = *end ? end + 1 : end;
                }
                else
                    p = end = p + strcspn(p, " \t/");

                snprintf(state->description, sizeof(state->description), "%.*s", (int)(end - start), start);
                state->selection.description = state->description;
                break;
            }
            default:
                err_print("Invalid option: /%c\n", p[-1]);
                return false;
        }

        p = skip_blanks(p);
    }

    *rest = p;
    return true;
}

/** The name @p e is shown with: long or short, justified, in the case asked for. */
static void select_name(const select_state *state, const select_entry *e, char *out, size_t size)
{
    const char *name = state->short_names && e->data.short_name[0] ? e->data.short_name : e->data.name;

    if(state->justify && strlen(name) <= 12 && strchr(name, '.') != name)
    {
        const char *dot    = strrchr(name, '.');
        size_t      length = dot ? (size_t)(dot - name) : strlen(name);

        snprintf(out, size, "%-8.*s %-3s", (int)length, name, dot ? dot + 1 : "");
    }
    else
        snprintf(out, size, "%s", name);

    for(char *c = out; *c; c++)
        if(state->lower)
            *c = (char)tolower((unsigned char)*c);
        else if(state->upper || shell.upper_case)
            *c = (char)toupper((unsigned char)*c);
}

static void put_text(unsigned row, unsigned column, unsigned width, const char *text, uint8_t attribute)
{
    size_t length = strlen(text);

    for(unsigned c = 0; c < width; c++) popup_put(row, column + c, c < length ? text[c] : ' ', attribute);
}

typedef struct
{
    select_state *state;
    const char   *command;
    unsigned      columns, rows;
    uint8_t       normal, bar;
    unsigned      marks;  ///< The marks given so far, which number the next.
    size_t        shift;
} select_view;

static void select_draw(select_view *v, long selected, long first)
{
    select_state      *state  = v->state;
    unsigned           marked = 0, list_rows = v->rows - 2;
    unsigned long long bytes = 0;
    char               text[LINE_MAX_BYTES], right[64];

    for(size_t i = 0; i < state->count; i++)
        if(state->entries[i].mark)
        {
            marked++;
            bytes += state->entries[i].data.info.size;
        }

    // The status bar: the command, the marked files, then the keys and the page.
    snprintf(right, sizeof(right), "  Marked: %4u files %9lluK ", marked, (bytes + 1023) / 1024);
    snprintf(text, sizeof(text), " SELECT %s", v->command);
    put_text(0, 0, v->columns - (unsigned)strlen(right), text, v->bar);
    put_text(0, v->columns - (unsigned)strlen(right), (unsigned)strlen(right), right, v->bar);

    unsigned pages = (unsigned)((state->count + list_rows - 1) / list_rows);

    snprintf(right, sizeof(right), "Page %2u of %2u ", (unsigned)(first / list_rows) + 1, pages ? pages : 1);
    put_text(1, 0, v->columns - (unsigned)strlen(right),
             state->one ? " Arrows move  Enter runs  Esc skips"
                        : " Arrows move  + Mark  - Clear  * Reverse  / None  Enter runs  Esc skips",
             v->bar);
    put_text(1, v->columns - (unsigned)strlen(right), (unsigned)strlen(right), right, v->bar);

    for(unsigned r = 0; r < list_rows; r++)
    {
        long    i         = first + (long)r;
        uint8_t attribute = v->normal;

        text[0] = '\0';

        if(i < (long)state->count)
        {
            const select_entry *e = &state->entries[i];
            const dos64_time   *t = select_time(state, &e->data);
            char                name[PATH_BYTES], size[32];
            int                 colour = dir_colour_of(&state->colours, &e->data);

            select_name(state, e, name, sizeof(name));

            if(e->data.info.attributes & DOS64_ATTR_DIRECTORY)
                snprintf(size, sizeof(size), "<DIR>");
            else
                grouped_number(e->data.info.size, size, sizeof(size));

            unsigned name_width = state->short_names || state->justify ? 12 : 32;

            char body[LINE_MAX_BYTES];

            snprintf(body, sizeof(body), "%-*.*s %12s  %02u-%02u-%04u %2u:%02u  %s", (int)name_width, (int)name_width,
                     name, size, t->month, t->day, t->year, t->hour, t->minute, e->description);

            // The mark stays in its column when the line scrolls.
            snprintf(text, sizeof(text), "%c%s", e->mark ? 0x10 : ' ',
                     body + (strlen(body) > v->shift ? v->shift : strlen(body)));

            if(colour >= 0) attribute = (uint8_t)colour;
        }

        if(i == selected) attribute = (uint8_t)(((attribute & 0x0F) << 4 | attribute >> 4) & 0x7F);

        put_text(2 + r, 0, v->columns, text, attribute);
    }
}

static void select_mark(select_view *v, select_entry *e, bool on)
{
    select_state *state = v->state;

    if(!on)
    {
        if(!e->mark) return;

        // The marks after it close up, keeping their order.
        for(size_t i = 0; i < state->count; i++)
            if(state->entries[i].mark > e->mark) state->entries[i].mark--;

        e->mark = 0;
        v->marks--;
        return;
    }

    if(e->mark) return;

    // /1: one file at a time.
    if(state->one)
        for(size_t i = 0; i < state->count; i++) select_mark(v, &state->entries[i], false);

    e->mark = ++v->marks;
}

/** Shows the list and lets the user mark files: 1 to run the command, 0 to skip this list, -1 to stop. */
static int select_list(select_view *v)
{
    select_state *state    = v->state;
    long          selected = 0, first = 0, list_rows = (long)v->rows - 2;
    char          search[33];
    size_t        typed = 0;

    for(;;)
    {
        if(selected < first) first = selected;
        if(selected >= first + list_rows) first = selected - list_rows + 1;

        select_draw(v, selected, first);

        int key = (int)(dos64_console_read(0) & 0xFF), scan = 0;

        if(!key) scan = (int)(dos64_console_read(0) & 0xFF);

        int code = key ? key : -scan;

        if(code != ' ' && code != '+' && code != '-' && code != '*' && code != '/' && code > ' ' && code < 0x7F)
        {
            // Typing finds the next name that starts with what was typed.
            if(typed + 1 < sizeof(search)) search[typed++] = (char)code;

            size_t i;

            for(i = 0; i < state->count; i++)
            {
                size_t at = ((size_t)selected + (typed == 1 ? 1 : 0) + i) % state->count;

                if(!strncasecmp(state->entries[at].data.name, search, typed))
                {
                    selected = (long)at;
                    break;
                }
            }

            if(i == state->count)
            {
                typed--;
                out_write("\a", 1);
            }

            continue;
        }

        typed = 0;

        switch(code)
        {
            case 3:
                return -1;
            case 27:
                return 0;
            case '\r':
                if(!v->marks) select_mark(v, &state->entries[selected], true);

                return 1;
            case ' ':
            case '+':
                if(state->one && !state->entries[selected].mark)
                    select_mark(v, &state->entries[selected], true);
                else if(!state->one)
                    select_mark(v, &state->entries[selected], code == '+' || !state->entries[selected].mark);

                if(selected + 1 < (long)state->count) selected++;

                break;
            case '-':
                select_mark(v, &state->entries[selected], false);

                if(selected + 1 < (long)state->count) selected++;

                break;
            case '*':
                if(state->one) break;

                for(size_t i = 0; i < state->count; i++)
                    if(!(state->entries[i].data.info.attributes & DOS64_ATTR_DIRECTORY))
                        select_mark(v, &state->entries[i], !state->entries[i].mark);

                break;
            case '/':
                for(size_t i = 0; i < state->count; i++) select_mark(v, &state->entries[i], false);

                break;
            case 'L' - 64:
            {
                // Ctrl-L: the file in LIST, then back to the list.
                char line[PATH_BYTES + 16];

                snprintf(line, sizeof(line), "list \"%s\"", state->entries[selected].path);
                run_expanded(line);
                break;
            }
            case -0x48:
                selected = selected ? selected - 1 : 0;
                break;
            case -0x50:
                selected = selected + 1 < (long)state->count ? selected + 1 : selected;
                break;
            case -0x49:
                selected = selected > list_rows ? selected - list_rows : 0;
                break;
            case -0x51:
                selected = selected + list_rows < (long)state->count ? selected + list_rows : (long)state->count - 1;
                break;
            case -0x47:
            case -0x84:
                selected = 0;
                break;
            case -0x4F:
            case -0x76:
                selected = (long)state->count - 1;
                break;
            case -0x4B:
                v->shift = v->shift >= 4 ? v->shift - 4 : 0;
                break;
            case -0x4D:
                v->shift += 4;
                break;
            default:
                break;
        }
    }
}

/** Appends @p name to @p out, in quotes when it holds blanks or characters the command line would take. */
static void append_name(char *out, size_t size, const char *name)
{
    size_t length = strlen(out);
    bool   quote  = strpbrk(name, " \t,;+=<>|&^()[]%`") != NULL;

    snprintf(out + length, size - length, "%s%s%s", quote ? "\"" : "", name, quote ? "\"" : "");
}

/** Runs @p before, the marked names in the order marked, and @p after: once for each, or once for all. */
static int select_run(select_state *state, const char *before, const char *after, bool together)
{
    size_t *order = malloc(state->count * sizeof(size_t));
    size_t  count = 0;
    int     code  = 0;

    if(!order) return 1;

    for(unsigned mark = 1; count < state->count; mark++)
    {
        size_t i;

        for(i = 0; i < state->count && state->entries[i].mark != mark; i++) {}

        if(i == state->count) break;

        order[count++] = i;
    }

    char line[LINE_MAX_BYTES];

    for(size_t n = 0; n < count && !shell.interrupted && !break_check() && !shell.exiting; n++)
    {
        if(!together || !n) snprintf(line, sizeof(line), "%s%s", before, *before ? " " : "");

        append_name(line, sizeof(line), state->entries[order[n]].path);

        if(together && n + 1 < count)
        {
            strncat(line, " ", sizeof(line) - strlen(line) - 1);
            continue;
        }

        strncat(line, after, sizeof(line) - strlen(line) - 1);
        code = run_expanded(line);
    }

    free(order);
    return code;
}

static int cmd_select(const char *arguments)
{
    select_state state = {0};
    const char  *rest;

    if(!select_switches(arguments, &state, &rest)) return 1;

    const char *open = group_start(rest, true);
    const char *close;

    if(open && *open == '(')
        close = group_end(open);
    else
        close = open ? strchr(open, ']') : NULL;

    if(!close)
    {
        err_print("Usage: SELECT [/1 /A:-rhsda /D /E /H /I\"text\" /J /L /O:-adegins /T:acw /X /Z] [command] "
                  "(files) | [files] ...\n");
        return 1;
    }

    char command[LINE_MAX_BYTES], before[LINE_MAX_BYTES], after[LINE_MAX_BYTES], list[LINE_MAX_BYTES];
    char files[LINE_MAX_BYTES];

    // The command, and the list, are expanded once: the names put in are not.
    snprintf(command, sizeof(command), "%.*s", (int)(open - rest), rest);
    size_t n = strlen(command);

    while(n && (command[n - 1] == ' ' || command[n - 1] == '\t')) command[--n] = '\0';

    snprintf(list, sizeof(list), "%.*s", (int)(close - open - 1), open + 1);

    if(!expand_text(command, before, sizeof(before)) || !expand_text(close + 1, after, sizeof(after)) ||
       !expand_text(list, files, sizeof(files)))
        return 1;

    state.selection.directories = true;
    dir_colours_read(&state.colours, state.no_colours);

    select_view view = {&state, rest};

    screen_size(&view.columns, &view.rows);

    uint16_t *saved = malloc((size_t)view.columns * view.rows * sizeof(uint16_t));
    unsigned  row, column, shape = 0;

    if(!saved)
    {
        err_print("Not enough memory\n");
        return 1;
    }

    dos64_video_get_cursor(0, &row, &column, &shape);

    for(unsigned r = 0; r < view.rows; r++)
        dos64_video_read_cells(r, 0, saved + (size_t)r * view.columns, view.columns);

    view.normal = (uint8_t)(dos64_console_attribute(-1) & 0xFF);
    view.bar    = (uint8_t)(((view.normal & 0x0F) << 4 | view.normal >> 4) & 0x7F);

    char  storage[LINE_MAX_BYTES];
    char *argv[MAX_NAMES];
    int   argc = split_arguments(files, storage, sizeof(storage), argv, MAX_NAMES, true);
    int   code = 0;

    // Each name in the list is a list of its own, Esc going on to the next.
    for(int i = 0; i < argc && !shell.interrupted; i++)
    {
        state.count = 0;
        view.marks  = 0;
        view.shift  = 0;

        files_each(argv[i], &state.selection, select_add, &state);

        if(!state.count) continue;

        sorting = &state;

        if(state.order[0]) qsort(state.entries, state.count, sizeof(select_entry), compare_selected);

        dos64_video_cursor_shape(0, 0, 1);

        int answer = select_list(&view);

        for(unsigned r = 0; r < view.rows; r++)
            dos64_video_write_cells(r, 0, saved + (size_t)r * view.columns, view.columns);

        dos64_video_set_cursor(row, column, 0);
        dos64_video_cursor_shape(shape >> 8 & 0xFF, shape & 0xFF, 0);

        if(answer < 0) break;

        if(answer > 0) code = select_run(&state, before, after, *open == '[');

        // The command may have written to the screen: what is there now comes back after the next list.
        dos64_video_get_cursor(0, &row, &column, &shape);

        for(unsigned r = 0; r < view.rows; r++)
            dos64_video_read_cells(r, 0, saved + (size_t)r * view.columns, view.columns);
    }

    free(saved);
    free(state.entries);
    return code;
}

const builtin wrap_builtins[] = {
    {"EXCEPT", cmd_except, true},
    {"GLOBAL", cmd_global, true},
    {"SELECT", cmd_select, true},
    {NULL, NULL},
};