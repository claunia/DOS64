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
 * @file heap.c
 * @brief General purpose heap built on whole pages.
 *
 * Every page the heap uses starts with a magic number telling whether it is a slab or the first page of a large
 * allocation, so heap_free() needs only the pointer. A slab keeps a free list threaded through its free objects; an
 * emptied slab goes back to the provider unless it is the only one of its class.
 */

#include <base/string.h>

#include "mm/heap.h"

#define SLAB_MAGIC  0x42414C534F443634ULL  // "64DOSLAB"
#define LARGE_MAGIC 0x45524C534F443634ULL  // "64DOSLRE"
#define FREE_MAGIC  0x45455246534F4436ULL  // Marks a free object, to catch double frees

#define LARGE_HEADER 16
#define SLAB_HEADER  64

struct heap_slab
{
    uint64_t   magic;
    heap_slab *next;  ///< In the class's partial list.
    heap_slab *previous;
    void      *free_list;
    uint32_t   size;      ///< Object size.
    uint32_t   classidx;  ///< Size class.
    uint32_t   free;      ///< Free objects.
    uint32_t   capacity;  ///< Objects in the slab.
};

_Static_assert(sizeof(heap_slab) <= SLAB_HEADER, "slab header");

typedef struct
{
    uint64_t magic;
    uint64_t pages;
} large_header;

/** A free object: the magic number catches double frees, next links the free list. */
typedef struct free_object
{
    uint64_t            magic;
    struct free_object *next;
} free_object;

static unsigned class_of(size_t size)
{
    unsigned c = 0;

    while(((size_t)16 << c) < size) c++;

    return c;
}

static void list_remove(heap *h, heap_slab *s)
{
    if(s->previous)
        s->previous->next = s->next;
    else if(h->partial[s->classidx] == s)
        h->partial[s->classidx] = s->next;

    if(s->next) s->next->previous = s->previous;

    s->next = s->previous = NULL;
}

static void list_push(heap *h, heap_slab *s)
{
    s->previous = NULL;
    s->next     = h->partial[s->classidx];

    if(s->next) s->next->previous = s;

    h->partial[s->classidx] = s;
}

static heap_slab *new_slab(heap *h, unsigned classidx)
{
    heap_slab *s = h->provider.allocate_pages(h->provider.context, 1);

    if(!s) return NULL;

    h->pages_in_use++;

    s->magic     = SLAB_MAGIC;
    s->size      = 16U << classidx;
    s->classidx  = classidx;
    s->capacity  = (HEAP_PAGE_SIZE - SLAB_HEADER) / s->size;
    s->free      = s->capacity;
    s->free_list = NULL;

    // Thread the free list from the end, so allocation starts at the lowest address.
    for(uint32_t i = s->capacity; i > 0; i--)
    {
        free_object *o = (free_object *)((uint8_t *)s + SLAB_HEADER + (i - 1) * s->size);

        o->magic     = FREE_MAGIC;
        o->next      = s->free_list;
        s->free_list = o;
    }

    list_push(h, s);

    return s;
}

void heap_init(heap *h, heap_page_provider provider)
{
    base_memset(h, 0, sizeof(*h));
    h->provider = provider;
}

void *heap_allocate(heap *h, size_t size)
{
    if(!size) return NULL;

    if(size > HEAP_MAX_SMALL)
    {
        if(size > SIZE_MAX - LARGE_HEADER - HEAP_PAGE_SIZE) return NULL;

        size_t        pages  = (size + LARGE_HEADER + HEAP_PAGE_SIZE - 1) / HEAP_PAGE_SIZE;
        large_header *header = h->provider.allocate_pages(h->provider.context, pages);

        if(!header) return NULL;

        header->magic = LARGE_MAGIC;
        header->pages = pages;
        h->pages_in_use += pages;
        h->bytes_in_use += pages * HEAP_PAGE_SIZE - LARGE_HEADER;

        return (uint8_t *)header + LARGE_HEADER;
    }

    unsigned   classidx = class_of(size);
    heap_slab *s        = h->partial[classidx];

    if(!s && !(s = new_slab(h, classidx))) return NULL;

    free_object *o = s->free_list;

    s->free_list = o->next;
    o->magic     = 0;
    s->free--;
    h->bytes_in_use += s->size;

    if(!s->free) list_remove(h, s);

    return o;
}

void *heap_allocate_zeroed(heap *h, size_t size)
{
    void *p = heap_allocate(h, size);

    if(p) base_memset(p, 0, heap_usable_size(h, p));

    return p;
}

bool heap_free(heap *h, void *pointer)
{
    if(!pointer) return true;

    uintptr_t address = (uintptr_t)pointer;
    uint64_t *page    = (uint64_t *)(address & ~(uintptr_t)(HEAP_PAGE_SIZE - 1));

    if(*page == LARGE_MAGIC)
    {
        large_header *header = (large_header *)page;

        if(address != (uintptr_t)page + LARGE_HEADER) return false;

        size_t pages = header->pages;

        header->magic = 0;
        h->pages_in_use -= pages;
        h->bytes_in_use -= pages * HEAP_PAGE_SIZE - LARGE_HEADER;
        h->provider.free_pages(h->provider.context, page, pages);

        return true;
    }

    if(*page != SLAB_MAGIC) return false;

    heap_slab *s      = (heap_slab *)page;
    uintptr_t  offset = address - (uintptr_t)s - SLAB_HEADER;

    if(address < (uintptr_t)s + SLAB_HEADER || offset % s->size || offset / s->size >= s->capacity) return false;

    free_object *o = pointer;

    if(o->magic == FREE_MAGIC) return false;

    o->magic     = FREE_MAGIC;
    o->next      = s->free_list;
    s->free_list = o;
    s->free++;
    h->bytes_in_use -= s->size;

    if(s->free == 1) list_push(h, s);

    // Give an empty slab back, unless it is the last one of its class.
    if(s->free == s->capacity && (s->next || s->previous))
    {
        list_remove(h, s);
        s->magic = 0;
        h->pages_in_use--;
        h->provider.free_pages(h->provider.context, s, 1);
    }

    return true;
}

size_t heap_usable_size(const heap *h, const void *pointer)
{
    (void)h;

    const uint64_t *page = (const uint64_t *)((uintptr_t)pointer & ~(uintptr_t)(HEAP_PAGE_SIZE - 1));

    if(*page == LARGE_MAGIC) return ((const large_header *)page)->pages * HEAP_PAGE_SIZE - LARGE_HEADER;

    return ((const heap_slab *)page)->size;
}