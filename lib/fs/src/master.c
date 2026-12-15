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
 * @file master.c
 * @brief Writing ISO9660 images: the primary tree, Joliet, Rock Ridge and El Torito.
 *
 * The image is laid out in this order: the system area, the volume descriptors (primary, El Torito boot record,
 * Joliet, terminator), the path tables, the boot catalogue, the directories of the primary tree then of the Joliet
 * tree, the Rock Ridge continuation areas, and the file data, which both trees share. Directories are numbered
 * breadth
 * first, as the path tables need them, and their records are sorted as ISO9660 asks.
 */

#include <base/format.h>
#include <base/string.h>

#include <fs/master.h>

#define BLOCK      2048
#define RECORD_MAX 254  ///< Directory records are kept even, within the 255 a length byte allows.
#define JOLIET_MAX 103  ///< Characters of a Joliet name, as long Joliet names go.
#define FILE_MAX   0xFFFFFFFFull

struct fs_iso_node
{
    fs_iso_node *parent;
    fs_iso_node *children;  ///< In the order they were added.
    fs_iso_node *next;
    char        *name;
    bool         directory;
    bool         hidden;
    uint64_t     size;

    fs_iso_reader read;
    void         *context;

    // Laid out by fs_iso_write().
    char          iso[13];  ///< Level 1 name, "NAME.EXT", without version.
    uint16_t      joliet[JOLIET_MAX];
    uint32_t      joliet_length;
    fs_iso_node **sorted;   ///< Visible children in primary order.
    fs_iso_node **jsorted;  ///< And in Joliet order.
    uint32_t      count;
    uint32_t      extent;  ///< Data, or the primary directory.
    uint32_t      dir_size;
    uint32_t      jextent;
    uint32_t      jdir_size;
    uint16_t      number;  ///< In the path tables.
    uint16_t      jnumber;
    uint32_t      ce_block;  ///< Rock Ridge continuation area of the node's record in its parent.
    uint32_t      ce_offset;
    uint32_t      ce_length;
};

struct fs_iso_tree
{
    void *(*allocate)(size_t);
    void (*free)(void *);
    fs_iso_node root;

    // Laid out by fs_iso_write().
    fs_iso_node **dirs;  ///< Breadth first, primary order.
    fs_iso_node **jdirs;
    uint32_t      dir_count;
    fs_iso_node **files;  ///< Every file, hidden ones too, in the order their data goes.
    uint32_t      file_count;
    uint32_t      path_size;
    uint32_t      jpath_size;
    uint32_t      path_blocks;
    uint32_t      jpath_blocks;
    uint32_t      descriptors;  ///< Blocks from 16 to the terminator.
    uint32_t      path_start;
    uint32_t      catalogue;
    uint32_t      ce_start;
    uint32_t      ce_blocks;
    uint32_t      blocks;
    uint32_t      root_ce_block;  ///< The ER entry of the root's "." record.
    uint32_t      root_ce_offset;
    uint32_t      root_ce_length;
};

// Building the tree.

fs_iso_tree *fs_iso_tree_new(void *(*allocate)(size_t), void (*free)(void *))
{
    fs_iso_tree *tree = allocate(sizeof(*tree));

    if(!tree) return NULL;

    base_memset(tree, 0, sizeof(*tree));
    tree->allocate       = allocate;
    tree->free           = free;
    tree->root.directory = true;

    return tree;
}

fs_iso_node *fs_iso_root(fs_iso_tree *tree) { return &tree->root; }

static fs_iso_node *add(fs_iso_tree *tree, fs_iso_node *parent, const char *name)
{
    size_t length = base_strlen(name);

    if(!length || !parent->directory) return NULL;

    fs_iso_node *node = tree->allocate(sizeof(*node));
    char        *copy = tree->allocate(length + 1);

    if(!node || !copy)
    {
        if(node) tree->free(node);
        if(copy) tree->free(copy);

        return NULL;
    }

    base_memset(node, 0, sizeof(*node));
    base_memcpy(copy, name, length + 1);
    node->name   = copy;
    node->parent = parent;

    // Kept in the order of adding, which is the order of the file data.
    fs_iso_node **last = &parent->children;

    while(*last) last = &(*last)->next;

    *last = node;

    return node;
}

fs_iso_node *fs_iso_add_directory(fs_iso_tree *tree, fs_iso_node *parent, const char *name)
{
    fs_iso_node *node = add(tree, parent, name);

    if(node) node->directory = true;

    return node;
}

fs_iso_node *fs_iso_add_file(fs_iso_tree *tree, fs_iso_node *parent, const char *name, uint64_t size,
                             fs_iso_reader read, void *context, bool hidden)
{
    fs_iso_node *node = add(tree, parent, name);

    if(node)
    {
        node->size    = size;
        node->read    = read;
        node->context = context;
        node->hidden  = hidden;
    }

    return node;
}

