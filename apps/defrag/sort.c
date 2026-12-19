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
 * @file sort.c
 * @brief DEFRAG's directory sorting (/S) and the clearing of unused space.
 *
 * A directory is read whole and cut into records: a FAT file's long name entries with its short entry, an exFAT
 * file's entry set, or an entry that stays first, such as "." or the volume label. Anything else, such as long name
 * entries that belong to no file, leaves the directory unsorted. The records are put in order and written to free
 * clusters, then relinked, with move_rewrite.
 */

#include "sort.h"

#include <stdlib.h>
#include <string.h>

#define CHUNK_BYTES (1u << 20)

typedef enum
{
    RECORD_FIRST,    ///< Stays first: ".", "..", the label, exFAT's bitmap and up-case table.
    RECORD_LIVE,     ///< A file or directory, sorted.
    RECORD_DELETED,  ///< A deleted one, after the others.
} record_kind;

typedef struct
{
    record_kind kind;
    uint32_t    start, entries;  ///< In entries of 32 bytes.
    uint32_t    original;
    bool        directory;
    uint64_t    size, stamp;
    uint16_t    name[256];
    uint32_t    length, extension;  ///< Of the name, and where its extension starts (length when none).
} record;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

static uint64_t cluster_sector(const volume *v, uint32_t cluster)
{ return v->data_start + (uint64_t)(cluster - 2) * v->cluster_sectors; }

static bool fixed_root(const volume *v, const object *o)
{ return o->kind == OBJECT_ROOT && (v->type == 12 || v->type == 16); }

static uint8_t *read_directory(volume *v, const object *o, size_t *bytes)
{
    uint8_t *data;

    *bytes = fixed_root(v, o) ? (size_t)v->root_sectors * v->sector_size : (size_t)o->count * v->cluster_bytes;

    if(!*bytes || !(data = malloc(*bytes))) return NULL;

    bool ok = true;

    if(fixed_root(v, o))
        ok = v->device->read(v->device->context, v->root_start, v->root_sectors, data);
    else
        for(uint32_t i = 0; ok && i < o->count; i++)
            ok = v->device->read(v->device->context, cluster_sector(v, o->clusters[i]), v->cluster_sectors,
                                 data + (size_t)i * v->cluster_bytes);

    if(!ok)
    {
        free(data);
        return NULL;
    }

    return data;
}

static void finish_name(record *r)
{
    r->extension = r->length;

    for(uint32_t i = r->length; i > 0; i--)
        if(r->name[i - 1] == '.')
        {
            r->extension = i;
            break;
        }
}

static void add_unit(record *r, uint16_t c)
{
    if(r->length < 255) r->name[r->length++] = c;
}

/** A FAT file's long name from its entries, which come last piece first; or its 8.3 name. */
static void fat_name(record *r, const uint8_t *data)
{
    static const uint8_t at[13] = {1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30};
    const uint8_t       *e      = data + (size_t)(r->start + r->entries - 1) * 32;

    for(uint32_t p = r->entries - 1; p > 0; p--)
        for(int i = 0; i < 13; i++)
        {
            uint16_t c = get16(data + (size_t)(r->start + p - 1) * 32 + at[i]);

            if(c == 0 || c == 0xFFFF) break;

            add_unit(r, c);
        }

    if(!r->length)
    {
        for(int i = 0; i < 8 && e[i] != ' '; i++) add_unit(r, i == 0 && e[i] == 0x05 ? 0xE5 : e[i]);

        if(e[8] != ' ')
        {
            add_unit(r, '.');

            for(int i = 8; i < 11 && e[i] != ' '; i++) add_unit(r, e[i]);
        }
    }

    finish_name(r);
}

static uint8_t short_checksum(const uint8_t *name)
{
    uint8_t sum = 0;

    for(int i = 0; i < 11; i++) sum = (uint8_t)(((sum & 1) << 7) + (sum >> 1) + name[i]);

    return sum;
}

