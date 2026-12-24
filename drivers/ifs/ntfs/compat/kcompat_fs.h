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
 * @file kcompat_fs.h
 * @brief Inodes, super blocks, mappings, the block layer and the rest of Linux's VFS for Linux's NTFS.
 *
 * Part of kcompat.h. Only what the read path uses works: inodes found or made by iget5_locked() and freed when their
 * last reference goes, mappings read through their read_folio(), bios read synchronously through the volume's sector
 * reader, NLS limited to UTF-8, and directories listed through dir_emit(). The write paths, the dentry cache, extended
 * attributes, ACLs and the iomap write and seek paths are declared so that the driver compiles, and fail when called.
 */

#ifndef DOS64_NTFS_KCOMPAT_FS_H
#define DOS64_NTFS_KCOMPAT_FS_H

#include "kcompat_base.h"
#include "kcompat_mm.h"

struct inode;
struct super_block;
struct file;
struct dentry;
struct bio;
struct block_device;
struct fs_context;
struct seq_file;
struct kiocb;
struct iov_iter;
struct vm_area_struct;
struct vm_fault;
struct poll_table_struct;
struct writeback_control;
struct readahead_control;
struct swap_info_struct;
struct kstatfs;
struct kstat;
struct path;
struct fiemap_extent_info;
struct file_lock;
struct file_kattr;
struct mnt_idmap;
struct user_namespace;
struct posix_acl;
struct iattr;
struct delayed_call;
struct fid;
struct pipe_inode_info;
struct file_lease;
struct vm_area_desc;

/* Time. */

void ktime_get_coarse_real_ts64(struct timespec64 *ts);
void ktime_get_real_ts64(struct timespec64 *ts);
#define current_time(inode) dos64_ntfs_current_time()
struct timespec64 dos64_ntfs_current_time(void);
#define ktime_get()              0LL
#define ktime_get_ns()           0ULL
#define ktime_get_real_seconds() dos64_ntfs_current_time().tv_sec
#define jiffies                  0UL
#define HZ                       100
#define msecs_to_jiffies(m)      ((unsigned long)(m))
#define time_after(a, b)         ((long)((b) - (a)) < 0)
#define NSEC_PER_SEC             1000000000L

/* Users and groups: every file belongs to user and group 0. */

#define KUIDT_INIT(v)           ((kuid_t){v})
#define KGIDT_INIT(v)           ((kgid_t){v})
#define GLOBAL_ROOT_UID         KUIDT_INIT(0)
#define GLOBAL_ROOT_GID         KGIDT_INIT(0)
#define INVALID_UID             KUIDT_INIT((uid_t) - 1)
#define INVALID_GID             KGIDT_INIT((gid_t) - 1)
#define uid_valid(u)            ((u).val != (uid_t) - 1)
#define gid_valid(g)            ((g).val != (gid_t) - 1)
#define uid_eq(a, b)            ((a).val == (b).val)
#define gid_eq(a, b)            ((a).val == (b).val)
#define make_kuid(ns, u)        KUIDT_INIT(u)
#define make_kgid(ns, g)        KGIDT_INIT(g)
#define from_kuid(ns, u)        ((u).val)
#define from_kgid(ns, g)        ((g).val)
#define from_kuid_munged(ns, u) ((u).val)
#define from_kgid_munged(ns, g) ((g).val)
#define current_user_ns()       ((struct user_namespace *)0)
#define current_fsuid()         GLOBAL_ROOT_UID
#define current_fsgid()         GLOBAL_ROOT_GID
#define in_group_p(g)           true
#define capable(c)              true
#define i_uid_read(i)           ((i)->i_uid.val)
#define i_gid_read(i)           ((i)->i_gid.val)
#define i_uid_write(i, u)       ((i)->i_uid.val = (u))
#define i_gid_write(i, g)       ((i)->i_gid.val = (g))
#define i_uid_into_vfsuid(m, i) ((i)->i_uid)
#define vfsuid_into_kuid(u)     (u)
extern struct user_namespace init_user_ns;
extern struct mnt_idmap      nop_mnt_idmap;

/* Modes. */

#define S_IFMT      00170000
#define S_IFSOCK    0140000
#define S_IFLNK     0120000
#define S_IFREG     0100000
#define S_IFBLK     0060000
#define S_IFDIR     0040000
#define S_IFCHR     0020000
#define S_IFIFO     0010000
#define S_ISUID     0004000
#define S_ISGID     0002000
#define S_ISVTX     0001000
#define S_IRWXU     00700
#define S_IRUSR     00400
#define S_IWUSR     00200
#define S_IXUSR     00100
#define S_IRWXG     00070
#define S_IRGRP     00040
#define S_IWGRP     00020
#define S_IXGRP     00010
#define S_IRWXO     00007
#define S_IROTH     00004
#define S_IWOTH     00002
#define S_IXOTH     00001
#define S_IRWXUGO   (S_IRWXU | S_IRWXG | S_IRWXO)
#define S_IALLUGO   (S_ISUID | S_ISGID | S_ISVTX | S_IRWXUGO)
#define S_IRUGO     (S_IRUSR | S_IRGRP | S_IROTH)
#define S_IWUGO     (S_IWUSR | S_IWGRP | S_IWOTH)
#define S_IXUGO     (S_IXUSR | S_IXGRP | S_IXOTH)
#define S_ISLNK(m)  (((m) & S_IFMT) == S_IFLNK)
#define S_ISREG(m)  (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m)  (((m) & S_IFMT) == S_IFDIR)
#define S_ISCHR(m)  (((m) & S_IFMT) == S_IFCHR)
#define S_ISBLK(m)  (((m) & S_IFMT) == S_IFBLK)
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)
typedef unsigned int mode_t;

#define DT_UNKNOWN 0
#define DT_FIFO    1
#define DT_CHR     2
#define DT_DIR     4
#define DT_BLK     6
#define DT_REG     8
#define DT_LNK     10
#define DT_SOCK    12
#define DT_WHT     14

#define MAJOR(d)          ((unsigned int)((d) >> 20))
#define MINOR(d)          ((unsigned int)((d) & 0xfffff))
#define MKDEV(a, b)       (((a) << 20) | (b))
#define new_decode_dev(d) ((dev_t)(d))
#define new_encode_dev(d) ((u32)(d))
#define old_valid_dev(d)  (MAJOR(d) < 256 && MINOR(d) < 256)

/* The NLS tables: DOS64's reader names files in UTF-8 only. */

#define NLS_MAX_CHARSET_SIZE 6
typedef u16 wchar_t_k;
#define wchar_t wchar_t_k
typedef u32 unicode_t;

enum utf16_endian
{
    UTF16_HOST_ENDIAN,
    UTF16_LITTLE_ENDIAN,
    UTF16_BIG_ENDIAN
};