static void free_layout(fs_iso_tree *tree, fs_iso_node *node)
{
    for(fs_iso_node *child = node->children; child; child = child->next) free_layout(tree, child);

    if(node->sorted) tree->free(node->sorted);
    if(node->jsorted) tree->free(node->jsorted);

    node->sorted = node->jsorted = NULL;
}

static void free_node(fs_iso_tree *tree, fs_iso_node *node)
{
    fs_iso_node *child = node->children;

    while(child)
    {
        fs_iso_node *next = child->next;

        free_node(tree, child);
        tree->free(child->name);
        tree->free(child);
        child = next;
    }
}

static void free_tables(fs_iso_tree *tree)
{
    free_layout(tree, &tree->root);

    if(tree->dirs) tree->free(tree->dirs);
    if(tree->jdirs) tree->free(tree->jdirs);
    if(tree->files) tree->free(tree->files);

    tree->dirs = tree->jdirs = tree->files = NULL;
}

void fs_iso_tree_free(fs_iso_tree *tree)
{
    free_tables(tree);
    free_node(tree, &tree->root);
    tree->free(tree);
}

// Names.

static bool d_character(char c) { return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

/** Level 1 name: upper case d-characters, eight for the name and three for the extension. */
static void make_iso_name(const fs_iso_node *node, char *base, char *ext)
{
    const char *name = node->name;
    const char *dot  = node->directory ? NULL : base_strrchr(name, '.');
    size_t      b = 0, e = 0;

    for(const char *p = name; *p && p != dot && b < 8; p++)
    {
        if(((uint8_t)*p & 0xC0) == 0x80) continue;  // The rest of a UTF-8 character.

        char c = (char)base_toupper(*p);

        base[b++] = d_character(c) ? c : '_';
    }

    if(dot)
        for(const char *p = dot + 1; *p && e < 3; p++)
        {
            if(((uint8_t)*p & 0xC0) == 0x80) continue;

            char c = (char)base_toupper(*p);

            ext[e++] = d_character(c) ? c : '_';
        }

    if(!b) base[b++] = '_';

    base[b] = '\0';
    ext[e]  = '\0';
}

static void join_name(const char *base, const char *ext, char *out)
{
    base_strlcpy(out, base, 13);

    if(ext[0])
    {
        base_strlcat(out, ".", 13);
        base_strlcat(out, ext, 13);
    }
}

static bool iso_name_taken(const fs_iso_node *directory, const fs_iso_node *upto, const char *name)
{
    for(const fs_iso_node *c = directory->children; c && c != upto; c = c->next)
        if(!c->hidden && !base_strcmp(c->iso, name)) return true;

    return false;
}

/** Gives the children of a directory their level 1 names, with numeric tails where names meet. */
static void name_children(fs_iso_node *directory)
{
    for(fs_iso_node *c = directory->children; c; c = c->next)
    {
        char base[9], ext[4], name[13];

        if(c->hidden) continue;

        make_iso_name(c, base, ext);
        join_name(base, ext, name);

        for(uint32_t n = 1; iso_name_taken(directory, c, name) && n < 10000000; n++)
        {
            char   digits[9];
            size_t length = (size_t)base_snprintf(digits, sizeof(digits), "%u", n);
            char   shorter[9];

            base_strlcpy(shorter, base, sizeof(shorter));

            if(base_strlen(shorter) > 8 - length) shorter[8 - length] = '\0';

            base_strlcat(shorter, digits, sizeof(shorter));
            join_name(shorter, ext, name);
        }

        base_strlcpy(c->iso, name, sizeof(c->iso));

        // Joliet names: UCS-2, without the characters Joliet forbids.
        uint16_t units[256];
        size_t   count = nls_utf8_to_utf16(c->name, units, 256);

        if(count == (size_t)-1) count = 0;

        if(count > JOLIET_MAX) count = JOLIET_MAX;

        for(size_t i = 0; i < count; i++)
        {
            uint16_t u = units[i];

            c->joliet[i] =
                (u < 0x20 || u == '*' || u == '/' || u == ':' || u == ';' || u == '?' || u == '\\') ? '_' : u;
        }

        c->joliet_length = (uint32_t)(count ? count : 1);

        if(!count) c->joliet[0] = '_';
    }
}

/** ISO9660 order: names, then extensions, each padded with spaces. */
static int compare_iso(const fs_iso_node *a, const fs_iso_node *b)
{
    const char *da = base_strchr(a->iso, '.'), *db = base_strchr(b->iso, '.');
    size_t na = da ? (size_t)(da - a->iso) : base_strlen(a->iso), nb = db ? (size_t)(db - b->iso) : base_strlen(b->iso);

    for(size_t i = 0; i < 8; i++)
    {
        char x = i < na ? a->iso[i] : ' ', y = i < nb ? b->iso[i] : ' ';

        if(x != y) return x < y ? -1 : 1;
    }

    const char *ea = da ? da + 1 : "", *eb = db ? db + 1 : "";

    for(size_t i = 0; i < 3; i++)
    {
        char x = i < base_strlen(ea) ? ea[i] : ' ', y = i < base_strlen(eb) ? eb[i] : ' ';

        if(x != y) return x < y ? -1 : 1;
    }

    return 0;
}

static int compare_joliet(const fs_iso_node *a, const fs_iso_node *b)
{
    for(uint32_t i = 0; i < a->joliet_length && i < b->joliet_length; i++)
        if(a->joliet[i] != b->joliet[i]) return a->joliet[i] < b->joliet[i] ? -1 : 1;

    return a->joliet_length < b->joliet_length ? -1 : a->joliet_length > b->joliet_length ? 1 : 0;
}

static void sort(fs_iso_node **nodes, uint32_t count, int (*compare)(const fs_iso_node *, const fs_iso_node *))
{
    for(uint32_t i = 1; i < count; i++)
    {
        fs_iso_node *node = nodes[i];
        uint32_t     j    = i;

        while(j && compare(nodes[j - 1], node) > 0)
        {
            nodes[j] = nodes[j - 1];
            j--;
        }

        nodes[j] = node;
    }
}

// Layout.

/** Names and sorts the tree below @p directory, and counts its directories and files. */
static fs_status prepare(fs_iso_tree *tree, fs_iso_node *directory, uint32_t *dirs, uint32_t *files)
{
    uint32_t count = 0;

    name_children(directory);

    for(fs_iso_node *c = directory->children; c; c = c->next)
    {
        if(!c->hidden) count++;

        if(c->directory)
        {
            (*dirs)++;

            fs_status status = prepare(tree, c, dirs, files);

            if(status != FS_OK) return status;
        }
        else
        {
            if(c->size >= FILE_MAX) return FS_UNSUPPORTED;

            (*files)++;
        }
    }

    directory->count   = count;
    directory->sorted  = tree->allocate((count ? count : 1) * sizeof(fs_iso_node *));
    directory->jsorted = tree->allocate((count ? count : 1) * sizeof(fs_iso_node *));

    if(!directory->sorted || !directory->jsorted) return FS_NO_MEMORY;

    uint32_t i = 0;

    for(fs_iso_node *c = directory->children; c; c = c->next)
        if(!c->hidden)
        {
            directory->sorted[i]  = c;
            directory->jsorted[i] = c;
            i++;
        }

    sort(directory->sorted, count, compare_iso);
    sort(directory->jsorted, count, compare_joliet);

    return FS_OK;
}

/** Lists the directories breadth first, in each tree's order, and numbers them for the path tables. */
static void number_directories(fs_iso_tree *tree)
{
    uint32_t count = 0, jcount = 0;

    tree->dirs[count++]   = &tree->root;
    tree->jdirs[jcount++] = &tree->root;
    tree->root.number = tree->root.jnumber = 1;

    for(uint32_t i = 0; i < count; i++)
        for(uint32_t c = 0; c < tree->dirs[i]->count; c++)
            if(tree->dirs[i]->sorted[c]->directory)
            {
                tree->dirs[i]->sorted[c]->number = (uint16_t)(count + 1);
                tree->dirs[count++]              = tree->dirs[i]->sorted[c];
            }

    for(uint32_t i = 0; i < jcount; i++)
        for(uint32_t c = 0; c < tree->jdirs[i]->count; c++)
            if(tree->jdirs[i]->jsorted[c]->directory)
            {
                tree->jdirs[i]->jsorted[c]->jnumber = (uint16_t)(jcount + 1);
                tree->jdirs[jcount++]               = tree->jdirs[i]->jsorted[c];
            }
}

static void collect_files(fs_iso_tree *tree, fs_iso_node *directory, uint32_t *count)
{
    for(fs_iso_node *c = directory->children; c; c = c->next)
        if(c->directory)
            collect_files(tree, c, count);
        else
            tree->files[(*count)++] = c;
}

// Rock Ridge.

enum
{
    RECORD_SELF,    ///< ".", for the directory itself.
    RECORD_PARENT,  ///< "..".
    RECORD_CHILD
};

/** The System Use entries of a record, before they are split between the record and a continuation area. */
typedef struct
{
    uint8_t  data[1024];
    uint32_t length;
    uint32_t ends[16];  ///< Where each entry ends.
    uint32_t count;
} susp;

static const char rr_id[] = "RRIP_1991A";
static const char rr_description[] =
    "THE ROCK RIDGE INTERCHANGE PROTOCOL PROVIDES SUPPORT FOR POSIX FILE SYSTEM SEMANTICS";
static const char rr_source[] = "PLEASE CONTACT DISC PUBLISHER FOR SPECIFICATION SOURCE.  SEE PUBLISHER IDENTIFIER "
                                "IN PRIMARY VOLUME DESCRIPTOR FOR CONTACT INFORMATION.";

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16(p + 2, v >> 16);
}

