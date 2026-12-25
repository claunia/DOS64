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
 * @file config.c
 * @brief The CONFIG.SYS parser: lines, menus, and which lines apply to the chosen menu item.
 *
 * Lines end with LF or CR LF, and a Ctrl-Z ends the text, as DOS editors left it. A directive's word may be followed by
 * =, by blanks, or both; MS-DOS 6's DEVICE?= and DR-DOS's ?"prompt"DEVICE= ask before the line.
 */

#include <base/string.h>

#include <nls/codepage.h>
#include "core/config.h"

#define MAX_INCLUDE_DEPTH 8
#define MAX_GOSUB_DEPTH   16
#define MAX_WALK_LINES    100000  ///< Lines a walk visits at most, for files that loop.

static const struct
{
    const char      *word;
    config_directive directive;
} directives[] = {
    {        "BREAK",       CONFIG_BREAK},
    {        "CHAIN",       CONFIG_CHAIN},
    {          "CLS",         CONFIG_CLS},
    {         "CPOS",        CONFIG_CPOS},
    {         "ECHO",        CONFIG_ECHO},
    {         "EXIT",        CONFIG_EXIT},
    {        "GOSUB",       CONFIG_GOSUB},
    {         "GOTO",        CONFIG_GOTO},
    {     "HOSTNAME",    CONFIG_HOSTNAME},
    {    "HIBUFFERS",     CONFIG_BUFFERS}, // DR-DOS's names of BUFFERSHIGH, DEVICEHIGH, DOS=HIGH and INSTALLHIGH.
    {     "HIDEVICE",      CONFIG_DEVICE},
    {        "HIDOS",         CONFIG_DOS},
    {    "HIINSTALL",     CONFIG_INSTALL},
    {          "IFS",         CONFIG_IFS},
    {       "RETURN",      CONFIG_RETURN},
    {       "SWITCH",      CONFIG_SWITCH},
    {      "TIMEOUT",     CONFIG_TIMEOUT},
    {     "TIMEZONE",          CONFIG_TZ},
    {      "BUFFERS",     CONFIG_BUFFERS},
    {          "RTC",         CONFIG_RTC},
    {  "BUFFERSHIGH",     CONFIG_BUFFERS},
    {      "COUNTRY",     CONFIG_COUNTRY},
    {       "DEVICE",      CONFIG_DEVICE},
    {   "DEVICEHIGH",      CONFIG_DEVICE},
    {          "DOS",         CONFIG_DOS},
    {        "FILES",       CONFIG_FILES},
    {    "FILESHIGH",       CONFIG_FILES},
    {      "INCLUDE",     CONFIG_INCLUDE},
    {      "INSTALL",     CONFIG_INSTALL},
    {  "INSTALLHIGH",     CONFIG_INSTALL},
    {    "LASTDRIVE",   CONFIG_LASTDRIVE},
    {"LASTDRIVEHIGH",   CONFIG_LASTDRIVE},
    {    "MENUCOLOR",   CONFIG_MENUCOLOR},
    {  "MENUDEFAULT", CONFIG_MENUDEFAULT},
    {     "MENUITEM",    CONFIG_MENUITEM},
    {        "MOUSE",       CONFIG_MOUSE},
    {    "POWERSAVE",   CONFIG_POWERSAVE},
    {      "NUMLOCK",     CONFIG_NUMLOCK},
    {          "SET",         CONFIG_SET},
    {        "SHELL",       CONFIG_SHELL},
    {       "STACKS",      CONFIG_STACKS},
    {   "STACKSHIGH",      CONFIG_STACKS},
    {      "SUBMENU",     CONFIG_SUBMENU},
    {     "SWITCHES",    CONFIG_SWITCHES},
    {           "TZ",          CONFIG_TZ},
};

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