struct nls_table
{
    const char *charset;
    int (*uni2char)(wchar_t uni, unsigned char *out, int boundlen);
    int (*char2uni)(const unsigned char *rawstring, int boundlen, wchar_t *uni);
    const unsigned char *charset2lower;
    const unsigned char *charset2upper;
};

struct nls_table *load_nls(const char *charset);
struct nls_table *load_nls_default(void);
void              unload_nls(struct nls_table *nls);
int               utf8s_to_utf16s(const u8 *s, int len, enum utf16_endian endian, wchar_t *pwcs, int maxlen);
int               utf16s_to_utf8s(const wchar_t *pwcs, int len, enum utf16_endian endian, u8 *s, int maxlen);
int               utf8_to_utf32(const u8 *s, int len, unicode_t *pu);
int               utf32_to_utf8(unicode_t u, u8 *s, int maxlen);

/* Block devices and bios. */

struct address_space_operations;

/** A mapping: the page cache of one inode, or of the whole device. */
struct address_space
{
    struct inode                          *host;
    const struct address_space_operations *a_ops;
    struct page                          **hash;
    unsigned long                          nrpages;
    gfp_t                                  gfp_mask;
    unsigned long                          flags;
    struct rw_semaphore                    invalidate_lock;
    errseq_t                               wb_err;
};

/** The volume, read through the sector reader the host gives. */
struct block_device
{
    struct address_space *bd_mapping;
    struct inode         *bd_inode;
    unsigned int          bd_block_size;
    unsigned int          logical_block_size;
    unsigned long long    nr_bytes;
    int (*read)(void *context, uint64_t sector, uint32_t count, void *buffer);
    void *context;
};

#define REQ_OP_READ         0u
#define REQ_OP_WRITE        1u
#define REQ_OP_FLUSH        2u
#define REQ_OP_DISCARD      3u
#define REQ_OP_MASK         0xffu
#define REQ_SYNC            (1u << 8)
#define REQ_META            (1u << 9)
#define REQ_PRIO            (1u << 10)
#define REQ_FUA             (1u << 11)
#define REQ_PREFLUSH        (1u << 12)
#define REQ_RAHEAD          (1u << 13)
#define REQ_IDLE            (1u << 14)
#define BLK_STS_OK          0
#define BLK_STS_IOERR       10
#define BIO_MAX_VECS        256u
#define SECTOR_MASK         (SECTOR_SIZE - 1)
#define BLKDEV_ZERO_NOUNMAP 1u

struct bio_vec
{
    struct page *bv_page;
    unsigned int bv_len;
    unsigned int bv_offset;
};

struct bvec_iter
{
    sector_t     bi_sector;
    unsigned int bi_size;
    unsigned int bi_idx;
};

typedef void(bio_end_io_t)(struct bio *);

struct bio
{
    struct block_device *bi_bdev;
    blk_opf_t            bi_opf;
    blk_status_t         bi_status;
    struct bvec_iter     bi_iter;
    bio_end_io_t        *bi_end_io;
    void                *bi_private;
    unsigned short       bi_vcnt;
    unsigned short       bi_max_vecs;
    struct bio_vec      *bi_io_vec;
    struct bio          *bi_chain;
};

struct bio_set
{ int dummy; };

struct folio_iter
{
    struct folio *folio;
    size_t        offset;
    size_t        length;
    unsigned int  idx;
};

struct bio *bio_alloc(struct block_device *bdev, unsigned short nr_vecs, blk_opf_t opf, gfp_t gfp);
struct bio *bio_alloc_bioset(struct block_device *bdev, unsigned short nr_vecs, blk_opf_t opf, gfp_t gfp,
                             struct bio_set *bs);
void        bio_put(struct bio *bio);
int         bio_add_page(struct bio *bio, struct page *page, unsigned int len, unsigned int off);
bool        bio_add_folio(struct bio *bio, struct folio *folio, size_t len, size_t off);
void        bio_add_folio_nofail(struct bio *bio, struct folio *folio, size_t len, size_t off);
unsigned    bio_add_vmalloc_chunk(struct bio *bio, void *vaddr, unsigned len);
bool        bio_add_vmalloc(struct bio *bio, void *vaddr, unsigned int len);
void        bio_chain(struct bio *bio, struct bio *parent);
void        submit_bio(struct bio *bio);
int         submit_bio_wait(struct bio *bio);
void        bio_init(struct bio *bio, struct block_device *bdev, struct bio_vec *table, unsigned short max_vecs,
                     blk_opf_t opf);
void        bio_uninit(struct bio *bio);
int         bdev_rw_virt(struct block_device *bdev, sector_t sector, void *data, size_t len, blk_opf_t op);
int         bioset_init(struct bio_set *bs, unsigned int pool_size, unsigned int front_pad, int flags);
void        bioset_exit(struct bio_set *bs);
#define BIOSET_NEED_BVECS      1
#define bio_max_segs(n)        ((unsigned short)min_t(unsigned int, n, BIO_MAX_VECS))
#define bio_end_sector(b)      ((b)->bi_iter.bi_sector + ((b)->bi_iter.bi_size >> SECTOR_SHIFT))
#define bio_op(b)              ((b)->bi_opf & REQ_OP_MASK)
#define bio_sectors(b)         ((b)->bi_iter.bi_size >> SECTOR_SHIFT)
#define blk_status_to_errno(s) ((s) ? -EIO : 0)
#define errno_to_blk_status(e) ((blk_status_t)((e) ? BLK_STS_IOERR : BLK_STS_OK))
#define bio_for_each_folio_all(fi, bio)                                                                          \
    for((fi).idx = 0; (fi).idx < (bio)->bi_vcnt && ((fi).folio = page_folio((bio)->bi_io_vec[(fi).idx].bv_page), \
                                                   (fi).offset = (bio)->bi_io_vec[(fi).idx].bv_offset,           \
                                                   (fi).length = (bio)->bi_io_vec[(fi).idx].bv_len, 1);          \
        (fi).idx++)

#define bdev_logical_block_size(b)          ((b)->logical_block_size)
#define bdev_physical_block_size(b)         ((b)->logical_block_size)
#define bdev_nr_bytes(b)                    ((b)->nr_bytes)
#define bdev_nr_sectors(b)                  ((b)->nr_bytes >> SECTOR_SHIFT)
#define bdev_max_discard_sectors(b)         ((void)(b), 0u)
#define bdev_discard_granularity(b)         ((void)(b), 0u)
#define bdev_read_only(b)                   ((void)(b), true)
#define bdev_freeze(b)                      ((void)(b), 0)
#define bdev_thaw(b)                        ((void)(b), 0)
#define sync_blockdev(b)                    ((void)(b), 0)
#define blkdev_issue_flush(b)               ((void)(b), 0)
#define blkdev_issue_discard(b, s, n, g)    ((void)(b), -EROFS)
#define blkdev_issue_zeroout(b, s, n, g, f) ((void)(b), -EROFS)
#define invalidate_bdev(b)                  ((void)(b))