static void put16_be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32_be(uint8_t *p, uint32_t v)
{
    put16_be(p, v >> 16);
    put16_be(p + 2, v);
}

static void both16(uint8_t *p, uint32_t v)
{
    put16(p, v);
    put16_be(p + 2, v);
}

static void both32(uint8_t *p, uint32_t v)
{
    put32(p, v);
    put32_be(p + 4, v);
}

static uint8_t *susp_entry(susp *s, char a, char b, uint32_t length)
{
    uint8_t *e = s->data + s->length;

    base_memset(e, 0, length);
    e[0] = (uint8_t)a;
    e[1] = (uint8_t)b;
    e[2] = (uint8_t)length;
    e[3] = 1;
    s->length += length;
    s->ends[s->count++] = s->length;

    return e;
}

static void build_susp(const fs_iso_node *node, int kind, bool root, susp *s)
{
    s->length = s->count = 0;

    if(kind == RECORD_SELF && root)
    {
        uint8_t *sp = susp_entry(s, 'S', 'P', 7);

        sp[4] = 0xBE;
        sp[5] = 0xEF;
    }

    uint8_t *px = susp_entry(s, 'P', 'X', 36);

    both32(px + 4, node->directory ? 040555 : 0100444);
    both32(px + 12, node->directory ? 2 : 1);

    if(kind == RECORD_CHILD)
    {
        size_t length = base_strlen(node->name);

        for(size_t at = 0; at < length;)
        {
            size_t   part = length - at > 200 ? 200 : length - at;
            uint8_t *nm   = susp_entry(s, 'N', 'M', (uint32_t)(5 + part));

            nm[4] = at + part < length ? 1 : 0;  // More follows.
            base_memcpy(nm + 5, node->name + at, part);
            at += part;
        }
    }

    if(kind == RECORD_SELF && root)
    {
        uint32_t l1 = sizeof(rr_id) - 1, l2 = sizeof(rr_description) - 1, l3 = sizeof(rr_source) - 1;
        uint8_t *er = susp_entry(s, 'E', 'R', 8 + l1 + l2 + l3);

        er[4] = (uint8_t)l1;
        er[5] = (uint8_t)l2;
        er[6] = (uint8_t)l3;
        er[7] = 1;
        base_memcpy(er + 8, rr_id, l1);
        base_memcpy(er + 8 + l1, rr_description, l2);
        base_memcpy(er + 8 + l1 + l2, rr_source, l3);
    }
}

