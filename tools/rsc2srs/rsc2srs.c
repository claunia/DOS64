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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file rsc2srs.c
 * @brief rsc2srs: converts a PC GEM .RSC resource file to a Sapphire .SRS script (D344).
 *
 * Reads a GEM .RSC file (Digital Research's GEM resource format, as used by PC GEM and
 * FreeGEM, little-endian) and writes a .SRS (Sapphire Resource Script) file that SRSC
 * compiles into the .rsrc and .icon sections of a Sapphire program. Built for the host
 * and for DOS64. Atari ST .RSC files are big-endian and are refused.
 *
 * The PC GEM .RSC format (verified against the FreeGEM sources and EmuTOS's rsrc_load):
 *
 *   RSHDR (36 bytes, 18 little-endian WORDs): version, offsets to the OBJECT, TEDINFO,
 *   ICONBLK, BITBLK, free-string, string-data, image-data, free-image and tree-index
 *   arrays, the counts of each, and the total file size. All offsets are WORDs from the
 *   file start, so a .RSC file is smaller than 64 KiB.
 *
 *   OBJECT (24 bytes): ob_next, ob_head, ob_tail (WORDs), ob_type, ob_flags, ob_state
 *   (UWORDs), ob_spec (LONG), ob_x, ob_y, ob_width, ob_height (UWORDs).
 *
 *   The links ob_next/ob_head/ob_tail are indices relative to the tree's root object
 *   (absolute index = root index + link), -1 for none; this is true in the file and in
 *   memory alike. Sibling lists are circular: the last child's ob_next points back to
 *   its parent, so the children of an object are iterated from ob_head to ob_tail
 *   inclusive. Child coordinates are relative to the parent.
 *
 *   Each coordinate WORD packs the character-cell count in the low byte and a signed
 *   pixel offset in the high byte: pixels = cells * cell size + offset. A width of 80
 *   cells means the full screen width. GEM's loader converts these to pixels at load
 *   time; rsc2srs does the same with the cell size given on the command line.
 *
 *   ob_spec is a LONG offset from the file start for G_TEXT, G_BOXTEXT, G_FTEXT and
 *   G_FBOXTEXT (to a TEDINFO), G_BUTTON, G_STRING and G_TITLE (to a string), G_ICON (to
 *   an ICONBLK) and G_IMAGE (to a BITBLK); it is a raw value (colour, character) for
 *   G_BOX, G_IBOX and G_BOXCHAR, and a USERBLK for G_USERDEF.
 *
 *   TEDINFO (28 bytes): te_ptext, te_ptmplt, te_pvalid (LONG offsets), te_font,
 *   te_junk1, te_just, te_color, te_junk2, te_thickness, te_txtlen, te_tmplen (WORDs).
 *
 *   ICONBLK (34 bytes): ib_pmask, ib_pdata, ib_ptext (LONG offsets) and 11 WORDs.
 *
 *   BITBLK (14 bytes): bi_pdata (LONG offset), bi_wb, bi_hl, bi_x, bi_y, bi_color (WORDs).
 *
 *   The tree index is a LONG array: rsh_ntree offsets from the file start to each
 *   tree's root OBJECT. The free strings are a LONG array of offsets to NUL-terminated
 *   strings in the string data area.
 *
 * What is converted:
 *   - Free strings become a STRINGTABLE (GEM free string i becomes id i+1).
 *   - A tree containing G_TITLE objects becomes a MENU: the titles in tree order, and
 *     under each title the items of the pull-down box whose absolute x aligns with the
 *     title's (PC GEM keeps the pull-downs under a desktop box, Atari GEM under the
 *     title itself; both are matched by x). Dash-only items become SEPARATOR and every
 *     text item gets the command <object index + 1> (GEM does not use the SELECTABLE
 *     flag in menu trees); disabled items are noted in comments.
 *   - Any other tree becomes a DIALOG: the root box as the background, then every
 *     object with its absolute pixel coordinates. G_BOX/G_IBOX become BOX, text objects
 *     become TEXT, G_BUTTON becomes BUTTON (command <object index + 1>), G_FTEXT and
 *     G_FBOXTEXT become FIELD (maximum length: the larger of the TEDINFO's text and
 *     template buffer lengths, minus the NUL). Images, icons,
 *     G_BOXCHAR and user-defined objects are listed as comments, not converted.
 *   - GEM PC marks keyboard shortcuts with '_' before the letter; it is converted to
 *     Sapphire's '&'. Object flags and states are not converted; disabled objects are
 *     noted in comments.
 *
 * Usage:
 *   rsc2srs <input.rsc> --output <output.srs> [--base <number>]
 *          [--char-w <pixels>] [--char-h <pixels>] [--screen-w <pixels>] [--screen-h <pixels>]
 *
 * --base sets the first resource number (default 1); the string table and the trees
 * take consecutive numbers from it. The cell size defaults to 8x8 pixels and the
 * screen to 640x200 (PC GEM's CGA mode).
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

/* ----- Little-endian readers. */

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* ----- GEM RSC structures (packed, little-endian). */

#define RSHDR_SIZE     36
#define OBJECT_SIZE    24
#define TEDINFO_SIZE   28
#define ICONBLK_SIZE   34
#define BITBLK_SIZE    14

/* RSHDR field offsets. */
#define RSH_VRSN     0
#define RSH_OBJECT   2
#define RSH_TEDINFO  4
#define RSH_ICONBLK  6
#define RSH_BITBLK   8
#define RSH_FRSTR    10
#define RSH_STRING   12
#define RSH_IMDATA   14
#define RSH_FRIMG    16
#define RSH_TRINDEX  18
#define RSH_NOBS     20
#define RSH_NTREE    22
#define RSH_NTED     24
#define RSH_NIB      26
#define RSH_NBB      28
#define RSH_NSTRING  30
#define RSH_NIMAGES  32
#define RSH_RSSIZE   34

/* OBJECT field offsets. */
#define OB_NEXT   0
#define OB_HEAD   2
#define OB_TAIL   4
#define OB_TYPE   6
#define OB_FLAGS  8
#define OB_STATE  10
#define OB_SPEC   12
#define OB_X      16
#define OB_Y      18
#define OB_WIDTH  20
#define OB_HEIGHT 22

/* TEDINFO field offsets. */
#define TE_PTEXT   0
#define TE_TXTLEN 24
#define TE_TMPLEN 26

/* ICONBLK field offsets. */
#define IB_PTEXT 8

/* BITBLK field offsets. */
#define BI_WB 4
#define BI_HL 6

/* GEM object types. */
#define G_BOX      20
#define G_TEXT     21
#define G_BOXTEXT  22
#define G_IMAGE    23
#define G_USERDEF  24
#define G_IBOX     25
#define G_BUTTON   26
#define G_BOXCHAR  27
#define G_STRING   28
#define G_FTEXT    29
#define G_FBOXTEXT 30
#define G_ICON     31
#define G_TITLE    32

/* GEM object flags. */
#define FL_HIDETREE   0x0080

/* GEM object states. */
#define ST_DISABLED 0x0008

#define MAX_DEPTH 64

/* ----- Options. */

typedef struct
{
    int base;
    int char_w, char_h;
    int screen_w, screen_h;
} options;

/* ----- The parsed RSC file. */

typedef struct
{
    uint8_t *data;
    size_t   size;

    uint16_t object_off, tedinfo_off, iconblk_off, bitblk_off;
    uint16_t frstr_off, string_off, imdata_off, frimg_off, trindex_off;
    uint16_t nobs, ntree, nted, nib, nbb, nstring, nimages, rssize, vrsn;
} rsc_file;

/* ----- Reading and validation. */

static bool rsc_read(rsc_file *r, const char *path)
{
    FILE *f = fopen(path, "rb");
    if(!f) { fprintf(stderr, "rsc2srs: cannot open %s\n", path); return false; }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if(size < RSHDR_SIZE)
    {
        fprintf(stderr, "rsc2srs: %s is too small to be a GEM .RSC file\n", path);
        fclose(f);
        return false;
    }

    r->data = malloc((size_t)size);
    if(!r->data) { fclose(f); return false; }

    if(fread(r->data, 1, (size_t)size, f) != (size_t)size)
    {
        fprintf(stderr, "rsc2srs: cannot read %s\n", path);
        free(r->data);
        fclose(f);
        return false;
    }
    fclose(f);

    r->size = (size_t)size;

    uint8_t *d = r->data;
    r->vrsn        = get16(d + RSH_VRSN);
    r->object_off  = get16(d + RSH_OBJECT);
    r->tedinfo_off = get16(d + RSH_TEDINFO);
    r->iconblk_off = get16(d + RSH_ICONBLK);
    r->bitblk_off  = get16(d + RSH_BITBLK);
    r->frstr_off   = get16(d + RSH_FRSTR);
    r->string_off  = get16(d + RSH_STRING);
    r->imdata_off  = get16(d + RSH_IMDATA);
    r->frimg_off   = get16(d + RSH_FRIMG);
    r->trindex_off = get16(d + RSH_TRINDEX);
    r->nobs        = get16(d + RSH_NOBS);
    r->ntree       = get16(d + RSH_NTREE);
    r->nted        = get16(d + RSH_NTED);
    r->nib         = get16(d + RSH_NIB);
    r->nbb         = get16(d + RSH_NBB);
    r->nstring     = get16(d + RSH_NSTRING);
    r->nimages     = get16(d + RSH_NIMAGES);
    r->rssize      = get16(d + RSH_RSSIZE);

    /* Validate every array against the file size. A big-endian (Atari ST) file fails
     * here, since its byte-swapped offsets point outside the file. */
    bool ok = r->nobs > 0 &&
              (size_t)r->object_off + (size_t)r->nobs * OBJECT_SIZE <= r->size &&
              (size_t)r->trindex_off + (size_t)r->ntree * 4 <= r->size &&
              (size_t)r->tedinfo_off + (size_t)r->nted * TEDINFO_SIZE <= r->size &&
              (size_t)r->iconblk_off + (size_t)r->nib * ICONBLK_SIZE <= r->size &&
              (size_t)r->bitblk_off + (size_t)r->nbb * BITBLK_SIZE <= r->size &&
              (size_t)r->frstr_off + (size_t)r->nstring * 4 <= r->size &&
              r->string_off < r->size;

    if(ok)
    {
        for(int t = 0; t < r->ntree; t++)
        {
            uint32_t root = get32(d + r->trindex_off + t * 4);
            if(root < r->object_off ||
               root >= (uint32_t)r->object_off + (uint32_t)r->nobs * OBJECT_SIZE ||
               (root - r->object_off) % OBJECT_SIZE != 0)
            {
                ok = false;
                break;
            }
        }
    }

    if(!ok)
    {
        fprintf(stderr, "rsc2srs: %s is not a valid little-endian PC GEM .RSC file\n"
                        "         (Atari ST .RSC files are big-endian and not supported)\n", path);
        free(r->data);
        r->data = NULL;
        return false;
    }

    return true;
}

/** Gets the OBJECT at the given absolute index. */
static const uint8_t *rsc_object(const rsc_file *r, int index)
{
    if(index < 0 || index >= r->nobs) return NULL;
    size_t off = (size_t)r->object_off + (size_t)index * OBJECT_SIZE;
    if(off + OBJECT_SIZE > r->size) return NULL;
    return r->data + off;
}

/** Reads a NUL-terminated string at the given file offset. */
static const char *rsc_string_at(const rsc_file *r, uint32_t offset)
{
    if(offset >= r->size) return NULL;
    const char *s = (const char *)(r->data + offset);
    size_t max = r->size - offset;
    if(!memchr(s, 0, max)) return NULL;
    return s;
}

/** Resolves a link WORD to an absolute object index (-1 for none). */
static int link_index(int root_index, int16_t link)
{
    if(link < 0) return -1;
    return root_index + link;
}

/** Decodes a packed coordinate WORD to pixels, clamped to the SRS uint16 range. */
static int coord_px(uint16_t word, int cell, int screen, bool is_width)
{
    int cells = word & 0xFF;
    int pix   = (int)(int8_t)(word >> 8);
    int v     = (is_width && cells == 80) ? screen : cells * cell;
    v += pix;
    if(v < 0) v = 0;
    if(v > 65535) v = 65535;
    return v;
}

/* ----- Decoded tree. */

typedef struct
{
    int      index;    /* absolute object index in the file */
    int      parent;   /* absolute parent index, -1 for the root */
    int      x, y, w, h;     /* pixels, relative to the parent */
    int      abs_x, abs_y;   /* pixels, accumulated from the tree root at 0,0 */
    uint16_t type, flags, state;
    uint32_t spec;
    const char *text;       /* decoded text, points into the file data, or NULL */
    uint32_t tedinfo_off;   /* TEDINFO offset for FIELD lengths, 0 if none */
    bool     hidden;        /* HIDETREE on this object or an ancestor */
} dec_obj;

/** Gets the text of an object according to its type; sets *tedinfo_off for TEDINFO types. */
static const char *object_text(const rsc_file *r, uint16_t type, uint32_t spec, uint32_t *tedinfo_off)
{
    *tedinfo_off = 0;

    if(spec == 0 || spec == 0xFFFFFFFFu)  /* no spec */
        return NULL;

    switch(type)
    {
        case G_BUTTON:
        case G_STRING:
        case G_TITLE:
            return rsc_string_at(r, spec);

        case G_TEXT:
        case G_BOXTEXT:
        case G_FTEXT:
        case G_FBOXTEXT:
            if((size_t)spec + TEDINFO_SIZE <= r->size)
            {
                *tedinfo_off = spec;
                return rsc_string_at(r, get32(r->data + spec + TE_PTEXT));
            }
            return NULL;

        case G_ICON:
            if((size_t)spec + ICONBLK_SIZE <= r->size)
                return rsc_string_at(r, get32(r->data + spec + IB_PTEXT));
            return NULL;

        default:
            return NULL;
    }
}

/** Recursively decodes an object and its children into the objs array. */
static void decode_object(const rsc_file *r, const options *opt, int root_index, int index, int parent,
                          int depth, int parent_abs_x, int parent_abs_y, bool parent_hidden,
                          dec_obj *objs, int *count, int max, uint8_t *visited)
{
    if(depth > MAX_DEPTH || *count >= max) return;
    if(index < 0 || index >= r->nobs || visited[index]) return;

    const uint8_t *o = rsc_object(r, index);
    if(!o) return;
    visited[index] = 1;

    dec_obj *d = &objs[*count];
    memset(d, 0, sizeof(*d));

    d->index  = index;
    d->parent = parent;
    d->type   = get16(o + OB_TYPE) & 0xFF;  /* the high byte holds attributes */
    d->flags  = get16(o + OB_FLAGS);
    d->state  = get16(o + OB_STATE);
    d->spec   = get32(o + OB_SPEC);
    d->x = coord_px(get16(o + OB_X), opt->char_w, opt->screen_w, false);
    d->y = coord_px(get16(o + OB_Y), opt->char_h, opt->screen_h, false);
    d->w = coord_px(get16(o + OB_WIDTH), opt->char_w, opt->screen_w, true);
    d->h = coord_px(get16(o + OB_HEIGHT), opt->char_h, opt->screen_h, false);
    /* The tree root sits at 0,0: its own x,y is its position on the GEM screen,
     * which a Sapphire dialog does not have. */
    if(parent < 0)
    {
        d->abs_x = 0;
        d->abs_y = 0;
    }
    else
    {
        d->abs_x = parent_abs_x + d->x;
        d->abs_y = parent_abs_y + d->y;
    }
    d->hidden = parent_hidden || (d->flags & FL_HIDETREE);
    d->text = object_text(r, d->type, d->spec, &d->tedinfo_off);

    (*count)++;

    /* Children: from ob_head to ob_tail inclusive, following ob_next. The last
     * child's ob_next points back to the parent (circular list), so stop at the
     * tail, at the parent, or after nobs steps (malformed file guard). */
    int child = link_index(root_index, (int16_t)get16(o + OB_HEAD));
    int last  = link_index(root_index, (int16_t)get16(o + OB_TAIL));
    int guard = 0;

    while(child >= 0 && child < r->nobs && guard++ < r->nobs)
    {
        decode_object(r, opt, root_index, child, index, depth + 1,
                      d->abs_x, d->abs_y, d->hidden, objs, count, max, visited);

        if(child == last) break;

        const uint8_t *c = rsc_object(r, child);
        if(!c) break;
        int next = link_index(root_index, (int16_t)get16(c + OB_NEXT));
        if(next == index || next == child) break;
        child = next;
    }
}

/* ----- .SRS emission helpers. */

/** Emits a string with SRS escaping; GEM PC '_' shortcut markers become Sapphire '&'. */
static void emit_text(FILE *out, const char *s)
{
    for(; *s; s++)
    {
        if(*s == '_' && isalnum((unsigned char)s[1]))
        {
            fputc('&', out);
            continue;
        }
        switch(*s)
        {
            case '"':  fputs("\\\"", out); break;
            case '\\': fputs("\\\\", out); break;
            case '\n': fputs("\\n", out); break;
            case '\t': fputs("\\t", out); break;
            case '\r': break;
            default:
                if(isprint((unsigned char)*s) || (unsigned char)*s >= 0x80)
                    fputc(*s, out);
                break;
        }
    }
}

/** Emits text inside a comment, with control characters replaced by spaces. */
static void emit_comment_text(FILE *out, const char *s)
{
    for(; *s; s++)
        fputc(isprint((unsigned char)*s) || (unsigned char)*s >= 0x80 ? *s : ' ', out);
}

/** True when the string is only dashes (a GEM menu separator), ignoring surrounding spaces. */
static bool is_dashes(const char *s)
{
    while(*s == ' ') s++;
    int n = 0;
    for(const char *p = s; *p && *p != ' '; p++)
    {
        if(*p != '-') return false;
        n++;
    }
    return n >= 2;
}

/** True for object types that carry a text item inside a menu pull-down. */
static bool is_text_item(uint16_t type)
{
    switch(type)
    {
        case G_STRING:
        case G_BUTTON:
        case G_TEXT:
        case G_BOXTEXT:
        case G_FTEXT:
        case G_FBOXTEXT:
        case G_BOXCHAR:
            return true;
        default:
            return false;
    }
}

/* ----- Conversion. */

static bool convert(const rsc_file *r, const char *input, const char *output, const options *opt)
{
    FILE *out = fopen(output, "w");
    if(!out)
    {
        fprintf(stderr, "rsc2srs: cannot write %s\n", output);
        return false;
    }

    fprintf(out, "; Converted from GEM .RSC by rsc2srs (D344).\n");
    fprintf(out, "; Source: %s (%u objects, %u trees, %u free strings, %u TEDINFOs, %u icon blocks, %u bit blocks).\n",
            input, r->nobs, r->ntree, r->nstring, r->nted, r->nib, r->nbb);
    fprintf(out, "; Coordinates: GEM character cells of %dx%d pixels plus signed pixel offsets;\n",
            opt->char_w, opt->char_h);
    fprintf(out, ";   screen %dx%d (a GEM width of 80 cells means the full screen width).\n",
            opt->screen_w, opt->screen_h);
    fprintf(out, "; GEM free string i -> STRINGTABLE id i+1; GEM tree t -> the resource number shown\n");
    fprintf(out, ";   in its comment; GEM object N -> command N+1 in menus and dialogs.\n");
    fprintf(out, "; GEM PC '_' shortcut markers before a letter are converted to Sapphire '&'.\n");
    fprintf(out, "; GEM images, icons, box characters and user-defined objects are listed as\n");
    fprintf(out, ";   comments, not converted; object flags and states are not converted either\n");
    fprintf(out, ";   (disabled objects are noted in comments).\n\n");

    int res_number = opt->base;

    /* Free strings -> STRINGTABLE. */
    if(r->nstring > 0)
    {
        fprintf(out, "STRINGTABLE %d\n", res_number);
        fprintf(out, "BEGIN\n");

        for(int i = 0; i < r->nstring; i++)
        {
            uint32_t str_off = get32(r->data + r->frstr_off + i * 4);
            const char *s = rsc_string_at(r, str_off);
            if(s)
            {
                fprintf(out, "    %d \"", i + 1);
                emit_text(out, s);
                fprintf(out, "\"\n");
            }
        }

        fprintf(out, "END\n\n");
        res_number++;
    }

    dec_obj *objs = malloc((size_t)r->nobs * sizeof(dec_obj));
    uint8_t *visited = malloc(r->nobs);
    int *position = malloc((size_t)r->nobs * sizeof(int));
    uint8_t *has_title_below = calloc(r->nobs, 1);
    if(!objs || !visited || !position || !has_title_below)
    {
        fprintf(stderr, "rsc2srs: out of memory\n");
        fclose(out);
        free(objs); free(visited); free(position); free(has_title_below);
        return false;
    }

    /* Trees -> MENU or DIALOG. */
    for(int t = 0; t < r->ntree; t++)
    {
        uint32_t root_off = get32(r->data + r->trindex_off + t * 4);
        int root_index = (int)((root_off - r->object_off) / OBJECT_SIZE);

        int count = 0;
        memset(visited, 0, r->nobs);
        decode_object(r, opt, root_index, root_index, -1, 0, 0, 0, false,
                      objs, &count, r->nobs, visited);

        for(int i = 0; i < r->nobs; i++) position[i] = -1;
        for(int i = 0; i < count; i++) position[objs[i].index] = i;

        /* A tree with G_TITLE objects is a menu bar. */
        bool is_menu = false;
        for(int i = 0; i < count; i++)
            if(objs[i].type == G_TITLE) { is_menu = true; break; }

        int number = res_number + t;
        fprintf(out, "; GEM tree %d (root object %d) -> %s %d\n",
                t, root_index, is_menu ? "MENU" : "DIALOG", number);

        if(is_menu)
        {
            /* Mark every ancestor of a title: those boxes are bar containers, not
             * pull-downs. */
            memset(has_title_below, 0, r->nobs);
            for(int i = 0; i < count; i++)
            {
                if(objs[i].type != G_TITLE) continue;
                for(int p = objs[i].index; p >= 0; )
                {
                    has_title_below[p] = 1;
                    int pp = position[p];
                    p = (pp >= 0) ? objs[pp].parent : -1;
                }
            }

            fprintf(out, "MENU %d\n", number);
            fprintf(out, "BEGIN\n");

            /* Emit each title with the items of the pull-down boxes matched to it by
             * absolute x (nearest title wins). */
            for(int i = 0; i < count; i++)
            {
                if(objs[i].type != G_TITLE) continue;

                fprintf(out, "\"");
                if(objs[i].text) emit_text(out, objs[i].text);
                fprintf(out, "\"\n");

                for(int b = 0; b < count; b++)
                {
                    dec_obj *box = &objs[b];
                    if(box->type != G_BOX && box->type != G_IBOX) continue;
                    if(box->index == root_index || has_title_below[box->index]) continue;

                    /* A pull-down box has at least one direct child that is a text item. */
                    bool has_items = false;
                    for(int c = 0; c < count; c++)
                        if(objs[c].parent == box->index && is_text_item(objs[c].type))
                        {
                            has_items = true;
                            break;
                        }
                    if(!has_items) continue;

                    /* Nearest title by absolute x. */
                    int best = -1;
                    int best_dx = 0x7FFFFFFF;
                    for(int ti = 0; ti < count; ti++)
                    {
                        if(objs[ti].type != G_TITLE) continue;
                        int dx = objs[ti].abs_x - box->abs_x;
                        if(dx < 0) dx = -dx;
                        if(dx < best_dx) { best_dx = dx; best = ti; }
                    }
                    if(best != i) continue;

                    for(int c = 0; c < count; c++)
                    {
                        dec_obj *item = &objs[c];
                        if(item->parent != box->index) continue;

                        /* GEM treats every text object in a pull-down as a menu item;
                         * the SELECTABLE flag is not used in menu trees. */
                        if(!is_text_item(item->type))
                        {
                            fprintf(out, "    ; GEM object %d (type %u) inside the pull-down, "
                                    "not converted\n", item->index, item->type);
                        }
                        else if(item->text && is_dashes(item->text))
                        {
                            fprintf(out, "    SEPARATOR\n");
                        }
                        else if(!item->text)
                        {
                            fprintf(out, "    ; GEM object %d has no text\n", item->index);
                        }
                        else
                        {
                            if(item->state & ST_DISABLED)
                                fprintf(out, "    ; GEM object %d is disabled\n", item->index);
                            fprintf(out, "    \"");
                            emit_text(out, item->text);
                            fprintf(out, "\",%d\n", item->index + 1);
                        }
                    }
                }
            }

            fprintf(out, "END\n\n");
        }
        else
        {
            fprintf(out, "DIALOG %d\n", number);
            fprintf(out, "BEGIN\n");

            for(int i = 0; i < count; i++)
            {
                dec_obj *d = &objs[i];

                /* The root is the dialog background: emit its size at 0,0. */
                if(d->index == root_index)
                {
                    if(d->type == G_BOX || d->type == G_IBOX)
                        fprintf(out, "    BOX 0,0,%d,%d\n", d->w, d->h);
                    continue;
                }
                if(d->hidden) continue;

                if(d->state & ST_DISABLED)
                    fprintf(out, "    ; GEM object %d is disabled\n", d->index);

                switch(d->type)
                {
                    case G_BOX:
                    case G_IBOX:
                        fprintf(out, "    BOX %d,%d,%d,%d\n", d->abs_x, d->abs_y, d->w, d->h);
                        break;

                    case G_TEXT:
                    case G_BOXTEXT:
                    case G_STRING:
                    case G_TITLE:
                        if(d->text)
                        {
                            fprintf(out, "    TEXT %d,%d,%d,%d,\"", d->abs_x, d->abs_y, d->w, d->h);
                            emit_text(out, d->text);
                            fprintf(out, "\"\n");
                        }
                        else
                            fprintf(out, "    ; GEM object %d (type %u) has no text\n", d->index, d->type);
                        break;

                    case G_BUTTON:
                        fprintf(out, "    BUTTON %d,%d,%d,%d,\"", d->abs_x, d->abs_y, d->w, d->h);
                        if(d->text) emit_text(out, d->text);
                        fprintf(out, "\",%d\n", d->index + 1);
                        break;

                    case G_FTEXT:
                    case G_FBOXTEXT:
                    {
                        /* GEM's te_txtlen and te_tmplen are the text and template
                         * buffer lengths including the NUL; the field takes the
                         * larger of the two, minus the NUL. */
                        int max = 80;
                        if(d->tedinfo_off && (size_t)d->tedinfo_off + TEDINFO_SIZE <= r->size)
                        {
                            int txtlen = get16(r->data + d->tedinfo_off + TE_TXTLEN);
                            int tmplen = get16(r->data + d->tedinfo_off + TE_TMPLEN);
                            int len = txtlen > tmplen ? txtlen : tmplen;
                            if(len > 1) max = len - 1;
                        }
                        fprintf(out, "    FIELD %d,%d,%d,%d,%d\n", d->abs_x, d->abs_y, d->w, d->h, max);
                        if(d->text && *d->text)
                        {
                            fprintf(out, "    ; initial text: \"");
                            emit_comment_text(out, d->text);
                            fprintf(out, "\"\n");
                        }
                        break;
                    }

                    case G_IMAGE:
                        if((size_t)d->spec + BITBLK_SIZE <= r->size)
                        {
                            const uint8_t *bb = r->data + d->spec;
                            fprintf(out, "    ; GEM object %d: IMAGE at %d,%d %dx%d, 1-bit bitmap "
                                    "(%u bytes wide, %u lines) at file offset 0x%x, not converted\n",
                                    d->index, d->abs_x, d->abs_y, d->w, d->h,
                                    get16(bb + BI_WB), get16(bb + BI_HL), d->spec);
                        }
                        else
                            fprintf(out, "    ; GEM object %d: IMAGE, not converted\n", d->index);
                        break;

                    case G_ICON:
                        fprintf(out, "    ; GEM object %d: ICON at %d,%d %dx%d (icon block at file "
                                "offset 0x%x), not converted\n",
                                d->index, d->abs_x, d->abs_y, d->w, d->h, d->spec);
                        break;

                    case G_BOXCHAR:
                        fprintf(out, "    ; GEM object %d: BOXCHAR at %d,%d %dx%d (value 0x%lx), "
                                "not converted\n",
                                d->index, d->abs_x, d->abs_y, d->w, d->h, (unsigned long)d->spec);
                        break;

                    case G_USERDEF:
                        fprintf(out, "    ; GEM object %d: USERDEF at %d,%d %dx%d, not converted\n",
                                d->index, d->abs_x, d->abs_y, d->w, d->h);
                        break;

                    default:
                        fprintf(out, "    ; GEM object %d: unknown type %u at %d,%d %dx%d, not converted\n",
                                d->index, d->type, d->abs_x, d->abs_y, d->w, d->h);
                        break;
                }
            }

            fprintf(out, "END\n\n");
        }
    }

    free(objs);
    free(visited);
    free(position);
    free(has_title_below);

    if(fclose(out) != 0)
    {
        fprintf(stderr, "rsc2srs: cannot finish writing %s\n", output);
        return false;
    }
    return true;
}

/* ----- Main. */

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s <input.rsc> --output <output.srs> [--base <number>]\n"
            "          [--char-w <pixels>] [--char-h <pixels>]\n"
            "          [--screen-w <pixels>] [--screen-h <pixels>]\n", prog);
    exit(1);
}