/* Inodes. */

#define I_NEW            (1u << 0)
#define I_DIRTY_SYNC     (1u << 1)
#define I_DIRTY_DATASYNC (1u << 2)
#define I_DIRTY_PAGES    (1u << 3)
#define I_FREEING        (1u << 4)
#define I_CLEAR          (1u << 5)
#define I_WILL_FREE      (1u << 6)
#define I_SYNC           (1u << 7)
#define I_DIRTY          (I_DIRTY_SYNC | I_DIRTY_DATASYNC | I_DIRTY_PAGES)
#define S_SYNC           (1u << 0)
#define S_NOATIME        (1u << 1)
#define S_APPEND         (1u << 2)
#define S_IMMUTABLE      (1u << 3)
#define S_DEAD           (1u << 4)
#define S_NOQUOTA        (1u << 5)
#define S_DIRSYNC        (1u << 6)
#define S_NOCMTIME       (1u << 7)
#define S_SWAPFILE       (1u << 8)
#define S_PRIVATE        (1u << 9)
#define S_IMA            (1u << 10)
#define S_AUTOMOUNT      (1u << 11)
#define S_NOSEC          (1u << 12)
#define S_DAX            0u
#define S_ENCRYPTED      (1u << 14)
#define S_CASEFOLD       (1u << 15)
#define S_VERITY         (1u << 16)
#define S_KERNEL_FILE    (1u << 17)
#define ACL_NOT_CACHED   ((void *)(-1))

struct inode_operations;
struct file_operations;

/** A VFS inode: the part of an NTFS inode that Linux keeps for every file system. */
struct inode
{
    umode_t                        i_mode;
    unsigned short                 i_opflags;
    kuid_t                         i_uid;
    kgid_t                         i_gid;
    unsigned int                   i_flags;
    struct posix_acl              *i_acl;
    struct posix_acl              *i_default_acl;
    const struct inode_operations *i_op;
    struct super_block            *i_sb;
    struct address_space          *i_mapping;
    u64                            i_ino;
    unsigned int                   i_nlink;
    dev_t                          i_rdev;
    loff_t                         i_size;
    struct timespec64              i_atime;
    struct timespec64              i_mtime;
    struct timespec64              i_ctime;
    spinlock_t                     i_lock;
    unsigned short                 i_bytes;
    u8                             i_blkbits;
    blkcnt_t                       i_blocks;
    unsigned int                   i_state;
    struct rw_semaphore            i_rwsem;
    atomic_t                       i_count;
    u32                            i_generation;
    u64                            i_version;
    const struct file_operations  *i_fop;
    struct address_space           i_data;
    void                          *i_private;
    struct list_head               i_sb_list;
    bool                           i_hashed;
};

struct super_operations
{
    struct inode *(*alloc_inode)(struct super_block *sb);
    void (*destroy_inode)(struct inode *);
    void (*free_inode)(struct inode *);
    void (*dirty_inode)(struct inode *, int flags);
    int (*write_inode)(struct inode *, struct writeback_control *wbc);
    int (*drop_inode)(struct inode *);
    void (*evict_inode)(struct inode *);
    void (*put_super)(struct super_block *);
    int (*sync_fs)(struct super_block *sb, int wait);
    int (*freeze_fs)(struct super_block *);
    int (*unfreeze_fs)(struct super_block *);
    int (*statfs)(struct dentry *, struct kstatfs *);
    void (*umount_begin)(struct super_block *);
    int (*show_options)(struct seq_file *, struct dentry *);
    void (*shutdown)(struct super_block *sb);
};

struct xattr_handler;
struct export_operations;
struct dentry_operations;

#define SB_RDONLY      (1ul << 0)
#define SB_NOSUID      (1ul << 1)
#define SB_NODEV       (1ul << 2)
#define SB_NOEXEC      (1ul << 3)
#define SB_SYNCHRONOUS (1ul << 4)
#define SB_MANDLOCK    (1ul << 6)
#define SB_DIRSYNC     (1ul << 7)
#define SB_NOATIME     (1ul << 10)
#define SB_NODIRATIME  (1ul << 11)
#define SB_SILENT      (1ul << 15)
#define SB_POSIXACL    (1ul << 16)
#define SB_INLINECRYPT (1ul << 17)
#define SB_KERNMOUNT   (1ul << 22)
#define SB_I_VERSION   (1ul << 23)
#define SB_LAZYTIME    (1ul << 25)
#define SB_ACTIVE      (1ul << 30)
#define SB_I_CGROUPWB  1u
#define SB_I_ALLOW_HSM 2u
#define SB_I_NOUMASK   4u

/** A mounted volume. */
struct super_block
{
    struct list_head                   s_inodes;
    unsigned long                      s_blocksize;
    unsigned char                      s_blocksize_bits;
    loff_t                             s_maxbytes;
    const struct super_operations     *s_op;
    const struct export_operations    *s_export_op;
    const struct xattr_handler *const *s_xattr;
    const struct dentry_operations    *s_d_op;
    unsigned long                      s_flags;
    unsigned long                      s_iflags;
    unsigned long                      s_magic;
    struct dentry                     *s_root;
    struct block_device               *s_bdev;
    void                              *s_fs_info;
    u32                                s_time_gran;
    time64_t                           s_time_min;
    time64_t                           s_time_max;
    errseq_t                           s_wb_err;
    char                               s_id[32];
    struct user_namespace             *s_user_ns;
};

#define sb_rdonly(sb)                       ((sb)->s_flags & SB_RDONLY)
#define sb_start_intwrite(sb)               ((void)(sb))
#define sb_end_intwrite(sb)                 ((void)(sb))
#define sb_start_write(sb)                  ((void)(sb))
#define sb_end_write(sb)                    ((void)(sb))
#define sb_start_pagefault(sb)              ((void)(sb))
#define sb_end_pagefault(sb)                ((void)(sb))
#define i_size_read(i)                      ((i)->i_size)
#define i_size_write(i, s)                  ((i)->i_size = (s))
#define i_blocksize(i)                      (1u << (i)->i_blkbits)
#define inode_state_read_once(i)            ((i)->i_state)
#define inode_state_read(i)                 ((i)->i_state)
#define inode_state_set(i, f)               ((i)->i_state |= (f))
#define inode_state_clear(i, f)             ((i)->i_state &= ~(f))
#define inode_lock(i)                       ((void)(i))
#define inode_unlock(i)                     ((void)(i))
#define inode_lock_shared(i)                ((void)(i))
#define inode_unlock_shared(i)              ((void)(i))
#define inode_lock_nested(i, c)             ((void)(i), (void)(c))
#define inode_trylock(i)                    ((void)(i), 1)
#define inode_dio_wait(i)                   ((void)(i))
#define inode_is_locked(i)                  ((void)(i), 1)
#define filemap_invalidate_lock(m)          ((void)(m))
#define filemap_invalidate_unlock(m)        ((void)(m))
#define filemap_invalidate_lock_shared(m)   ((void)(m))
#define filemap_invalidate_unlock_shared(m) ((void)(m))
#define IS_RDONLY(i)                        sb_rdonly((i)->i_sb)
#define IS_IMMUTABLE(i)                     ((i)->i_flags & S_IMMUTABLE)
#define IS_APPEND(i)                        ((i)->i_flags & S_APPEND)
#define IS_SYNC(i)                          ((i)->i_flags & S_SYNC)
#define IS_DIRSYNC(i)                       ((i)->i_flags & S_DIRSYNC)
#define IS_NOATIME(i)                       ((i)->i_flags & S_NOATIME)
#define IS_POSIXACL(i)                      ((i)->i_sb->s_flags & SB_POSIXACL)
#define HAS_UNMAPPED_ID(m, i)               false