/** Cuts a FAT directory into records; false when it holds something that cannot be moved with confidence. */
static bool fat_records(const uint8_t *data, size_t bytes, record *out, uint32_t *count, bool root)
{
    uint32_t n = 0, pending = 0, pending_start = 0, total = (uint32_t)(bytes / 32);

    for(uint32_t i = 0; i < total && data[(size_t)i * 32]; i++)
    {
        const uint8_t *e       = data + (size_t)i * 32;
        bool           deleted = e[0] == 0xE5;

        // Deleted pieces of a long name are records of their own: their file is gone or will be found separately.
        if(e[11] == 0x0F && deleted)
        {
            if(pending) return false;

            out[n++] = (record){.kind = RECORD_DELETED, .start = i, .entries = 1, .original = i};
            continue;
        }

        if(e[11] == 0x0F)
        {
            // The first piece on disk is the last of the name, marked; pieces without their file stop the sort.
            if((e[0] & 0x40) ? pending != 0 : pending == 0) return false;

            if(!pending) pending_start = i;

            pending++;
            continue;
        }

        record r = {.kind = RECORD_LIVE, .start = pending ? pending_start : i, .entries = pending + 1, .original = i};

        if(pending && (deleted || data[(size_t)pending_start * 32 + 13] != short_checksum(e))) return false;

        pending = 0;

        if(deleted)
            r.kind = RECORD_DELETED;
        else if(e[11] & 0x08 || (!root && e[0] == '.' && (e[1] == ' ' || e[1] == '.')))
            r.kind = RECORD_FIRST;
        else
        {
            r.directory = e[11] & 0x10;
            r.size      = r.directory ? 0 : get32(e + 28);
            r.stamp     = ((uint64_t)get16(e + 24) << 16 | get16(e + 22)) << 8;
            out[n]      = r;
            fat_name(&out[n], data);
            n++;
            continue;
        }

        out[n++] = r;
    }

    *count = n;
    return pending == 0;
}

/** Cuts an exFAT directory into records, as fat_records does. */
static bool exfat_records(const uint8_t *data, size_t bytes, record *out, uint32_t *count)
{
    uint32_t n = 0, total = (uint32_t)(bytes / 32);

    for(uint32_t i = 0; i < total && data[(size_t)i * 32];)
    {
        const uint8_t *e    = data + (size_t)i * 32;
        uint8_t        type = e[0];

        if(type == 0x81 || type == 0x82 || type == 0x83)
        {
            out[n++] = (record){.kind = RECORD_FIRST, .start = i, .entries = 1, .original = i};
            i++;
            continue;
        }

        if(!(type & 0x80))
        {
            // A deleted set keeps its entries together when they are as many as it says, deleted too.
            uint32_t entries = 1;

            if(type == 0x05 && e[1] >= 2 && i + 1 + e[1] <= total)
            {
                entries = 1u + e[1];

                for(uint32_t k = 1; k < entries; k++)
                    if((data[(size_t)(i + k) * 32] & 0xC0) != 0x40) entries = 1;
            }

            out[n++] = (record){.kind = RECORD_DELETED, .start = i, .entries = entries, .original = i};
            i += entries;
            continue;
        }

        if(type != 0x85 || e[1] < 2 || i + 1 + e[1] > total) return false;

        uint32_t entries = 1u + e[1];

        for(uint32_t k = 1; k < entries; k++)
            if((data[(size_t)(i + k) * 32] & 0xC0) != 0xC0) return false;

        const uint8_t *stream = e + 32;

        if(stream[0] != 0xC0) return false;

        record *r = &out[n];

        *r = (record){.kind      = RECORD_LIVE,
                      .start     = i,
                      .entries   = entries,
                      .original  = i,
                      .directory = (get16(e + 4) & 0x10) != 0,
                      .size      = get64(stream + 24),
                      .stamp     = (uint64_t)get32(e + 12) << 8 | e[21]};

        for(uint32_t u = 0; u < stream[3] && 2 + u / 15 < entries; u++)
            add_unit(r, get16(data + (size_t)(i + 2 + u / 15) * 32 + 2 + (u % 15) * 2));

        finish_name(r);

        if(r->directory) r->size = 0;

        n++;
        i += entries;
    }

    *count = n;
    return true;
}

