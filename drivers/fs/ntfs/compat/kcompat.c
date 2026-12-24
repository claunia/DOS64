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
 * @file kcompat.c
 * @brief The Linux kernel services that Linux's NTFS driver calls, written for DOS64.
 *
 * Memory from the host's allocator, a page cache of 4 KiB folios, inodes kept in a list per super block, the block
 * device read through the host's sector reader, synchronous bios, UTF-8 names, deferred work and the small helpers
 * the driver needs. Everything here runs in one thread: DOS64's reader is never entered twice at once.
 */

#include "kcompat.h"
#include "kcompat_host.h"

/* The host. */

static const struct dos64_ntfs_host *host;

void dos64_ntfs_set_host(const struct dos64_ntfs_host *h) { host = h; }

/* Memory. Each block starts with its size, so that krealloc() knows how much to copy. */

#define ALLOC_HEADER 16

void *dos64_ntfs_alloc(size_t size, gfp_t gfp)
{
    if(size > ((size_t)1 << 40)) return NULL;
    u8 *p = host->alloc(size + ALLOC_HEADER);
    if(!p) return NULL;
    *(size_t *)p = size;
    if(gfp & __GFP_ZERO) memset(p + ALLOC_HEADER, 0, size);
    return p + ALLOC_HEADER;
}

void dos64_ntfs_free(const void *p)
{
    if(p && !IS_ERR(p)) host->free((u8 *)p - ALLOC_HEADER);
}

void *dos64_ntfs_realloc(void *p, size_t size, gfp_t gfp)
{
    if(!p) return dos64_ntfs_alloc(size, gfp);
    size_t old = *(size_t *)((u8 *)p - ALLOC_HEADER);
    void  *n   = dos64_ntfs_alloc(size, gfp);
    if(!n) return NULL;
    memcpy(n, p, min(old, size));
    if(size > old && (gfp & __GFP_ZERO)) memset((u8 *)n + old, 0, size - old);
    dos64_ntfs_free(p);
    return n;
}

struct kmem_cache *kmem_cache_create(const char *name, unsigned int size, unsigned int align, unsigned int flags,
                                     void (*ctor)(void *))
{
    (void)name;
    (void)align;
    (void)flags;
    struct kmem_cache *c = dos64_ntfs_alloc(sizeof(*c), GFP_KERNEL);
    if(c)
    {
        c->size = size;
        c->ctor = ctor;
    }
    return c;
}

void kmem_cache_destroy(struct kmem_cache *cache) { dos64_ntfs_free(cache); }

void *kmem_cache_alloc(struct kmem_cache *cache, gfp_t gfp)
{
    void *p = dos64_ntfs_alloc(cache->size, gfp);
    if(p && cache->ctor) cache->ctor(p);
    return p;
}

void kmem_cache_free(struct kmem_cache *cache, void *p)
{
    (void)cache;
    dos64_ntfs_free(p);
}

char *kstrdup(const char *s, gfp_t gfp)
{
    if(!s) return NULL;
    size_t n = strlen(s) + 1;
    char  *d = dos64_ntfs_alloc(n, gfp);
    if(d) memcpy(d, s, n);
    return d;
}

char *kstrndup(const char *s, size_t max, gfp_t gfp)
{
    if(!s) return NULL;
    size_t n = base_strnlen(s, max);
    char  *d = dos64_ntfs_alloc(n + 1, gfp);
    if(d)
    {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}

void *kmemdup(const void *src, size_t len, gfp_t gfp)
{
    void *d = dos64_ntfs_alloc(len, gfp);
    if(d) memcpy(d, src, len);
    return d;
}

long strscpy(char *dst, const char *src, size_t size)
{
    if(!size) return -E2BIG;
    size_t n = base_strnlen(src, size);
    if(n == size)
    {
        memcpy(dst, src, size - 1);
        dst[size - 1] = 0;
        return -E2BIG;
    }
    memcpy(dst, src, n + 1);
    return (long)n;
}

int dos64_ntfs_scnprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = base_vsnprintf(buf, size, fmt, ap);
    va_end(ap);
    if(n < 0 || !size) return 0;
    return (size_t)n >= size ? (int)size - 1 : n;
}

/* Messages. Linux's %pV, which formats a struct va_format, comes last in the driver's messages: what comes before
 * it is formatted, its arguments skipped, and the struct's own format and arguments formatted after them. */

static void skip_args(const char *fmt, va_list *ap)
{
    for(; *fmt; fmt++)
    {
        if(*fmt != '%') continue;
        fmt++;
        while(*fmt && base_strchr("-+ #0123456789.", *fmt)) fmt++;
        int longs = 0;
        while(*fmt && base_strchr("hlzjt", *fmt))
        {
            if(*fmt == 'l' || *fmt == 'z' || *fmt == 'j' || *fmt == 't') longs++;
            fmt++;
        }
        switch(*fmt)
        {
            case 's':
            case 'p':
                (void)va_arg(*ap, void *);
                break;
            case '%':
            case 0:
                break;
            default:
                if(longs)
                    (void)va_arg(*ap, long long);
                else
                    (void)va_arg(*ap, int);
        }
        if(!*fmt) break;
    }
}

