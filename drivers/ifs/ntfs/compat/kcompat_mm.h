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
 * @file kcompat_mm.h
 * @brief Memory, pages, folios and the page cache for Linux's NTFS.
 *
 * Part of kcompat.h. Memory comes from the host's allocator (see ntfsread.h). A folio is one 4 KiB page: Linux's
 * NTFS works with folios of any size, but asks only for single pages. The page cache keeps each mapping's folios in
 * a small hash table and frees the least recently used ones nobody holds once the cache passes its limit.
 */

#ifndef DOS64_NTFS_KCOMPAT_MM_H
#define DOS64_NTFS_KCOMPAT_MM_H

#include "kcompat_base.h"

/* Allocation. */

#define GFP_KERNEL           0x01u
#define GFP_NOFS             0x02u
#define GFP_NOIO             0x04u
#define GFP_ATOMIC           0x08u
#define GFP_USER             0x10u
#define GFP_HIGHUSER         0x20u
#define GFP_NOWAIT           0x40u
#define __GFP_HIGHMEM        0x100u
#define __GFP_NOFAIL         0x200u
#define __GFP_ZERO           0x400u
#define __GFP_NOWARN         0x800u
#define __GFP_RETRY_MAYFAIL  0x1000u
#define __GFP_MOVABLE        0x2000u
#define __GFP_FS             0x4000u
#define __GFP_IO             0x8000u
#define GFP_HIGHUSER_MOVABLE (GFP_HIGHUSER | __GFP_MOVABLE)
#define SLAB_HWCACHE_ALIGN   0x1u
#define SLAB_RECLAIM_ACCOUNT 0x2u
#define SLAB_ACCOUNT         0x4u
#define SLAB_PANIC           0x8u
#define SLAB_MEM_SPREAD      0x10u
#define PAGE_KERNEL          0

void *dos64_ntfs_alloc(size_t size, gfp_t gfp);
void  dos64_ntfs_free(const void *p);

static inline void dos64_ntfs_free_kfree_(void *p) { dos64_ntfs_free(*(void **)p); }

void *dos64_ntfs_realloc(void *p, size_t size, gfp_t gfp);

#define kmalloc(s, g)           dos64_ntfs_alloc(s, g)
#define kzalloc(s, g)           dos64_ntfs_alloc(s, (g) | __GFP_ZERO)
#define kcalloc(n, s, g)        dos64_ntfs_alloc(size_mul(n, s), (g) | __GFP_ZERO)
#define kmalloc_array(n, s, g)  dos64_ntfs_alloc(size_mul(n, s), g)
#define krealloc(p, s, g)       dos64_ntfs_realloc(p, s, g)
#define kvrealloc(p, s, g)      dos64_ntfs_realloc(p, s, g)
#define kvmalloc(s, g)          dos64_ntfs_alloc(s, g)
#define kvzalloc(s, g)          dos64_ntfs_alloc(s, (g) | __GFP_ZERO)
#define kvcalloc(n, s, g)       dos64_ntfs_alloc(size_mul(n, s), (g) | __GFP_ZERO)
#define kvmalloc_array(n, s, g) dos64_ntfs_alloc(size_mul(n, s), g)
#define vmalloc(s)              dos64_ntfs_alloc(s, GFP_KERNEL)
#define vzalloc(s)              dos64_ntfs_alloc(s, GFP_KERNEL | __GFP_ZERO)
#define __vmalloc(s, g)         dos64_ntfs_alloc(s, g)
#define vmalloc_array(n, s)     dos64_ntfs_alloc(size_mul(n, s), GFP_KERNEL)
#define kfree(p)                dos64_ntfs_free(p)
#define kvfree(p)               dos64_ntfs_free(p)
#define vfree(p)                dos64_ntfs_free(p)
#define kfree_sensitive(p)      dos64_ntfs_free(p)
#define kmalloc_obj(v, ...)     ((__typeof__(v) *)dos64_ntfs_alloc(sizeof(v), GFP_KERNEL __VA_OPT__(| __VA_ARGS__)))
#define kzalloc_obj(v, ...)     ((__typeof__(v) *)dos64_ntfs_alloc(sizeof(v), __GFP_ZERO __VA_OPT__(| __VA_ARGS__)))
#define kvzalloc_obj(v, ...)    kzalloc_obj(v __VA_OPT__(, __VA_ARGS__))
#define kmalloc_objs(v, n, ...) \
    ((__typeof__(v) *)dos64_ntfs_alloc(size_mul(sizeof(v), n), GFP_KERNEL __VA_OPT__(| __VA_ARGS__)))
#define kzalloc_objs(v, n, ...) \
    ((__typeof__(v) *)dos64_ntfs_alloc(size_mul(sizeof(v), n), __GFP_ZERO __VA_OPT__(| __VA_ARGS__)))
