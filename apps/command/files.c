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
 * @file files.c
 * @brief COMMAND.COM's file selection, switches and prompts, shared by the file commands.
 *
 * A file name may hold 4DOS wildcards, and may be an include list: names joined by semicolons, where those without a
 * directory take the first one's. Directories are read whole and their names matched by lib/shell, so long and short
 * names both match, as in 4DOS. The matches are gathered before they are visited, as the visit may rename or delete
 * them.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/colors.h>
#include <shell/descript.h>
#include <shell/select.h>

#include "command.h"

#define MAX_ARGUMENTS 128

// ----- Switches

static shell_stamp stamp(const dos64_time *t)
{ return (shell_stamp){t->year, t->month, t->day, t->hour, t->minute, t->second}; }

bool ranges_strip(const char *text, char *out, size_t size, shell_ranges *ranges, bool *found)
{
    dos64_time t     = {0};
    size_t     n     = 0;
    char       quote = 0;

    dos64_get_time(&t);

    shell_stamp now = stamp(&t);

    for(const char *p = text; *p;)
    {
        if(quote)
        {
            if(*p == quote) quote = 0;
        }
        else if(*p == '"')
            quote = '"';
        else if(p[0] == '/' && p[1] == '[')
        {
            size_t used;

            if(!shell_range_parse(p, &now, ranges, &used))
            {
                err_print("Invalid range \"%.*s\"\n", (int)strcspn(p, "] \t"), p);
                return false;
            }

            *found = true;
            p += used;
            continue;
        }

        if(n + 1 < size) out[n++] = *p;

        p++;
    }

    out[n] = '\0';
    return true;
}

bool ranges_match(const shell_ranges *ranges, const dos64_find_data *data)
{
    shell_range_file file = {data->name,
                             data->short_name,
                             data->info.size,
                             stamp(&data->info.modified),
                             stamp(&data->info.accessed),
                             stamp(&data->info.created)};

    return shell_range_match(ranges, &file);
}

int command_line(const char *arguments, char *storage, size_t size, char **argv, int max, switches *found)
{
    char *all[MAX_ARGUMENTS];
    char  text[LINE_MAX_BYTES];

    memset(found, 0, sizeof(*found));

    // Ranges first: they may hold blanks.
    if(!ranges_strip(arguments, text, sizeof(text), &found->ranges, &found->has_ranges)) text[0] = '\0';

    int count = split_arguments(text, storage, size, all, MAX_ARGUMENTS, true);
    int kept  = 0;

    for(int i = 0; i < count; i++)
    {
        const char *s = all[i];

        if(s[0] != '/' || !s[1])
        {
            if(kept < max) argv[kept++] = all[i];

            continue;
        }

        while(*s == '/')
        {
            s++;

            // /A: takes the attributes after it; /I takes the text after it.
            if(toupper((unsigned char)s[0]) == 'A' && s[1] == ':')
            {
                const char *end = strchr(s + 2, '/');
                size_t      n   = end ? (size_t)(end - s - 2) : strlen(s + 2);

                found->has_attributes = true;
                snprintf(found->attributes, sizeof(found->attributes), "%.*s", (int)n, s + 2);
                s += 2 + n;
                continue;
            }

            if(toupper((unsigned char)s[0]) == 'I')
            {
                found->has_description = true;
                snprintf(found->description, sizeof(found->description), "%s", s + 1);
                s += strlen(s);
                continue;
            }

            for(; *s && *s != '/'; s++)
            {
                size_t n = strlen(found->letters);

                if(n + 1 < sizeof(found->letters)) found->letters[n] = (char)toupper((unsigned char)*s);
            }
        }
    }

    return kept;
}

bool has_switch(const switches *found, char letter) { return strchr(found->letters, letter) != NULL; }

bool selection_from_switches(const switches *found, file_selection *selection)
{
    if(found->has_description) selection->description = found->description;
    if(found->has_ranges) selection->ranges = &found->ranges;

    if(!found->has_attributes) return true;

    if(!shell_attribute_select(found->attributes, &selection->attributes))
    {
        err_print("Invalid attribute \"%s\"\n", found->attributes);
        return false;
    }

    selection->selected = true;

    return true;
}

