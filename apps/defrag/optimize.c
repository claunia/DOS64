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
 * @file optimize.c
 * @brief DEFRAG's methods: MS-DOS DEFRAG's and Norton Speed Disk's ways of laying a volume out.
 *
 * The full methods put the objects in an order and give each the next clusters from the start of the volume, past
 * the ones that never move; placing an object moves whatever is in its way to free space beyond, and then the object
 * into place, a run at a time. Unfragmenting files only moves each file whole to the first free run that holds it.
 * Unfragmenting free space moves the last runs of data into the first gaps, so the data ends up packed and the free
 * space in one piece, with the files as fragmented as they were.
 */

#include "optimize.h"

#include <stdlib.h>
#include <string.h>

#include <fs/names.h>

/** Files that never move: MIRORSAV.FIL names where MIRROR.FIL's clusters are, for UNFORMAT (D196). */
static const char *const always_unmovable[] = {"MIRROR.FIL", "MIRORSAV.FIL"};

typedef struct
{
    volume                 *v;
    const optimize_options *options;
    optimize_result        *result;
    uint8_t                *fixed;  ///< Per cluster: 1 when it never moves.
    uint32_t                free;   ///< Free clusters, which no move changes.
    uint64_t                done, total;
} context;

static const char *name_of(const char *path)
{
    const char *slash = strrchr(path, '\\');

    return slash ? slash + 1 : path;
}

static bool matches(const char *const *patterns, size_t count, const char *name)
{
    for(size_t i = 0; i < count; i++)
        if(fs_wildcard_match(patterns[i], name)) return true;

    return false;
}

bool optimize_movable(const volume *v, const optimize_options *options, uint32_t index)
{
    const object *o    = &v->objects[index];
    const char   *name = name_of(o->path);

    if(!move_possible(v, index)) return false;

    if(o->kind != OBJECT_FILE) return true;

    if(!options->move_hidden && (o->attributes & (FS_ATTR_HIDDEN | FS_ATTR_SYSTEM))) return false;

    if(o->parent == 0 && matches(always_unmovable, sizeof(always_unmovable) / sizeof(*always_unmovable), name))
        return false;

    return !matches(options->unmovable, options->unmovable_count, name);
}

static bool report(context *c, uint32_t object)
{
    if(!c->options->progress || c->options->progress(c->options->context, c->v, object, c->done, c->total)) return true;

    c->result->stopped = true;
    return false;
}

static bool do_move(context *c, uint32_t index, uint32_t from, uint32_t count, uint32_t destination)
{
    move_status status = move_clusters(c->v, index, from, count, destination, c->options->verify);

    if(status != MOVE_OK)
    {
        c->result->error        = status;
        c->result->error_object = index;
        return false;
    }

    c->result->clusters_moved += count;
    return true;
}

/** The length of the free run from @p at, at most @p max. */
static uint32_t free_length(const volume *v, uint32_t at, uint32_t max)
{
    uint32_t n = 0;

    while(n < max && at + n < v->clusters + 2 && v->owner[at + n] == CLUSTER_FREE) n++;

    return n;
}

/**
 * A free run outside [@p lo, @p hi): one that holds @p want from @p hi on, else the first with any, from @p hi on and
 * then from the start. 0 when there is none; its length, at most @p want, in @p length.
 */
static uint32_t find_free(const volume *v, uint32_t want, uint32_t lo, uint32_t hi, uint32_t *length)
{
    uint32_t end = v->clusters + 2;

    for(uint32_t c = hi > 2 ? hi : 2; c < end;)
    {
        uint32_t n = free_length(v, c, want);

        if(n == want)
        {
            *length = n;
            return c;
        }

        c += n ? n : 1;
    }

    for(int pass = 0; pass < 2; pass++)
        for(uint32_t c = pass ? 2 : hi; c < (pass ? lo : end); c++)
            if(v->owner[c] == CLUSTER_FREE)
            {
                *length = free_length(v, c, want);

                if(pass && c + *length > lo) *length = lo - c;

                return c;
            }

    return 0;
}

static uint32_t position_of(const object *o, uint32_t cluster)
{
    for(uint32_t i = 0; i < o->count; i++)
        if(o->clusters[i] == cluster) return i;

    return o->count;
}

/** Moves @p count clusters of an object from @p from to free space outside [@p lo, @p hi), in as many runs as it takes.
 */
static bool relocate(context *c, uint32_t index, uint32_t from, uint32_t count, uint32_t lo, uint32_t hi)
{
    while(count)
    {
        uint32_t length, at = find_free(c->v, count, lo, hi, &length);

        if(!at || !length)
        {
            c->result->full = true;
            return false;
        }

        if(!do_move(c, index, from, length, at)) return false;

        from += length;
        count -= length;
    }

    return true;
}