#define kvmalloc_objs(v, n, ...)           kmalloc_objs(v, n __VA_OPT__(, __VA_ARGS__))
#define kvzalloc_objs(v, n, ...)           kzalloc_objs(v, n __VA_OPT__(, __VA_ARGS__))
#define is_vmalloc_addr(p)                 ((void)(p), false)
#define totalram_pages()                   (~0UL >> 13)
#define memalloc_nofs_save()               0u
#define memalloc_nofs_restore(f)           ((void)(f))
#define memalloc_noio_save()               0u
#define memalloc_noio_restore(f)           ((void)(f))
#define memalloc_flags_save(f)             ((void)(f), 0u)
#define memalloc_flags_restore(f)          ((void)(f))
#define invalidate_kernel_vmap_range(p, s) ((void)(p), (void)(s))
#define flush_kernel_vmap_range(p, s)      ((void)(p), (void)(s))

struct kmem_cache
{
    size_t size;
    void (*ctor)(void *);
};

struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align, unsigned int flags,
                                     void (*ctor)(void *));
void               kmem_cache_destroy(struct kmem_cache *cache);
void              *kmem_cache_alloc(struct kmem_cache *cache, gfp_t gfp);
void               kmem_cache_free(struct kmem_cache *cache, void *p);
#define kmem_cache_zalloc(c, g) kmem_cache_alloc(c, (g) | __GFP_ZERO)

/* Pages and folios. */

#define PAGE_SHIFT       12
#define PAGE_SIZE        (1UL << PAGE_SHIFT)
#define PAGE_MASK        (~(PAGE_SIZE - 1))
#define SECTOR_SHIFT     9
#define SECTOR_SIZE      (1 << SECTOR_SHIFT)
#define MAX_LFS_FILESIZE ((loff_t)LLONG_MAX)

struct address_space;

/* The fields of a page, which a folio shares with the one page it is. */
#define DOS64_PAGE_FIELDS           \
    unsigned long         flags;    \
    struct address_space *mapping;  \
    pgoff_t               index;    \
    void                 *data;     \
    int                   refcount; \
    unsigned long private;          \
    struct page     *hash_next;     \
    struct list_head lru;

/** One 4 KiB page of the page cache, or a lone page from alloc_page(). */
struct page
{ DOS64_PAGE_FIELDS };

/** A folio is a page: the driver never asks for larger ones. */
struct folio
{
    union
    {
        struct
        { DOS64_PAGE_FIELDS };
        struct page page;
    };
};

enum dos64_page_flags
{
    PG_locked,
    PG_uptodate,
    PG_dirty,
    PG_writeback,
    PG_error,
    PG_private,
};

static inline struct folio *page_folio(struct page *p) { return (struct folio *)p; }

static inline struct page *folio_page(struct folio *f, unsigned long n) { return &f[n].page; }