int printk(const char *fmt, ...)
{
    char    line[320];
    int     n = 0;
    va_list ap;
    va_start(ap, fmt);

    const char *v = fmt;
    while((v = base_strchr(v, '%')) && v[1] != 0 && !(v[1] == 'p' && v[2] == 'V')) v += v[1] == '%' ? 2 : 1;
    if(!v || !v[1])
        n = base_vsnprintf(line, sizeof(line), fmt, ap);
    else
    {
        char   prefix[128];
        size_t plen = min((size_t)(v - fmt), sizeof(prefix) - 1);
        memcpy(prefix, fmt, plen);
        prefix[plen] = 0;
        va_list copy;
        va_copy(copy, ap);
        n = base_vsnprintf(line, sizeof(line), prefix, copy);
        va_end(copy);
        skip_args(prefix, &ap);
        struct va_format *vaf = va_arg(ap, struct va_format *);
        if(n >= 0 && (size_t)n < sizeof(line))
        {
            va_copy(copy, *vaf->va);
            n += base_vsnprintf(line + n, sizeof(line) - (size_t)n, vaf->fmt, copy);
            va_end(copy);
        }
        if(n >= 0 && (size_t)n < sizeof(line)) n += base_snprintf(line + n, sizeof(line) - (size_t)n, "%s", v + 3);
    }
    va_end(ap);

    size_t len = base_strnlen(line, sizeof(line));
    while(len && line[len - 1] == '\n') line[--len] = 0;
    if(host && host->log && len) host->log(line);
    return n;
}

void dos64_ntfs_bug(const char *file, int line)
{
    printk("ntfs: internal error at %s:%d\n", file, line);
    __builtin_trap();
}

void seq_printf(struct seq_file *m, const char *fmt, ...)
{
    (void)m;
    (void)fmt;
}

void seq_puts(struct seq_file *m, const char *s)
{
    (void)m;
    (void)s;
}

/* Time: the reader never writes, so it never needs the time of day. */

struct timespec64 dos64_ntfs_current_time(void) { return (struct timespec64){0, 0}; }

void ktime_get_coarse_real_ts64(struct timespec64 *ts) { *ts = dos64_ntfs_current_time(); }

void ktime_get_real_ts64(struct timespec64 *ts) { *ts = dos64_ntfs_current_time(); }

struct user_namespace
{ int dummy; };

struct mnt_idmap
{ int dummy; };

struct user_namespace init_user_ns;
struct mnt_idmap      nop_mnt_idmap;
struct task_struct    dos64_ntfs_task;

/* Bits and trees. */

unsigned long find_next_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{
    while(offset < size)
    {
        unsigned long word = addr[offset / BITS_PER_LONG] >> (offset % BITS_PER_LONG);
        if(word)
        {
            offset += __ffs(word);
            return min(offset, size);
        }
        offset = (offset / BITS_PER_LONG + 1) * BITS_PER_LONG;
    }
    return size;
}

unsigned long find_next_zero_bit(const unsigned long *addr, unsigned long size, unsigned long offset)
{
    while(offset < size)
    {
        unsigned long word = ~addr[offset / BITS_PER_LONG] >> (offset % BITS_PER_LONG);
        if(word)
        {
            offset += __ffs(word);
            return min(offset, size);
        }
        offset = (offset / BITS_PER_LONG + 1) * BITS_PER_LONG;
    }
    return size;
}

struct rb_node *rb_first(const struct rb_root *root)
{
    struct rb_node *n = root->rb_node;
    while(n && n->rb_left) n = n->rb_left;
    return n;
}

static void rb_replace_child(struct rb_root *root, struct rb_node *parent, struct rb_node *old, struct rb_node *n)
{
    if(!parent)
        root->rb_node = n;
    else if(parent->rb_left == old)
        parent->rb_left = n;
    else
        parent->rb_right = n;
    if(n) n->rb_parent = parent;
}

void rb_erase(struct rb_node *node, struct rb_root *root)
{
    if(!node->rb_left)
        rb_replace_child(root, node->rb_parent, node, node->rb_right);
    else if(!node->rb_right)
        rb_replace_child(root, node->rb_parent, node, node->rb_left);
    else
    {
        struct rb_node *next = node->rb_right;
        while(next->rb_left) next = next->rb_left;
        if(next->rb_parent != node)
        {
            rb_replace_child(root, next->rb_parent, next, next->rb_right);
            next->rb_right            = node->rb_right;
            next->rb_right->rb_parent = next;
        }
        rb_replace_child(root, node->rb_parent, node, next);
        next->rb_left            = node->rb_left;
        next->rb_left->rb_parent = next;
    }
}

void sort(void *base, size_t num, size_t size, int (*cmp)(const void *, const void *),
          void (*swap_fn)(void *, void *, int))
{
    u8 *b = base;
    /* Insertion sort: the driver sorts only a few elements. */
    for(size_t i = 1; i < num; i++)
        for(size_t j = i; j > 0 && cmp(b + (j - 1) * size, b + j * size) > 0; j--)
        {
            if(swap_fn)
                swap_fn(b + (j - 1) * size, b + j * size, (int)size);
            else
                for(size_t k = 0; k < size; k++)
                {
                    u8 t                  = b[(j - 1) * size + k];
                    b[(j - 1) * size + k] = b[j * size + k];
                    b[j * size + k]       = t;
                }
        }
}

/* Deferred work: kept until something waits for its result or the volume goes. */

