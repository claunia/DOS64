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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file srsc.c
 * @brief SRSC: Sapphire's resource compiler (D344). Built for the host and for DOS64 (\DEV\BIN).
 *
 * Reads a .SRS (Sapphire Resource Script) text file and writes:
 *   --rsrc <file>   the .rsrc section binary (PE resource directory + SRES data)
 *   --icon <file>   the .icon section binary (when the script has ICON statements)
 *   --coff <file>   a COFF object (AMD64) with .rsrc and .icon sections, linked into the program as any
 *                   object (D344), instead of embedding the raw section binaries afterwards
 *   --header <file> the C header of the resource numbers
 *
 * The .SRS format (line-based, ; starts a comment):
 *
 *   LANGUAGE 0x0409              ; language for the blocks that follow (default 0, neutral)
 *
 *   STRINGTABLE <number>
 *   BEGIN
 *       <id> "<text>"
 *   END
 *
 *   DIALOG <number>
 *   BEGIN
 *       BOX <x>,<y>,<w>,<h>[,"<label>"]
 *       TEXT <x>,<y>,<w>,<h>,"<label>"[,<value>]
 *       FIELD <x>,<y>,<w>,<h>,<max>[,"<label>"][,<flags>]
 *       BUTTON <x>,<y>,<w>,<h>,"<label>",<command>[,<flags>]
 *       CHECK <x>,<y>,<w>,<h>,"<label>",<command>[,<flags>]
 *       RADIO <x>,<y>,<w>,<h>,"<label>",<command>[,<flags>]
 *       LIST <x>,<y>,<w>,<h>[,<flags>]
 *       COMBO <x>,<y>,<w>,<h>[,<flags>]
 *       FRAME <x>,<y>,<w>,<h>,"<label>"
 *   END
 *
 * <flags> is a '|'-separated list of SELECTABLE, DEFAULT, EXIT, EDITABLE, RADIO_GROUP, HIDDEN and
 * FOCUS_FIRST; without it the statement's default flags apply (FIELD: SELECTABLE|EDITABLE, the
 * buttons: SELECTABLE, LIST and COMBO: SELECTABLE). TEXT's optional <value> identifies the object when the
 * program patches it. A LIST's lines and its sap_list are patched in by the program, as a FIELD's sap_field is,
 * and so are a COMBO's lines and its sap_combo; a COMBO with EDITABLE can be typed in (D490).
 * A FIELD's optional <label> is not drawn by the host; it identifies the field when the program looks
 * it up (several fields in one dialog are told apart by their labels).
 *
 *   MENU <number>
 *   BEGIN
 *       "<title>"
 *           "<item>",<command>
 *           SEPARATOR
 *       "<title>"
 *           "<item>",<command>
 *   END
 *
 *   ICON <number> "<file>"       ; an SVG or PNG icon (.icon section)
 *   IMAGE <number> "<file>"      ; a PNG image (.rsrc, SAPPIMG)
 *   FONT <number> "<file>"       ; a TrueType font (.rsrc, SAPPFONT)
 *   DATA <number> "<file>"       ; raw bytes (.rsrc, SAPPDATA)
 *
 * Usage:
 *   srsc <script.srs> --rsrc <out.bin> [--icon <out.bin>] [--header <out.h>]
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

/* ----- Little-endian readers/writers. */

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

/* ----- Resource types (D344). */

#define RESTYPE_TREE   1
#define RESTYPE_MENU   2
#define RESTYPE_STRING 3
#define RESTYPE_IMAGE  4
#define RESTYPE_FONT   7
#define RESTYPE_DATA   8

static const char *const restype_names[] = {
    NULL, "SAPPTREE", "SAPPMENU", "SAPPSTR", "SAPPIMG", NULL, NULL, "SAPPFONT", "SAPPDATA"
};

#define SRES_HEADER_SIZE 16
#define SRES_SIGNATURE   0x53455253u  /* "SRES" */
#define SRES_VERSION     1

/* Object kinds for DIALOG resources. */
#define OBJ_BOX    0
#define OBJ_TEXT   1
#define OBJ_FIELD  2
#define OBJ_BUTTON 3
#define OBJ_CHECK  4
#define OBJ_RADIO  5
#define OBJ_LIST   6
#define OBJ_FRAME  9
#define OBJ_COMBO  11

#define OBJ_FLAG_SELECTABLE   0x01
#define OBJ_FLAG_DEFAULT      0x02
#define OBJ_FLAG_EXIT         0x04
#define OBJ_FLAG_EDITABLE     0x08
#define OBJ_FLAG_RADIO_GROUP  0x10
#define OBJ_FLAG_HIDDEN       0x20
#define OBJ_FLAG_FOCUS_FIRST  0x40
#define OBJ_FLAG_SEPARATOR   0x80

#define RSRC_OBJ_SIZE 40
#define RSRC_OBJ_NONE 0xFFFFu

/* PE resource directory constants. */
#define PE_RES_DIR_SIZE    16
#define PE_RES_ENTRY_SIZE  8
#define PE_RES_DATA_SIZE   16
#define PE_RES_FLAG_NAME   0x80000000u
#define PE_RES_FLAG_DIR    0x80000000u

/* ----- Dynamic buffer. */

typedef struct
{
    uint8_t *data;
    size_t   size;
    size_t   capacity;
} buffer;

static void buf_init(buffer *b) { b->data = NULL; b->size = 0; b->capacity = 0; }
static void buf_free(buffer *b) { free(b->data); b->data = NULL; b->size = b->capacity = 0; }

static bool buf_reserve(buffer *b, size_t needed)
{
    if(needed <= b->capacity) return true;
    size_t cap = b->capacity ? b->capacity : 256;
    while(cap < needed) cap *= 2;
    uint8_t *p = realloc(b->data, cap);
    if(!p) return false;
    b->data = p;
    b->capacity = cap;
    return true;
}

static bool buf_put(buffer *b, const void *data, size_t size)
{
    if(!buf_reserve(b, b->size + size)) return false;
    memcpy(b->data + b->size, data, size);
    b->size += size;
    return true;
}

static bool buf_put16(buffer *b, uint16_t v)
{
    uint8_t p[2]; put16(p, v); return buf_put(b, p, 2);
}

static bool buf_put32(buffer *b, uint32_t v)
{
    uint8_t p[4]; put32(p, v); return buf_put(b, p, 4);
}

