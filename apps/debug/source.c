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
 * @file source.c
 * @brief DEBUG's source-level commands (D379): the debugged program's images and their debugging information,
 * symbols for addresses, and the dot commands .LINE, .SYM and .DLL.
 */

#include "source.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define MAX_ADDRESSES 32
#define TEXT_SIZE     512

// ----- Images

/** The headers of the image at @p path, which give its entry and its size in memory; false when they cannot be read. */
static bool image_headers(const char *path, uint32_t *entry, uint32_t *size)
{
    pefile pe;
    FILE  *file = fopen(path, "rb");

    if(!file) return false;

    uint8_t header[4096];
    size_t  have = fread(header, 1, sizeof(header), file);

    fclose(file);

    bool ok = pefile_parse(&pe, header, have) == PEFILE_OK;

    if(ok)
    {
        *entry = pe.entry;
        *size  = pe.image_size;
    }

    pefile_free(&pe);

    return ok;
}

bool src_add_image(src_session *session, const char *path, uint64_t base)
{
    if(session->count == SRC_MAX_IMAGES) return false;

    src_image *image = &session->images[session->count];

    memset(image, 0, sizeof(*image));
    snprintf(image->path, sizeof(image->path), "%s", path);

    if(!dbg_find(&image->info, path, session->tree, session->search, &image->found, image->used, sizeof(image->used)))
        return false;

    image->base = base;
    image->size = image->info.pe.image_size;
    image->bias = base - image->info.image_base;

    // A debug file's headers count its debugging sections, which the image it was split from has not: the image's
    // own give the memory it was loaded into.
    uint32_t entry, size;

    if(image->found != DBG_FOUND_IMAGE && image->found != DBG_FOUND_NONE && image_headers(path, &entry, &size))
        image->size = size;

    session->count++;

    return true;
}

bool src_add_program(src_session *session, const char *path, uint64_t entry)
{
    uint32_t offset, size;

    // The headers are enough to find the entry's offset.
    if(!image_headers(path, &offset, &size)) return false;

    return src_add_image(session, path, entry - offset);
}

void src_clear(src_session *session)
{
    for(size_t i = 0; i < session->count; i++) dbg_info_free(&session->images[i].info);

    session->count = 0;
}

const src_image *src_image_at(const src_session *session, uint64_t address)
{
    for(size_t i = 0; i < session->count; i++)
    {
        const src_image *image = &session->images[i];

        if(address >= image->base && address - image->base < image->size) return image;
    }

    return NULL;
}

// ----- Names and addresses

/** Splits "file:line", the last colon followed by digits alone; false when @p text is not one. */
static bool file_line(const char *text, size_t length, char *file, size_t size, uint32_t *line)
{
    size_t colon = length;

    while(colon && text[colon - 1] != ':') colon--;

    if(!colon || colon == length || colon - 1 >= size) return false;

    for(size_t i = colon; i < length; i++)
        if(!isdigit((unsigned char)text[i])) return false;

    memcpy(file, text, colon - 1);
    file[colon - 1] = 0;
    *line           = (uint32_t)strtoul(text + colon, NULL, 10);

    return *file != 0;
}

static bool resolve(const src_session *session, const char *text, size_t length, uint64_t *address, bool entry)
{
    char     name[TEXT_SIZE], file[TEXT_SIZE];
    uint32_t line;

    if(!length || length >= sizeof(name)) return false;

    memcpy(name, text, length);
    name[length] = 0;

    if(file_line(name, length, file, sizeof(file), &line))
    {
        for(size_t i = 0; i < session->count; i++)
        {
            uint64_t found;

            if(dbg_line_addresses(&session->images[i].info, file, line, &found, 1, NULL))
            {
                *address = found + session->images[i].bias;
                return true;
            }
        }

        return false;
    }

    for(size_t i = 0; i < session->count; i++)
    {
        const src_image    *image = &session->images[i];
        const dbg_function *f     = dbg_function_named(&image->info, name);

        if(f)
        {
            *address = (entry ? f->entry : dbg_function_body(&image->info, f)) + image->bias;
            return true;
        }

        const dbg_variable *v = dbg_variable_named(&image->info, name);

        if(v && v->address)
        {
            *address = v->address + image->bias;
            return true;
        }

        for(size_t s = 0; s < image->info.symbol_count; s++)
            if(!strcmp(image->info.symbols[s].name, name))
            {
                *address = image->info.symbols[s].address + image->bias;
                return true;
            }
    }

    return false;
}