static uint16_t fold(uint16_t c) { return c >= 'a' && c <= 'z' ? (uint16_t)(c - 32) : c; }

static int compare_units(const uint16_t *a, uint32_t a_length, const uint16_t *b, uint32_t b_length)
{
    for(uint32_t i = 0; i < a_length && i < b_length; i++)
        if(fold(a[i]) != fold(b[i])) return fold(a[i]) < fold(b[i]) ? -1 : 1;

    return a_length < b_length ? -1 : a_length > b_length;
}

static int compare(const record *a, const record *b, const sort_options *options)
{
    if(a->directory != b->directory) return a->directory ? -1 : 1;

    int r = 0;

    switch(options->key)
    {
        case SORT_EXTENSION:
            // By extension, then by name.
            r = compare_units(a->name + a->extension, a->length - a->extension, b->name + b->extension,
                              b->length - b->extension);

            if(!r) r = compare_units(a->name, a->length, b->name, b->length);

            break;
        case SORT_NAME:
            r = compare_units(a->name, a->length, b->name, b->length);
            break;
        case SORT_DATE:
            r = a->stamp < b->stamp ? -1 : a->stamp > b->stamp;
            break;
        case SORT_SIZE:
            r = a->size < b->size ? -1 : a->size > b->size;
            break;
        default:
            break;
    }

    if(options->descending) r = -r;

    return r ? r : a->original < b->original ? -1 : 1;
}

/** A stable merge sort of the live records, which compare() orders. */
static void merge_sort(record **items, record **scratch, uint32_t count, const sort_options *options)
{
    if(count < 2) return;

    uint32_t half = count / 2;

    merge_sort(items, scratch, half, options);
    merge_sort(items + half, scratch, count - half, options);

    uint32_t i = 0, j = half, k = 0;

    while(i < half && j < count) scratch[k++] = compare(items[j], items[i], options) < 0 ? items[j++] : items[i++];

    while(i < half) scratch[k++] = items[i++];

    while(j < count) scratch[k++] = items[j++];

    memcpy(items, scratch, count * sizeof(*items));
}

/** The first run of @p count free clusters, or 0. */
static uint32_t free_run(const volume *v, uint32_t count)
{
    for(uint32_t c = 2, run = 0; c < v->clusters + 2; c++)
    {
        run = v->owner[c] == CLUSTER_FREE ? run + 1 : 0;

        if(run == count) return c - count + 1;
    }

    return 0;
}

typedef struct
{
    uint32_t entry, index;
} child;

static int by_entry(const void *a, const void *b)
{
    const child *x = a, *y = b;

    return x->entry < y->entry ? -1 : x->entry > y->entry;
}

/** Tells the files and directories in the directory where their entries are, after it was written in @p order. */
static void renumber(volume *v, uint32_t index, record *const *order, uint32_t n, bool exfat)
{
    uint32_t count    = 0;
    child   *children = malloc((v->object_count ? v->object_count : 1) * sizeof(child));

    if(!children) return;

    for(uint32_t k = 0; k < v->object_count; k++)
        if(v->objects[k].parent == index && k != index) children[count++] = (child){v->objects[k].entry, k};

    qsort(children, count, sizeof(child), by_entry);

    for(uint32_t i = 0, at = 0; i < n; at += order[i++]->entries)
    {
        // An object's entry: FAT's short entry, the last of its record; exFAT's set, the first.
        uint32_t last  = exfat ? 0 : order[i]->entries - 1;
        child    key   = {(order[i]->start + last) * 32, 0};
        child   *found = bsearch(&key, children, count, sizeof(child), by_entry);

        if(found) v->objects[found->index].entry = (at + last) * 32;
    }

    free(children);
}