static bool buf_zeros(buffer *b, size_t count)
{
    if(!buf_reserve(b, b->size + count)) return false;
    memset(b->data + b->size, 0, count);
    b->size += count;
    return true;
}

/* ----- Parsed script structures. */

typedef enum
{
    ENTRY_STRINGTABLE,
    ENTRY_DIALOG,
    ENTRY_MENU,
    ENTRY_ICON,
    ENTRY_IMAGE,
    ENTRY_FONT,
    ENTRY_DATA
} entry_kind;

typedef struct { uint32_t id; char *text; } string_entry;

typedef struct
{
    uint16_t kind, flags;
    uint16_t x, y, w, h;
    char    *text;
    uint32_t value;
} dialog_object;

typedef struct
{
    char    *text;      /* Title (depth 0) or item text (depth 1). */
    uint32_t command;
    bool     separator;
    int      depth;
} menu_entry;

typedef struct resource_entry resource_entry;

struct resource_entry
{
    entry_kind       kind;
    uint32_t         number;
    uint16_t         language;
    resource_entry  *next;

    union
    {
        struct { string_entry *entries; size_t count; } stringtable;
        struct { dialog_object *objects; size_t count; } dialog;
        struct { menu_entry *entries; size_t count; } menu;
        struct { char *filename; } file;
    } u;
};

typedef struct
{
    resource_entry *entries;
    uint16_t        current_language;
} script;

/* ----- Script parser. */

#define MAX_LINE 1024

static char *skip_ws(char *p) { while(*p && isspace((unsigned char)*p)) p++; return p; }

static bool parse_uint(char **p, uint32_t *out)
{
    char *s = skip_ws(*p);
    if(*s == ',') s = skip_ws(s + 1);
    char *end;
    unsigned long v = strtoul(s, &end, 0);
    if(end == s) return false;
    *out = (uint32_t)v;
    *p = end;
    return true;
}

static bool parse_string(char **p, char **out)
{
    char *s = skip_ws(*p);
    if(*s == ',') s = skip_ws(s + 1);
    if(*s != '"') return false;
    s++;

    char *start = s;
    while(*s && *s != '"')
    {
        if(*s == '\\' && s[1]) s++;
        s++;
    }
    if(*s != '"') return false;

    size_t len = (size_t)(s - start);
    char *str = malloc(len + 1);
    if(!str) return false;

    size_t j = 0;
    for(size_t i = 0; i < len; i++)
    {
        if(start[i] == '\\' && i + 1 < len)
        {
            i++;
            switch(start[i])
            {
                case 'n': str[j++] = '\n'; break;
                case 't': str[j++] = '\t'; break;
                case '\\': str[j++] = '\\'; break;
                case '"': str[j++] = '"'; break;
                default: str[j++] = start[i]; break;
            }
        }
        else
            str[j++] = start[i];
    }
    str[j] = 0;

    *out = str;
    *p = s + 1;
    return true;
}

/* The object flags a dialog statement can name, for its optional flags argument. */
static const struct
{
    const char *name;
    uint16_t    flag;
} flag_names[] = {
    {"SELECTABLE",  OBJ_FLAG_SELECTABLE},
    {"DEFAULT",     OBJ_FLAG_DEFAULT},
    {"EXIT",        OBJ_FLAG_EXIT},
    {"EDITABLE",    OBJ_FLAG_EDITABLE},
    {"RADIO_GROUP", OBJ_FLAG_RADIO_GROUP},
    {"HIDDEN",      OBJ_FLAG_HIDDEN},
    {"FOCUS_FIRST", OBJ_FLAG_FOCUS_FIRST},
};

/* Parses an optional ",NAME(|NAME)*" flags argument at @p p. Returns 1 when one was present and valid
 * (the flags in @p flags, @p p past it), 0 when there is none, -1 when there is one but it is bad. */
static int parse_flags(char **p, uint16_t *flags)
{
    char *q = skip_ws(*p);

    if(*q != ',') return 0;

    q++;
    uint16_t f = 0;

    for(;;)
    {
        q = skip_ws(q);
        int matched = 0;

        for(size_t i = 0; i < sizeof(flag_names) / sizeof(flag_names[0]); i++)
        {
            size_t len = strlen(flag_names[i].name);

            if(strncmp(q, flag_names[i].name, len) == 0 && !isalnum((unsigned char)q[len]) && q[len] != '_')
            {
                f |= flag_names[i].flag;
                q += len;
                matched = 1;
                break;
            }
        }

        if(!matched) return -1;

        q = skip_ws(q);

        if(*q != '|') break;

        q++;
    }

    *flags = f;
    *p = q;
    return 1;
}

static resource_entry *new_entry(script *s, entry_kind kind, uint32_t number)
{
    resource_entry *e = calloc(1, sizeof(*e));
    if(!e) return NULL;
    e->kind = kind;
    e->number = number;
    e->language = s->current_language;
    e->next = s->entries;
    s->entries = e;
    return e;
}

static bool parse_stringtable(script *s, FILE *f, uint32_t number, int *script_line)
{
    int lineno = *script_line;

    resource_entry *e = new_entry(s, ENTRY_STRINGTABLE, number);
    if(!e) return false;

    size_t capacity = 16;
    e->u.stringtable.entries = malloc(capacity * sizeof(string_entry));
    e->u.stringtable.count = 0;

    char line[MAX_LINE];
    bool in_block = false;

    while(fgets(line, sizeof(line), f))
    {
        lineno++;
        char *p = skip_ws(line);
        if(*p == ';' || *p == 0) continue;

        if(!in_block)
        {
            if(strncmp(p, "BEGIN", 5) == 0) { in_block = true; continue; }
            fprintf(stderr, "srsc: line %d: expected BEGIN\n", lineno);
            return false;
        }
        if(strncmp(p, "END", 3) == 0)
        {
            *script_line = lineno;  /* The script goes on after the block's lines. */
            return true;
        }

        uint32_t id;
        char    *text;
        if(!parse_uint(&p, &id) || !parse_string(&p, &text))
        {
            fprintf(stderr, "srsc: line %d: expected <id> \"<text>\"\n", lineno);
            return false;
        }

        if(e->u.stringtable.count >= capacity)
        {
            capacity *= 2;
            string_entry *n = realloc(e->u.stringtable.entries, capacity * sizeof(string_entry));
            if(!n) return false;
            e->u.stringtable.entries = n;
        }

        e->u.stringtable.entries[e->u.stringtable.count].id = id;
        e->u.stringtable.entries[e->u.stringtable.count].text = text;
        e->u.stringtable.count++;
    }

    fprintf(stderr, "srsc: line %d: unexpected EOF in STRINGTABLE\n", lineno);
    return false;
}