static LIST_HEAD(pending_work);
static struct workqueue_struct the_workqueue;

struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...)
{
    (void)fmt;
    (void)flags;
    (void)max_active;
    return &the_workqueue;
}

void destroy_workqueue(struct workqueue_struct *wq) { (void)wq; }

bool queue_work(struct workqueue_struct *wq, struct work_struct *work)
{
    (void)wq;
    if(work->pending) return false;
    work->pending = true;
    list_add_tail(&work->entry, &pending_work);
    return true;
}

bool cancel_work_sync(struct work_struct *work)
{
    if(!work->pending) return false;
    list_del(&work->entry);
    work->pending = false;
    return true;
}

bool flush_work(struct work_struct *work)
{
    if(!work->pending) return false;
    list_del(&work->entry);
    work->pending = false;
    work->func(work);
    return true;
}

void flush_workqueue(struct workqueue_struct *wq)
{
    (void)wq;
    dos64_ntfs_run_pending_work();
}

void dos64_ntfs_run_pending_work(void)
{
    while(!list_empty(&pending_work)) flush_work(list_first_entry(&pending_work, struct work_struct, entry));
}

/* UTF-8, the only character set of the reader. Unpaired surrogates pass through as three-byte sequences, so that
 * every NTFS name has a UTF-8 form that leads back to it. */

int utf32_to_utf8(unicode_t u, u8 *s, int maxlen)
{
    if(u < 0x80 && maxlen >= 1)
    {
        s[0] = (u8)u;
        return 1;
    }
    if(u < 0x800 && maxlen >= 2)
    {
        s[0] = (u8)(0xc0 | (u >> 6));
        s[1] = (u8)(0x80 | (u & 0x3f));
        return 2;
    }
    if(u < 0x10000 && maxlen >= 3)
    {
        s[0] = (u8)(0xe0 | (u >> 12));
        s[1] = (u8)(0x80 | ((u >> 6) & 0x3f));
        s[2] = (u8)(0x80 | (u & 0x3f));
        return 3;
    }
    if(u >= 0x10000 && u < 0x110000 && maxlen >= 4)
    {
        s[0] = (u8)(0xf0 | (u >> 18));
        s[1] = (u8)(0x80 | ((u >> 12) & 0x3f));
        s[2] = (u8)(0x80 | ((u >> 6) & 0x3f));
        s[3] = (u8)(0x80 | (u & 0x3f));
        return 4;
    }
    return -1;
}

int utf8_to_utf32(const u8 *s, int len, unicode_t *pu)
{
    if(len < 1) return -1;
    u8 c = s[0];
    if(c < 0x80)
    {
        *pu = c;
        return 1;
    }
    int       n;
    unicode_t u, least;
    if((c & 0xe0) == 0xc0)
    {
        n     = 2;
        u     = c & 0x1f;
        least = 0x80;
    }
    else if((c & 0xf0) == 0xe0)
    {
        n     = 3;
        u     = c & 0x0f;
        least = 0x800;
    }
    else if((c & 0xf8) == 0xf0)
    {
        n     = 4;
        u     = c & 0x07;
        least = 0x10000;
    }
    else
        return -1;
    if(len < n) return -1;
    for(int i = 1; i < n; i++)
    {
        if((s[i] & 0xc0) != 0x80) return -1;
        u = (u << 6) | (s[i] & 0x3f);
    }
    if(u < least || u >= 0x110000) return -1;
    *pu = u;
    return n;
}

int utf8s_to_utf16s(const u8 *s, int len, enum utf16_endian endian, wchar_t *pwcs, int maxlen)
{
    (void)endian;
    int out = 0;
    while(len > 0 && *s && out < maxlen)
    {
        unicode_t u;
        int       n = utf8_to_utf32(s, len, &u);
        if(n < 0) return -EINVAL;
        s += n;
        len -= n;
        if(u >= 0x10000)
        {
            if(out + 2 > maxlen) break;
            u -= 0x10000;
            pwcs[out++] = (wchar_t)(0xd800 | (u >> 10));
            pwcs[out++] = (wchar_t)(0xdc00 | (u & 0x3ff));
        }
        else
            pwcs[out++] = (wchar_t)u;
    }
    return out;
}

int utf16s_to_utf8s(const wchar_t *pwcs, int len, enum utf16_endian endian, u8 *s, int maxlen)
{
    (void)endian;
    int out = 0;
    while(len > 0 && *pwcs && out < maxlen)
    {
        unicode_t u = *pwcs++;
        len--;
        if(u >= 0xd800 && u < 0xdc00 && len > 0 && *pwcs >= 0xdc00 && *pwcs < 0xe000)
        {
            u = 0x10000 + ((u - 0xd800) << 10) + (*pwcs++ - 0xdc00);
            len--;
        }
        int n = utf32_to_utf8(u, s + out, maxlen - out);
        if(n < 0) break;
        out += n;
    }
    return out;
}

static int utf8_uni2char(wchar_t uni, unsigned char *out, int boundlen)
{
    int n = utf32_to_utf8(uni, out, boundlen);
    return n < 0 ? -ENAMETOOLONG : n;
}

static int utf8_char2uni(const unsigned char *raw, int boundlen, wchar_t *uni)
{
    unicode_t u;
    int       n = utf8_to_utf32(raw, boundlen, &u);
    if(n < 0 || u > 0xffff) return -EINVAL;
    *uni = (wchar_t)u;
    return n;
}