static bool description_matches(const file_selection *selection, const char *descriptions, size_t length,
                                const char *name)
{
    char description[LINE_MAX_BYTES];

    if(!descriptions || !shell_description_find(descriptions, length, name, description, sizeof(description)))
        description[0] = '\0';

    return shell_wildcard(selection->description, description);
}

// ----- Prompts

char prompt_choice(const char *question, const char *choices)
{
    out_print("%s (", question);

    for(const char *c = choices; *c; c++) out_print("%s%c", c == choices ? "" : "/", *c);

    out_print(")? ");

    for(;;)
    {
        int key = toupper((int)(dos64_console_read(0) & 0xFF));

        if(key == 0x1B || key == 0x03)
        {
            out_print("\n");
            return 0;
        }

        if(key && strchr(choices, key))
        {
            out_print("%c\n", key);
            return (char)key;
        }
    }
}

unsigned screen_rows(void)
{
    // SETDOS /R and ScreenRows say how many rows to page by.
    if(shell.rows) return shell.rows;

    dos64_video_mode mode;

    if(dos64_video_get_mode(&mode) >= 0 && mode.rows) return mode.rows;

    return 25;
}

bool pager_line(pager *p)
{
    if(!p->enabled) return true;

    if(!p->rows) p->rows = screen_rows();

    if(++p->lines < p->rows - 1) return true;

    p->lines = 0;
    out_print("Press Esc to quit or any other key to continue...");

    int key = (int)(dos64_console_read(0) & 0xFF);

    out_print("\r                                                 \r");

    return key != 0x1B && key != 0x03;
}

// ----- File selection

typedef struct
{
    char           **names;
    dos64_find_data *data;
    size_t           count;
    size_t           capacity;
} match_list;

static bool add_match(match_list *list, const dos64_find_data *data)
{
    if(list->count == list->capacity)
    {
        size_t           capacity = list->capacity ? list->capacity * 2 : 64;
        dos64_find_data *grown    = realloc(list->data, capacity * sizeof(*grown));

        if(!grown) return false;

        list->data     = grown;
        list->capacity = capacity;
    }

    list->data[list->count++] = *data;

    return true;
}

static bool selected(const file_selection *selection, const dos64_find_data *data)
{
    uint8_t attributes = data->info.attributes;

    if(selection->ranges && !ranges_match(selection->ranges, data)) return false;

    if(selection->selected) return shell_attributes_match(&selection->attributes, attributes);

    if(!selection->hidden && (attributes & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM))) return false;
    if(!selection->directories && (attributes & DOS64_ATTR_DIRECTORY)) return false;

    return true;
}

static bool is_dots(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }

/** Splits @p spec into its directory, with its last separator, and its name. */
static void split_path(const char *spec, char *directory, size_t size, const char **name)
{
    const char *slash = strrchr(spec, '\\');
    const char *other = strrchr(spec, '/');

    if(other && (!slash || other > slash)) slash = other;

    if(!slash && isalpha((unsigned char)spec[0]) && spec[1] == ':') slash = spec + 1;

    size_t length = slash ? (size_t)(slash - spec + 1) : 0;

    snprintf(directory, size, "%.*s", (int)length, spec);
    *name = spec + length;
}

/** Visits what @p pattern matches in @p directory, and then, with /S, in its subdirectories. */
/** Why the search of the first directory failed, for %_SYSERR when nothing matched. */
static int64_t search_failure;