static bool parse_dialog(script *s, FILE *f, uint32_t number, int *script_line)
{
    int lineno = *script_line;

    resource_entry *e = new_entry(s, ENTRY_DIALOG, number);
    if(!e) return false;

    size_t capacity = 16;
    e->u.dialog.objects = malloc(capacity * sizeof(dialog_object));
    e->u.dialog.count = 0;

    char line[MAX_LINE];
    bool in_block = false;

    while(fgets(line, sizeof(line), f))
    {
        lineno++;
        char *p = skip_ws(line);
        if(*p == ';' || *p == 0) continue;

        if(!in_block)
        {
            if(strncmp(p, "BEGIN", 5) == 0) { in_block = true; continue; }
            fprintf(stderr, "srsc: line %d: expected BEGIN\n", lineno);
            return false;
        }
        if(strncmp(p, "END", 3) == 0)
        {
            *script_line = lineno;  /* The script goes on after the block's lines. */
            return true;
        }

        dialog_object obj = {0};
        uint32_t x, y, w, h, v;
        bool ok = false;

        if(strncmp(p, "BOX", 3) == 0)
        {
            p += 3;
            obj.kind = OBJ_BOX;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h);

            /* An optional label: the dialog's title, on the root box. */
            if(ok)
            {
                char *q = skip_ws(p);

                if(*q == ',') ok = parse_string(&p, &obj.text);
            }
        }
        else if(strncmp(p, "TEXT", 4) == 0)
        {
            p += 4;
            obj.kind = OBJ_TEXT;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_string(&p, &obj.text);

            /* An optional value, to identify the object when the program patches it. */
            if(ok && *skip_ws(p) == ',')
            {
                uint32_t tv;

                if(parse_uint(&p, &tv))
                    obj.value = tv;
                else
                    ok = false;
            }
        }
        else if(strncmp(p, "FIELD", 5) == 0)
        {
            p += 5;
            obj.kind = OBJ_FIELD;
            obj.flags = OBJ_FLAG_SELECTABLE | OBJ_FLAG_EDITABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_uint(&p, &v);
            obj.value = v;

            /* An optional label. The host does not draw a field's text, but the program can find the
             * field by it, as res.h's mv_find_label() does. */
            if(ok)
            {
                char *q = skip_ws(p);

                if(*q == ',')
                {
                    char *r = skip_ws(q + 1);

                    if(*r == '"') ok = parse_string(&p, &obj.text);
                }
            }
        }
        else if(strncmp(p, "BUTTON", 6) == 0)
        {
            p += 6;
            obj.kind = OBJ_BUTTON;
            obj.flags = OBJ_FLAG_SELECTABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_string(&p, &obj.text) && parse_uint(&p, &v);
            obj.value = v;
        }
        else if(strncmp(p, "CHECK", 5) == 0)
        {
            p += 5;
            obj.kind = OBJ_CHECK;
            obj.flags = OBJ_FLAG_SELECTABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_string(&p, &obj.text) && parse_uint(&p, &v);
            obj.value = v;
        }
        else if(strncmp(p, "RADIO", 5) == 0)
        {
            p += 5;
            obj.kind = OBJ_RADIO;
            obj.flags = OBJ_FLAG_SELECTABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_string(&p, &obj.text) && parse_uint(&p, &v);
            obj.value = v;
        }
        else if(strncmp(p, "LIST", 4) == 0)
        {
            p += 4;
            obj.kind = OBJ_LIST;
            obj.flags = OBJ_FLAG_SELECTABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h);
        }
        else if(strncmp(p, "COMBO", 5) == 0)
        {
            /* A combo box: its lines and its sap_combo are the program's to give, as a LIST's (D490). */
            p += 5;
            obj.kind = OBJ_COMBO;
            obj.flags = OBJ_FLAG_SELECTABLE;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h);
        }
        else if(strncmp(p, "FRAME", 5) == 0)
        {
            p += 5;
            obj.kind = OBJ_FRAME;
            ok = parse_uint(&p, &x) && parse_uint(&p, &y) && parse_uint(&p, &w) && parse_uint(&p, &h) &&
                 parse_string(&p, &obj.text);
        }

        /* The optional flags argument, on the statements that take one. */
        if(ok && obj.kind != OBJ_BOX && obj.kind != OBJ_TEXT && obj.kind != OBJ_FRAME)
        {
            uint16_t fl;
            int      r = parse_flags(&p, &fl);

            if(r < 0)
                ok = false;
            else if(r > 0)
                obj.flags = fl;
        }

        if(!ok)
        {
            fprintf(stderr, "srsc: line %d: bad dialog object\n", lineno);
            return false;
        }

        obj.x = (uint16_t)x; obj.y = (uint16_t)y; obj.w = (uint16_t)w; obj.h = (uint16_t)h;

        if(e->u.dialog.count >= capacity)
        {
            capacity *= 2;
            dialog_object *n = realloc(e->u.dialog.objects, capacity * sizeof(dialog_object));
            if(!n) return false;
            e->u.dialog.objects = n;
        }

        e->u.dialog.objects[e->u.dialog.count++] = obj;
    }

    fprintf(stderr, "srsc: line %d: unexpected EOF in DIALOG\n", lineno);
    return false;
}