static struct nls_table utf8_table = {
    .charset  = "utf8",
    .uni2char = utf8_uni2char,
    .char2uni = utf8_char2uni,
};

struct nls_table *load_nls(const char *charset) { return strcmp(charset, "utf8") == 0 ? &utf8_table : NULL; }

struct nls_table *load_nls_default(void) { return &utf8_table; }

void unload_nls(struct nls_table *nls) { (void)nls; }

/* The block device. Reads of any offset and length go through a bounce buffer when they do not fall on the
 * device's sectors; reads past the end of the device give zeros. */

int dos64_ntfs_bdev_read(struct block_device *bdev, u64 offset, void *buffer, size_t length)
{
    u8 *out = buffer;
    if(offset >= bdev->nr_bytes)
    {
        memset(out, 0, length);
        return 0;
    }
    if(length > bdev->nr_bytes - offset)
    {
        size_t inside = (size_t)(bdev->nr_bytes - offset);
        memset(out + inside, 0, length - inside);
        length = inside;
    }
    u32 lbs = bdev->logical_block_size;
    if(offset % lbs == 0 && length % lbs == 0)
        return bdev->read(bdev->context, offset / lbs, (u32)(length / lbs), out) ? -EIO : 0;

    u64    first  = offset / lbs;
    u64    last   = (offset + length + lbs - 1) / lbs;
    size_t span   = (size_t)(last - first) * lbs;
    u8    *bounce = dos64_ntfs_alloc(span, GFP_NOFS);
    if(!bounce) return -ENOMEM;
    int err = bdev->read(bdev->context, first, (u32)(last - first), bounce) ? -EIO : 0;
    if(!err) memcpy(out, bounce + (offset - first * lbs), length);
    dos64_ntfs_free(bounce);
    return err;
}

int bdev_rw_virt(struct block_device *bdev, sector_t sector, void *data, size_t len, blk_opf_t op)
{
    if((op & REQ_OP_MASK) != REQ_OP_READ) return -EROFS;
    return dos64_ntfs_bdev_read(bdev, (u64)sector << SECTOR_SHIFT, data, len);
}

/* Bios: read synchronously; writes fail, as the volume is read only. */

struct bio *bio_alloc(struct block_device *bdev, unsigned short nr_vecs, blk_opf_t opf, gfp_t gfp)
{
    if(!nr_vecs) nr_vecs = 1;
    struct bio *bio = dos64_ntfs_alloc(sizeof(*bio) + nr_vecs * sizeof(struct bio_vec), gfp | __GFP_ZERO);
    if(!bio) return NULL;
    bio->bi_bdev     = bdev;
    bio->bi_opf      = opf;
    bio->bi_max_vecs = nr_vecs;
    bio->bi_io_vec   = (struct bio_vec *)(bio + 1);
    return bio;
}

struct bio *bio_alloc_bioset(struct block_device *bdev, unsigned short nr_vecs, blk_opf_t opf, gfp_t gfp,
                             struct bio_set *bs)
{
    (void)bs;
    return bio_alloc(bdev, nr_vecs, opf, gfp);
}

void bio_init(struct bio *bio, struct block_device *bdev, struct bio_vec *table, unsigned short max_vecs, blk_opf_t opf)
{
    memset(bio, 0, sizeof(*bio));
    bio->bi_bdev     = bdev;
    bio->bi_opf      = opf;
    bio->bi_io_vec   = table;
    bio->bi_max_vecs = max_vecs;
}

void bio_uninit(struct bio *bio) { (void)bio; }

void bio_put(struct bio *bio) { dos64_ntfs_free(bio); }

int bioset_init(struct bio_set *bs, unsigned int pool_size, unsigned int front_pad, int flags)
{
    (void)bs;
    (void)pool_size;
    (void)front_pad;
    (void)flags;
    return 0;
}

void bioset_exit(struct bio_set *bs) { (void)bs; }

int bio_add_page(struct bio *bio, struct page *page, unsigned int len, unsigned int off)
{
    if(bio->bi_vcnt >= bio->bi_max_vecs) return 0;
    bio->bi_io_vec[bio->bi_vcnt++] = (struct bio_vec){page, len, off};
    bio->bi_iter.bi_size += len;
    return (int)len;
}

bool bio_add_folio(struct bio *bio, struct folio *folio, size_t len, size_t off)
{ return bio_add_page(bio, &folio->page, (unsigned int)len, (unsigned int)off) > 0; }

void bio_add_folio_nofail(struct bio *bio, struct folio *folio, size_t len, size_t off)
{ bio_add_folio(bio, folio, len, off); }

unsigned bio_add_vmalloc_chunk(struct bio *bio, void *vaddr, unsigned len)
{
    (void)bio;
    (void)vaddr;
    (void)len;
    return 0;
}

bool bio_add_vmalloc(struct bio *bio, void *vaddr, unsigned int len)
{
    (void)bio;
    (void)vaddr;
    (void)len;
    return false;
}

void bio_chain(struct bio *bio, struct bio *parent) { bio->bi_chain = parent; }