static bool is_word(char c)
{ return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

bool config_name_is(const char *name, size_t length, const char *word)
{ return base_strlen(word) == length && !base_strncasecmp(name, word, length); }

config_directive config_directive_of(const char *word, size_t length)
{
    for(size_t i = 0; i < sizeof(directives) / sizeof(directives[0]); i++)
        if(config_name_is(word, length, directives[i].word)) return directives[i].directive;

    return CONFIG_UNKNOWN;
}

/**
 * Whether the word of @p length bytes at @p text is an option of DEVICEHIGH or INSTALLHIGH that only places the
 * program in upper memory: /L:regions, /S, or MS-DOS 5's SIZE=hex.
 */
static bool is_high_option(const char *text, size_t length)
{
    if(length >= 3 && text[0] == '/' && (text[1] == 'L' || text[1] == 'l') && text[2] == ':') return true;
    if(length == 2 && text[0] == '/' && (text[1] == 'S' || text[1] == 's')) return true;

    return length >= 5 && !base_strncasecmp(text, "SIZE=", 5);
}

void config_parse_line(const char *text, size_t length, unsigned number, config_line *line)
{
    size_t at = 0;

    base_memset(line, 0, sizeof(*line));
    line->number = number;

    while(at < length && is_blank(text[at])) at++;

    // Trailing blanks and a stray CR never count.
    while(length > at && (is_blank(text[length - 1]) || text[length - 1] == '\r')) length--;

    if(at == length || text[at] == ';') return;

    // DR-DOS: a label.
    if(text[at] == ':')
    {
        size_t end = at + 1;

        while(end < length && !is_blank(text[end])) end++;

        line->directive   = CONFIG_LABEL;
        line->name        = text + at + 1;
        line->name_length = end - at - 1;
        return;
    }

    if(text[at] == '[')
    {
        size_t end = at + 1;

        while(end < length && text[end] != ']') end++;

        line->directive   = CONFIG_BLOCK;
        line->name        = text + at + 1;
        line->name_length = end - at - 1;

        while(line->name_length && is_blank(line->name[line->name_length - 1])) line->name_length--;
        while(line->name_length && is_blank(line->name[0]))
        {
            line->name++;
            line->name_length--;
        }

        return;
    }

    // DR-DOS: ?"prompt" before the directive.
    if(text[at] == '?')
    {
        line->ask = true;
        at++;

        if(at < length && text[at] == '"')
        {
            size_t end = ++at;

            while(end < length && text[end] != '"') end++;

            line->prompt        = text + at;
            line->prompt_length = end - at;
            at                  = end < length ? end + 1 : end;
        }

        while(at < length && is_blank(text[at])) at++;
    }

    size_t word = at;

    while(at < length && is_word(text[at])) at++;

    line->name        = text + word;
    line->name_length = at - word;

    if(config_name_is(line->name, line->name_length, "REM") && (at == length || is_blank(text[at])))
    {
        line->directive   = CONFIG_NONE;
        line->name        = NULL;
        line->name_length = 0;
        return;
    }

    line->directive = line->name_length ? config_directive_of(line->name, line->name_length) : CONFIG_UNKNOWN;

    // MS-DOS 6: DEVICE?=.
    if(at < length && text[at] == '?')
    {
        line->ask = true;
        at++;
    }

    while(at < length && is_blank(text[at])) at++;

    if(at < length && text[at] == '=') at++;

    while(at < length && is_blank(text[at])) at++;

    // DEVICEHIGH and INSTALLHIGH, and DR-DOS's HIDEVICE and HIINSTALL, load where DEVICE and INSTALL do: their upper
    // memory options are passed over.
    if(config_name_is(line->name, line->name_length, "DEVICEHIGH") ||
       config_name_is(line->name, line->name_length, "INSTALLHIGH") ||
       config_name_is(line->name, line->name_length, "HIDEVICE") ||
       config_name_is(line->name, line->name_length, "HIINSTALL"))
        for(;;)
        {
            size_t end = at;

            while(end < length && !is_blank(text[end])) end++;

            if(!is_high_option(text + at, end - at)) break;

            at = end;

            while(at < length && is_blank(text[at])) at++;
        }

    line->value        = text + at;
    line->value_length = length - at;
}

/** The next line of the text from @p *at: its start and length without the end; false at the end of the text. */
static bool next_line(const char *text, size_t length, size_t *at, const char **start, size_t *line_length)
{
    if(*at >= length || text[*at] == 0x1A) return false;

    size_t end = *at;

    while(end < length && text[end] != '\n' && text[end] != 0x1A) end++;

    *start       = text + *at;
    *line_length = end - *at;
    *at          = end < length && text[end] == '\n' ? end + 1 : end;

    return true;
}

/** Copies a field of a comma-separated value, trimmed, into @p out of CONFIG_NAME_MAX bytes. */
static void copy_field(const char *field, size_t length, char *out)
{
    while(length && is_blank(*field))
    {
        field++;
        length--;
    }

    while(length && is_blank(field[length - 1])) length--;

    // Cut short at a character's start, as the lines are UTF-8 once read.
    if(length >= CONFIG_NAME_MAX)
    {
        length = CONFIG_NAME_MAX - 1;

        while(length && ((unsigned char)field[length] & 0xC0) == 0x80) length--;
    }

    base_memcpy(out, field, length);
    out[length] = '\0';
}

/** Splits a value at its first comma: the part before, and after it, or an empty one. */
static void split(const config_line *line, char *first, char *second)
{
    size_t comma = 0;

    while(comma < line->value_length && line->value[comma] != ',') comma++;

    copy_field(line->value, comma, first);

    if(comma < line->value_length)
        copy_field(line->value + comma + 1, line->value_length - comma - 1, second);
    else
        second[0] = '\0';
}

static unsigned parse_unsigned(const char *s, bool *ok)
{
    unsigned value = 0;

    *ok = *s != '\0';

    for(; *s; s++)
    {
        if(*s < '0' || *s > '9' || value > (UINT32_MAX - 9) / 10)
        {
            *ok = false;
            return 0;
        }

        value = value * 10 + (unsigned)(*s - '0');
    }

    return value;
}

bool config_read_menu(const char *text, size_t length, const char *block, config_menu *menu)
{
    const char *start;
    size_t      at     = 0, line_length;
    unsigned    number = 0;
    bool        inside = false, found = false;
    char        default_name[CONFIG_NAME_MAX] = "";

    base_memset(menu, 0, sizeof(*menu));
    menu->timeout    = -1;
    menu->foreground = 7;
    menu->numlock    = -1;

    while(next_line(text, length, &at, &start, &line_length))
    {
        config_line line;

        config_parse_line(start, line_length, ++number, &line);

        if(line.directive == CONFIG_BLOCK)
        {
            inside = config_name_is(line.name, line.name_length, block);
            found  = found || inside;
            continue;
        }

        if(!inside) continue;

        char first[CONFIG_NAME_MAX], second[CONFIG_NAME_MAX];
        bool ok;

        switch(line.directive)
        {
            case CONFIG_MENUITEM:
            case CONFIG_SUBMENU:
            {
                if(menu->count == CONFIG_MENU_ITEMS) break;

                config_menu_item *item = &menu->items[menu->count++];

                split(&line, item->name, item->text);

                if(!item->text[0]) base_memcpy(item->text, item->name, CONFIG_NAME_MAX);

                item->submenu = line.directive == CONFIG_SUBMENU;
                break;
            }
            case CONFIG_MENUDEFAULT:
            {
                split(&line, default_name, second);

                unsigned seconds = parse_unsigned(second, &ok);

                if(ok) menu->timeout = seconds > 90 ? 90 : (int)seconds;

                break;
            }
            case CONFIG_MENUCOLOR:
            {
                split(&line, first, second);

                unsigned colour = parse_unsigned(first, &ok);

                if(ok && colour < 16) menu->foreground = (uint8_t)colour;

                colour = parse_unsigned(second, &ok);

                if(ok && colour < 16) menu->background = (uint8_t)colour;

                break;
            }
            case CONFIG_NUMLOCK:
            {
                bool on;

                if(config_on_off(&line, &on)) menu->numlock = on;

                break;
            }
            default:
                break;
        }
    }

    for(unsigned i = 0; i < menu->count; i++)
        if(default_name[0] && config_name_is(default_name, base_strlen(default_name), menu->items[i].name))
            menu->default_item = i;

    return found;
}

typedef struct
{
    const char  *text;
    size_t       length;
    config_visit visit;
    void        *context;
    bool         stopped;
} walker;

static bool is_menu_line(config_directive directive)
{
    return directive == CONFIG_MENUITEM || directive == CONFIG_SUBMENU || directive == CONFIG_MENUDEFAULT ||
           directive == CONFIG_MENUCOLOR;
}

static void walk_block(walker *w, const char *name, size_t name_length, int depth);

/** Visits a line that applies, or the block it INCLUDEs. */
static void apply(walker *w, const config_line *line, int depth)
{
    if(w->stopped || line->directive == CONFIG_NONE || is_menu_line(line->directive)) return;

    if(line->directive == CONFIG_INCLUDE)
    {
        size_t length = line->value_length;

        while(length && is_blank(line->value[length - 1])) length--;

        if(depth < MAX_INCLUDE_DEPTH) walk_block(w, line->value, length, depth + 1);

        return;
    }

    if(!w->visit(w->context, line)) w->stopped = true;
}

static void walk_block(walker *w, const char *name, size_t name_length, int depth)
{
    const char *start;
    size_t      at     = 0, line_length;
    unsigned    number = 0;
    bool        inside = false;

    while(!w->stopped && next_line(w->text, w->length, &at, &start, &line_length))
    {
        config_line line;

        config_parse_line(start, line_length, ++number, &line);

        if(line.directive == CONFIG_BLOCK)
        {
            if(inside) return;

            inside = line.name_length == name_length && !base_strncasecmp(line.name, name, name_length);
            continue;
        }

        if(inside) apply(w, &line, depth);
    }
}

/** Where a walk is: the next line's offset and number, and whether the block it is in applies. */
typedef struct
{
    size_t   at;
    unsigned number;
    bool     applies;
} position;

static bool block_applies(const config_line *header, const char *chosen)
{
    return config_name_is(header->name, header->name_length, "COMMON") ||
           (chosen && config_name_is(header->name, header->name_length, chosen));
}

/** Finds :label, giving the position after it. False when there is no such label. */
static bool find_label(const char *text, size_t length, const char *chosen, const char *label, size_t label_length,
                       position *where)
{
    const char *start;
    size_t      line_length;
    position    p = {0, 0, true};

    while(label_length && is_blank(label[label_length - 1])) label_length--;

    while(next_line(text, length, &p.at, &start, &line_length))
    {
        config_line line;

        config_parse_line(start, line_length, ++p.number, &line);

        if(line.directive == CONFIG_BLOCK)
            p.applies = block_applies(&line, chosen);
        else if(line.directive == CONFIG_LABEL && line.name_length == label_length &&
                !base_strncasecmp(line.name, label, label_length))
        {
            *where = p;
            return true;
        }
    }

    return false;
}

/** The @p index th label of a SWITCH's comma-separated list, from 1. */
static bool switch_label(const config_line *line, unsigned index, const char **label, size_t *label_length)
{
    const char *v = line->value, *end = line->value + line->value_length;

    for(unsigned i = 1; v <= end; i++)
    {
        const char *comma = v;

        while(comma < end && *comma != ',') comma++;

        if(i == index)
        {
            while(v < comma && is_blank(*v)) v++;

            *label        = v;
            *label_length = (size_t)(comma - v);
            return *label_length > 0;
        }

        v = comma + 1;
    }

    return false;
}

static unsigned switch_options(const config_line *line)
{
    unsigned options = line->value_length ? 1 : 0;

    for(size_t i = 0; i < line->value_length; i++) options += line->value[i] == ',';

    return options;
}

void config_walk_with(const char *text, size_t length, const char *chosen, config_visit visit, config_choose choose,
                      void *context)
{
    walker      w = {text, length, visit, context, false};
    const char *start;
    size_t      line_length;
    position    p = {0, 0, true};  // Lines before any block apply.
    position    returns[MAX_GOSUB_DEPTH];
    unsigned    depth = 0, lines = 0;

    while(!w.stopped && lines++ < MAX_WALK_LINES && next_line(text, length, &p.at, &start, &line_length))
    {
        config_line line;
        const char *label        = NULL;
        size_t      label_length = 0;
        bool        call         = false;

        config_parse_line(start, line_length, ++p.number, &line);

        if(line.directive == CONFIG_BLOCK)
        {
            p.applies = block_applies(&line, chosen);
            continue;
        }

        if(!p.applies) continue;

        switch(line.directive)
        {
            case CONFIG_LABEL:
                continue;
            case CONFIG_GOTO:
            case CONFIG_GOSUB:
                label        = line.value;
                label_length = line.value_length;
                call         = line.directive == CONFIG_GOSUB;
                break;
            case CONFIG_RETURN:
                if(depth) p = returns[--depth];

                continue;
            case CONFIG_EXIT:
                return;
            case CONFIG_SWITCH:
            {
                unsigned picked = choose ? choose(context, &line, switch_options(&line)) : 0;

                if(!picked || !switch_label(&line, picked, &label, &label_length)) continue;

                call = true;
                break;
            }
            default:
                apply(&w, &line, 0);
                continue;
        }

        position target;

        if(!find_label(text, length, chosen, label, label_length, &target)) continue;

        if(call)
        {
            if(depth == MAX_GOSUB_DEPTH) continue;

            returns[depth++] = p;
        }

        p = target;
    }
}

void config_walk(const char *text, size_t length, const char *chosen, config_visit visit, void *context)
{ config_walk_with(text, length, chosen, visit, NULL, context); }

bool config_find(const char *text, size_t length, config_directive directive, config_line *line)
{
    const char *start;
    size_t      at     = 0, line_length;
    unsigned    number = 0;

    while(next_line(text, length, &at, &start, &line_length))
    {
        config_parse_line(start, line_length, ++number, line);

        if(line->directive == directive) return true;
    }

    return false;
}

bool config_number(const config_line *line, unsigned *number)
{
    char text[16];

    if(!line->value_length || line->value_length >= sizeof(text)) return false;

    base_memcpy(text, line->value, line->value_length);
    text[line->value_length] = '\0';

    bool ok;

    *number = parse_unsigned(text, &ok);

    return ok;
}

bool config_mouse(const config_line *line, config_mouse_settings *settings)
{
    unsigned *fields[4] = {&settings->across, &settings->down, &settings->threshold, &settings->profile};
    unsigned  most[4]   = {100, 100, 100, 4};
    size_t    at        = 0;

    *settings = (config_mouse_settings){0, 0, 0, 0};

    for(int field = 0;; field++)
    {
        char   text[8];
        size_t length = 0;

        if(field == 4) return false;

        while(at < line->value_length && (line->value[at] == ' ' || line->value[at] == '\t')) at++;

        while(at < line->value_length && line->value[at] != ',' && line->value[at] != ' ' && line->value[at] != '\t' &&
              length < sizeof(text) - 1)
            text[length++] = line->value[at++];

        text[length] = '\0';

        while(at < line->value_length && (line->value[at] == ' ' || line->value[at] == '\t')) at++;

        // A field left empty keeps its default.
        if(length)
        {
            bool ok;

            *fields[field] = parse_unsigned(text, &ok);

            if(!ok || !*fields[field] || *fields[field] > most[field]) return false;
        }

        if(at >= line->value_length) return true;

        if(line->value[at++] != ',') return false;
    }
}

bool config_powersave(const config_line *line, config_powersave_settings *settings)
{
    static const char *const names[4]  = {"DISK", "MONITOR", "SLEEP", "OFF"};
    unsigned                *fields[4] = {&settings->disk, &settings->monitor, &settings->sleep, &settings->off};
    bool                     given[4]  = {false, false, false, false};
    size_t                   at        = 0;

    *settings = (config_powersave_settings){0, 0, 0, 0};

    for(;;)
    {
        while(at < line->value_length && (is_blank(line->value[at]) || line->value[at] == ',')) at++;

        if(at >= line->value_length) return true;

        // NAME:time.
        size_t name = at;

        while(at < line->value_length && line->value[at] != ':' && line->value[at] != ',' && !is_blank(line->value[at]))
            at++;

        size_t name_length = at - name;

        if(at >= line->value_length || line->value[at] != ':') return false;

        size_t time = ++at;

        while(at < line->value_length && line->value[at] != ',' && !is_blank(line->value[at])) at++;

        int field = -1;

        for(int i = 0; i < 4; i++)
            if(config_name_is(line->value + name, name_length, names[i])) field = i;

        if(field < 0 || given[field]) return false;

        given[field] = true;

        if(config_name_is(line->value + time, at - time, "OFF")) continue;

        char text[8];
        bool ok = at - time < sizeof(text);

        if(!ok) return false;

        base_memcpy(text, line->value + time, at - time);
        text[at - time] = '\0';
        *fields[field]  = parse_unsigned(text, &ok);

        if(!ok || *fields[field] > CONFIG_POWERSAVE_MOST) return false;
    }
}

bool config_on_off(const config_line *line, bool *on)
{
    if(config_name_is(line->value, line->value_length, "ON"))
        *on = true;
    else if(config_name_is(line->value, line->value_length, "OFF"))
        *on = false;
    else
        return false;

    return true;
}

typedef struct
{
    config_directive directive;
    config_line      line;
    bool             found;
} last_search;

static bool visit_last(void *context, const config_line *line)
{
    last_search *search = context;

    if(line->directive == search->directive)
    {
        search->line  = *line;
        search->found = true;
    }

    return true;
}

bool config_last(const char *text, size_t length, const char *chosen, config_directive directive, config_line *line)
{
    last_search search = {.directive = directive, .found = false};

    config_walk_with(text, length, chosen, visit_last, NULL, &search);

    if(search.found) *line = search.line;

    return search.found;
}

bool config_country(const char *text, size_t length, const char *chosen, config_line *line)
{ return config_last(text, length, chosen, CONFIG_COUNTRY, line); }

static bool is_letter_or_digit(char c)
{ return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); }