static bool parse_menu(script *s, FILE *f, uint32_t number, int *script_line)
{
    int lineno = *script_line;

    resource_entry *e = new_entry(s, ENTRY_MENU, number);
    if(!e) return false;

    size_t capacity = 16;
    e->u.menu.entries = malloc(capacity * sizeof(menu_entry));
    e->u.menu.count = 0;

    char line[MAX_LINE];
    bool in_block = false;

    while(fgets(line, sizeof(line), f))
    {
        lineno++;
        char *raw = line;
        char *p = skip_ws(line);
        if(*p == ';' || *p == 0) continue;

        if(!in_block)
        {
            if(strncmp(p, "BEGIN", 5) == 0) { in_block = true; continue; }
            fprintf(stderr, "srsc: line %d: expected BEGIN\n", lineno);
            return false;
        }
        if(strncmp(p, "END", 3) == 0)
        {
            *script_line = lineno;  /* The script goes on after the block's lines. */
            return true;
        }

        /* Depth from leading whitespace. */
        int depth = (p != raw) ? 1 : 0;

        menu_entry me = {0};
        me.depth = depth;

        if(strncmp(p, "SEPARATOR", 9) == 0)
        {
            me.separator = true;
            me.depth = 1;
        }
        else
        {
            if(!parse_string(&p, &me.text))
            {
                fprintf(stderr, "srsc: line %d: expected string\n", lineno);
                return false;
            }
            if(depth == 1)
            {
                if(!parse_uint(&p, &me.command))
                {
                    fprintf(stderr, "srsc: line %d: expected command\n", lineno);
                    return false;
                }
            }
        }

        if(e->u.menu.count >= capacity)
        {
            capacity *= 2;
            menu_entry *n = realloc(e->u.menu.entries, capacity * sizeof(menu_entry));
            if(!n) return false;
            e->u.menu.entries = n;
        }

        e->u.menu.entries[e->u.menu.count++] = me;
    }

    fprintf(stderr, "srsc: line %d: unexpected EOF in MENU\n", lineno);
    return false;
}

static bool parse_script(script *s, const char *filename)
{
    FILE *f = fopen(filename, "r");
    if(!f)
    {
        fprintf(stderr, "srsc: cannot open %s\n", filename);
        return false;
    }

    s->entries = NULL;
    s->current_language = 0;

    char line[MAX_LINE];
    int  lineno = 0;
    bool ok = true;

    while(fgets(line, sizeof(line), f))
    {
        lineno++;
        char *p = skip_ws(line);
        if(*p == ';' || *p == 0) continue;

        uint32_t number;

        if(strncmp(p, "LANGUAGE", 8) == 0)
        {
            p += 8;
            uint32_t lang;
            if(!parse_uint(&p, &lang)) { fprintf(stderr, "srsc: line %d: expected language ID\n", lineno); ok = false; break; }
            s->current_language = (uint16_t)lang;
        }
        else if(strncmp(p, "STRINGTABLE", 11) == 0)
        {
            p += 11;
            if(!parse_uint(&p, &number) || !parse_stringtable(s, f, number, &lineno)) { ok = false; break; }
        }
        else if(strncmp(p, "DIALOG", 6) == 0)
        {
            p += 6;
            if(!parse_uint(&p, &number) || !parse_dialog(s, f, number, &lineno)) { ok = false; break; }
        }
        else if(strncmp(p, "MENU", 4) == 0)
        {
            p += 4;
            if(!parse_uint(&p, &number) || !parse_menu(s, f, number, &lineno)) { ok = false; break; }
        }
        else if(strncmp(p, "ICON", 4) == 0)
        {
            p += 4;
            char *file;
            if(!parse_uint(&p, &number) || !parse_string(&p, &file)) { fprintf(stderr, "srsc: line %d: ICON needs number and file\n", lineno); ok = false; break; }
            resource_entry *e = new_entry(s, ENTRY_ICON, number);
            if(!e) { ok = false; break; }
            e->u.file.filename = file;
        }
        else if(strncmp(p, "IMAGE", 5) == 0)
        {
            p += 5;
            char *file;
            if(!parse_uint(&p, &number) || !parse_string(&p, &file)) { fprintf(stderr, "srsc: line %d: IMAGE needs number and file\n", lineno); ok = false; break; }
            resource_entry *e = new_entry(s, ENTRY_IMAGE, number);
            if(!e) { ok = false; break; }
            e->u.file.filename = file;
        }
        else if(strncmp(p, "FONT", 4) == 0)
        {
            p += 4;
            char *file;
            if(!parse_uint(&p, &number) || !parse_string(&p, &file)) { fprintf(stderr, "srsc: line %d: FONT needs number and file\n", lineno); ok = false; break; }
            resource_entry *e = new_entry(s, ENTRY_FONT, number);
            if(!e) { ok = false; break; }
            e->u.file.filename = file;
        }
        else if(strncmp(p, "DATA", 4) == 0)
        {
            p += 4;
            char *file;
            if(!parse_uint(&p, &number) || !parse_string(&p, &file)) { fprintf(stderr, "srsc: line %d: DATA needs number and file\n", lineno); ok = false; break; }
            resource_entry *e = new_entry(s, ENTRY_DATA, number);
            if(!e) { ok = false; break; }
            e->u.file.filename = file;
        }
        else
        {
            fprintf(stderr, "srsc: line %d: unknown statement\n", lineno);
            ok = false;
            break;
        }
    }

    fclose(f);
    return ok;
}

/* ----- SRES data builders. */

static bool build_stringtable_data(resource_entry *e, buffer *out)
{
    string_entry *entries = e->u.stringtable.entries;
    size_t        count   = e->u.stringtable.count;

    /* Sort by ID. */
    for(size_t i = 0; i < count; i++)
        for(size_t j = i + 1; j < count; j++)
            if(entries[j].id < entries[i].id)
            {
                string_entry tmp = entries[i]; entries[i] = entries[j]; entries[j] = tmp;
            }

    buffer payload;
    buf_init(&payload);

    buf_put32(&payload, (uint32_t)count);

    size_t entries_off = payload.size;
    for(size_t i = 0; i < count; i++)
    {
        buf_put32(&payload, entries[i].id);
        buf_put32(&payload, 0);  /* Offset placeholder. */
    }

    for(size_t i = 0; i < count; i++)
    {
        uint32_t offset = (uint32_t)payload.size;
        buf_put(&payload, entries[i].text, strlen(entries[i].text) + 1);
        put32(payload.data + entries_off + i * 8 + 4, offset);
    }

    buf_put32(out, SRES_SIGNATURE);
    buf_put16(out, SRES_VERSION);
    buf_put16(out, RESTYPE_STRING);
    buf_put32(out, (uint32_t)payload.size);
    buf_put32(out, 0);
    buf_put(out, payload.data, payload.size);

    buf_free(&payload);
    return true;
}