static inline struct timespec64 inode_get_atime(const struct inode *i) { return i->i_atime; }

static inline struct timespec64 inode_get_mtime(const struct inode *i) { return i->i_mtime; }

static inline struct timespec64 inode_get_ctime(const struct inode *i) { return i->i_ctime; }

static inline time64_t inode_get_atime_sec(const struct inode *i) { return i->i_atime.tv_sec; }

static inline time64_t inode_get_mtime_sec(const struct inode *i) { return i->i_mtime.tv_sec; }

static inline time64_t inode_get_ctime_sec(const struct inode *i) { return i->i_ctime.tv_sec; }

static inline struct timespec64 inode_set_atime_to_ts(struct inode *i, struct timespec64 t) { return i->i_atime = t; }

static inline struct timespec64 inode_set_mtime_to_ts(struct inode *i, struct timespec64 t) { return i->i_mtime = t; }

static inline struct timespec64 inode_set_ctime_to_ts(struct inode *i, struct timespec64 t) { return i->i_ctime = t; }

static inline struct timespec64 inode_set_ctime_current(struct inode *i)
{ return i->i_ctime = dos64_ntfs_current_time(); }

static inline struct timespec64 inode_set_atime(struct inode *i, time64_t s, long ns)
{
    i->i_atime = (struct timespec64){s, ns};
    return i->i_atime;
}

static inline struct timespec64 inode_set_mtime(struct inode *i, time64_t s, long ns)
{
    i->i_mtime = (struct timespec64){s, ns};
    return i->i_mtime;
}

static inline struct timespec64 inode_set_ctime(struct inode *i, time64_t s, long ns)
{
    i->i_ctime = (struct timespec64){s, ns};
    return i->i_ctime;
}

static inline bool timespec64_equal(const struct timespec64 *a, const struct timespec64 *b)
{ return a->tv_sec == b->tv_sec && a->tv_nsec == b->tv_nsec; }

static inline int timespec64_compare(const struct timespec64 *a, const struct timespec64 *b)
{
    if(a->tv_sec != b->tv_sec) return a->tv_sec < b->tv_sec ? -1 : 1;
    return a->tv_nsec < b->tv_nsec ? -1 : a->tv_nsec > b->tv_nsec;
}

static inline void set_nlink(struct inode *i, unsigned int n) { i->i_nlink = n; }

static inline void inc_nlink(struct inode *i) { i->i_nlink++; }

static inline void drop_nlink(struct inode *i) { i->i_nlink--; }

static inline void clear_nlink(struct inode *i) { i->i_nlink = 0; }

static inline void inode_inc_iversion(struct inode *i) { i->i_version++; }

static inline u64 inode_query_iversion(struct inode *i) { return i->i_version; }

#define inode_peek_iversion(i)            ((i)->i_version)
#define inode_set_iversion(i, v)          ((i)->i_version = (v))
#define inode_eq_iversion(i, v)           ((i)->i_version == (v))
#define inode_wrong_type(i, m)            ((((i)->i_mode ^ (m)) & S_IFMT) != 0)
#define inode_unhashed(i)                 (!(i)->i_hashed)
#define inode_attach_wb(i, f)             ((void)(i))
#define inode_init_owner(m, i, d, mo)     ((i)->i_mode = (mo))
#define inode_owner_or_capable(m, i)      true
#define inode_needs_sync(i)               false
#define inode_generic_drop(i)             1
#define generic_drop_inode(i)             1
#define inode_has_buffers(i)              false
#define mapping_set_error(m, e)           ((void)(m), (void)(e))
#define mapping_gfp_mask(m)               ((m)->gfp_mask)
#define mapping_set_gfp_mask(m, g)        ((m)->gfp_mask = (g))
#define mapping_set_large_folios(m)       ((void)(m))
#define mapping_set_folio_min_order(m, o) ((void)(m))
#define mapping_set_unevictable(m)        ((void)(m))
#define mapping_mapped(m)                 false
#define mapping_writably_mapped(m)        false
#define mapping_tagged(m, t)              false
#define mark_inode_dirty(i)               ((void)(i))
#define mark_inode_dirty_sync(i)          ((void)(i))
#define __mark_inode_dirty(i, f)          ((void)(i))
#define inode_needs_update_time(i)        0
#define write_inode_now(i, s)             ((void)(i), 0)
#define sync_inode_metadata(i, w)         ((void)(i), 0)
#define file_update_time(f)               0
#define file_modified(f)                  0
#define security_inode_init_security(...) 0
#define init_special_inode(i, m, d)       ((i)->i_mode = (m), (i)->i_rdev = (d))

void          inode_init_once(struct inode *inode);
struct inode *new_inode(struct super_block *sb);
struct inode *iget5_locked(struct super_block *sb, u64               hashval, int (*test)(struct inode *, void *),
                           int (*set)(struct inode *, void *), void *data);