#define folio_index(f)                    ((f)->index)
#define folio_mapping(f)                  ((f)->mapping)
#define folio_size(f)                     ((size_t)PAGE_SIZE)
#define folio_shift(f)                    PAGE_SHIFT
#define folio_nr_pages(f)                 1L
#define folio_order(f)                    0
#define folio_pos(f)                      ((loff_t)(f)->index << PAGE_SHIFT)
#define folio_next_pos(f)                 (folio_pos(f) + (loff_t)PAGE_SIZE)
#define folio_next_index(f)               ((f)->index + 1)
#define folio_address(f)                  ((f)->data)
#define folio_contains(f, i)              ((f)->index == (i))
#define offset_in_folio(f, p)             ((size_t)((unsigned long long)(p) & (PAGE_SIZE - 1)))
#define offset_in_page(p)                 ((size_t)((unsigned long)(p) & (PAGE_SIZE - 1)))
#define page_address(p)                   ((p)->data)
#define page_offset(p)                    ((loff_t)(p)->index << PAGE_SHIFT)
#define page_index(p)                     ((p)->index)
#define page_mapping(p)                   ((p)->mapping)
#define folio_test_uptodate(f)            test_bit(PG_uptodate, &(f)->flags)
#define folio_test_locked(f)              test_bit(PG_locked, &(f)->flags)
#define folio_test_dirty(f)               test_bit(PG_dirty, &(f)->flags)
#define folio_test_writeback(f)           test_bit(PG_writeback, &(f)->flags)
#define folio_test_private(f)             test_bit(PG_private, &(f)->flags)
#define folio_mark_uptodate(f)            set_bit(PG_uptodate, &(f)->flags)
#define folio_clear_uptodate(f)           clear_bit(PG_uptodate, &(f)->flags)
#define folio_lock(f)                     set_bit(PG_locked, &(f)->flags)
#define folio_unlock(f)                   clear_bit(PG_locked, &(f)->flags)
#define folio_trylock(f)                  (folio_lock(f), true)
#define folio_mark_dirty(f)               ((void)(f), false)
#define folio_clear_dirty(f)              ((void)(f), false)
#define folio_clear_dirty_for_io(f)       ((void)(f), false)
#define folio_mark_accessed(f)            ((void)(f))
#define folio_wait_writeback(f)           ((void)(f))
#define folio_wait_stable(f)              ((void)(f))
#define folio_start_writeback(f)          ((void)(f))
#define folio_end_writeback(f)            ((void)(f))
#define folio_redirty_for_writepage(w, f) ((void)(w), (void)(f), false)
#define folio_get(f)                      ((f)->refcount++)
#define get_page(p)                       ((p)->refcount++)
#define PageUptodate(p)                   test_bit(PG_uptodate, &(p)->flags)
#define PageDirty(p)                      test_bit(PG_dirty, &(p)->flags)
#define PageLocked(p)                     test_bit(PG_locked, &(p)->flags)
#define SetPageUptodate(p)                set_bit(PG_uptodate, &(p)->flags)
#define ClearPageUptodate(p)              clear_bit(PG_uptodate, &(p)->flags)
#define SetPageError(p)                   set_bit(PG_error, &(p)->flags)
#define ClearPageError(p)                 clear_bit(PG_error, &(p)->flags)
#define lock_page(p)                      set_bit(PG_locked, &(p)->flags)
#define unlock_page(p)                    clear_bit(PG_locked, &(p)->flags)
#define trylock_page(p)                   (lock_page(p), true)
#define set_page_dirty(p)                 ((void)(p), false)
#define flush_dcache_page(p)              ((void)(p))
#define flush_dcache_folio(f)             ((void)(f))
#define mark_page_accessed(p)             ((void)(p))
#define kmap(p)                           page_address(p)
#define kunmap(p)                         ((void)(p))
#define kmap_atomic(p)                    page_address(p)
#define kunmap_atomic(a)                  ((void)(a))
#define kmap_local_page(p)                page_address(p)
#define kmap_local_folio(f, o)            ((void *)((char *)folio_address(f) + (o)))
#define kunmap_local(a)                   ((void)(a))
#define VM_MAP                            0
/* Pages are never contiguous: the driver falls back to a buffer of its own when vmap() fails. */
#define vmap(pp, n, f, prot)              ((void)(pp), (void)(n), (void *)NULL)
#define vunmap(a)                         ((void)(a))

void         folio_put(struct folio *folio);
void         put_page(struct page *page);
struct page *alloc_page(gfp_t gfp);
struct page *alloc_pages(gfp_t gfp, unsigned int order);
void         __free_page(struct page *page);
#define __free_pages(p, o) __free_page(p)
struct folio *folio_alloc(gfp_t gfp, unsigned int order);

static inline void folio_zero_range(struct folio *f, size_t start, size_t len)
{ memset((char *)folio_address(f) + start, 0, len); }

static inline void folio_zero_segment(struct folio *f, size_t start, size_t end)
{
    if(end > start) memset((char *)folio_address(f) + start, 0, end - start);
}

static inline void folio_zero_segments(struct folio *f, size_t s1, size_t e1, size_t s2, size_t e2)
{
    folio_zero_segment(f, s1, e1);
    folio_zero_segment(f, s2, e2);
}

static inline void zero_user_segments(struct page *p, unsigned s1, unsigned e1, unsigned s2, unsigned e2)
{ folio_zero_segments(page_folio(p), s1, e1, s2, e2); }

static inline void zero_user_segment(struct page *p, unsigned start, unsigned end)
{ folio_zero_segment(page_folio(p), start, end); }

static inline void zero_user(struct page *p, unsigned start, unsigned len)
{ folio_zero_range(page_folio(p), start, len); }

static inline void memzero_page(struct page *p, size_t off, size_t len) { zero_user(p, (unsigned)off, (unsigned)len); }

static inline void memcpy_from_folio(void *to, struct folio *f, size_t off, size_t len)
{ memcpy(to, (char *)folio_address(f) + off, len); }

static inline void memcpy_to_folio(struct folio *f, size_t off, const void *from, size_t len)
{ memcpy((char *)folio_address(f) + off, from, len); }

static inline void memcpy_from_page(char *to, struct page *p, size_t off, size_t len)
{ memcpy(to, (char *)page_address(p) + off, len); }

static inline void memcpy_to_page(struct page *p, size_t off, const char *from, size_t len)
{ memcpy((char *)page_address(p) + off, from, len); }

static inline size_t folio_fill_tail(struct folio *f, size_t off, const char *from, size_t len)
{
    memcpy((char *)folio_address(f) + off, from, len);
    folio_zero_segment(f, off + len, PAGE_SIZE);
    return len;
}

struct folio_batch
{
    unsigned int  nr;
    struct folio *folios[31];
};

#endif