/**
 * How many bytes of the entries stay in a record with an identifier of @p id_length bytes; the rest goes to a
 * continuation area, after a CE entry the record also holds.
 */
static uint32_t susp_inline(const susp *s, uint32_t id_length)
{
    uint32_t room = RECORD_MAX - (33 + id_length + (id_length % 2 ? 0 : 1));

    if(s->length <= room) return s->length;

    uint32_t kept = 0;

    for(uint32_t i = 0; i < s->count && s->ends[i] + 28 <= room; i++) kept = s->ends[i];

    return kept;
}

// Records.

static void put_date(uint8_t *p, const fs_time *t)
{
    p[0] = (uint8_t)(t->year >= 1900 ? t->year - 1900 : 0);
    p[1] = t->month;
    p[2] = t->day;
    p[3] = t->hour;
    p[4] = t->minute;
    p[5] = t->second;
    p[6] = 0;
}

static uint32_t record_length(uint32_t id_length, uint32_t su_length)
{
    uint32_t length = 33 + id_length + (id_length % 2 ? 0 : 1) + su_length;

    return length + (length & 1);
}

/** Writes a directory record; returns its length. */
static uint32_t put_record(uint8_t *out, const uint8_t *id, uint32_t id_length, uint32_t extent, uint32_t size,
                           bool directory, const fs_time *t, const uint8_t *su, uint32_t su_length)
{
    uint32_t length = record_length(id_length, su_length);

    base_memset(out, 0, length);
    out[0] = (uint8_t)length;
    both32(out + 2, extent);
    both32(out + 10, size);
    put_date(out + 18, t);
    out[25] = directory ? 2 : 0;
    both16(out + 28, 1);
    out[32] = (uint8_t)id_length;
    base_memcpy(out + 33, id, id_length);

    if(su_length) base_memcpy(out + 33 + id_length + (id_length % 2 ? 0 : 1), su, su_length);

    return length;
}