struct inode *ilookup5(struct super_block *sb, u64 hashval, int (*test)(struct inode *, void *), void *data);
struct inode *ilookup5_nowait(struct super_block *sb, u64 hashval, int (*test)(struct inode *, void *), void *data);
struct inode *iget_locked(struct super_block *sb, unsigned long ino);
struct inode *igrab(struct inode *inode);
void          ihold(struct inode *inode);
void          iput(struct inode *inode);
void          unlock_new_inode(struct inode *inode);
void          discard_new_inode(struct inode *inode);
void          iget_failed(struct inode *inode);
void          insert_inode_hash(struct inode *inode);
void          remove_inode_hash(struct inode *inode);
void          clear_inode(struct inode *inode);
void          make_bad_inode(struct inode *inode);
bool          is_bad_inode(struct inode *inode);
void         *alloc_inode_sb(struct super_block *sb, struct kmem_cache *cache, gfp_t gfp);
void          truncate_inode_pages(struct address_space *mapping, loff_t start);
void          truncate_inode_pages_final(struct address_space *mapping);
void          truncate_inode_pages_range(struct address_space *mapping, loff_t start, loff_t end);
void          truncate_pagecache(struct inode *inode, loff_t newsize);
void          truncate_pagecache_range(struct inode *inode, loff_t start, loff_t end);
void          truncate_setsize(struct inode *inode, loff_t newsize);
int           invalidate_inode_pages2_range(struct address_space *mapping, pgoff_t start, pgoff_t end);
int           filemap_write_and_wait(struct address_space *mapping);
int           filemap_write_and_wait_range(struct address_space *mapping, loff_t start, loff_t end);
int           filemap_fdatawrite(struct address_space *mapping);
int           filemap_fdatawait(struct address_space *mapping);
int           filemap_fdatawrite_range(struct address_space *mapping, loff_t start, loff_t end);
int           filemap_flush(struct address_space *mapping);
int           file_write_and_wait_range(struct file *file, loff_t start, loff_t end);
int           errseq_check(errseq_t *eseq, errseq_t since);
int           errseq_check_and_advance(errseq_t *eseq, errseq_t *since);
#define errseq_set(e, err) ((void)(e), (void)(err))
#define errseq_sample(e)   0u

/* The page cache. */

#define FGP_ACCESSED       0x01u
#define FGP_LOCK           0x02u
#define FGP_CREAT          0x04u
#define FGP_WRITE          0x08u
#define FGP_NOFS           0x10u
#define FGP_NOWAIT         0x20u
#define FGP_FOR_MMAP       0x40u
#define FGP_STABLE         0x80u
#define FGP_WRITEBEGIN     (FGP_LOCK | FGP_WRITE | FGP_CREAT | FGP_STABLE)
#define AOP_TRUNCATED_PAGE 0x80001

struct file_ra_state
{
    pgoff_t      start;
    unsigned int size;
    unsigned int async_size;
    unsigned int ra_pages;
    unsigned int mmap_miss;
    loff_t       prev_pos;
};

struct address_space_operations
{
    int (*read_folio)(struct file *, struct folio *);
    void (*readahead)(struct readahead_control *);
    int (*writepages)(struct address_space *, struct writeback_control *);
    bool (*dirty_folio)(struct address_space *, struct folio *);
    sector_t (*bmap)(struct address_space *, sector_t);
    void (*invalidate_folio)(struct folio *, size_t offset, size_t len);
    bool (*release_folio)(struct folio *, gfp_t);
    int (*migrate_folio)(struct address_space *, struct folio *dst, struct folio *src, int mode);
    bool (*is_partially_uptodate)(struct folio *, size_t from, size_t count);
    int (*error_remove_folio)(struct address_space *, struct folio *);
    int (*swap_activate)(struct swap_info_struct *sis, struct file *file, sector_t *span);
};

struct folio *__filemap_get_folio(struct address_space *mapping, pgoff_t index, unsigned int fgp, gfp_t gfp);
struct folio *read_mapping_folio(struct address_space *mapping, pgoff_t index, struct file *file);
struct page  *read_mapping_page(struct address_space *mapping, pgoff_t index, struct file *file);
struct folio *read_cache_folio(struct address_space *mapping, pgoff_t                     index,
                               int (*filler)(struct file *, struct folio *), struct file *file);
struct page  *grab_cache_page_nowait(struct address_space *mapping, pgoff_t index);
#define filemap_get_folio(m, i)      __filemap_get_folio(m, i, 0, 0)
#define filemap_lock_folio(m, i)     __filemap_get_folio(m, i, FGP_LOCK, 0)
#define filemap_grab_folio(m, i)     __filemap_get_folio(m, i, FGP_LOCK | FGP_CREAT | FGP_ACCESSED, 0)
#define find_get_page(m, i)          dos64_ntfs_find_page(m, i, 0)
#define find_lock_page(m, i)         dos64_ntfs_find_page(m, i, FGP_LOCK)
#define find_or_create_page(m, i, g) dos64_ntfs_find_page(m, i, FGP_LOCK | FGP_CREAT)
#define grab_cache_page(m, i)        dos64_ntfs_find_page(m, i, FGP_LOCK | FGP_CREAT)
struct page *dos64_ntfs_find_page(struct address_space *mapping, pgoff_t index, unsigned int fgp);
#define file_ra_state_init(ra, m)                   ((void)(ra), (void)(m))
#define page_cache_sync_readahead(m, ra, f, i, n)   ((void)(m), (void)(ra))
#define page_cache_async_readahead(m, ra, f, fo, n) ((void)(m), (void)(ra))
#define filemap_dirty_folio(m, f)                   ((void)(m), (void)(f), false)
#define filemap_release_folio(f, g)                 ((void)(f), true)
#define folio_cancel_dirty(f)                       ((void)(f))

/* Files and directories. */

#define FMODE_READ             0x1u
#define FMODE_WRITE            0x2u
#define FMODE_LSEEK            0x4u
#define FMODE_NOWAIT           0x8u
#define FMODE_CAN_ODIRECT      0x10u
#define FMODE_BUF_RASYNC       0x20u
#define FOP_BUFFER_RASYNC      0x1u
#define FOP_DIO_PARALLEL_WRITE 0x2u
#define FOP_UNSIGNED_OFFSET    0x4u
#define FOP_DONTCACHE          0x8u
#define FOP_BUFFER_WASYNC      0x10u
#define FOP_MMAP_SYNC          0x20u
#define O_DIRECT               040000
#define O_SYNC                 04010000
#define O_DSYNC                010000
#define O_APPEND               02000
#define O_NOATIME              01000000
#define SEEK_SET               0
#define SEEK_CUR               1
#define SEEK_END               2
#define SEEK_DATA              3
#define SEEK_HOLE              4
#define RENAME_NOREPLACE       1u
#define RENAME_EXCHANGE        2u
#define RENAME_WHITEOUT        4u
#define LOOKUP_RCU             0x1u
#define MAY_EXEC               0x1
#define MAY_WRITE              0x2
#define MAY_READ               0x4
#define MAY_NOT_BLOCK          0x80

/** An open file: only a directory's, which ntfs_readdir() is given. */
struct file
{
    struct inode                 *f_inode;
    struct address_space         *f_mapping;
    const struct file_operations *f_op;
    void                         *private_data;
    loff_t                        f_pos;
    unsigned int                  f_flags;
    fmode_t                       f_mode;
    struct file_ra_state          f_ra;
    errseq_t                      f_wb_err;
};

#define file_inode(f)     ((f)->f_inode)
#define file_mnt_idmap(f) (&nop_mnt_idmap)
#define file_accessed(f)  ((void)(f))

struct dir_context;
typedef bool (*filldir_t)(struct dir_context *, const char *, int, loff_t, u64, unsigned);