static bool build_dialog_data(resource_entry *e, buffer *out)
{
    dialog_object *objects = e->u.dialog.objects;
    size_t         count   = e->u.dialog.count;

    buffer payload;
    buf_init(&payload);

    buf_put32(&payload, (uint32_t)count);

    size_t objects_off = payload.size;
    buf_zeros(&payload, count * RSRC_OBJ_SIZE);

    for(size_t i = 0; i < count; i++)
    {
        uint8_t *obj = payload.data + objects_off + i * RSRC_OBJ_SIZE;

        put16(obj + 0, RSRC_OBJ_NONE);  /* next */
        put16(obj + 2, RSRC_OBJ_NONE);  /* child */
        put16(obj + 4, RSRC_OBJ_NONE);  /* last */
        put16(obj + 6, objects[i].kind);
        put16(obj + 8, objects[i].flags);
        put16(obj + 10, 0);              /* state */
        put16(obj + 12, objects[i].x);
        put16(obj + 14, objects[i].y);
        put16(obj + 16, objects[i].w);
        put16(obj + 18, objects[i].h);

        if(objects[i].text)
        {
            uint32_t offset = (uint32_t)payload.size;
            buf_put(&payload, objects[i].text, strlen(objects[i].text) + 1);

            /* Adding the text may have moved the payload, and the record with it. */
            obj = payload.data + objects_off + i * RSRC_OBJ_SIZE;
            put32(obj + 20, offset);
        }
        else
            put32(obj + 20, 0xFFFFFFFFu);

        put32(obj + 24, objects[i].value);
        /* Bytes 28-39: key, modifiers, reserved, padding — all zero. */
    }

    buf_put32(out, SRES_SIGNATURE);
    buf_put16(out, SRES_VERSION);
    buf_put16(out, RESTYPE_TREE);
    buf_put32(out, (uint32_t)payload.size);
    buf_put32(out, 0);
    buf_put(out, payload.data, payload.size);

    buf_free(&payload);
    return true;
}

static bool build_menu_data(resource_entry *e, buffer *out)
{
    menu_entry *entries = e->u.menu.entries;
    size_t      count   = e->u.menu.count;

    buffer payload;
    buf_init(&payload);

    buf_put32(&payload, (uint32_t)count);

    size_t entries_off = payload.size;
    for(size_t i = 0; i < count; i++)
    {
        buf_put16(&payload, (uint16_t)entries[i].depth);
        buf_put16(&payload, entries[i].separator ? OBJ_FLAG_SEPARATOR : 0);
        buf_put32(&payload, entries[i].command);
        buf_put32(&payload, 0);  /* Text offset placeholder. */
    }

    for(size_t i = 0; i < count; i++)
    {
        if(entries[i].text)
        {
            uint32_t offset = (uint32_t)payload.size;
            buf_put(&payload, entries[i].text, strlen(entries[i].text) + 1);
            put32(payload.data + entries_off + i * 12 + 8, offset);
        }
        else
            put32(payload.data + entries_off + i * 12 + 8, 0xFFFFFFFFu);
    }

    buf_put32(out, SRES_SIGNATURE);
    buf_put16(out, SRES_VERSION);
    buf_put16(out, RESTYPE_MENU);
    buf_put32(out, (uint32_t)payload.size);
    buf_put32(out, 0);
    buf_put(out, payload.data, payload.size);

    buf_free(&payload);
    return true;
}

static bool read_file(const char *filename, buffer *out)
{
    FILE *f = fopen(filename, "rb");
    if(!f) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if(size < 0) { fclose(f); return false; }
    if(!buf_reserve(out, (size_t)size)) { fclose(f); return false; }
    size_t rd = fread(out->data, 1, (size_t)size, f);
    fclose(f);
    if(rd != (size_t)size) return false;
    out->size = (size_t)size;
    return true;
}

static bool build_file_data(resource_entry *e, uint16_t type, buffer *out)
{
    buffer file_data;
    buf_init(&file_data);

    if(!read_file(e->u.file.filename, &file_data))
    {
        fprintf(stderr, "srsc: cannot read %s\n", e->u.file.filename);
        buf_free(&file_data);
        return false;
    }

    buf_put32(out, SRES_SIGNATURE);
    buf_put16(out, SRES_VERSION);
    buf_put16(out, type);
    buf_put32(out, (uint32_t)file_data.size);
    buf_put32(out, 0);
    buf_put(out, file_data.data, file_data.size);

    buf_free(&file_data);
    return true;
}

/* ----- .rsrc section builder.
 *
 * Two phases:
 *   1. Build all SRES data blobs and collect them into a sorted list.
 *   2. Calculate the layout (all offsets), then write the section sequentially.
 *
 * Section layout:
 *   [root directory + entries]
 *   [type directories + entries]
 *   [name directories + entries]
 *   [data entries]
 *   [Unicode type name strings]
 *   [padding to 8]
 *   [SRES data blobs]
 */

typedef struct
{
    uint16_t type;
    uint32_t number;
    uint16_t language;
    buffer   sres;       /* SRES header + payload. */
    uint32_t data_off;   /* Offset of this SRES blob within the section. */
} built_resource;

static int compare_built(const void *a, const void *b)
{
    const built_resource *ra = a, *rb = b;
    if(ra->type != rb->type) return (int)ra->type - (int)rb->type;
    if(ra->number != rb->number) return (int)(ra->number - rb->number);
    return (int)ra->language - (int)rb->language;
}