/** The identifier of a record in the primary tree: 0 for ".", 1 for "..", or the name with ";1" for files. */
static uint32_t primary_id(const fs_iso_node *node, int kind, uint8_t *id)
{
    if(kind != RECORD_CHILD)
    {
        id[0] = kind == RECORD_SELF ? 0 : 1;
        return 1;
    }

    size_t length = base_strlen(node->iso);

    base_memcpy(id, node->iso, length);

    if(!node->directory)
    {
        base_memcpy(id + length, ";1", 2);
        length += 2;
    }

    return (uint32_t)length;
}

static uint32_t joliet_id(const fs_iso_node *node, int kind, uint8_t *id)
{
    if(kind != RECORD_CHILD)
    {
        id[0] = kind == RECORD_SELF ? 0 : 1;
        return 1;
    }

    uint32_t n = 0;

    for(uint32_t i = 0; i < node->joliet_length; i++, n += 2) put16_be(id + n, node->joliet[i]);

    if(!node->directory)
    {
        put16_be(id + n, ';');
        put16_be(id + n + 2, '1');
        n += 4;
    }

    return n;
}

/** Adds a record of @p length bytes to a directory being sized or written: records do not cross blocks. */
static uint32_t place(uint32_t *offset, uint32_t length)
{
    if(*offset % BLOCK + length > BLOCK) *offset += BLOCK - *offset % BLOCK;

    uint32_t at = *offset;

    *offset += length;

    return at;
}

/** The node a record of a directory describes. */
static const fs_iso_node *record_node(const fs_iso_node *directory, int kind, uint32_t child, bool joliet)
{
    if(kind == RECORD_SELF) return directory;
    if(kind == RECORD_PARENT) return directory->parent ? directory->parent : directory;

    return joliet ? directory->jsorted[child] : directory->sorted[child];
}

/**
 * Walks the records of a directory of the primary tree: sizes it, places the continuation areas of its records, or
 * with @p out writes it and their continuation areas into @p ce (the buffer of every continuation block).
 */
static void primary_directory(fs_iso_tree *tree, fs_iso_node *directory, const fs_iso_options *o, uint8_t *out,
                              uint8_t *ce, uint32_t *ce_used)
{
    uint32_t offset = 0;

    for(uint32_t i = 0; i < directory->count + 2; i++)
    {
        int                kind = i == 0 ? RECORD_SELF : i == 1 ? RECORD_PARENT : RECORD_CHILD;
        const fs_iso_node *node = record_node(directory, kind, i - 2, false);
        uint8_t            id[16];
        uint32_t           id_length = primary_id(node, kind, id);
        susp               s;
        uint32_t           kept = 0, length;
        uint8_t            su[RECORD_MAX];
        bool               root_self = kind == RECORD_SELF && directory == &tree->root;

        s.length = 0;

        if(o->rock_ridge)
        {
            build_susp(node, kind, root_self, &s);
            kept = susp_inline(&s, id_length);
        }

        uint32_t su_length = kept + (kept < s.length ? 28 : 0);

        length = record_length(id_length, su_length);

        uint32_t at = place(&offset, length);

        // The continuation area of the record, when it needs one.
        uint32_t *ce_block  = root_self ? &tree->root_ce_block : &((fs_iso_node *)node)->ce_block;
        uint32_t *ce_offset = root_self ? &tree->root_ce_offset : &((fs_iso_node *)node)->ce_offset;
        uint32_t *ce_length = root_self ? &tree->root_ce_length : &((fs_iso_node *)node)->ce_length;

        if(kept < s.length && !out)
        {
            uint32_t rest = s.length - kept;

            if(*ce_used % BLOCK + rest > BLOCK) *ce_used += BLOCK - *ce_used % BLOCK;

            *ce_block  = *ce_used / BLOCK;
            *ce_offset = *ce_used % BLOCK;
            *ce_length = rest;
            *ce_used += rest;
        }

        if(!out) continue;

        base_memcpy(su, s.data, kept);

        if(kept < s.length)
        {
            uint8_t *e = su + kept;

            base_memset(e, 0, 28);
            e[0] = 'C';
            e[1] = 'E';
            e[2] = 28;
            e[3] = 1;
            both32(e + 4, tree->ce_start + *ce_block);
            both32(e + 12, *ce_offset);
            both32(e + 20, *ce_length);
            base_memcpy(ce + (size_t)*ce_block * BLOCK + *ce_offset, s.data + kept, *ce_length);
        }

        uint32_t extent = node->extent;
        uint32_t size   = node->directory ? node->dir_size : (uint32_t)node->size;

        put_record(out + at, id, id_length, extent, size, node->directory, &o->time, su, su_length);
    }

    if(!out) directory->dir_size = (offset + BLOCK - 1) / BLOCK * BLOCK;
}