static int bio_do(struct bio *bio)
{
    if(bio_op(bio) != REQ_OP_READ) return -EROFS;
    u64 pos = (u64)bio->bi_iter.bi_sector << SECTOR_SHIFT;
    for(unsigned i = 0; i < bio->bi_vcnt; i++)
    {
        struct bio_vec *v   = &bio->bi_io_vec[i];
        int             err = dos64_ntfs_bdev_read(bio->bi_bdev, pos, (u8 *)v->bv_page->data + v->bv_offset, v->bv_len);
        if(err) return err;
        pos += v->bv_len;
    }
    return 0;
}

void submit_bio(struct bio *bio)
{
    int err        = bio_do(bio);
    bio->bi_status = errno_to_blk_status(err);
    if(err && bio->bi_chain) bio->bi_chain->bi_status = bio->bi_status;
    if(bio->bi_end_io) bio->bi_end_io(bio);
}

int submit_bio_wait(struct bio *bio)
{
    int err        = bio_do(bio);
    bio->bi_status = errno_to_blk_status(err);
    return err;
}

/* The page cache. */

#define HASH_BUCKETS 64
#define CACHE_LIMIT  1024

static LIST_HEAD(lru);
static unsigned long cached_pages;

static struct folio *folio_new(gfp_t gfp)
{
    struct folio *f = dos64_ntfs_alloc(sizeof(*f), gfp | __GFP_ZERO);
    if(!f) return NULL;
    f->data = dos64_ntfs_alloc(PAGE_SIZE, gfp | __GFP_ZERO);
    if(!f->data)
    {
        dos64_ntfs_free(f);
        return NULL;
    }
    f->refcount = 1;
    INIT_LIST_HEAD(&f->lru);
    return f;
}

void folio_put(struct folio *folio)
{
    if(--folio->refcount > 0) return;
    dos64_ntfs_free(folio->data);
    dos64_ntfs_free(folio);
}

void put_page(struct page *page) { folio_put(page_folio(page)); }

struct page *alloc_page(gfp_t gfp)
{
    struct folio *f = folio_new(gfp);
    return f ? &f->page : NULL;
}

struct page *alloc_pages(gfp_t gfp, unsigned int order) { return order ? NULL : alloc_page(gfp); }

void __free_page(struct page *page) { put_page(page); }

struct folio *folio_alloc(gfp_t gfp, unsigned int order) { return order ? NULL : folio_new(gfp); }

static struct page **bucket(struct address_space *mapping, pgoff_t index)
{ return &mapping->hash[index % HASH_BUCKETS]; }

static struct folio *cache_find(struct address_space *mapping, pgoff_t index)
{
    if(!mapping->hash) return NULL;
    for(struct page *p = *bucket(mapping, index); p; p = p->hash_next)
        if(p->index == index) return page_folio(p);
    return NULL;
}

/* Takes the folio out of its mapping and drops the cache's reference. */
static void cache_remove(struct folio *f)
{
    struct address_space *mapping = f->mapping;
    struct page         **link    = bucket(mapping, f->index);
    while(*link != &f->page) link = &(*link)->hash_next;
    *link = f->hash_next;
    list_del(&f->lru);
    mapping->nrpages--;
    cached_pages--;
    f->mapping = NULL;
    folio_put(f);
}

static void cache_trim(void)
{
    struct folio *f, *next;
    list_for_each_entry_safe(f, next, &lru, lru)
    {
        if(cached_pages <= CACHE_LIMIT) break;
        if(f->refcount == 1 && !folio_test_locked(f)) cache_remove(f);
    }
}

static struct folio *cache_add(struct address_space *mapping, pgoff_t index, gfp_t gfp)
{
    if(!mapping->hash)
    {
        mapping->hash = dos64_ntfs_alloc(HASH_BUCKETS * sizeof(struct page *), GFP_NOFS | __GFP_ZERO);
        if(!mapping->hash) return NULL;
    }
    cache_trim();
    struct folio *f = folio_new(gfp);
    if(!f) return NULL;
    f->mapping              = mapping;
    f->index                = index;
    f->hash_next            = *bucket(mapping, index);
    *bucket(mapping, index) = &f->page;
    list_add_tail(&f->lru, &lru);
    mapping->nrpages++;
    cached_pages++;
    return f;
}

struct folio *__filemap_get_folio(struct address_space *mapping, pgoff_t index, unsigned int fgp, gfp_t gfp)
{
    struct folio *f = cache_find(mapping, index);
    if(f)
        list_move_tail(&f->lru, &lru);
    else
    {
        if(!(fgp & FGP_CREAT)) return ERR_PTR(-ENOENT);
        f = cache_add(mapping, index, gfp);
        if(!f) return ERR_PTR(-ENOMEM);
    }
    folio_get(f);
    if(fgp & FGP_LOCK) folio_lock(f);
    return f;
}

struct page *dos64_ntfs_find_page(struct address_space *mapping, pgoff_t index, unsigned int fgp)
{
    struct folio *f = __filemap_get_folio(mapping, index, fgp, GFP_NOFS);
    return IS_ERR(f) ? NULL : &f->page;
}

struct page *grab_cache_page_nowait(struct address_space *mapping, pgoff_t index)
{ return dos64_ntfs_find_page(mapping, index, FGP_LOCK | FGP_CREAT); }