bool config_host_name(const config_line *line, char *name, size_t size)
{
    size_t      length = line->value_length;
    const char *v      = line->value;

    if(!length || length > CONFIG_HOST_NAME_MAX || length >= size) return false;

    // A DNS label (RFC 1123): letters, digits and hyphens, neither first nor last a hyphen.
    if(v[0] == '-' || v[length - 1] == '-') return false;

    for(size_t i = 0; i < length; i++)
        if(!is_letter_or_digit(v[i]) && v[i] != '-') return false;

    base_memcpy(name, v, length);
    name[length] = '\0';

    return true;
}

bool config_parse_country(const config_line *line, unsigned *country, unsigned *codepage, const char **file,
                          size_t *file_length)
{
    const char *v = line->value, *end = line->value + line->value_length;
    unsigned    fields[2] = {0, 0};
    int         field     = 0;

    if(v == end) return false;

    for(; v < end && field < 2; v++)
    {
        if(*v == ',')
        {
            field++;
            continue;
        }

        if(*v < '0' || *v > '9' || fields[field] > 9999) return false;

        fields[field] = fields[field] * 10 + (unsigned)(*v - '0');
    }

    if(fields[0] == 0 || fields[0] > 999) return false;

    *country     = fields[0];
    *codepage    = fields[1];
    *file        = v;
    *file_length = (size_t)(end - v);

    return true;
}

/** Whether a line is valid UTF-8 from start to end. */
static bool is_utf8(const char *text, size_t length)
{
    for(size_t i = 0; i < length;)
    {
        if((unsigned char)text[i] < 0x80)
        {
            i++;
            continue;
        }

        uint32_t character;
        size_t   used = nls_utf8_decode(text + i, length - i, &character);

        if(!used) return false;

        i += used;
    }

    return true;
}

size_t config_to_utf8(const char *text, size_t length, const nls_codepage *codepage, char *out)
{
    size_t n = 0;

    if(!codepage) codepage = nls_codepage_find(437);

    for(size_t at = 0; at < length;)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        if(end < length) end++;

        if(is_utf8(text + at, end - at) || !codepage)
        {
            base_memcpy(out + n, text + at, end - at);
            n += end - at;
            at = end;
            continue;
        }

        while(at < end)
        {
            uint32_t character;
            size_t   used = nls_codepage_decode(codepage, NULL, text + at, end - at, &character);

            if((unsigned char)text[at] < 0x80 && used == 1)
                out[n++] = text[at];
            else
                n += nls_utf8_encode(character, out + n);

            at += used;
        }
    }

    return n;
}