sort_outcome sort_directory(volume *v, uint32_t index, const sort_options *options, move_status *error)
{
    object  *o = &v->objects[index];
    size_t   bytes;
    uint8_t *data = read_directory(v, o, &bytes);

    *error = MOVE_OK;

    if(!data)
    {
        *error = MOVE_READ;
        return SORT_FAILED;
    }

    uint32_t     total = (uint32_t)(bytes / 32), count = 0, n = 0;
    record      *records = malloc((total ? total : 1) * sizeof(record));
    record     **order   = malloc((total ? total : 1) * sizeof(record *) * 2);
    uint8_t     *sorted  = calloc(1, bytes);
    sort_outcome outcome = SORT_SKIPPED;
    bool         exfat   = v->type == VOLUME_EXFAT;

    if(!records || !order || !sorted)
    {
        *error  = MOVE_NO_MEMORY;
        outcome = SORT_FAILED;
        goto done;
    }

    if(!(exfat ? exfat_records(data, bytes, records, &count)
               : fat_records(data, bytes, records, &count, o->kind == OBJECT_ROOT)))
        goto done;

    // The order: what stays first, then the live records sorted, then the deleted ones.
    for(int kind = RECORD_FIRST; kind <= RECORD_DELETED; kind++)
    {
        uint32_t from = n;

        for(uint32_t i = 0; i < count; i++)
            if(records[i].kind == (record_kind)kind) order[n++] = &records[i];

        if(kind == RECORD_LIVE && options->key != SORT_NONE) merge_sort(order + from, order + total, n - from, options);
    }

    uint32_t at = 0;

    for(uint32_t i = 0; i < n; i++)
    {
        memcpy(sorted + (size_t)at * 32, data + (size_t)order[i]->start * 32, (size_t)order[i]->entries * 32);
        at += order[i]->entries;
    }

    if(!memcmp(sorted, data, bytes))
    {
        outcome = SORT_UNCHANGED;
        goto done;
    }

    // Write it, and tell the files and directories in it where their entries are now.
    if(fixed_root(v, o))
    {
        if(!v->device->write(v->device->context, v->root_start, v->root_sectors, sorted))
        {
            *error  = MOVE_WRITE;
            outcome = SORT_FAILED;
            goto done;
        }

        if(options->verify &&
           (!v->device->read(v->device->context, v->root_start, v->root_sectors, data) || memcmp(data, sorted, bytes)))
        {
            *error  = MOVE_VERIFY;
            outcome = SORT_FAILED;
            goto done;
        }
    }
    else
    {
        uint32_t destination = move_possible(v, index) ? free_run(v, o->count) : 0;

        if(!destination) goto done;

        if((*error = move_rewrite(v, index, sorted, destination, options->verify)) != MOVE_OK)
        {
            outcome = SORT_FAILED;
            goto done;
        }
    }

    renumber(v, index, order, n, exfat);

    outcome = SORT_SORTED;

done:
    free(data);
    free(records);
    free(order);
    free(sorted);
    return outcome;
}

bool wipe_free(volume *v, bool (*progress)(void *context, uint64_t done, uint64_t total), void *context)
{
    uint32_t chunk = CHUNK_BYTES / v->cluster_bytes ? CHUNK_BYTES / v->cluster_bytes : 1;
    uint8_t *zeros = calloc(chunk, v->cluster_bytes);
    uint64_t total = 0, done = 0;
    bool     ok = zeros != NULL;

    for(uint32_t c = 2; c < v->clusters + 2; c++) total += v->owner[c] == CLUSTER_FREE;

    for(uint32_t c = 2; ok && c < v->clusters + 2;)
    {
        uint32_t n = 0;

        while(n < chunk && c + n < v->clusters + 2 && v->owner[c + n] == CLUSTER_FREE) n++;

        if(!n)
        {
            c++;
            continue;
        }

        ok = v->device->write(v->device->context, cluster_sector(v, c), n * v->cluster_sectors, zeros);
        done += n;
        c += n;

        if(ok && progress && !progress(context, done, total)) ok = false;
    }

    free(zeros);
    return ok;
}