static void joliet_directory(fs_iso_node *directory, const fs_iso_options *o, uint8_t *out)
{
    uint32_t offset = 0;

    for(uint32_t i = 0; i < directory->count + 2; i++)
    {
        int                kind = i == 0 ? RECORD_SELF : i == 1 ? RECORD_PARENT : RECORD_CHILD;
        const fs_iso_node *node = record_node(directory, kind, i - 2, true);
        uint8_t            id[2 * JOLIET_MAX + 4];
        uint32_t           id_length = joliet_id(node, kind, id);
        uint32_t           at        = place(&offset, record_length(id_length, 0));

        if(out)
            put_record(out + at, id, id_length, node->directory ? node->jextent : node->extent,
                       node->directory ? node->jdir_size : (uint32_t)node->size, node->directory, &o->time, NULL, 0);
    }

    if(!out) directory->jdir_size = (offset + BLOCK - 1) / BLOCK * BLOCK;
}

static uint32_t path_table_size(fs_iso_tree *tree, bool joliet)
{
    uint32_t size = 0;

    for(uint32_t i = 0; i < tree->dir_count; i++)
    {
        const fs_iso_node *d = joliet ? tree->jdirs[i] : tree->dirs[i];
        uint32_t length      = d == &tree->root ? 1 : joliet ? d->joliet_length * 2 : (uint32_t)base_strlen(d->iso);

        size += 8 + length + (length & 1);
    }

    return size;
}

static uint32_t blocks_for(uint64_t bytes) { return (uint32_t)((bytes + BLOCK - 1) / BLOCK); }

/** Lays the image out: names, sizes and the place of everything. */
static fs_status lay_out(fs_iso_tree *tree, const fs_iso_options *o)
{
    uint32_t dirs = 1, files = 0;

    free_tables(tree);

    fs_status status = prepare(tree, &tree->root, &dirs, &files);

    if(status != FS_OK) return status;

    if(dirs > 0xFFFF) return FS_UNSUPPORTED;

    tree->dir_count  = dirs;
    tree->file_count = files;
    tree->dirs       = tree->allocate(dirs * sizeof(fs_iso_node *));
    tree->jdirs      = tree->allocate(dirs * sizeof(fs_iso_node *));
    tree->files      = tree->allocate((files ? files : 1) * sizeof(fs_iso_node *));

    if(!tree->dirs || !tree->jdirs || !tree->files) return FS_NO_MEMORY;

    number_directories(tree);
    files = 0;
    collect_files(tree, &tree->root, &files);

    if(o->efi_boot && (o->efi_boot->directory || !o->efi_boot->hidden)) return FS_UNSUPPORTED;

    // Sizes: directories, continuation areas and path tables.
    uint32_t ce_used = 0;

    for(uint32_t i = 0; i < tree->dir_count; i++)
    {
        primary_directory(tree, tree->dirs[i], o, NULL, NULL, &ce_used);

        if(o->joliet) joliet_directory(tree->dirs[i], o, NULL);
    }

    tree->ce_blocks    = blocks_for(ce_used);
    tree->path_size    = path_table_size(tree, false);
    tree->jpath_size   = o->joliet ? path_table_size(tree, true) : 0;
    tree->path_blocks  = blocks_for(tree->path_size);
    tree->jpath_blocks = blocks_for(tree->jpath_size);
    tree->descriptors  = 2 + (o->efi_boot ? 1 : 0) + (o->joliet ? 1 : 0);

    // Places.
    uint32_t next = 16 + tree->descriptors;

    tree->path_start = next;
    next += 2 * tree->path_blocks + 2 * tree->jpath_blocks;

    if(o->efi_boot) tree->catalogue = next++;

    for(uint32_t i = 0; i < tree->dir_count; i++)
    {
        tree->dirs[i]->extent = next;
        next += tree->dirs[i]->dir_size / BLOCK;
    }

    if(o->joliet)
        for(uint32_t i = 0; i < tree->dir_count; i++)
        {
            tree->jdirs[i]->jextent = next;
            next += tree->jdirs[i]->jdir_size / BLOCK;
        }

    tree->ce_start = next;
    next += tree->ce_blocks;

    for(uint32_t i = 0; i < tree->file_count; i++)
    {
        tree->files[i]->extent = next;

        if((uint64_t)next + blocks_for(tree->files[i]->size) > UINT32_MAX) return FS_UNSUPPORTED;

        next += blocks_for(tree->files[i]->size);
    }

    tree->blocks = next;

    return FS_OK;
}

uint64_t fs_iso_size(fs_iso_tree *tree, const fs_iso_options *options)
{ return lay_out(tree, options) == FS_OK ? tree->blocks : 0; }

// Writing.

typedef struct
{
    const fs_iso_options *o;
    uint64_t              block;  ///< The next block to write.
    bool                  ok;
} writer;