struct dir_context
{
    filldir_t actor;
    loff_t    pos;
    int       count;
};

static inline bool dir_emit(struct dir_context *ctx, const char *name, int namelen, u64 ino, unsigned type)
{ return ctx->actor(ctx, name, namelen, ctx->pos, ino, type); }

static inline bool dir_emit_dots(struct file *file, struct dir_context *ctx)
{
    if(ctx->pos == 0)
    {
        if(!ctx->actor(ctx, ".", 1, ctx->pos, file->f_inode->i_ino, DT_DIR)) return false;
        ctx->pos = 1;
    }
    if(ctx->pos == 1)
    {
        if(!ctx->actor(ctx, "..", 2, ctx->pos, 0, DT_DIR)) return false;
        ctx->pos = 2;
    }
    return true;
}

struct file_operations
{
    struct module *owner;
    unsigned int   fop_flags;
    loff_t (*llseek)(struct file *, loff_t, int);
    ssize_t (*read)(struct file *, char *, size_t, loff_t *);
    ssize_t (*write)(struct file *, const char *, size_t, loff_t *);
    ssize_t (*read_iter)(struct kiocb *, struct iov_iter *);
    ssize_t (*write_iter)(struct kiocb *, struct iov_iter *);
    int (*iterate_shared)(struct file *, struct dir_context *);
    long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
    long (*compat_ioctl)(struct file *, unsigned int, unsigned long);
    int (*mmap)(struct file *, struct vm_area_struct *);
    int (*mmap_prepare)(void *);
    int (*open)(struct inode *, struct file *);
    int (*flush)(struct file *, void *id);
    int (*release)(struct inode *, struct file *);
    int (*fsync)(struct file *, loff_t, loff_t, int datasync);
    long (*fallocate)(struct file *file, int mode, loff_t offset, loff_t len);
    int (*setlease)(struct file *, int, struct file_lease **, void **);
    ssize_t (*splice_read)(struct file *, loff_t *, struct pipe_inode_info *, size_t, unsigned int);
    ssize_t (*splice_write)(struct pipe_inode_info *, struct file *, loff_t *, size_t, unsigned int);
    int (*setlease_old)(void);
};

struct file_lease;

struct inode_operations
{
    struct dentry *(*lookup)(struct inode *, struct dentry *, unsigned int);
    const char *(*get_link)(struct dentry *, struct inode *, struct delayed_call *);
    int (*permission)(struct mnt_idmap *, struct inode *, int);
    struct posix_acl *(*get_inode_acl)(struct inode *, int, bool);
    int (*readlink)(struct dentry *, char *, int);
    int (*create)(struct mnt_idmap *, struct inode *, struct dentry *, umode_t, bool);
    int (*link)(struct dentry *, struct inode *, struct dentry *);
    int (*unlink)(struct inode *, struct dentry *);
    int (*symlink)(struct mnt_idmap *, struct inode *, struct dentry *, const char *);
    struct dentry *(*mkdir)(struct mnt_idmap *, struct inode *, struct dentry *, umode_t);
    int (*rmdir)(struct inode *, struct dentry *);
    int (*mknod)(struct mnt_idmap *, struct inode *, struct dentry *, umode_t, dev_t);
    int (*rename)(struct mnt_idmap *, struct inode *, struct dentry *, struct inode *, struct dentry *, unsigned int);
    int (*setattr)(struct mnt_idmap *, struct dentry *, struct iattr *);
    int (*getattr)(struct mnt_idmap *, const struct path *, struct kstat *, u32, unsigned int);
    ssize_t (*listxattr)(struct dentry *, char *, size_t);
    int (*fiemap)(struct inode *, struct fiemap_extent_info *, u64 start, u64 len);
    int (*update_time)(struct inode *, int);
    struct posix_acl *(*get_acl)(struct mnt_idmap *, struct dentry *, int);
    int (*set_acl)(struct mnt_idmap *, struct dentry *, struct posix_acl *, int);
    int (*fileattr_set)(struct mnt_idmap *, struct dentry *, struct file_kattr *);
    int (*fileattr_get)(struct dentry *, struct file_kattr *);
};

/** A dentry: DOS64's reader has no dentry cache; only the root's exists, for the super block. */
struct dentry
{
    struct inode       *d_inode;
    struct super_block *d_sb;
    struct qstr         d_name;
    struct dentry      *d_parent;
    void               *d_fsdata;
};

struct dentry_operations
{
    int (*d_hash)(const struct dentry *, struct qstr *);
    int (*d_compare)(const struct dentry *, unsigned int, const char *, const struct qstr *);
};

#define d_inode(d)               ((d)->d_inode)
#define d_really_is_negative(d)  ((d)->d_inode == NULL)
#define d_really_is_positive(d)  ((d)->d_inode != NULL)
#define d_is_negative(d)         ((d)->d_inode == NULL)
#define dget(d)                  (d)
#define dget_parent(d)           ((d)->d_parent)
#define dput(d)                  ((void)(d))
#define d_instantiate(d, i)      ((d)->d_inode = (i))
#define d_drop(d)                ((void)(d))
#define d_invalidate(d)          ((void)(d))
#define set_default_d_op(sb, op) ((sb)->s_d_op = (op))
struct dentry *d_make_root(struct inode *root);
struct dentry *d_splice_alias(struct inode *inode, struct dentry *dentry);
struct dentry *d_obtain_alias(struct inode *inode);
struct dentry *d_find_alias(struct inode *inode);
char          *dentry_path_raw(const struct dentry *dentry, char *buf, int buflen);

/* Mounting. */

enum fs_context_purpose
{
    FS_CONTEXT_FOR_MOUNT,
    FS_CONTEXT_FOR_SUBMOUNT,
    FS_CONTEXT_FOR_RECONFIGURE,
};

struct fs_parameter;
struct fs_parse_result;
struct fs_context_operations;
struct fs_parameter_spec;

/** The mount request: the device given by the reader, read only, with the default options. */
struct fs_context
{
    const struct fs_context_operations *ops;
    struct file_system_type            *fs_type;
    void                               *fs_private;
    void                               *s_fs_info;
    struct dentry                      *root;
    struct user_namespace              *user_ns;
    const char                         *source;
    unsigned int                        sb_flags;
    unsigned int                        sb_flags_mask;
    enum fs_context_purpose             purpose;
    struct block_device                *bdev;
};

struct fs_context_operations
{
    void (*free)(struct fs_context *fc);
    int (*dup)(struct fs_context *fc, struct fs_context *src_fc);
    int (*parse_param)(struct fs_context *fc, struct fs_parameter *param);
    int (*parse_monolithic)(struct fs_context *fc, void *data);
    int (*get_tree)(struct fs_context *fc);
    int (*reconfigure)(struct fs_context *fc);
};