struct folio *read_cache_folio(struct address_space *mapping, pgoff_t                     index,
                               int (*filler)(struct file *, struct folio *), struct file *file)
{
    struct folio *f = __filemap_get_folio(mapping, index, FGP_CREAT, GFP_NOFS);
    if(IS_ERR(f) || folio_test_uptodate(f)) return f;
    folio_lock(f);
    int err = filler(file, f);
    if(folio_test_locked(f)) folio_unlock(f);
    if(!err && !folio_test_uptodate(f)) err = -EIO;
    if(err)
    {
        folio_put(f);
        return ERR_PTR(err);
    }
    return f;
}

struct folio *read_mapping_folio(struct address_space *mapping, pgoff_t index, struct file *file)
{ return read_cache_folio(mapping, index, mapping->a_ops->read_folio, file); }

struct page *read_mapping_page(struct address_space *mapping, pgoff_t index, struct file *file)
{
    struct folio *f = read_mapping_folio(mapping, index, file);
    return IS_ERR(f) ? ERR_CAST(f) : &f->page;
}

void truncate_inode_pages_range(struct address_space *mapping, loff_t start, loff_t end)
{
    if(!mapping->hash) return;
    pgoff_t first = (pgoff_t)((start + PAGE_SIZE - 1) >> PAGE_SHIFT);
    pgoff_t last  = end < 0 ? ~(pgoff_t)0 : (pgoff_t)(end >> PAGE_SHIFT);
    for(unsigned b = 0; b < HASH_BUCKETS; b++)
    {
        struct page *p = mapping->hash[b];
        while(p)
        {
            struct page *next = p->hash_next;
            if(p->index >= first && p->index <= last) cache_remove(page_folio(p));
            p = next;
        }
    }
}

void truncate_inode_pages(struct address_space *mapping, loff_t start)
{ truncate_inode_pages_range(mapping, start, -1); }

void truncate_inode_pages_final(struct address_space *mapping)
{
    truncate_inode_pages_range(mapping, 0, -1);
    dos64_ntfs_free(mapping->hash);
    mapping->hash = NULL;
}

void truncate_pagecache(struct inode *inode, loff_t newsize) { truncate_inode_pages(inode->i_mapping, newsize); }

void truncate_pagecache_range(struct inode *inode, loff_t start, loff_t end)
{ truncate_inode_pages_range(inode->i_mapping, start, end); }

void truncate_setsize(struct inode *inode, loff_t newsize)
{
    i_size_write(inode, newsize);
    truncate_pagecache(inode, newsize);
}

int invalidate_inode_pages2_range(struct address_space *mapping, pgoff_t start, pgoff_t end)
{
    truncate_inode_pages_range(mapping, (loff_t)start << PAGE_SHIFT, ((loff_t)end << PAGE_SHIFT) | (PAGE_SIZE - 1));
    return 0;
}

int filemap_write_and_wait(struct address_space *mapping)
{
    (void)mapping;
    return 0;
}

int filemap_write_and_wait_range(struct address_space *mapping, loff_t start, loff_t end)
{
    (void)mapping;
    (void)start;
    (void)end;
    return 0;
}

int filemap_fdatawrite(struct address_space *mapping)
{
    (void)mapping;
    return 0;
}

int filemap_fdatawait(struct address_space *mapping)
{
    (void)mapping;
    return 0;
}

int filemap_fdatawrite_range(struct address_space *mapping, loff_t start, loff_t end)
{
    (void)mapping;
    (void)start;
    (void)end;
    return 0;
}

int filemap_flush(struct address_space *mapping)
{
    (void)mapping;
    return 0;
}

int file_write_and_wait_range(struct file *file, loff_t start, loff_t end)
{
    (void)file;
    (void)start;
    (void)end;
    return 0;
}

int errseq_check(errseq_t *eseq, errseq_t since)
{
    (void)eseq;
    (void)since;
    return 0;
}

int errseq_check_and_advance(errseq_t *eseq, errseq_t *since)
{
    (void)eseq;
    (void)since;
    return 0;
}

struct folio *writeback_iter(struct address_space *mapping, struct writeback_control *wbc, struct folio *folio,
                             int *error)
{
    (void)mapping;
    (void)wbc;
    (void)folio;
    *error = 0;
    return NULL;
}

int iomap_zero_range(struct inode *inode, loff_t pos, loff_t len, bool *did_zero, iomap_iter_next_fn next,
                     const struct iomap_write_ops *write_ops, void *private)
{
    (void)inode;
    (void)pos;
    (void)len;
    (void)did_zero;
    (void)next;
    (void)write_ops;
    (void)private;
    return -EROFS;
}

bool iomap_dirty_folio(struct address_space *mapping, struct folio *folio)
{
    (void)mapping;
    (void)folio;
    return false;
}

size_t iov_iter_count(const struct iov_iter *i)
{
    (void)i;
    return 0;
}

size_t fault_in_iov_iter_readable(const struct iov_iter *i, size_t bytes)
{
    (void)i;
    return bytes;
}

size_t copy_folio_from_iter_atomic(struct folio *folio, size_t offset, size_t bytes, struct iov_iter *i)
{
    (void)folio;
    (void)offset;
    (void)bytes;
    (void)i;
    return 0;
}

/* Inodes. */

static const struct address_space_operations empty_aops;

void inode_init_once(struct inode *inode)
{
    memset(inode, 0, sizeof(*inode));
    INIT_LIST_HEAD(&inode->i_sb_list);
}