static bool build_rsrc_section(script *s, buffer *out)
{
    /* Phase 1: build all SRES data blobs. */
    size_t         capacity = 16;
    built_resource *res = malloc(capacity * sizeof(built_resource));
    size_t         count = 0;

    for(resource_entry *e = s->entries; e; e = e->next)
    {
        if(e->kind == ENTRY_ICON) continue;

        uint16_t type;
        buffer   data;
        buf_init(&data);
        bool     ok = false;

        switch(e->kind)
        {
            case ENTRY_STRINGTABLE: type = RESTYPE_STRING; ok = build_stringtable_data(e, &data); break;
            case ENTRY_DIALOG:      type = RESTYPE_TREE;   ok = build_dialog_data(e, &data); break;
            case ENTRY_MENU:        type = RESTYPE_MENU;   ok = build_menu_data(e, &data); break;
            case ENTRY_IMAGE:       type = RESTYPE_IMAGE;  ok = build_file_data(e, type, &data); break;
            case ENTRY_FONT:        type = RESTYPE_FONT;   ok = build_file_data(e, type, &data); break;
            case ENTRY_DATA:        type = RESTYPE_DATA;   ok = build_file_data(e, type, &data); break;
            default:                buf_free(&data); continue;
        }

        if(!ok) { buf_free(&data); free(res); return false; }

        if(count >= capacity)
        {
            capacity *= 2;
            built_resource *n = realloc(res, capacity * sizeof(built_resource));
            if(!n) { buf_free(&data); free(res); return false; }
            res = n;
        }

        res[count].type = type;
        res[count].number = e->number;
        res[count].language = e->language;
        res[count].sres = data;
        res[count].data_off = 0;
        count++;
    }

    if(count == 0)
    {
        free(res);
        return true;
    }

    qsort(res, count, sizeof(built_resource), compare_built);

    /* Phase 2: calculate layout. */

    /* Group by type. */
    uint16_t types[16];
    size_t   type_count = 0;
    for(size_t i = 0; i < count; i++)
    {
        bool found = false;
        for(size_t j = 0; j < type_count; j++)
            if(types[j] == res[i].type) { found = true; break; }
        if(!found && type_count < 16)
            types[type_count++] = res[i].type;
    }

    /* For each type, group by number. For each (type, number), count languages. */
    /* We'll store per-type info in arrays. */

    typedef struct
    {
        uint32_t number;
        size_t   first_res;   /* First index in res[] with this (type, number). */
        size_t   lang_count;
        size_t   name_dir_off;   /* Offset of name directory. */
        size_t   data_entries_off; /* Offset of this number's data entries. */
    } number_info;

    typedef struct
    {
        uint16_t     type;
        size_t       type_dir_off;
        size_t       name_string_off;
        number_info  numbers[256];
        size_t       number_count;
    } type_info;

    type_info type_infos[16];
    memset(type_infos, 0, sizeof(type_infos));

    for(size_t t = 0; t < type_count; t++)
    {
        type_infos[t].type = types[t];

        /* Collect unique numbers for this type. */
        for(size_t i = 0; i < count; i++)
        {
            if(res[i].type != types[t]) continue;

            bool found = false;
            for(size_t n = 0; n < type_infos[t].number_count; n++)
                if(type_infos[t].numbers[n].number == res[i].number)
                {
                    found = true;
                    type_infos[t].numbers[n].lang_count++;
                    break;
                }

            if(!found && type_infos[t].number_count < 256)
            {
                number_info *ni = &type_infos[t].numbers[type_infos[t].number_count];
                ni->number = res[i].number;
                ni->first_res = i;
                ni->lang_count = 1;
                type_infos[t].number_count++;
            }
        }
    }

    /* Calculate sizes and assign offsets. */
    size_t offset = 0;

    /* Root directory. */
    size_t root_off = offset;
    offset += PE_RES_DIR_SIZE + type_count * PE_RES_ENTRY_SIZE;

    /* Type directories. */
    for(size_t t = 0; t < type_count; t++)
    {
        type_infos[t].type_dir_off = offset;
        offset += PE_RES_DIR_SIZE + type_infos[t].number_count * PE_RES_ENTRY_SIZE;
    }

    /* Name directories. */
    for(size_t t = 0; t < type_count; t++)
        for(size_t n = 0; n < type_infos[t].number_count; n++)
        {
            type_infos[t].numbers[n].name_dir_off = offset;
            offset += PE_RES_DIR_SIZE + type_infos[t].numbers[n].lang_count * PE_RES_ENTRY_SIZE;
        }

    /* Data entries. */
    for(size_t t = 0; t < type_count; t++)
        for(size_t n = 0; n < type_infos[t].number_count; n++)
        {
            type_infos[t].numbers[n].data_entries_off = offset;
            offset += type_infos[t].numbers[n].lang_count * PE_RES_DATA_SIZE;
        }

    /* Unicode type name strings. */
    for(size_t t = 0; t < type_count; t++)
    {
        type_infos[t].name_string_off = offset;
        const char *name = restype_names[types[t]];
        offset += 2 + strlen(name) * 2;
    }

    /* Padding to 8-byte alignment for SRES data. */
    while(offset % 8) offset++;

    /* SRES data blobs. */
    for(size_t i = 0; i < count; i++)
    {
        res[i].data_off = (uint32_t)offset;
        offset += res[i].sres.size;
    }

    size_t total_size = offset;

    /* Phase 3: write the section. */
    buf_reserve(out, total_size);
    memset(out->data, 0, total_size);
    out->size = total_size;

    /* Write root directory. */
    uint8_t *root = out->data + root_off;
    put16(root + 12, (uint16_t)type_count);  /* Named entries. */
    put16(root + 14, 0);                      /* ID entries. */

    for(size_t t = 0; t < type_count; t++)
    {
        uint8_t *e = root + PE_RES_DIR_SIZE + t * PE_RES_ENTRY_SIZE;
        put32(e, PE_RES_FLAG_NAME | (uint32_t)type_infos[t].name_string_off);
        put32(e + 4, PE_RES_FLAG_DIR | (uint32_t)type_infos[t].type_dir_off);
    }

    /* Write Unicode type name strings. */
    for(size_t t = 0; t < type_count; t++)
    {
        const char *name = restype_names[types[t]];
        uint8_t    *p = out->data + type_infos[t].name_string_off;
        size_t      len = strlen(name);
        put16(p, (uint16_t)len);
        for(size_t i = 0; i < len; i++)
            put16(p + 2 + i * 2, (uint8_t)name[i]);
    }

    /* Write type directories, name directories, and data entries. */
    for(size_t t = 0; t < type_count; t++)
    {
        uint8_t *tdir = out->data + type_infos[t].type_dir_off;
        put16(tdir + 12, 0);
        put16(tdir + 14, (uint16_t)type_infos[t].number_count);

        for(size_t n = 0; n < type_infos[t].number_count; n++)
        {
            number_info *ni = &type_infos[t].numbers[n];

            /* Type directory entry. */
            uint8_t *te = tdir + PE_RES_DIR_SIZE + n * PE_RES_ENTRY_SIZE;
            put32(te, ni->number);
            put32(te + 4, PE_RES_FLAG_DIR | (uint32_t)ni->name_dir_off);

            /* Name directory. */
            uint8_t *ndir = out->data + ni->name_dir_off;
            put16(ndir + 12, 0);
            put16(ndir + 14, (uint16_t)ni->lang_count);

            /* Collect languages for this (type, number), sorted. */
            uint16_t langs[32];
            size_t   lang_idx[32];
            size_t   lc = 0;

            for(size_t i = ni->first_res; i < count; i++)
            {
                if(res[i].type != types[t] || res[i].number != ni->number) break;
                langs[lc] = res[i].language;
                lang_idx[lc] = i;
                lc++;
            }

            /* Sort by language. */
            for(size_t a = 0; a < lc; a++)
                for(size_t b = a + 1; b < lc; b++)
                    if(langs[b] < langs[a])
                    {
                        uint16_t tmpl = langs[a]; langs[a] = langs[b]; langs[b] = tmpl;
                        size_t tmpi = lang_idx[a]; lang_idx[a] = lang_idx[b]; lang_idx[b] = tmpi;
                    }

            /* Write name directory entries and data entries. */
            for(size_t l = 0; l < lc; l++)
            {
                /* Name directory entry. */
                uint8_t *ne = ndir + PE_RES_DIR_SIZE + l * PE_RES_ENTRY_SIZE;
                put32(ne, langs[l]);
                put32(ne + 4, (uint32_t)(ni->data_entries_off + l * PE_RES_DATA_SIZE));

                /* Data entry. */
                uint8_t *de = out->data + ni->data_entries_off + l * PE_RES_DATA_SIZE;
                built_resource *br = &res[lang_idx[l]];
                put32(de, br->data_off);
                put32(de + 4, (uint32_t)br->sres.size);
                put32(de + 8, 0);
                put32(de + 12, 0);
            }
        }
    }

    /* Write SRES data blobs. */
    for(size_t i = 0; i < count; i++)
        memcpy(out->data + res[i].data_off, res[i].sres.data, res[i].sres.size);

    /* Free. */
    for(size_t i = 0; i < count; i++)
        buf_free(&res[i].sres);
    free(res);

    return true;
}