struct file_system_type
{
    const char *name;
    int         fs_flags;
    int (*init_fs_context)(struct fs_context *);
    const struct fs_parameter_spec *parameters;
    void (*kill_sb)(struct super_block *);
    struct module *owner;
};

#define FS_REQUIRES_DEV       1
#define FS_BINARY_MOUNTDATA   2
#define FS_HAS_SUBTYPE        4
#define FS_USERNS_MOUNT       8
#define FS_ALLOW_IDMAP        32
#define FS_RENAME_DOES_D_MOVE 32768

int  register_filesystem(struct file_system_type *fs);
int  unregister_filesystem(struct file_system_type *fs);
int  get_tree_bdev(struct fs_context *fc, int (*fill_super)(struct super_block *, struct fs_context *));
void kill_block_super(struct super_block *sb);
void generic_shutdown_super(struct super_block *sb);
int  sb_set_blocksize(struct super_block *sb, int size);
int  sb_min_blocksize(struct super_block *sb, int size);
#define sync_filesystem(sb)      ((void)(sb), 0)
#define errorf(fc, ...)          (printk(__VA_ARGS__), -EINVAL)
#define invalf(fc, ...)          (printk(__VA_ARGS__), -EINVAL)
#define warnf(fc, ...)           printk(__VA_ARGS__)
#define infof(fc, ...)           printk(__VA_ARGS__)
#define fsparam_flag(n, o)       {n, o, 0, NULL}
#define fsparam_flag_no(n, o)    {n, o, 0, NULL}
#define fsparam_bool(n, o)       {n, o, 0, NULL}
#define fsparam_u32(n, o)        {n, o, 0, NULL}
#define fsparam_u32oct(n, o)     {n, o, 0, NULL}
#define fsparam_s32(n, o)        {n, o, 0, NULL}
#define fsparam_string(n, o)     {n, o, 0, NULL}
#define fsparam_enum(n, o, e)    {n, o, 0, e}
#define fsparam_uid(n, o)        {n, o, 0, NULL}
#define fsparam_gid(n, o)        {n, o, 0, NULL}
#define fsparam_u64(n, o)        {n, o, 0, NULL}
#define __fsparam(t, n, o, f, d) {n, o, 0, NULL}

struct constant_table
{
    const char *name;
    int         value;
};

struct fs_parameter_spec
{
    const char                  *name;
    u8                           opt;
    unsigned short               flags;
    const struct constant_table *data;
};

struct fs_parameter
{
    const char *key;
    int         type;
    size_t      size;
    char       *string;
};

struct fs_parse_result
{
    bool negated;

    union
    {
        bool         boolean;
        int          int_32;
        unsigned int uint_32;
        u64          uint_64;
        kuid_t       uid;
        kgid_t       gid;
    };
};

int fs_parse(struct fs_context *fc, const struct fs_parameter_spec *desc, struct fs_parameter *param,
             struct fs_parse_result *result);

/* Exporting, extended attributes, ACLs and other parts the reader leaves out. */

struct export_operations
{
    int (*encode_fh)(struct inode *, u32 *, int *, struct inode *);
    struct dentry *(*fh_to_dentry)(struct super_block *, struct fid *, int, int);
    struct dentry *(*fh_to_parent)(struct super_block *, struct fid *, int, int);
    struct dentry *(*get_parent)(struct dentry *);
    int (*commit_metadata)(struct inode *);
};

struct fid
{
    union
    {
        struct
        {
            u32 ino;
            u32 gen;
            u32 parent_ino;
            u32 parent_gen;
        } i32;

        u32 raw[0];
    };
};

#define FILEID_INO32_GEN        1
#define FILEID_INO32_GEN_PARENT 2
#define FILEID_INVALID          255

struct dentry *generic_fh_to_dentry(struct super_block *sb, struct fid *fid, int fh_len, int fh_type,
                                    struct inode *(*get_inode)(struct super_block *, u64, u32));
struct dentry *generic_fh_to_parent(struct super_block *sb, struct fid *fid, int fh_len, int fh_type,
                                    struct inode *(*get_inode)(struct super_block *, u64, u32));

struct xattr_handler
{
    const char *name;
    const char *prefix;
    int         flags;
    bool (*list)(struct dentry *dentry);
    int (*get)(const struct xattr_handler *, struct dentry *dentry, struct inode *inode, const char *name, void *buffer,
               size_t size);
    int (*set)(const struct xattr_handler *, const struct mnt_idmap *idmap, struct dentry *dentry, struct inode *inode,
               const char *name, const void *buffer, size_t size, int flags);
};

#define XATTR_CREATE                         0x1
#define XATTR_REPLACE                        0x2
#define XATTR_SIZE_MAX                       65536
#define XATTR_NAME_MAX                       255
#define XATTR_LIST_MAX                       65536
#define XATTR_USER_PREFIX                    "user."
#define XATTR_USER_PREFIX_LEN                5
#define XATTR_SYSTEM_PREFIX                  "system."
#define XATTR_SECURITY_PREFIX                "security."
#define XATTR_TRUSTED_PREFIX                 "trusted."
#define XATTR_NAME_POSIX_ACL_ACCESS          "system.posix_acl_access"
#define XATTR_NAME_POSIX_ACL_DEFAULT         "system.posix_acl_default"
#define ACL_TYPE_ACCESS                      0x8000
#define ACL_TYPE_DEFAULT                     0x4000
#define xattr_prefix(h)                      ((h)->prefix ? (h)->prefix : (h)->name)
#define xattr_full_name(h, n)                (n)
#define security_inode_listsecurity(i, b, s) 0
#define posix_acl_release(a)                 ((void)(a))
#define forget_all_cached_acls(i)            ((void)(i))
#define set_cached_acl(i, t, a)              ((void)(i))
#define cache_no_acl(i)                      ((void)(i))

struct seq_file
{
    char  *buf;
    size_t size;
    size_t count;
};

void seq_printf(struct seq_file *m, const char *fmt, ...) __printf(2, 3);
void seq_puts(struct seq_file *m, const char *s);
#define seq_show_option(m, n, v) ((void)(m))

struct kstatfs
{
    long long f_type;
    long long f_bsize;
    u64       f_blocks;
    u64       f_bfree;
    u64       f_bavail;
    u64       f_files;
    u64       f_ffree;

    struct
    { int val[2]; } f_fsid;

    long long f_namelen;
    long long f_frsize;
};

static inline __typeof__(((struct kstatfs *)0)->f_fsid) u64_to_fsid(u64 v)
{
    __typeof__(((struct kstatfs *)0)->f_fsid) f = {
        {(int)(u32)v, (int)(u32)(v >> 32)}
    };
    return f;
}

struct writeback_control
{
    long         nr_to_write;
    int          sync_mode;
    loff_t       range_start;
    loff_t       range_end;
    unsigned int for_sync : 1;
};