static void emit(writer *w, const void *data, uint32_t blocks)
{
    if(w->ok && blocks) w->ok = w->o->write(w->o->context, w->block, blocks, data);

    w->block += blocks;
}

/** Fills a text field with @p text and spaces; in UCS-2 for Joliet. */
static void put_text(uint8_t *p, size_t size, const char *text, bool ucs2, bool d_characters)
{
    size_t length = base_strlen(text);

    for(size_t i = 0, at = 0; at < size; i++)
    {
        char c = i < length ? text[i] : ' ';

        if(d_characters)
        {
            c = (char)base_toupper(c);

            if(!d_character(c) && c != ' ') c = '_';
        }

        if(ucs2)
        {
            if(at + 1 < size) put16_be(p + at, (uint8_t)c);

            at += 2;
        }
        else
            p[at++] = (uint8_t)c;
    }
}

static void put_long_date(uint8_t *p, const fs_time *t)
{
    base_snprintf((char *)p, 17, "%04u%02u%02u%02u%02u%02u00", t->year, t->month, t->day, t->hour, t->minute,
                  t->second);
    p[16] = 0;
}

static void volume_descriptor(fs_iso_tree *tree, const fs_iso_options *o, bool joliet, uint8_t *d)
{
    base_memset(d, 0, BLOCK);
    d[0] = joliet ? 2 : 1;
    base_memcpy(d + 1, "CD001", 5);
    d[6] = 1;
    put_text(d + 8, 32, "DOS64", joliet, false);
    put_text(d + 40, 32, o->volume_id ? o->volume_id : "", joliet, !joliet);
    both32(d + 80, tree->blocks);

    if(joliet)
    {
        d[88] = 0x25;
        d[89] = 0x2F;
        d[90] = 0x45;
    }

    both16(d + 120, 1);
    both16(d + 124, 1);
    both16(d + 128, BLOCK);

    uint32_t size  = joliet ? tree->jpath_size : tree->path_size;
    uint32_t start = tree->path_start + (joliet ? 2 * tree->path_blocks : 0);
    uint32_t count = joliet ? tree->jpath_blocks : tree->path_blocks;

    both32(d + 132, size);
    put32(d + 140, start);
    put32_be(d + 148, start + count);

    uint8_t id = 0;

    put_record(d + 156, &id, 1, joliet ? tree->root.jextent : tree->root.extent,
               joliet ? tree->root.jdir_size : tree->root.dir_size, true, &o->time, NULL, 0);
    put_text(d + 190, 128, "", joliet, false);
    put_text(d + 318, 128, "", joliet, false);
    put_text(d + 446, 128, "", joliet, false);
    put_text(d + 574, 128, "DOS64", joliet, false);
    put_text(d + 702, 37, "", joliet, false);
    put_text(d + 739, 37, "", joliet, false);
    put_text(d + 776, 37, "", joliet, false);
    put_long_date(d + 813, &o->time);
    put_long_date(d + 830, &o->time);
    base_memset(d + 847, '0', 16);
    base_memset(d + 864, '0', 16);
    d[881] = 1;
}

static void path_table(fs_iso_tree *tree, bool joliet, bool big_endian, uint8_t *out)
{
    uint32_t at = 0;

    for(uint32_t i = 0; i < tree->dir_count; i++)
    {
        const fs_iso_node *d      = joliet ? tree->jdirs[i] : tree->dirs[i];
        const fs_iso_node *parent = d->parent ? d->parent : d;
        uint32_t           extent = joliet ? d->jextent : d->extent;
        uint32_t           number = joliet ? parent->jnumber : parent->number;
        uint8_t            id[2 * JOLIET_MAX];
        uint32_t           length = 1;

        if(d == &tree->root)
            id[0] = 0;
        else if(joliet)
            length = joliet_id(d, RECORD_CHILD, id);
        else
            length = primary_id(d, RECORD_CHILD, id);

        out[at]     = (uint8_t)length;
        out[at + 1] = 0;

        if(big_endian)
        {
            put32_be(out + at + 2, extent);
            put16_be(out + at + 6, number);
        }
        else
        {
            put32(out + at + 2, extent);
            put16(out + at + 6, number);
        }

        base_memcpy(out + at + 8, id, length);
        at += 8 + length + (length & 1);
    }
}

static void boot_record(fs_iso_tree *tree, uint8_t *d)
{
    static const char system[] = "EL TORITO SPECIFICATION";

    base_memset(d, 0, BLOCK);
    base_memcpy(d + 1, "CD001", 5);
    d[6] = 1;
    base_memcpy(d + 7, system, sizeof(system) - 1);
    put32(d + 71, tree->catalogue);
}