/* ----- .icon section builder. */

static bool build_icon_section(script *s, buffer *out)
{
    size_t count = 0;
    for(resource_entry *e = s->entries; e; e = e->next)
        if(e->kind == ENTRY_ICON) count++;

    if(count == 0) return true;

    buf_put(out, "ICON", 4);
    buf_put16(out, 1);
    buf_put16(out, (uint16_t)count);

    size_t entries_off = out->size;
    buf_zeros(out, count * 16);

    size_t idx = 0;
    for(resource_entry *e = s->entries; e; e = e->next)
    {
        if(e->kind != ENTRY_ICON) continue;

        buffer file_data;
        buf_init(&file_data);

        if(!read_file(e->u.file.filename, &file_data))
        {
            fprintf(stderr, "srsc: cannot read icon %s\n", e->u.file.filename);
            buf_free(&file_data);
            return false;
        }

        uint16_t kind = 2;  /* PNG. */
        const char *ext = strrchr(e->u.file.filename, '.');
        if(ext && (strcmp(ext, ".svg") == 0 || strcmp(ext, ".SVG") == 0))
            kind = 1;

        /* A PNG's size, from its IHDR chunk, which follows the signature: the host chooses the PNG of the size it
         * draws at. An SVG has none, being drawn at any. */
        uint16_t width = 0, height = 0;

        if(kind == 2 && file_data.size >= 24 && memcmp(file_data.data + 12, "IHDR", 4) == 0)
        {
            const uint8_t *ihdr = file_data.data + 16;
            uint32_t       w    = (uint32_t)ihdr[0] << 24 | (uint32_t)ihdr[1] << 16 | (uint32_t)ihdr[2] << 8 | ihdr[3];
            uint32_t       h    = (uint32_t)ihdr[4] << 24 | (uint32_t)ihdr[5] << 16 | (uint32_t)ihdr[6] << 8 | ihdr[7];

            width  = w > 0xFFFF ? 0xFFFF : (uint16_t)w;
            height = h > 0xFFFF ? 0xFFFF : (uint16_t)h;
        }

        uint32_t offset = (uint32_t)out->size;
        buf_put(out, file_data.data, file_data.size);

        uint8_t *entry = out->data + entries_off + idx * 16;
        put16(entry + 0, (uint16_t)e->number);
        put16(entry + 2, kind);
        put16(entry + 4, width);
        put16(entry + 6, height);
        put32(entry + 8, offset);
        put32(entry + 12, (uint32_t)file_data.size);

        buf_free(&file_data);
        idx++;
    }

    return true;
}

/* ----- C header generator. */

static bool write_header(script *s, const char *filename)
{
    FILE *f = fopen(filename, "w");
    if(!f)
    {
        fprintf(stderr, "srsc: cannot write %s\n", filename);
        return false;
    }

    fprintf(f, "/* Generated by SRSC. Do not edit. */\n\n");
    fprintf(f, "#ifndef SAPPHRES_H\n#define SAPPHRES_H\n\n");

    for(resource_entry *e = s->entries; e; e = e->next)
    {
        const char *prefix = "SAPP_RES";
        switch(e->kind)
        {
            case ENTRY_STRINGTABLE: prefix = "SAPP_STR"; break;
            case ENTRY_DIALOG:      prefix = "SAPP_DLG"; break;
            case ENTRY_MENU:        prefix = "SAPP_MENU"; break;
            case ENTRY_ICON:        prefix = "SAPP_ICON"; break;
            case ENTRY_IMAGE:       prefix = "SAPP_IMG"; break;
            case ENTRY_FONT:        prefix = "SAPP_FONT"; break;
            case ENTRY_DATA:        prefix = "SAPP_DATA"; break;
        }

        fprintf(f, "#define %s_%u %u\n", prefix, e->number, e->number);

        if(e->kind == ENTRY_STRINGTABLE)
            for(size_t i = 0; i < e->u.stringtable.count; i++)
                fprintf(f, "#define %s_%u_%u %u\n", prefix, e->number,
                        e->u.stringtable.entries[i].id, e->u.stringtable.entries[i].id);
    }

    fprintf(f, "\n#endif\n");
    fclose(f);
    return true;
}