bool src_resolve(const src_session *session, const char *text, size_t length, uint64_t *address)
{ return resolve(session, text, length, address, false); }

bool src_resolve_entry(const src_session *session, const char *text, size_t length, uint64_t *address)
{ return resolve(session, text, length, address, true); }

bool src_symbolize(const src_session *session, uint64_t address, char *out, size_t size)
{
    const src_image *image = src_image_at(session, address);

    if(!image) return false;

    uint64_t            linked = address - image->bias;
    const dbg_function *f      = dbg_function_at(&image->info, linked);

    // An inlined call is shown by the function it is in, whose code it is.
    while(f && f->inlined && f->parent != DBG_NONE) f = &image->info.functions[f->parent];

    if(f)
    {
        uint64_t start = image->info.ranges[f->first_range].low;

        if(linked == start)
            snprintf(out, size, "%s", f->display_name);
        else
            snprintf(out, size, "%s+%llX", f->display_name, (unsigned long long)(linked - start));

        return true;
    }

    const dbg_symbol *s = dbg_symbol_at(&image->info, linked);

    if(!s) return false;

    if(linked == s->address)
        snprintf(out, size, "%s", s->name);
    else
        snprintf(out, size, "%s+%llX", s->name, (unsigned long long)(linked - s->address));

    return true;
}

// ----- Commands

static const char *skip(const char *p)
{
    while(*p == ' ' || *p == '\t') p++;

    return p;
}

/** The parameter's end: the line's, without trailing blanks. */
static size_t parameter(const char *p)
{
    size_t length = strlen(p);

    while(length && (p[length - 1] == ' ' || p[length - 1] == '\t')) length--;

    return length;
}

/** A C number, decimal or 0x hexadecimal, filling the whole parameter. */
static bool c_number(const char *p, size_t length, uint64_t *value)
{
    char  text[32];
    char *end;

    if(!length || length >= sizeof(text) || !isdigit((unsigned char)*p)) return false;

    memcpy(text, p, length);
    text[length] = 0;
    *value       = strtoull(text, &end, 0);

    return !*end;
}

static void show_position(FILE *out, const char *file, uint32_t line, uint32_t column)
{
    if(column)
        fprintf(out, "%s:%u:%u", file ? file : "?", (unsigned)line, (unsigned)column);
    else
        fprintf(out, "%s:%u", file ? file : "?", (unsigned)line);
}

/** .LINE address: the address's function, file and line, and the calls inlined there. */
static bool line_of_address(const src_session *session, uint64_t address, FILE *out)
{
    const src_image *image = src_image_at(session, address);
    char             name[TEXT_SIZE];
    dbg_line         line;

    if(!image || (!image->info.has_dwarf && !image->info.has_pdb))
    {
        fprintf(out, "No debugging information there\n");
        return true;
    }

    uint64_t linked = address - image->bias;

    fprintf(out, "%016llX  ", (unsigned long long)address);

    if(src_symbolize(session, address, name, sizeof(name))) fprintf(out, "%s  ", name);

    if(dbg_line_at(&image->info, linked, &line))
        show_position(out, line.file, line.line, line.column);
    else
        fprintf(out, "no line");

    fprintf(out, "\n");

    // Each call inlined there, innermost first, with where it was called from.
    for(const dbg_function *f = dbg_function_at(&image->info, linked); f && f->inlined;)
    {
        const char *call_file = f->call_file != DBG_NONE ? image->info.files[f->call_file] : NULL;

        fprintf(out, "                  in %s, inlined at ", f->display_name);
        show_position(out, call_file, f->call_line, f->call_column);
        fprintf(out, "\n");

        f = f->parent != DBG_NONE ? &image->info.functions[f->parent] : NULL;
    }

    return true;
}

/** .LINE file:line: the line's addresses. */
static bool addresses_of_line(const src_session *session, const char *file, uint32_t line, FILE *out)
{
    bool any = false;

    for(size_t i = 0; i < session->count; i++)
    {
        const src_image *image = &session->images[i];
        uint64_t         found[MAX_ADDRESSES];
        uint32_t         actual;
        size_t           count = dbg_line_addresses(&image->info, file, line, found, MAX_ADDRESSES, &actual);

        for(size_t k = 0; k < count && k < MAX_ADDRESSES; k++)
        {
            uint64_t address = found[k] + image->bias;
            char     name[TEXT_SIZE];
            dbg_line where;

            any = true;

            if(!dbg_line_at(&image->info, found[k], &where)) where.file = file;

            show_position(out, where.file, actual, 0);
            fprintf(out, "  %016llX", (unsigned long long)address);

            if(src_symbolize(session, address, name, sizeof(name))) fprintf(out, "  %s", name);

            fprintf(out, "\n");
        }
    }

    if(!any) fprintf(out, "No code at that line\n");

    return true;
}