static void boot_catalogue(const fs_iso_options *o, uint8_t *c)
{
    base_memset(c, 0, BLOCK);
    c[0]  = 1;
    c[1]  = 0xEF;  // EFI.
    c[30] = 0x55;
    c[31] = 0xAA;

    uint16_t sum = 0;

    for(uint32_t i = 0; i < 32; i += 2) sum = (uint16_t)(sum + (c[i] | c[i + 1] << 8));

    put16(c + 28, (uint16_t)(0x10000 - sum));

    uint64_t sectors = (o->efi_boot->size + 511) / 512;

    c[32] = 0x88;
    put16(c + 38, sectors > 0xFFFF ? 0xFFFF : (uint32_t)sectors);
    put32(c + 40, o->efi_boot->extent);
}

fs_status fs_iso_write(fs_iso_tree *tree, const fs_iso_options *options)
{
    fs_status status = lay_out(tree, options);

    if(status != FS_OK) return status;

    const uint32_t chunk = 32;  // Blocks of file data at a time.
    uint32_t       table = tree->path_blocks > tree->jpath_blocks ? tree->path_blocks : tree->jpath_blocks;
    size_t         size  = (size_t)BLOCK * chunk;

    if(table * BLOCK > size) size = (size_t)table * BLOCK;

    uint8_t *buffer = tree->allocate(size);
    uint8_t *ce     = tree->allocate((size_t)(tree->ce_blocks ? tree->ce_blocks : 1) * BLOCK);
    writer   w      = {options, 0, true};

    if(!buffer || !ce)
    {
        if(buffer) tree->free(buffer);
        if(ce) tree->free(ce);

        return FS_NO_MEMORY;
    }

    // The system area.
    base_memset(buffer, 0, BLOCK);

    for(uint32_t i = 0; i < 16; i++) emit(&w, buffer, 1);

    // The volume descriptors.
    volume_descriptor(tree, options, false, buffer);
    emit(&w, buffer, 1);

    if(options->efi_boot)
    {
        boot_record(tree, buffer);
        emit(&w, buffer, 1);
    }

    if(options->joliet)
    {
        volume_descriptor(tree, options, true, buffer);
        emit(&w, buffer, 1);
    }

    base_memset(buffer, 0, BLOCK);
    buffer[0] = 255;
    base_memcpy(buffer + 1, "CD001", 5);
    buffer[6] = 1;
    emit(&w, buffer, 1);

    // The path tables, little then big endian, for each tree.
    for(int joliet = 0; joliet <= (options->joliet ? 1 : 0); joliet++)
        for(int big = 0; big <= 1; big++)
        {
            uint32_t blocks = joliet ? tree->jpath_blocks : tree->path_blocks;

            base_memset(buffer, 0, (size_t)blocks * BLOCK);
            path_table(tree, joliet, big, buffer);
            emit(&w, buffer, blocks);
        }

    if(options->efi_boot)
    {
        boot_catalogue(options, buffer);
        emit(&w, buffer, 1);
    }

    // The directories, filling the continuation areas on the way.
    base_memset(ce, 0, (size_t)(tree->ce_blocks ? tree->ce_blocks : 1) * BLOCK);

    for(int joliet = 0; joliet <= (options->joliet ? 1 : 0) && w.ok; joliet++)
        for(uint32_t i = 0; i < tree->dir_count && w.ok; i++)
        {
            fs_iso_node *d     = joliet ? tree->jdirs[i] : tree->dirs[i];
            uint32_t     bytes = joliet ? d->jdir_size : d->dir_size;
            uint8_t     *out   = tree->allocate(bytes);

            if(!out)
            {
                status = FS_NO_MEMORY;
                break;
            }

            base_memset(out, 0, bytes);

            if(joliet)
                joliet_directory(d, options, out);
            else
                primary_directory(tree, d, options, out, ce, NULL);

            emit(&w, out, bytes / BLOCK);
            tree->free(out);
        }

    if(status == FS_OK) emit(&w, ce, tree->ce_blocks);

    // The file data.
    for(uint32_t i = 0; i < tree->file_count && w.ok && status == FS_OK; i++)
    {
        fs_iso_node *f = tree->files[i];

        for(uint64_t at = 0; at < f->size && w.ok;)
        {
            uint64_t part   = f->size - at > (uint64_t)chunk * BLOCK ? (uint64_t)chunk * BLOCK : f->size - at;
            uint32_t blocks = blocks_for(part);

            base_memset(buffer + part, 0, (size_t)blocks * BLOCK - (size_t)part);

            if(!f->read(f->context, at, buffer, (size_t)part))
            {
                status = FS_IO_ERROR;
                break;
            }

            emit(&w, buffer, blocks);
            at += part;
        }
    }

    tree->free(buffer);
    tree->free(ce);

    if(status == FS_OK && !w.ok) status = FS_IO_ERROR;

    return status;
}