/** Moves the object to @p targets, its clusters' places in order: what is in the way goes elsewhere first. */
static bool place(context *c, uint32_t index, const uint32_t *targets)
{
    volume  *v     = c->v;
    object  *o     = &v->objects[index];
    uint32_t count = o->count, lo = targets[0], hi = targets[count - 1] + 1;

    for(uint32_t k = 0; k < count;)
    {
        if(o->clusters[k] == targets[k])
        {
            k++;
            continue;
        }

        uint32_t m = 1;

        while(k + m < count && targets[k + m] == targets[k] + m && o->clusters[k + m] != targets[k + m]) m++;

        // A run no longer than the free clusters: what is in its way always finds room, if not beyond the object's
        // place then in it, to be moved again later.
        if(m > c->free) m = c->free;

        if(!m)
        {
            c->result->full = true;
            return false;
        }

        uint32_t first = targets[k], last = targets[k] + m;

        // Whatever is in the way, the object's own clusters too, moved beyond its place if there is room there.
        for(uint32_t t = first; t < last; t++)
            while(v->owner[t] != CLUSTER_FREE)
            {
                uint32_t      y     = v->owner[t] - 1;
                const object *other = &v->objects[y];
                uint32_t      p = position_of(other, t), n = 1;

                if(p == other->count) return false;

                while(p + n < other->count && other->clusters[p + n] == t + n && t + n < last) n++;

                bool moved = relocate(c, y, p, n, lo, hi);

                if(!moved && c->result->full && c->result->error == MOVE_OK)
                {
                    c->result->full = false;
                    moved           = relocate(c, y, p, n, first, last);
                }

                if(!moved) return false;
            }

        if(!do_move(c, index, k, m, first)) return false;

        k += m;
    }

    return true;
}

typedef struct
{
    uint32_t group;
    uint64_t key;
    uint32_t index;
} rank;

static int by_rank(const void *a, const void *b)
{
    const rank *x = a, *y = b;

    if(x->group != y->group) return x->group < y->group ? -1 : 1;

    if(x->key != y->key) return x->key < y->key ? -1 : 1;

    return x->index < y->index ? -1 : x->index > y->index;
}

/** The objects the method places, in order; how many in @p count. */
static uint32_t *order_of(context *c, uint32_t *count)
{
    volume                 *v       = c->v;
    const optimize_options *options = c->options;
    rank                   *ranks   = malloc(v->object_count * sizeof(rank));
    uint32_t               *parents = calloc(v->object_count, sizeof(uint32_t));
    uint32_t               *out = NULL, n = 0, directories = 0;

    if(!ranks || !parents) goto done;

    // A directory's rank among the directories, in the order the tree was walked.
    for(uint32_t i = 0; i < v->object_count; i++)
        if(v->objects[i].kind == OBJECT_DIRECTORY || v->objects[i].kind == OBJECT_ROOT) parents[i] = directories++;

    bool directories_first = options->method != METHOD_FULL;

    for(uint32_t i = 0; i < v->object_count; i++)
    {
        const object *o         = &v->objects[i];
        bool          directory = o->kind != OBJECT_FILE;

        if(!o->count || !optimize_movable(v, options, i)) continue;

        if(options->method == METHOD_DIRECTORIES_ONLY && !directory) continue;

        // Files placed first by pattern, in the patterns' order; then the rest. The directories come before all
        // files when the method puts them first, and among the rest as found otherwise.
        uint32_t first = (uint32_t)options->first_count;

        for(uint32_t p = 0; !directory && p < options->first_count; p++)
            if(fs_wildcard_match(options->first[p], name_of(o->path)))
            {
                first = p;
                break;
            }

        rank r = {0, o->clusters[0], i};

        if(directories_first)
            r.group = directory ? 0 : 1 + first;
        else
            r.group = directory ? (uint32_t)options->first_count : first;

        if(directories_first && directory)
            r.key = parents[i];
        else if(options->method == METHOD_FULL_FILE_REORDER && !directory)
            r.key = (uint64_t)parents[o->parent] << 32 | i;

        ranks[n++] = r;
    }

    qsort(ranks, n, sizeof(rank), by_rank);

    if((out = malloc((n ? n : 1) * sizeof(uint32_t))))
    {
        for(uint32_t i = 0; i < n; i++) out[i] = ranks[i].index;

        *count = n;
    }

done:
    free(ranks);
    free(parents);
    return out;
}