void *alloc_inode_sb(struct super_block *sb, struct kmem_cache *cache, gfp_t gfp)
{
    (void)sb;
    return kmem_cache_alloc(cache, gfp);
}

static struct inode *inode_alloc(struct super_block *sb)
{
    struct inode *inode;
    if(sb->s_op && sb->s_op->alloc_inode)
        inode = sb->s_op->alloc_inode(sb);
    else
    {
        inode = dos64_ntfs_alloc(sizeof(*inode), GFP_NOFS | __GFP_ZERO);
        if(inode) inode_init_once(inode);
    }
    if(!inode) return NULL;
    inode->i_sb            = sb;
    inode->i_blkbits       = sb->s_blocksize_bits;
    inode->i_flags         = 0;
    inode->i_nlink         = 1;
    inode->i_size          = 0;
    inode->i_blocks        = 0;
    inode->i_state         = 0;
    inode->i_hashed        = false;
    inode->i_op            = NULL;
    inode->i_fop           = NULL;
    inode->i_private       = NULL;
    inode->i_acl           = NULL;
    inode->i_default_acl   = NULL;
    inode->i_data.host     = inode;
    inode->i_data.a_ops    = &empty_aops;
    inode->i_data.hash     = NULL;
    inode->i_data.nrpages  = 0;
    inode->i_data.gfp_mask = GFP_NOFS;
    inode->i_mapping       = &inode->i_data;
    atomic_set(&inode->i_count, 1);
    list_add_tail(&inode->i_sb_list, &sb->s_inodes);
    return inode;
}

static void inode_free(struct inode *inode)
{
    struct super_block *sb = inode->i_sb;
    list_del(&inode->i_sb_list);
    if(sb->s_op && sb->s_op->free_inode)
        sb->s_op->free_inode(inode);
    else if(sb->s_op && sb->s_op->destroy_inode)
        sb->s_op->destroy_inode(inode);
    else
        dos64_ntfs_free(inode);
}

static void inode_evict(struct inode *inode)
{
    struct super_block *sb = inode->i_sb;
    inode->i_state |= I_FREEING;
    if(sb->s_op && sb->s_op->evict_inode)
        sb->s_op->evict_inode(inode);
    else
    {
        truncate_inode_pages_final(&inode->i_data);
        clear_inode(inode);
    }
    /* In case the file system left pages behind. */
    truncate_inode_pages_final(&inode->i_data);
    inode_free(inode);
}

struct inode *new_inode(struct super_block *sb) { return inode_alloc(sb); }

static struct inode *inode_find(struct super_block *sb, int (*test)(struct inode *, void *), void *data)
{
    struct inode *inode;
    list_for_each_entry(inode, &sb->s_inodes, i_sb_list)
    {
        if(inode->i_hashed && !(inode->i_state & I_FREEING) && test(inode, data)) return inode;
    }
    return NULL;
}

struct inode *iget5_locked(struct super_block *sb, u64               hashval, int (*test)(struct inode *, void *),
                           int (*set)(struct inode *, void *), void *data)
{
    (void)hashval;
    struct inode *inode = inode_find(sb, test, data);
    if(inode)
    {
        atomic_inc(&inode->i_count);
        return inode;
    }
    inode = inode_alloc(sb);
    if(!inode) return NULL;
    inode->i_state = I_NEW;
    if(set(inode, data))
    {
        inode_free(inode);
        return NULL;
    }
    inode->i_hashed = true;
    return inode;
}

struct inode *ilookup5(struct super_block *sb, u64 hashval, int (*test)(struct inode *, void *), void *data)
{
    (void)hashval;
    struct inode *inode = inode_find(sb, test, data);
    if(inode) atomic_inc(&inode->i_count);
    return inode;
}

struct inode *ilookup5_nowait(struct super_block *sb, u64 hashval, int (*test)(struct inode *, void *), void *data)
{ return ilookup5(sb, hashval, test, data); }

struct inode *find_inode_nowait(struct super_block *sb, u64 hashval, int (*match)(struct inode *, u64, void *),
                                void *data)
{
    struct inode *inode;
    list_for_each_entry(inode, &sb->s_inodes, i_sb_list)
    {
        if(!inode->i_hashed) continue;
        int r = match(inode, hashval, data);
        if(r) return r > 0 ? inode : NULL;
    }
    return NULL;
}

struct inode *igrab(struct inode *inode)
{
    if(inode->i_state & (I_FREEING | I_WILL_FREE)) return NULL;
    atomic_inc(&inode->i_count);
    return inode;
}

void ihold(struct inode *inode) { atomic_inc(&inode->i_count); }

void iput(struct inode *inode)
{
    if(!inode || IS_ERR(inode)) return;
    if(!atomic_dec_and_test(&inode->i_count)) return;
    inode_evict(inode);
}

void unlock_new_inode(struct inode *inode) { inode->i_state &= ~I_NEW; }

void discard_new_inode(struct inode *inode)
{
    inode->i_state &= ~I_NEW;
    iput(inode);
}

void iget_failed(struct inode *inode)
{
    make_bad_inode(inode);
    discard_new_inode(inode);
}

void insert_inode_hash(struct inode *inode) { inode->i_hashed = true; }

void remove_inode_hash(struct inode *inode) { inode->i_hashed = false; }

void clear_inode(struct inode *inode) { inode->i_state = I_FREEING | I_CLEAR; }