static bool command_line(const src_session *session, const char *p, FILE *out)
{
    size_t   length = parameter(p);
    uint64_t address;
    char     file[TEXT_SIZE];
    uint32_t line;

    if(!length) return false;
    if(c_number(p, length, &address)) return line_of_address(session, address, out);
    if(file_line(p, length, file, sizeof(file), &line)) return addresses_of_line(session, file, line, out);

    // A function's line is its first instruction's.
    if(!src_resolve_entry(session, p, length, &address))
    {
        fprintf(out, "No symbol of that name\n");
        return true;
    }

    return line_of_address(session, address, out);
}

/** Whether @p name matches @p pattern, with * and ?, in any case. */
static bool matches(const char *pattern, const char *name)
{
    if(!*pattern) return !*name;

    if(*pattern == '*')
    {
        for(const char *n = name;; n++)
        {
            if(matches(pattern + 1, n)) return true;
            if(!*n) return false;
        }
    }

    if(!*name) return false;
    if(*pattern != '?' && toupper((unsigned char)*pattern) != toupper((unsigned char)*name)) return false;

    return matches(pattern + 1, name + 1);
}

static bool command_symbol(const src_session *session, const char *p, FILE *out)
{
    static const char *const kinds[] = {"function", "data    ", "export  "};
    size_t                   length  = parameter(p);
    uint64_t                 address;
    char                     pattern[TEXT_SIZE], name[TEXT_SIZE];
    bool                     any = false;

    if(!length || length >= sizeof(pattern)) return false;

    if(c_number(p, length, &address))
    {
        if(src_symbolize(session, address, name, sizeof(name)))
            fprintf(out, "%016llX  %s\n", (unsigned long long)address, name);
        else
            fprintf(out, "No symbol there\n");

        return true;
    }

    memcpy(pattern, p, length);
    pattern[length] = 0;

    for(size_t i = 0; i < session->count; i++)
    {
        const src_image *image = &session->images[i];

        for(size_t s = 0; s < image->info.symbol_count; s++)
        {
            const dbg_symbol *symbol = &image->info.symbols[s];

            // An export at the address of a function or variable of the same name is shown once.
            if(symbol->kind == DBG_SYMBOL_EXPORT && s && image->info.symbols[s - 1].address == symbol->address &&
               !strcmp(image->info.symbols[s - 1].name, symbol->name))
                continue;

            if(!matches(pattern, symbol->name)) continue;

            any = true;
            fprintf(out, "%016llX  %s  %s\n", (unsigned long long)(symbol->address + image->bias), kinds[symbol->kind],
                    symbol->name);
        }
    }

    if(!any) fprintf(out, "No symbol matches\n");

    return true;
}

static bool command_images(const src_session *session, const char *p, FILE *out)
{
    static const char *const found[] = {"no debugging information", "in the image", "", "", "", ""};

    if(*p) return false;

    for(size_t i = 0; i < session->count; i++)
    {
        const src_image *image = &session->images[i];

        fprintf(out, "%016llX %016llX  %s  ", (unsigned long long)image->base,
                (unsigned long long)(image->base + image->size - 1), image->path);

        if(image->found == DBG_FOUND_NONE || image->found == DBG_FOUND_IMAGE)
            fprintf(out, "%s\n", found[image->found]);
        else
            fprintf(out, "%s\n", image->used);
    }

    if(!session->count) fprintf(out, "No program loaded\n");

    return true;
}

bool src_command(src_session *session, const char *line, FILE *out)
{
    static const struct
    {
        const char *name;
        bool (*run)(const src_session *, const char *, FILE *);
    } commands[] = {
        {"LINE",   command_line},
        { "SYM", command_symbol},
        { "DLL", command_images}
    };

    const char *p = skip(line);

    if(*p != '.') return false;

    p++;

    size_t word = 0;

    while(isalpha((unsigned char)p[word])) word++;

    for(size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
    {
        if(strlen(commands[i].name) != word) continue;

        bool same = true;

        for(size_t k = 0; k < word; k++) same &= toupper((unsigned char)p[k]) == commands[i].name[k];

        if(same) return commands[i].run(session, skip(p + word), out);
    }

    return false;
}