int main(int argc, char **argv)
{
    const char *input = NULL;
    const char *output = NULL;
    options opt = { 1, 8, 8, 640, 200 };

    for(int i = 1; i < argc; i++)
    {
        if(strcmp(argv[i], "--output") == 0 && i + 1 < argc)
            output = argv[++i];
        else if(strcmp(argv[i], "--base") == 0 && i + 1 < argc)
            opt.base = atoi(argv[++i]);
        else if(strcmp(argv[i], "--char-w") == 0 && i + 1 < argc)
            opt.char_w = atoi(argv[++i]);
        else if(strcmp(argv[i], "--char-h") == 0 && i + 1 < argc)
            opt.char_h = atoi(argv[++i]);
        else if(strcmp(argv[i], "--screen-w") == 0 && i + 1 < argc)
            opt.screen_w = atoi(argv[++i]);
        else if(strcmp(argv[i], "--screen-h") == 0 && i + 1 < argc)
            opt.screen_h = atoi(argv[++i]);
        else if(argv[i][0] != '-')
            input = argv[i];
        else
            usage(argv[0]);
    }

    if(!input || !output || opt.base < 0 || opt.char_w <= 0 || opt.char_h <= 0 ||
       opt.screen_w <= 0 || opt.screen_h <= 0)
        usage(argv[0]);

    rsc_file rsc = {0};
    if(!rsc_read(&rsc, input))
        return 1;

    bool ok = convert(&rsc, input, output, &opt);

    free(rsc.data);
    return ok ? 0 : 1;
}