void make_bad_inode(struct inode *inode)
{
    remove_inode_hash(inode);
    inode->i_mode = S_IFREG;
}

bool is_bad_inode(struct inode *inode)
{
    (void)inode;
    return false;
}

/* Dentries: only the root's. */

struct dentry *d_make_root(struct inode *root)
{
    if(!root) return NULL;
    struct dentry *d = dos64_ntfs_alloc(sizeof(*d), GFP_NOFS | __GFP_ZERO);
    if(!d)
    {
        iput(root);
        return NULL;
    }
    d->d_inode  = root;
    d->d_sb     = root->i_sb;
    d->d_parent = d;
    return d;
}

struct dentry *d_splice_alias(struct inode *inode, struct dentry *dentry)
{
    (void)dentry;
    iput(inode);
    return ERR_PTR(-EOPNOTSUPP);
}

struct dentry *d_obtain_alias(struct inode *inode)
{
    iput(inode);
    return ERR_PTR(-EOPNOTSUPP);
}

struct dentry *d_find_alias(struct inode *inode)
{
    (void)inode;
    return NULL;
}

char *dentry_path_raw(const struct dentry *dentry, char *buf, int buflen)
{
    (void)dentry;
    if(buflen < 2) return ERR_PTR(-ENAMETOOLONG);
    buf[buflen - 2] = '/';
    buf[buflen - 1] = 0;
    return buf + buflen - 2;
}

struct dentry *generic_fh_to_dentry(struct super_block *sb, struct fid *fid, int fh_len, int fh_type,
                                    struct inode *(*get_inode)(struct super_block *, u64, u32))
{
    (void)sb;
    (void)fid;
    (void)fh_len;
    (void)fh_type;
    (void)get_inode;
    return ERR_PTR(-EOPNOTSUPP);
}

struct dentry *generic_fh_to_parent(struct super_block *sb, struct fid *fid, int fh_len, int fh_type,
                                    struct inode *(*get_inode)(struct super_block *, u64, u32))
{ return generic_fh_to_dentry(sb, fid, fh_len, fh_type, get_inode); }

/* Mounting. */

struct file_system_type *dos64_ntfs_fs_type;

int register_filesystem(struct file_system_type *fs)
{
    dos64_ntfs_fs_type = fs;
    return 0;
}

int unregister_filesystem(struct file_system_type *fs)
{
    if(dos64_ntfs_fs_type == fs) dos64_ntfs_fs_type = NULL;
    return 0;
}

int fs_parse(struct fs_context *fc, const struct fs_parameter_spec *desc, struct fs_parameter *param,
             struct fs_parse_result *result)
{
    (void)fc;
    (void)desc;
    (void)param;
    (void)result;
    return -ENOPARAM;
}

int sb_set_blocksize(struct super_block *sb, int size)
{
    if(size < 512 || size > (int)PAGE_SIZE || !is_power_of_2(size) ||
       (unsigned)size < bdev_logical_block_size(sb->s_bdev))
        return 0;
    sb->s_blocksize      = (unsigned long)size;
    sb->s_blocksize_bits = (unsigned char)ilog2(size);
    return size;
}

int sb_min_blocksize(struct super_block *sb, int size)
{
    int minsize = (int)bdev_logical_block_size(sb->s_bdev);
    return sb_set_blocksize(sb, max(size, minsize));
}

int get_tree_bdev(struct fs_context *fc, int (*fill_super)(struct super_block *, struct fs_context *))
{
    struct super_block *sb = dos64_ntfs_alloc(sizeof(*sb), GFP_NOFS | __GFP_ZERO);
    if(!sb) return -ENOMEM;
    INIT_LIST_HEAD(&sb->s_inodes);
    sb->s_bdev           = fc->bdev;
    sb->s_fs_info        = fc->s_fs_info;
    fc->s_fs_info        = NULL;
    sb->s_flags          = fc->sb_flags;
    sb->s_user_ns        = &init_user_ns;
    sb->s_blocksize      = 512;
    sb->s_blocksize_bits = 9;
    sb->s_maxbytes       = MAX_LFS_FILESIZE;
    memcpy(sb->s_id, "ntfs", 5);
    int err = fill_super(sb, fc);
    if(err)
    {
        /* fill_super() frees what it made, the volume included, when it fails. */
        while(!list_empty(&sb->s_inodes)) inode_evict(list_first_entry(&sb->s_inodes, struct inode, i_sb_list));
        dos64_ntfs_free(sb);
        return err;
    }
    sb->s_flags |= SB_ACTIVE;
    fc->root = sb->s_root;
    return 0;
}

void generic_shutdown_super(struct super_block *sb)
{
    if(sb->s_root)
    {
        iput(sb->s_root->d_inode);
        dos64_ntfs_free(sb->s_root);
        sb->s_root = NULL;
    }
    if(sb->s_op && sb->s_op->put_super) sb->s_op->put_super(sb);
    while(!list_empty(&sb->s_inodes))
    {
        struct inode *inode = list_first_entry(&sb->s_inodes, struct inode, i_sb_list);
        printk("ntfs: inode %llu still in use at unmount\n", (unsigned long long)inode->i_ino);
        inode_evict(inode);
    }
}

void kill_block_super(struct super_block *sb)
{
    generic_shutdown_super(sb);
    dos64_ntfs_free(sb);
}