/** The full methods and directories only: each object in order, at the next clusters that move. */
static bool lay_out(context *c)
{
    volume   *v = c->v;
    uint32_t  count, cursor = 2;
    uint32_t *order   = order_of(c, &count);
    uint32_t *targets = malloc((v->clusters ? v->clusters : 1) * sizeof(uint32_t));
    bool      ok      = order && targets;

    for(uint32_t i = 0; ok && i < count; i++) c->total += v->objects[order[i]].count;

    for(uint32_t i = 0; ok && i < count; i++)
    {
        object *o = &v->objects[order[i]];

        if(!(ok = report(c, order[i]))) break;

        for(uint32_t k = 0; k < o->count; k++)
        {
            while(cursor < v->clusters + 2 && c->fixed[cursor]) cursor++;

            targets[k] = cursor++;
        }

        if(cursor > v->clusters + 2)
        {
            c->result->full = true;
            ok              = false;
            break;
        }

        ok = place(c, order[i], targets);

        c->done += o->count;
        c->result->objects_placed++;
    }

    if(ok) report(c, UINT32_MAX);

    free(order);
    free(targets);
    return ok && !c->result->stopped;
}

/** Each file in pieces moved whole to the first free run that holds it; those that fit nowhere stay. */
static bool unfragment_files(context *c)
{
    volume *v = c->v;

    for(uint32_t i = 0; i < v->object_count; i++)
        if(v->objects[i].fragments > 1 && optimize_movable(v, c->options, i)) c->total += v->objects[i].count;

    for(uint32_t i = 0; i < v->object_count; i++)
    {
        object *o = &v->objects[i];

        if(o->fragments < 2 || !optimize_movable(v, c->options, i)) continue;

        if(!report(c, i)) return false;

        uint32_t length, at = find_free(v, o->count, 2, 2, &length);

        if(at && length == o->count)
        {
            if(!do_move(c, i, 0, o->count, at)) return false;

            c->result->objects_placed++;
        }

        c->done += o->count;
    }

    report(c, UINT32_MAX);
    return !c->result->stopped;
}

/** The last runs of data moved into the first gaps, until the free space is in one piece at the end. */
static bool unfragment_free(context *c)
{
    volume  *v  = c->v;
    uint32_t lo = 2, hi = v->clusters + 1;

    // What is to move: the data beyond where the data packed from the start would end.
    uint32_t used = 0;

    for(uint32_t k = 2; k < v->clusters + 2; k++) used += v->owner[k] != CLUSTER_FREE;

    for(uint32_t k = 2 + used; k < v->clusters + 2; k++) c->total += v->owner[k] != CLUSTER_FREE && !c->fixed[k];

    for(;;)
    {
        while(lo < v->clusters + 2 && v->owner[lo] != CLUSTER_FREE) lo++;

        while(hi > lo && (v->owner[hi] == CLUSTER_FREE || c->fixed[hi])) hi--;

        if(hi <= lo) break;

        uint32_t      y     = v->owner[hi] - 1;
        const object *other = &v->objects[y];
        uint32_t      gap = free_length(v, lo, hi - lo), p = position_of(other, hi), n = 1;

        if(p == other->count) return false;

        while(p > 0 && n < gap && other->clusters[p - 1] == other->clusters[p] - 1)
        {
            p--;
            n++;
        }

        if(!report(c, y) || !do_move(c, y, p, n, lo)) return false;

        c->done += n;
    }

    report(c, UINT32_MAX);
    return !c->result->stopped;
}

bool optimize(volume *v, const optimize_options *options, optimize_result *result)
{
    context c = {v, options, result, calloc(v->clusters + 2, 1), 0, 0, 0};

    memset(result, 0, sizeof(*result));

    if(!c.fixed)
    {
        result->error = MOVE_NO_MEMORY;
        return false;
    }

    for(uint32_t k = 2; k < v->clusters + 2; k++) c.free += v->owner[k] == CLUSTER_FREE;

    for(uint32_t k = 2; k < v->clusters + 2; k++)
        c.fixed[k] = v->owner[k] == CLUSTER_BAD ||
                     (v->owner[k] != CLUSTER_FREE && !optimize_movable(v, options, v->owner[k] - 1));

    bool ok;

    switch(options->method)
    {
        case METHOD_UNFRAGMENT_FILES:
            ok = unfragment_files(&c);
            break;
        case METHOD_UNFRAGMENT_FREE:
            ok = unfragment_free(&c);
            break;
        default:
            ok = lay_out(&c);
            break;
    }

    free(c.fixed);
    return ok;
}