#define WB_SYNC_NONE 0
#define WB_SYNC_ALL  1

/* Work queues, wait queues and completions: work runs when the reader asks for its result. */

struct work_struct;
typedef void (*work_func_t)(struct work_struct *work);

struct work_struct
{
    work_func_t      func;
    struct list_head entry;
    bool             pending;
};

struct delayed_work
{ struct work_struct work; };

struct workqueue_struct
{ int dummy; };

#define WQ_UNBOUND              0x2u
#define WQ_MEM_RECLAIM          0x8u
#define WQ_FREEZABLE            0x4u
#define WQ_PERCPU               0x100u
#define INIT_WORK(w, f)         ((w)->func = (f), INIT_LIST_HEAD(&(w)->entry), (w)->pending = false)
#define INIT_DELAYED_WORK(w, f) INIT_WORK(&(w)->work, f)
struct workqueue_struct *alloc_workqueue(const char *fmt, unsigned int flags, int max_active, ...);
void                     destroy_workqueue(struct workqueue_struct *wq);
bool                     queue_work(struct workqueue_struct *wq, struct work_struct *work);
bool                     cancel_work_sync(struct work_struct *work);
bool                     flush_work(struct work_struct *work);
void                     flush_workqueue(struct workqueue_struct *wq);
void                     dos64_ntfs_run_pending_work(void);
#define schedule_work(w) queue_work(NULL, w)
#define rcu_barrier() \
    do                \
    {                 \
    } while(0)

typedef struct
{
    int dummy;
} wait_queue_head_t;

struct completion
{ unsigned int done; };

#define init_waitqueue_head(w)   ((void)(w))
#define wake_up(w)               ((void)(w))
#define wake_up_all(w)           ((void)(w))
#define wake_up_interruptible(w) ((void)(w))
#define wait_event(w, c)                        \
    do                                          \
    {                                           \
        if(!(c)) dos64_ntfs_run_pending_work(); \
    } while(0)
#define wait_event_interruptible(w, c) \
    ({                                 \
        wait_event(w, c);              \
        0;                             \
    })
#define init_completion(c)        ((c)->done = 0)
#define reinit_completion(c)      ((c)->done = 0)
#define complete(c)               ((c)->done++)
#define complete_all(c)           ((c)->done = ~0u)
#define wait_for_completion(c)    ((void)(c))
#define wait_for_completion_io(c) ((void)(c))
#define schedule() \
    do             \
    {              \
    } while(0)
#define schedule_timeout_uninterruptible(t) 0
#define msleep(m)                           ((void)(m))
#define fatal_signal_pending(t)             false
#define signal_pending(t)                   false

struct task_struct
{ int dummy; };

extern struct task_struct dos64_ntfs_task;
#define current (&dos64_ntfs_task)

/* sysctl, proc and the rest. */

struct ctl_table
{
    const char *procname;
    void       *data;
    int         maxlen;
    umode_t     mode;
    void       *proc_handler;
};

struct ctl_table_header
{ int dummy; };

/* Shutdown, labels, trimming and other write-side interfaces. */

#define SB_FORCE                      (1ul << 31)
#define FSLABEL_MAX                   256
#define FS_SHUTDOWN_FLAGS_DEFAULT     0
#define FS_SHUTDOWN_FLAGS_LOGFLUSH    1
#define FS_SHUTDOWN_FLAGS_NOLOGFLUSH  2
#define I_CREATING                    (1u << 8)
#define BIO_POOL_SIZE                 2
#define DECLARE_COMPLETION_ONSTACK(c) struct completion c = {0}
#define super_set_uuid(sb, u, l)      ((void)(sb))
#define sync_inodes_sb(sb)            ((void)(sb))
#define generic_file_llseek           NULL
#define generic_read_dir              NULL
#define generic_setlease              NULL

struct fstrim_range
{
    u64 start;
    u64 len;
    u64 minlen;
};

struct inode *find_inode_nowait(struct super_block *sb, u64 hashval, int (*match)(struct inode *, u64, void *),
                                void *data);
struct folio *writeback_iter(struct address_space *mapping, struct writeback_control *wbc, struct folio *folio,
                             int *error);
size_t        iov_iter_count(const struct iov_iter *i);
size_t        fault_in_iov_iter_readable(const struct iov_iter *i, size_t bytes);
size_t        copy_folio_from_iter_atomic(struct folio *folio, size_t offset, size_t bytes, struct iov_iter *i);

/* The iomap interface: its types, for the declarations of the driver's own headers; the reader reads without it. */

#define IOMAP_HOLE      0
#define IOMAP_DELALLOC  1
#define IOMAP_MAPPED    2
#define IOMAP_UNWRITTEN 3
#define IOMAP_INLINE    4
#define IOMAP_NULL_ADDR (-1ULL)
#define IOMAP_F_NEW     (1u << 0)
#define IOMAP_F_DIRTY   (1u << 1)
#define IOMAP_F_MERGED  (1u << 3)
#define IOMAP_WRITE     (1u << 0)
#define IOMAP_ZERO      (1u << 1)
#define IOMAP_REPORT    (1u << 2)
#define IOMAP_FAULT     (1u << 3)
#define IOMAP_DIRECT    (1u << 4)
#define IOMAP_NOWAIT    (1u << 5)
#define IOMAP_UNSHARE   (1u << 7)

struct iomap
{
    u64                  addr;
    loff_t               offset;
    u64                  length;
    u16                  type;
    u16                  flags;
    struct block_device *bdev;
    void                *inline_data;
    void *private;
};

struct iomap_iter
{
    struct inode *inode;
    loff_t        pos;
    u64           len;
    loff_t        iter_start_pos;
    int           status;
    unsigned      flags;
    struct iomap  iomap;
    struct iomap  srcmap;
    void *private;
};

typedef int (*iomap_iter_next_fn)(const struct iomap_iter *iter, struct iomap *iomap, struct iomap *srcmap);

#define DECLARE_IOMAP_ITER_NEXT(name) int name(const struct iomap_iter *iter, struct iomap *iomap, struct iomap *srcmap)

struct iomap_write_ops
{
    void (*put_folio)(struct inode *inode, loff_t pos, unsigned copied, struct folio *folio);
    bool (*iomap_valid)(struct inode *inode, const struct iomap *iomap);
};

struct iomap_writeback_ops
{
    int (*writeback_range)(void *wpc, struct folio *folio, u64 pos, unsigned int len, u64 end_pos);
    int (*writeback_submit)(void *wpc, int error);
};

int  iomap_zero_range(struct inode *inode, loff_t pos, loff_t len, bool *did_zero, iomap_iter_next_fn next,
                      const struct iomap_write_ops *write_ops, void *private);
bool iomap_dirty_folio(struct address_space *mapping, struct folio *folio);

#endif