/* ----- COFF object output (D344).
 *
 * Writes the .rsrc and .icon section binaries as a Microsoft COFF object (AMD64), so the linker merges them
 * into the program as any object, instead of embedding raw section binaries afterwards. Sections without
 * content are left out. lld sets the PE resource data directory from the .rsrc section, which is how
 * Sapphire's resource reader finds it; the .icon section is found by name in the section table. */

#define COFF_MACHINE_AMD64        0x8664u
#define COFF_HEADER_SIZE          20u
#define COFF_SECTION_HEADER_SIZE  40u
#define COFF_SCN_INITIALIZED_DATA 0x00000040u
#define COFF_SCN_MEM_READ         0x40000000u
#define COFF_SCN_ALIGN_16BYTES    0x00500000u

static bool write_coff(const char *filename, const buffer *rsrc, const buffer *icon)
{
    const buffer *data[2] = { rsrc, icon };
    const char   *name[2] = { ".rsrc", ".icon" };
    uint32_t      size[2] = { rsrc ? (uint32_t)rsrc->size : 0u, icon ? (uint32_t)icon->size : 0u };
    int           index[2];
    int           count = 0;

    for(int i = 0; i < 2; i++)
        if(size[i] > 0) index[count++] = i;

    uint32_t offset = (COFF_HEADER_SIZE + (uint32_t)count * COFF_SECTION_HEADER_SIZE + 15u) & ~15u;
    uint32_t ptr[2] = { 0, 0 };

    for(int k = 0; k < count; k++)
    {
        ptr[k] = offset;
        offset += (size[index[k]] + 15u) & ~15u;
    }
    uint32_t symtab = offset;

    buffer out;
    buf_init(&out);
    bool ok = true;

    /* COFF header: AMD64, no optional header, no symbols, deterministic timestamp. */
    ok = ok && buf_put16(&out, COFF_MACHINE_AMD64);
    ok = ok && buf_put16(&out, (uint16_t)count);
    ok = ok && buf_put32(&out, 0);          /* TimeDateStamp */
    ok = ok && buf_put32(&out, symtab);     /* PointerToSymbolTable */
    ok = ok && buf_put32(&out, 0);          /* NumberOfSymbols */
    ok = ok && buf_put16(&out, 0);          /* SizeOfOptionalHeader */
    ok = ok && buf_put16(&out, 0);          /* Characteristics */

    for(int k = 0; ok && k < count; k++)
    {
        int      i = index[k];
        uint8_t  sh[COFF_SECTION_HEADER_SIZE];
        memset(sh, 0, sizeof(sh));
        memcpy(sh, name[i], strlen(name[i]));
        put32(sh + 16, size[i]);             /* SizeOfRawData */
        put32(sh + 20, ptr[k]);              /* PointerToRawData */
        put32(sh + 36, COFF_SCN_ALIGN_16BYTES | COFF_SCN_INITIALIZED_DATA | COFF_SCN_MEM_READ);
        ok = buf_put(&out, sh, sizeof(sh));
    }

    for(int k = 0; ok && k < count; k++)
    {
        int i = index[k];
        ok = buf_zeros(&out, ptr[k] - (uint32_t)out.size) &&
             buf_put(&out, data[i]->data, size[i]);
    }

    /* Empty symbol table, then the string table's size field alone. */
    ok = ok && buf_zeros(&out, symtab - (uint32_t)out.size);
    ok = ok && buf_put32(&out, 4);

    if(ok)
    {
        FILE *f = fopen(filename, "wb");
        if(!f)
        {
            fprintf(stderr, "srsc: cannot write %s\n", filename);
            ok = false;
        }
        else
        {
            ok = fwrite(out.data, 1, out.size, f) == out.size;
            if(fclose(f) != 0) ok = false;
            if(!ok) fprintf(stderr, "srsc: cannot write %s\n", filename);
        }
    }

    buf_free(&out);
    return ok;
}

/* ----- Main. */

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s <script.srs> [--rsrc <out.bin>] [--icon <out.bin>] [--coff <out.obj>] [--header <out.h>]\n", prog);
    exit(1);
}

int main(int argc, char **argv)
{
    const char *script_file = NULL;
    const char *rsrc_out = NULL;
    const char *icon_out = NULL;
    const char *coff_out = NULL;
    const char *header_out = NULL;

    for(int i = 1; i < argc; i++)
    {
        if(strcmp(argv[i], "--rsrc") == 0 && i + 1 < argc)
            rsrc_out = argv[++i];
        else if(strcmp(argv[i], "--icon") == 0 && i + 1 < argc)
            icon_out = argv[++i];
        else if(strcmp(argv[i], "--coff") == 0 && i + 1 < argc)
            coff_out = argv[++i];
        else if(strcmp(argv[i], "--header") == 0 && i + 1 < argc)
            header_out = argv[++i];
        else if(argv[i][0] != '-')
            script_file = argv[i];
        else
            usage(argv[0]);
    }

    if(!script_file || (!rsrc_out && !coff_out))
        usage(argv[0]);

    script s;
    if(!parse_script(&s, script_file))
        return 1;

    buffer rsrc;
    buf_init(&rsrc);

    if(!build_rsrc_section(&s, &rsrc))
    {
        fprintf(stderr, "srsc: failed to build .rsrc section\n");
        return 1;
    }

    if(rsrc_out)
    {
        FILE *f = fopen(rsrc_out, "wb");
        if(!f)
        {
            fprintf(stderr, "srsc: cannot write %s\n", rsrc_out);
            return 1;
        }
        fwrite(rsrc.data, 1, rsrc.size, f);
        fclose(f);
    }

    buffer icon;
    buf_init(&icon);

    if(icon_out || coff_out)
    {
        if(!build_icon_section(&s, &icon))
        {
            fprintf(stderr, "srsc: failed to build .icon section\n");
            return 1;
        }

        if(icon_out && icon.size > 0)
        {
            FILE *f = fopen(icon_out, "wb");
            if(!f)
            {
                fprintf(stderr, "srsc: cannot write %s\n", icon_out);
                return 1;
            }
            fwrite(icon.data, 1, icon.size, f);
            fclose(f);
        }
    }

    if(coff_out && !write_coff(coff_out, &rsrc, icon.size > 0 ? &icon : NULL))
    {
        buf_free(&icon);
        buf_free(&rsrc);
        return 1;
    }

    buf_free(&icon);
    buf_free(&rsrc);

    if(header_out && !write_header(&s, header_out))
        return 1;

    return 0;
}