static long each_in(const char *directory, const char *pattern, const file_selection *selection, file_visit visit,
                    void *context, bool *stop, int depth)
{
    char            search[PATH_BYTES + 4];
    dos64_find_data data;
    match_list      matches = {0}, subdirectories = {0};
    long            count = 0;
    unsigned        all   = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY | DOS64_ATTR_READ_ONLY;

    snprintf(search, sizeof(search), "%s*", directory);

    // /I matches against the directory's descriptions, read once.
    size_t descriptions_length = 0;
    char  *descriptions        = selection->description ? descriptions_load(directory, &descriptions_length) : NULL;

    int64_t handle = dos64_find_first(file_passwords(search), all, &data);

    if(handle < 0 && !depth) search_failure = handle;

    if(handle >= 0)
    {
        do
        {
            if(is_dots(data.name)) continue;

            if((shell_wildcard(pattern, data.name) ||
                (data.short_name[0] && shell_wildcard(pattern, data.short_name))) &&
               selected(selection, &data) &&
               (!selection->description ||
                description_matches(selection, descriptions, descriptions_length, data.name)))
                add_match(&matches, &data);

            if(selection->recurse && (data.info.attributes & DOS64_ATTR_DIRECTORY) &&
               (selection->hidden || selection->selected || !(data.info.attributes & DOS64_ATTR_HIDDEN)))
                add_match(&subdirectories, &data);
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    free(descriptions);

    for(size_t i = 0; i < matches.count && !*stop && !shell.interrupted; i++)
    {
        char path[PATH_BYTES];

        snprintf(path, sizeof(path), "%s%s", directory, matches.data[i].name);
        count++;

        if(!visit(context, path, &matches.data[i])) *stop = true;
    }

    for(size_t i = 0; i < subdirectories.count && !*stop && depth < 64; i++)
    {
        char path[PATH_BYTES];

        snprintf(path, sizeof(path), "%s%s\\", directory, subdirectories.data[i].name);
        count += each_in(path, pattern, selection, visit, context, stop, depth + 1);
    }

    free(matches.data);
    free(subdirectories.data);

    return count;
}

static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    if(attributes >= 0) return attributes & DOS64_ATTR_DIRECTORY;

    size_t length = strlen(path);

    return (length == 2 && path[1] == ':') || (length == 3 && path[1] == ':' && path[2] == '\\') ||
           !strcmp(path, "\\") || !strcmp(path, ".") || !strcmp(path, "..");
}

// ----- Passwords given after names (DR-DOS's, D239)

#define PASSWORD_BYTES    16
#define PASSWORDS_GIVEN   8
#define PASSWORDS_BUFFERS 4

/** The passwords a part of a file name gave: after directories' names, and after its last name. */
typedef struct
{
    int count;

    struct
    {
        char name[256];
        char password[PASSWORD_BYTES];
    } directories[PASSWORDS_GIVEN];

    char last[PASSWORD_BYTES];
    char last_after[256];  ///< The name it followed, which is a directory's when the name is listed: DIR \P;PASSWORD.
} part_passwords;

/** Those of the part files_each is visiting. */
static part_passwords visiting;

static bool separator(char c) { return c == '\\' || c == '/'; }

/** The last name of @p path, which may end in a separator: where it starts and its length. */
static const char *last_name(const char *path, size_t *length)
{
    size_t end = strlen(path), start;

    while(end && separator(path[end - 1])) end--;

    for(start = end; start && !separator(path[start - 1]) && path[start - 1] != ':'; start--) {}

    *length = end - start;
    return path + start;
}

static bool exists(const char *path) { return dos64_get_attributes(path) >= 0; }

/** Whether an entry has the last name of @p path, ';' and all, which the kernel would take for a password. */
static bool named_with_semicolon(const char *path)
{
    dos64_find_data data;
    size_t          length;
    const char     *name = last_name(path, &length);
    int64_t handle       = dos64_find_first(path, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY, &data);

    if(handle < 0) return false;

    dos64_find_close(handle);

    return (strlen(data.name) == length && !dos64_strnicmp(data.name, name, length)) ||
           (strlen(data.short_name) == length && !dos64_strnicmp(data.short_name, name, length));
}

/**
 * Takes the next part of an include list, a;b;c, out of @p *at into @p clean, and the passwords given after its names
 * into @p passwords. A ';' is DR-DOS's, a password following a name, when an entry is not named with it, the word after
 * it has no wildcards, dots or drive, and it follows a directory and comes before a backslash, or ends a name and no
 * entry has the word for a name. Otherwise it starts the next part.
 */
static bool next_part(const char **at, char *clean, size_t size, part_passwords *passwords)
{
    char        raw[PATH_BYTES];
    size_t      out = 0, kept = 0;
    const char *p = *at;

    memset(passwords, 0, sizeof(*passwords));

    if(!*p) return false;

    raw[0] = clean[0] = '\0';

    while(*p)
    {
        if(*p != ';')
        {
            if(out + 1 < sizeof(raw) && kept + 1 < size)
            {
                raw[out++]    = *p;
                clean[kept++] = *p;
                raw[out] = clean[kept] = '\0';
            }

            p++;
            continue;
        }

        size_t token = strcspn(p + 1, ";\\/");
        char   word[PASSWORD_BYTES * 4], with[PATH_BYTES];

        snprintf(word, sizeof(word), "%.*s", (int)token, p + 1);
        snprintf(with, sizeof(with), "%s;%s", raw, word);

        // A name with a ';' of its own.
        if(token && kept && named_with_semicolon(with))
        {
            snprintf(raw, sizeof(raw), "%s", with);
            snprintf(clean + kept, size - kept, ";%s", word);
            out  = strlen(raw);
            kept = strlen(clean);
            p += 1 + token;
            continue;
        }

        bool   word_only = token && token < sizeof(word) && !strpbrk(word, "*?.:");
        bool   directory = separator(p[1 + token]);
        size_t name_length;

        last_name(clean, &name_length);

        if(word_only && kept && !separator(clean[kept - 1]) && name_length)
        {
            if(directory && passwords->count < PASSWORDS_GIVEN && dos64_get_attributes(raw) >= 0 &&
               (dos64_get_attributes(raw) & DOS64_ATTR_DIRECTORY))
            {
                const char *name = last_name(clean, &name_length);

                snprintf(passwords->directories[passwords->count].name, sizeof(passwords->directories[0].name), "%.*s",
                         (int)name_length, name);
                snprintf(passwords->directories[passwords->count].password, PASSWORD_BYTES, "%s", word);
                passwords->count++;
                snprintf(raw, sizeof(raw), "%s", with);
                out = strlen(raw);
                p += 1 + token;
                continue;
            }

            // A word no entry beside the name is named.
            char        beside[PATH_BYTES];
            const char *name = last_name(raw, &name_length);

            snprintf(beside, sizeof(beside), "%.*s%s", (int)(name - raw), raw, word);

            if(!directory && !passwords->last[0] && !exists(beside))
            {
                const char *after = last_name(clean, &name_length);

                snprintf(passwords->last, PASSWORD_BYTES, "%s", word);
                snprintf(passwords->last_after, sizeof(passwords->last_after), "%.*s", (int)name_length, after);
                snprintf(raw, sizeof(raw), "%s", with);
                out = strlen(raw);
                p += 1 + token;
                continue;
            }
        }

        // The next part of the list.
        p++;
        break;
    }

    *at = p;
    return true;
}

const char *file_passwords(const char *path)
{
    static char buffers[PASSWORDS_BUFFERS][PATH_BYTES];
    static int  next;

    if(!visiting.count && !visiting.last[0]) return path;

    char  *out    = buffers[next];
    size_t length = 0;

    next   = (next + 1) % PASSWORDS_BUFFERS;
    out[0] = '\0';

    for(const char *p = path; *p;)
    {
        const char *end = p;

        while(*end && !separator(*end)) end++;

        size_t name = (size_t)(end - p);

        length += (size_t)snprintf(out + length, PATH_BYTES - length, "%.*s", (int)name, p);

        if(length >= PATH_BYTES) return path;

        // A directory's password goes after its name; the last name's after the last, and after the directory it
        // named, when the directory is listed.
        bool given = false;

        for(int i = 0; *end && name && i < visiting.count && !given; i++)
            if(strlen(visiting.directories[i].name) == name && !dos64_strnicmp(visiting.directories[i].name, p, name))
            {
                length += (size_t)snprintf(out + length, PATH_BYTES - length, ";%s", visiting.directories[i].password);
                given = true;
            }

        if(*end && name && !given && visiting.last[0] && strlen(visiting.last_after) == name &&
           !dos64_strnicmp(visiting.last_after, p, name))
            length += (size_t)snprintf(out + length, PATH_BYTES - length, ";%s", visiting.last);

        if(!*end && name && visiting.last[0])
            length += (size_t)snprintf(out + length, PATH_BYTES - length, ";%s", visiting.last);

        if(*end) length += (size_t)snprintf(out + length, PATH_BYTES - length, "%c", *end++);

        if(length >= PATH_BYTES) return path;

        p = end;
    }

    return out;
}

bool file_part(const char **at, char *part, size_t size)
{
    part_passwords passwords;

    if(!next_part(at, part, size, &passwords)) return false;

    for(int i = 0; i < passwords.count && visiting.count < PASSWORDS_GIVEN; i++)
        visiting.directories[visiting.count++] = passwords.directories[i];

    if(passwords.last[0])
    {
        snprintf(visiting.last, sizeof(visiting.last), "%s", passwords.last);
        snprintf(visiting.last_after, sizeof(visiting.last_after), "%s", passwords.last_after);
    }

    return true;
}

void file_passwords_end(void) { memset(&visiting, 0, sizeof(visiting)); }

void file_not_found(const char *name)
{
    char shown[LISTED_BYTES];

    if(!password_refused(name)) err_print("File not found \"%s\"\n", listed_given_path(name, shown, sizeof(shown)));
}

bool password_refused(const char *path)
{
    if(shell.system_error != DOS64_E_INVALID_PASSWORD) return false;

    // The name is shown without the passwords typed with it.
    char           shown[PATH_BYTES];
    part_passwords passwords;
    const char    *at = path;

    if(!next_part(&at, shown, sizeof(shown), &passwords) || *at) snprintf(shown, sizeof(shown), "%s", path);

    char listed[LISTED_BYTES];

    err_print("Invalid password \"%s\"\n", listed_given_path(shown, listed, sizeof(listed)));
    return true;
}

long files_each(const char *spec, const file_selection *selection, file_visit visit, void *context)
{
    char           first_directory[PATH_BYTES] = "";
    char           part[PATH_BYTES];
    long           count = 0;
    bool           stop  = false;
    part_passwords outer = visiting, passwords;

    search_failure = 0;

    // An include list: a;b;c, where names without a directory take the first one's, and DR-DOS's passwords after
    // names: a;password.
    for(const char *at = spec; !stop && next_part(&at, part, sizeof(part), &passwords);)
    {
        char        directory[PATH_BYTES], whole[PATH_BYTES];
        const char *name;

        if(!part[0]) continue;

        visiting = passwords;

        split_path(part, directory, sizeof(directory), &name);

        if(!directory[0] && first_directory[0])
            snprintf(directory, sizeof(directory), "%s", first_directory);
        else if(!first_directory[0])
            snprintf(first_directory, sizeof(first_directory), "%s", directory);

        snprintf(whole, sizeof(whole), "%s%s", directory, name);

        // A directory named alone means what is in it.
        if(selection->contents && !shell_has_wildcards(whole) && is_directory(file_passwords(whole)))
        {
            size_t length = strlen(whole);

            snprintf(directory, sizeof(directory), "%s%s", whole,
                     length && whole[length - 1] != '\\' && whole[length - 1] != ':' ? "\\" : "");
            name = "*";
        }

        count += each_in(directory, *name ? name : "*", selection, visit, context, &stop, 0);
    }

    visiting = outer;

    // A missing directory, or one whose password was not given, says so; otherwise nothing matched the name.
    if(!count)
        system_result(search_failure == -DOS64_E_PATH_NOT_FOUND || search_failure == -DOS64_E_INVALID_PASSWORD
                          ? search_failure
                          : -DOS64_E_FILE_NOT_FOUND);

    return count;
}

bool only_wildcards(const char *spec)
{
    const char *name = spec, *slash = strrchr(spec, '\\');

    if(slash) name = slash + 1;
    if(!slash && isalpha((unsigned char)spec[0]) && spec[1] == ':') name = spec + 2;

    return *name && strspn(name, "*?.") == strlen(name) && strpbrk(name, "*?");
}

bool names_directory(const char *spec) { return !shell_has_wildcards(spec) && is_directory(spec); }

/** @p value with thousands separators. */
const char *grouped_number(unsigned long long value, char *out, size_t size)
{
    char   digits[32];
    int    n = snprintf(digits, sizeof(digits), "%llu", value);
    size_t o = 0;

    for(int i = 0; i < n && o + 2 < size; i++)
    {
        if(i && (n - i) % 3 == 0) out[o++] = thousands_separator();

        out[o++] = digits[i];
    }

    out[o] = '\0';

    return out;
}

// ----- COLORDIR and the order of names

void dir_colours_read(dir_colours *state, bool disabled)
{
    const char *spec = env_get("COLORDIR", 8);
    char        text[LINE_MAX_BYTES];

    state->normal = -1;
    state->count  = 0;

    if(!spec || !*spec) spec = shell.color_dir;

    if(!*spec || disabled || !dos64_is_console(1)) return;

    int normal = (int)dos64_console_attribute(-1);

    snprintf(text, sizeof(text), "%s", spec);

    for(char *entry = strtok(text, ";"); entry && state->count < 32; entry = strtok(NULL, ";"))
    {
        char *colon = strchr(entry, ':');

        if(!colon) continue;

        *colon = '\0';

        // The background may be left out: the screen's is used.
        shell_colors colours;
        size_t       used;
        int          foreground;
        const char  *name = colon + 1;
        uint8_t      attribute;

        while(*name == ' ') name++;

        if(shell_parse_colors(name, &colours, &used))
            attribute = colours.attribute;
        else if(shell_parse_color(name, &foreground, &used))
            attribute = (uint8_t)((normal & 0xF0) | foreground);
        else
            continue;

        colour_entry *c = &state->entries[state->count++];

        snprintf(c->names, sizeof(c->names), "%s", entry);
        c->attribute = attribute;
    }

    if(state->count) state->normal = normal;
}

int dir_colour_of(const dir_colours *state, const dos64_find_data *data)
{
    const char *dot       = strrchr(data->name, '.');
    const char *extension = dot && dot != data->name ? dot + 1 : "";
    uint8_t     a         = data->info.attributes;

    for(int i = 0; i < state->count; i++)
    {
        char names[256];

        snprintf(names, sizeof(names), "%s", state->entries[i].names);

        for(char *name = strtok(names, " \t"); name; name = strtok(NULL, " \t"))
        {
            bool match;

            if(!dos64_stricmp(name, "DIRS"))
                match = a & DOS64_ATTR_DIRECTORY;
            else if(!dos64_stricmp(name, "RDONLY"))
                match = a & DOS64_ATTR_READ_ONLY;
            else if(!dos64_stricmp(name, "HIDDEN"))
                match = a & DOS64_ATTR_HIDDEN;
            else if(!dos64_stricmp(name, "SYSTEM"))
                match = a & DOS64_ATTR_SYSTEM;
            else if(!dos64_stricmp(name, "ARCHIVE"))
                match = a & DOS64_ATTR_ARCHIVE;
            else
                match = !(a & DOS64_ATTR_DIRECTORY) && shell_wildcard(name, extension);

            if(match) return state->entries[i].attribute;
        }
    }

    return -1;
}

int compare_file_names(const char *a, const char *b, bool ascii)
{
    while(*a && *b)
    {
        if(!ascii && isdigit((unsigned char)*a) && isdigit((unsigned char)*b))
        {
            while(*a == '0') a++;
            while(*b == '0') b++;

            size_t x = strspn(a, "0123456789"), y = strspn(b, "0123456789");

            if(x != y) return x < y ? -1 : 1;

            int digits = strncmp(a, b, x);

            if(digits) return digits;

            a += x;
            b += y;
            continue;
        }

        int x = toupper((unsigned char)*a), y = toupper((unsigned char)*b);

        if(x != y) return x - y;

        a++;
        b++;
    }

    return *a ? 1 : *b ? -1 : 0;
}

void file_order_default(file_order *order)
{
    snprintf(order->keys, sizeof(order->keys), "n");
    order->reverse_all = false;
    order->ascii       = false;
    order->time        = 'w';
}

const char *file_order_parse(const char *p, file_order *order)
{
    size_t k     = 0;
    bool   minus = false, unsorted = false;

    if(*p == ':') p++;

    for(; *p && *p != ' ' && *p != '\t' && *p != '/'; p++)
    {
        char key = (char)tolower((unsigned char)*p);

        if(key == '-')
            minus = true;
        else if(key == 'r')
            order->reverse_all = true;
        else if(key == 'a')
            order->ascii = true;
        else if(key == 'u')
            unsorted = true;
        else if(strchr("degins", key))
        {
            if(k + 1 < sizeof(order->keys)) order->keys[k++] = minus ? (char)toupper((unsigned char)key) : key;

            minus = false;
        }
        else if(key != 'c')
        {
            // c, the compression ratio, is accepted: DOS64 has no compressed drives.
            err_print("Invalid option: /O:%c\n", *p);
            return NULL;
        }
    }

    if(unsorted)
        order->keys[0] = '\0';
    else if(k)
        order->keys[k] = '\0';

    return p;
}

const dos64_time *file_order_time(const file_order *order, const dos64_find_data *data)
{ return order->time == 'c' ? &data->info.created : order->time == 'a' ? &data->info.accessed : &data->info.modified; }

static long long time_value(const dos64_time *t)
{ return (((((long long)t->year * 13 + t->month) * 32 + t->day) * 24 + t->hour) * 60 + t->minute) * 60 + t->second; }

static const char *name_extension(const char *name)
{
    const char *dot = strrchr(name, '.');

    return dot && dot != name ? dot + 1 : "";
}

int file_order_compare(const file_order *order, const dos64_find_data *a, const char *a_description,
                       const dos64_find_data *b, const char *b_description)
{
    for(const char *key = order->keys; *key; key++)
    {
        int       result = 0;
        long long x, y;

        switch(tolower((unsigned char)*key))
        {
            case 'g':
                result = (int)((b->info.attributes & DOS64_ATTR_DIRECTORY) != 0) -
                         (int)((a->info.attributes & DOS64_ATTR_DIRECTORY) != 0);
                break;
            case 'n':
                result = compare_file_names(a->name, b->name, order->ascii);
                break;
            case 'e':
                result = compare_file_names(name_extension(a->name), name_extension(b->name), order->ascii);
                break;
            case 'i':
                result = dos64_stricmp(a_description ? a_description : "", b_description ? b_description : "");
                break;
            case 's':
                result = a->info.size < b->info.size ? -1 : a->info.size > b->info.size;
                break;
            case 'd':
                x      = time_value(file_order_time(order, a));
                y      = time_value(file_order_time(order, b));
                result = x < y ? -1 : x > y;
                break;
            default:
                break;
        }

        if(isupper((unsigned char)*key)) result = -result;
        if(order->reverse_all) result = -result;
        if(result) return result;
    }

    return 0;
}

// ----- Reading text files

char *file_read_all(const char *path, size_t *length)
{
    int fd = dos64_open(path, DOS64_OPEN_READ, 0);

    if(fd < 0) return NULL;

    size_t capacity = 4096, used = 0;
    char  *data = malloc(capacity);

    while(data)
    {
        if(used == capacity)
        {
            char *bigger = realloc(data, capacity * 2);

            if(!bigger)
            {
                free(data);
                data = NULL;
                break;
            }

            data = bigger;
            capacity *= 2;
        }

        int64_t got = dos64_read(fd, data + used, capacity - used);

        if(got <= 0) break;

        used += (size_t)got;
    }

    dos64_close(fd);
    *length = used;
    return data;
}

text_line *text_lines_split(const char *data, size_t length, size_t *count)
{
    char       end      = memchr(data, '\n', length) ? '\n' : '\r';
    size_t     capacity = 64, n = 0;
    text_line *lines = malloc(capacity * sizeof(*lines));

    for(size_t at = 0; lines && at < length;)
    {
        size_t stop = at;

        while(stop < length && data[stop] != end && stop - at < TEXT_LINE_MAX) stop++;

        if(n == capacity)
        {
            text_line *bigger = realloc(lines, capacity * 2 * sizeof(*lines));

            if(!bigger) break;

            lines = bigger;
            capacity *= 2;
        }

        size_t shown = stop - at;

        // The CR of a CR LF is not part of the line.
        if(end == '\n' && shown && data[stop - 1] == '\r') shown--;

        lines[n] = (text_line){at, shown, (long)n + 1};
        n++;
        at = stop < length && data[stop] == end ? stop + 1 : stop;
    }

    *count = n;
    return lines;
}