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
 * @file ext4read.c
 * @brief A read-only reader of ext2, ext3 and ext4 volumes over lwext4, from a function that reads sectors.
 *
 * lwext4 is given a block device whose reads go to the sector reader and whose writes go to memory, sector by sector,
 * where its reads find them again: the overlay. The volume is mounted without lwext4's ext4_fs_init(), which refuses
 * the incompatible features it cannot write, inline data and the checksum seed among them, though they do not stop it
 * from reading; the reader checks the features itself, and reads inline data and walks directories on its own.
 *
 * A journal that needs recovery is replayed by lwext4's jbd_recover() into the overlay: its transactions' blocks, the
 * superblock it then clears of the flag that asks for recovery, and the journal's own superblock all stay in memory.
 */

#include "ext4read.h"

// lwext4's headers do not all include what they use, so they come in an order where each finds what it needs.
// clang-format off
#include <ext4_config.h>
#include <ext4_types.h>
#include <ext4_misc.h>
#include <ext4_errno.h>
#include <ext4_blockdev.h>
#include <ext4_bcache.h>
#include <ext4_fs.h>
#include <ext4_super.h>
#include <ext4_inode.h>
#include <ext4_extent.h>
#include <ext4_journal.h>
// clang-format on

#include <string.h>

/** The incompatible features the reader reads through. */
#define READ_INCOMPAT                                                                                             \
    (EXT4_FINCOM_FILETYPE | EXT4_FINCOM_RECOVER | EXT4_FINCOM_META_BG | EXT4_FINCOM_EXTENTS | EXT4_FINCOM_64BIT | \
     EXT4_FINCOM_MMP | EXT4_FINCOM_FLEX_BG | EXT4_FINCOM_EA_INODE | INCOMPAT_CSUM_SEED | EXT4_FINCOM_LARGEDIR |   \
     EXT4_FINCOM_INLINE_DATA | INCOMPAT_ENCRYPT | INCOMPAT_CASEFOLD)

#define INCOMPAT_CSUM_SEED 0x2000   ///< lwext4's EXT4_FINCOM_BG_USE_META_CSUM: checksums seeded by s_checksum_seed
#define INCOMPAT_ENCRYPT   0x10000  ///< Encrypted directories and files
#define INCOMPAT_CASEFOLD  0x20000  ///< Directories whose names are looked up without regard to case

#define INODE_FLAG_ENCRYPT 0x00000800

#define CACHE_BLOCKS  64    ///< Blocks in lwext4's cache
#define OVERLAY_SLOTS 1024  ///< Hash buckets of the overlay
#define MAX_SYMLINKS  40    ///< Symbolic links followed in one lookup
#define INLINE_BLOCK  60    ///< Bytes of i_block, where inline data starts
#define XATTR_MAGIC   0xEA020000U
#define XATTR_SYSTEM  7  ///< The name index of "system." attributes, whose "data" holds the rest of inline data
#define INLINE_POS    2  ///< An inline directory's first position after "." and ".."

/** A sector lwext4 wrote, kept in memory. */
typedef struct overlay_sector
{
    struct overlay_sector *next;
    uint64_t               sector;
    uint8_t                data[];
} overlay_sector;

struct ext4r_volume
{
    struct ext4_blockdev_iface iface;
    struct ext4_blockdev       bdev;
    struct ext4_bcache         bcache;
    struct ext4_fs             fs;

    ext4r_read_sectors read;
    void              *context;
    uint32_t           sector_size;

    overlay_sector *overlay[OVERLAY_SLOTS];
    size_t          overlaid;

    uint32_t block_size, inode_size;
    bool     replayed, cache_bound;
};

// ----- The block device -----

static ext4r_volume *volume_of(struct ext4_blockdev *bdev) { return bdev->bdif->p_user; }

static overlay_sector **overlay_slot(ext4r_volume *v, uint64_t sector)
{
    overlay_sector **slot = &v->overlay[(sector * 0x9E3779B97F4A7C15ULL) >> 54];

    while(*slot && (*slot)->sector != sector) slot = &(*slot)->next;

    return slot;
}

static int device_open(struct ext4_blockdev *bdev)
{
    ext4r_volume *v = volume_of(bdev);

    v->iface.ph_bbuf = ext4_user_calloc(1, v->sector_size);
    return v->iface.ph_bbuf ? EOK : ENOMEM;
}

static int device_close(struct ext4_blockdev *bdev)
{
    ext4r_volume *v = volume_of(bdev);

    ext4_user_free(v->iface.ph_bbuf);
    v->iface.ph_bbuf = NULL;
    return EOK;
}

static int device_read(struct ext4_blockdev *bdev, void *buffer, uint64_t sector, uint32_t count)
{
    ext4r_volume *v = volume_of(bdev);

    if(sector + count > v->iface.ph_bcnt || v->read(v->context, sector, count, buffer)) return EIO;

    if(v->overlaid)
        for(uint32_t i = 0; i < count; i++)
        {
            overlay_sector *s = *overlay_slot(v, sector + i);

            if(s) memcpy((uint8_t *)buffer + (size_t)i * v->sector_size, s->data, v->sector_size);
        }

    return EOK;
}

/** Writes go to memory only: the volume is never written. */
static int device_write(struct ext4_blockdev *bdev, const void *buffer, uint64_t sector, uint32_t count)
{
    ext4r_volume *v = volume_of(bdev);

    if(sector + count > v->iface.ph_bcnt) return EIO;

    for(uint32_t i = 0; i < count; i++)
    {
        overlay_sector **slot = overlay_slot(v, sector + i);

        if(!*slot)
        {
            overlay_sector *s = ext4_user_calloc(1, sizeof(overlay_sector) + v->sector_size);

            if(!s) return ENOMEM;

            s->sector = sector + i;
            *slot     = s;
            v->overlaid++;
        }

        memcpy((*slot)->data, (const uint8_t *)buffer + (size_t)i * v->sector_size, v->sector_size);
    }

    return EOK;
}

static int status_of(int error)
{
    switch(error)
    {
        case EOK:
            return EXT4R_OK;
        case ENOMEM:
            return EXT4R_E_NO_MEMORY;
        case EIO:
            return EXT4R_E_IO;
        case ENOTSUP:
            return EXT4R_E_UNSUPPORTED;
        default:
            return EXT4R_E_CORRUPT;
    }
}

// ----- Mounting -----

static bool features_readable(const struct ext4_sblock *sb)
{
    if(ext4_get32(sb, rev_level) == 0) return true;

    return !(ext4_get32(sb, features_incompatible) & ~(uint32_t)READ_INCOMPAT);
}

/** Replays the journal into the overlay when the volume was not cleanly unmounted. */
static int replay_journal(ext4r_volume *v)
{
    struct ext4_sblock *sb = &v->fs.sb;

    if(!ext4_sb_feature_com(sb, EXT4_FCOM_HAS_JOURNAL) || !ext4_sb_feature_incom(sb, EXT4_FINCOM_RECOVER))
        return EXT4R_OK;

    // A journal on a device of its own cannot be read from here.
    uint32_t journal = ext4_get32(sb, journal_inode_number);

    if(!journal || journal > ext4_get32(sb, inodes_count)) return EXT4R_E_UNSUPPORTED;

    struct jbd_fs *jbd = ext4_user_calloc(1, sizeof(*jbd));

    if(!jbd) return EXT4R_E_NO_MEMORY;

    int r = jbd_get_fs(&v->fs, jbd);

    if(r == EOK)
    {
        r     = jbd_recover(jbd);
        int p = jbd_put_fs(jbd);

        if(r == EOK) r = p;
    }

    ext4_user_free(jbd);

    if(r != EOK) return status_of(r);

    // The superblock as the journal left it, or as the replay cleared it of its need for recovery, is in the overlay.
    r = ext4_sb_read(&v->bdev, sb);

    if(r != EOK) return status_of(r);

    if(!ext4_sb_check(sb)) return EXT4R_E_CORRUPT;

    if(!features_readable(sb)) return EXT4R_E_UNSUPPORTED;

    v->replayed = true;
    return EXT4R_OK;
}

int ext4r_mount(ext4r_read_sectors read, void *context, uint32_t sector_size, uint64_t sectors, ext4r_volume **volume)
{
    *volume = NULL;

    if(!read || sector_size < 512 || sector_size > EXT4_MAX_BLOCK_SIZE || (sector_size & (sector_size - 1)) ||
       sectors < 4096 / sector_size)
        return EXT4R_E_INVALID;

    ext4r_volume *v = ext4_user_calloc(1, sizeof(*v));

    if(!v) return EXT4R_E_NO_MEMORY;

    v->read        = read;
    v->context     = context;
    v->sector_size = sector_size;

    v->iface.open     = device_open;
    v->iface.bread    = device_read;
    v->iface.bwrite   = device_write;
    v->iface.close    = device_close;
    v->iface.ph_bsize = sector_size;
    v->iface.ph_bcnt  = sectors;
    v->iface.p_user   = v;
    v->bdev.bdif      = &v->iface;
    v->bdev.part_size = sectors * sector_size;

    int r = ext4_block_init(&v->bdev);

    if(r != EOK)
    {
        ext4_user_free(v);
        return status_of(r);
    }

    int status = EXT4R_OK;

    struct ext4_sblock *sb = &v->fs.sb;

    if(ext4_sb_read(&v->bdev, sb) != EOK)
        status = EXT4R_E_IO;
    else if(!ext4_sb_check(sb))
        status = EXT4R_E_NOT_EXT;
    else if(!features_readable(sb))
        status = EXT4R_E_UNSUPPORTED;
    else
    {
        v->block_size = ext4_sb_get_block_size(sb);
        v->inode_size = ext4_get32(sb, rev_level) ? ext4_get16(sb, inode_size) : 128;

        if(v->block_size > EXT4_MAX_BLOCK_SIZE || v->block_size % sector_size || v->inode_size > v->block_size)
            status = EXT4R_E_UNSUPPORTED;
    }

    if(status == EXT4R_OK)
    {
        // What ext4_fs_init() sets, read-only.
        v->fs.bdev      = &v->bdev;
        v->fs.read_only = true;

        uint32_t per_block = v->block_size / sizeof(uint32_t);

        v->fs.inode_block_limits[0]     = EXT4_INODE_DIRECT_BLOCK_COUNT;
        v->fs.inode_blocks_per_level[0] = 1;

        for(int i = 1; i < 4; i++)
        {
            v->fs.inode_blocks_per_level[i] = v->fs.inode_blocks_per_level[i - 1] * per_block;
            v->fs.inode_block_limits[i]     = v->fs.inode_block_limits[i - 1] + v->fs.inode_blocks_per_level[i];
        }

        if(ext4_block_set_lb_size(&v->bdev, v->block_size) != EOK ||
           ext4_bcache_init_dynamic(&v->bcache, CACHE_BLOCKS, v->block_size) != EOK)
            status = EXT4R_E_NO_MEMORY;
        else
        {
            ext4_block_bind_bcache(&v->bdev, &v->bcache);
            v->bdev.fs     = &v->fs;
            v->cache_bound = true;
            status         = replay_journal(v);
        }
    }

    ext4r_stat root;

    if(status == EXT4R_OK)
    {
        status = ext4r_stat_inode(v, EXT4R_ROOT, &root);

        if(status == EXT4R_OK && root.type != EXT4R_DIRECTORY) status = EXT4R_E_CORRUPT;
    }

    if(status != EXT4R_OK)
    {
        ext4r_unmount(v);
        return status;
    }

    *volume = v;
    return EXT4R_OK;
}

void ext4r_unmount(ext4r_volume *v)
{
    if(!v) return;

    if(v->cache_bound)
    {
        ext4_bcache_cleanup(&v->bcache);
        ext4_bcache_fini_dynamic(&v->bcache);
    }

    ext4_block_fini(&v->bdev);

    for(size_t i = 0; i < OVERLAY_SLOTS; i++)
        while(v->overlay[i])
        {
            overlay_sector *next = v->overlay[i]->next;

            ext4_user_free(v->overlay[i]);
            v->overlay[i] = next;
        }

    ext4_user_free(v);
}

int ext4r_get_info(ext4r_volume *v, ext4r_info *info)
{
    struct ext4_sblock *sb = &v->fs.sb;

    memset(info, 0, sizeof(*info));
    info->block_size  = v->block_size;
    info->blocks      = ext4_sb_get_blocks_cnt(sb);
    info->free_blocks = ext4_sb_get_free_blocks_cnt(sb);
    info->inodes      = ext4_get32(sb, inodes_count);
    info->free_inodes = ext4_get32(sb, free_inodes_count);
    memcpy(info->label, sb->volume_name, sizeof(sb->volume_name));
    memcpy(info->uuid, sb->uuid, sizeof(info->uuid));
    info->compat    = ext4_get32(sb, features_compatible);
    info->incompat  = ext4_get32(sb, features_incompatible);
    info->ro_compat = ext4_get32(sb, features_read_only);
    info->replayed  = v->replayed;
    return EXT4R_OK;
}

// ----- Inodes -----

static int get_inode(ext4r_volume *v, uint32_t inode, struct ext4_inode_ref *ref)
{
    if(!inode || inode > ext4_get32(&v->fs.sb, inodes_count)) return EXT4R_E_INVALID;

    return status_of(ext4_fs_get_inode_ref(&v->fs, inode, ref));
}

static void put_inode(struct ext4_inode_ref *ref)
{
    ref->dirty = false;
    ext4_fs_put_inode_ref(ref);
}

static uint32_t le32_at(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static uint16_t le16_at(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/** Bytes of the inode past its first 128, as i_extra_isize says, within the inode. */
static uint32_t extra_size(ext4r_volume *v, const struct ext4_inode *inode)
{
    if(v->inode_size <= EXT4_GOOD_OLD_INODE_SIZE) return 0;

    uint32_t extra = to_le16(inode->extra_isize);

    return extra <= v->inode_size - EXT4_GOOD_OLD_INODE_SIZE ? extra : 0;
}

static ext4r_time make_time(uint32_t seconds, uint32_t extra, bool has_extra)
{
    ext4r_time t = {(int32_t)seconds, 0};

    if(has_extra)
    {
        t.seconds += (int64_t)(extra & 3) << 32;
        t.nanoseconds = extra >> 2;
    }

    return t;
}

static uint64_t inode_size_of(const struct ext4_inode *inode)
{ return to_le32(inode->size_lo) | (uint64_t)to_le32(inode->size_hi) << 32; }

static uint8_t type_of(uint16_t mode)
{
    switch(mode & EXT4_INODE_MODE_TYPE_MASK)
    {
        case EXT4_INODE_MODE_FILE:
            return EXT4R_FILE;
        case EXT4_INODE_MODE_DIRECTORY:
            return EXT4R_DIRECTORY;
        case EXT4_INODE_MODE_SOFTLINK:
            return EXT4R_SYMLINK;
        default:
            return EXT4R_OTHER;
    }
}

static void fill_stat(ext4r_volume *v, uint32_t number, const struct ext4_inode *inode, ext4r_stat *stat)
{
    uint32_t extra = extra_size(v, inode);

    memset(stat, 0, sizeof(*stat));
    stat->inode = number;
    stat->mode  = to_le16(inode->mode);
    stat->type  = type_of(stat->mode);
    stat->flags = to_le32(inode->flags);
    stat->links = to_le16(inode->links_count);
    stat->uid   = to_le16(inode->uid) | (uint32_t)to_le16(inode->osd2.linux2.uid_high) << 16;
    stat->gid   = to_le16(inode->gid) | (uint32_t)to_le16(inode->osd2.linux2.gid_high) << 16;
    stat->size  = inode_size_of(inode);

    // i_ctime_extra ends 8 bytes into the extra space, i_mtime_extra 12, i_atime_extra 16, i_crtime_extra 24.
    stat->changed  = make_time(to_le32(inode->change_inode_time), to_le32(inode->ctime_extra), extra >= 8);
    stat->modified = make_time(to_le32(inode->modification_time), to_le32(inode->mtime_extra), extra >= 12);
    stat->accessed = make_time(to_le32(inode->access_time), to_le32(inode->atime_extra), extra >= 16);

    if(extra >= 24)
    {
        stat->created     = make_time(to_le32(inode->crtime), to_le32(inode->crtime_extra), true);
        stat->has_created = true;
    }
}

int ext4r_stat_inode(ext4r_volume *v, uint32_t inode, ext4r_stat *stat)
{
    struct ext4_inode_ref ref;
    int                   status = get_inode(v, inode, &ref);

    if(status != EXT4R_OK) return status;

    fill_stat(v, inode, ref.inode, stat);
    put_inode(&ref);
    return EXT4R_OK;
}

// ----- Inline data -----

static bool is_inline(const struct ext4_inode *inode) { return to_le32(inode->flags) & EXT4_INODE_FLAG_INLINE_DATA; }

/**
 * The value of the inode's "system.data" attribute, in the attributes kept in the inode past i_extra_isize: the inline
 * data that does not fit in i_block. Empty when there is none.
 */
static void inline_rest(ext4r_volume *v, const struct ext4_inode *inode, const uint8_t **data, uint32_t *size)
{
    *data = NULL;
    *size = 0;

    uint32_t extra = extra_size(v, inode);

    if(!extra) return;

    const uint8_t *base  = (const uint8_t *)inode;
    uint32_t       start = EXT4_GOOD_OLD_INODE_SIZE + extra, end = v->inode_size;

    if(start + 4 > end || le32_at(base + start) != XATTR_MAGIC) return;

    uint32_t first = start + 4, at = first;

    // Each entry: e_name_len, e_name_index, e_value_offs (from the first entry), e_value_inum, e_value_size, e_hash,
    // then its name, padded to 4 bytes; four zero bytes end them.
    while(at + 16 <= end && le32_at(base + at))
    {
        uint8_t  name_length = base[at], index = base[at + 1];
        uint32_t offset = le16_at(base + at + 2), size_ = le32_at(base + at + 8);

        if(at + 16 + name_length > end) return;

        if(index == XATTR_SYSTEM && name_length == 4 && !memcmp(base + at + 16, "data", 4) && !le32_at(base + at + 4))
        {
            if(first + offset + size_ > end) return;

            *data = base + first + offset;
            *size = size_;
            return;
        }

        at += (16 + name_length + 3) & ~3U;
    }
}

/** Copies up to @p bytes of inline data from @p offset. */
static size_t read_inline(ext4r_volume *v, const struct ext4_inode *inode, uint64_t offset, uint8_t *out, size_t bytes)
{
    const uint8_t *rest;
    uint32_t       rest_size;

    inline_rest(v, inode, &rest, &rest_size);

    uint64_t size = inode_size_of(inode), stored = INLINE_BLOCK + (uint64_t)rest_size;

    if(size > stored) size = stored;

    if(offset >= size) return 0;

    if(bytes > size - offset) bytes = (size_t)(size - offset);

    for(size_t i = 0; i < bytes; i++)
    {
        uint64_t at = offset + i;

        out[i] = at < INLINE_BLOCK ? ((const uint8_t *)inode->blocks)[at] : rest[at - INLINE_BLOCK];
    }

    return bytes;
}

// ----- Block mapping and file data -----

/**
 * The physical block of logical block @p block, 0 for a hole or an unwritten extent, and in @p run how many blocks
 * follow it contiguously, as many as @p most.
 */
static int map_block(struct ext4_inode_ref *ref, uint64_t block, uint32_t most, uint64_t *physical, uint32_t *run)
{
    *physical = 0;
    *run      = 1;

    if(block > UINT32_MAX) return EXT4R_OK;

    if(to_le32(ref->inode->flags) & EXT4_INODE_FLAG_EXTENTS)
    {
        ext4_fsblk_t first;
        uint32_t     count;
        int          r = ext4_extent_get_blocks(ref, (ext4_lblk_t)block, most, &first, false, &count);

        if(r != EOK) return status_of(r);

        *physical = first;
        *run      = count ? count : 1;
        return EXT4R_OK;
    }

    ext4_fsblk_t first;
    int          r = ext4_fs_get_inode_dblk_idx(ref, (ext4_lblk_t)block, &first, false);

    if(r != EOK) return status_of(r);

    *physical = first;

    // Blocks that follow it on the disk too are read with it.
    while(first && *run < most && block + *run <= UINT32_MAX)
    {
        ext4_fsblk_t next;

        if(ext4_fs_get_inode_dblk_idx(ref, (ext4_lblk_t)(block + *run), &next, false) != EOK || next != first + *run)
            break;

        (*run)++;
    }

    return EXT4R_OK;
}

/** Reads from the inode's blocks, which the caller holds the reference of. */
static int read_blocks(ext4r_volume *v, struct ext4_inode_ref *ref, uint64_t offset, uint8_t *out, size_t bytes,
                       size_t *done)
{
    uint64_t size = inode_size_of(ref->inode);

    *done = 0;

    if(offset >= size) return EXT4R_OK;

    if(bytes > size - offset) bytes = (size_t)(size - offset);

    while(*done < bytes)
    {
        uint64_t block  = offset / v->block_size;
        uint32_t within = (uint32_t)(offset % v->block_size);
        size_t   left   = bytes - *done;
        uint64_t most   = ((uint64_t)within + left + v->block_size - 1) / v->block_size;
        uint64_t physical;
        uint32_t run;
        int      status = map_block(ref, block, most > 65536 ? 65536 : (uint32_t)most, &physical, &run);

        if(status != EXT4R_OK) return status;

        uint64_t span = (uint64_t)run * v->block_size - within;
        size_t   take = span < left ? (size_t)span : left;

        if(!physical)
            memset(out + *done, 0, take);
        else if(!within && take >= v->block_size)
        {
            // Whole blocks go straight to the caller's buffer.
            uint32_t whole = (uint32_t)(take / v->block_size);

            if(ext4_blocks_get_direct(&v->bdev, out + *done, physical, whole) != EOK) return EXT4R_E_IO;

            take = (size_t)whole * v->block_size;
        }
        else
        {
            struct ext4_block b;

            if(take > v->block_size - within) take = v->block_size - within;

            if(ext4_block_get(&v->bdev, &b, physical) != EOK) return EXT4R_E_IO;

            memcpy(out + *done, b.data + within, take);
            ext4_block_set(&v->bdev, &b);
        }

        *done += take;
        offset += take;
    }

    return EXT4R_OK;
}

/** Reads the inode's data, inline or in blocks. */
static int read_data(ext4r_volume *v, struct ext4_inode_ref *ref, uint64_t offset, uint8_t *out, size_t bytes,
                     size_t *done)
{
    if(is_inline(ref->inode))
    {
        *done = read_inline(v, ref->inode, offset, out, bytes);
        return EXT4R_OK;
    }

    return read_blocks(v, ref, offset, out, bytes, done);
}

/** A symbolic link's target kept in i_block: shorter than 60 bytes, in no block and not inline. */
static bool is_fast_symlink(ext4r_volume *v, const struct ext4_inode *inode)
{
    if((to_le16(inode->mode) & EXT4_INODE_MODE_TYPE_MASK) != EXT4_INODE_MODE_SOFTLINK || is_inline(inode) ||
       (to_le32(inode->flags) & EXT4_INODE_FLAG_EXTENTS) || inode_size_of(inode) >= INLINE_BLOCK)
        return false;

    // Its blocks, in 512-byte units, count only an extended attribute block if it has one.
    uint32_t blocks = to_le32(inode->blocks_count_lo);
    uint32_t xattr  = to_le32(inode->file_acl_lo) ? v->block_size / 512 : 0;

    return blocks == xattr;
}

int ext4r_read(ext4r_volume *v, uint32_t inode, uint64_t offset, void *buffer, size_t bytes, size_t *done)
{
    struct ext4_inode_ref ref;
    int                   status = get_inode(v, inode, &ref);

    *done = 0;

    if(status != EXT4R_OK) return status;

    uint8_t type = type_of(to_le16(ref.inode->mode));

    if(type == EXT4R_DIRECTORY)
        status = EXT4R_E_IS_DIR;
    else if(to_le32(ref.inode->flags) & INODE_FLAG_ENCRYPT)
        status = EXT4R_E_ENCRYPTED;
    else if(is_fast_symlink(v, ref.inode))
    {
        uint64_t size = inode_size_of(ref.inode);

        if(offset < size)
        {
            *done = bytes < size - offset ? bytes : (size_t)(size - offset);
            memcpy(buffer, (const uint8_t *)ref.inode->blocks + offset, *done);
        }
    }
    else
        status = read_data(v, &ref, offset, buffer, bytes, done);

    put_inode(&ref);
    return status;
}

int ext4r_readlink(ext4r_volume *v, uint32_t inode, char *buffer, size_t size)
{
    ext4r_stat stat;
    int        status = ext4r_stat_inode(v, inode, &stat);

    if(status != EXT4R_OK) return status;

    if(stat.type != EXT4R_SYMLINK) return EXT4R_E_INVALID;

    if(!size || stat.size >= size || stat.size > 4096) return EXT4R_E_INVALID;

    size_t done;

    status = ext4r_read(v, inode, 0, buffer, (size_t)stat.size, &done);

    if(status != EXT4R_OK) return status;

    if(done != stat.size) return EXT4R_E_CORRUPT;

    for(size_t i = 0; i < done; i++)
        if(!buffer[i]) return EXT4R_E_CORRUPT;

    buffer[done] = 0;
    return (int)done;
}

// ----- Directories -----

/** A directory entry as found, before its inode is read. */
typedef struct
{
    uint32_t inode;
    uint8_t  length;
    char     name[EXT4R_NAME_MAX + 1];
} raw_entry;

/**
 * The first entry in use of the directory entries in @p data, @p size bytes, at or after @p *at, which moves past it:
 * 1, 0 when there is none, or EXT4R_E_CORRUPT. A record length of 0 or 65535 stands for 65536, a 64 KiB block's.
 */
static int next_in(ext4r_volume *v, const uint8_t *data, uint32_t size, uint32_t *at, raw_entry *entry)
{
    bool     filetype = ext4_sb_feature_incom(&v->fs.sb, EXT4_FINCOM_FILETYPE);
    uint32_t walk     = 0;

    // Entries are walked from the start, so that a position that is not an entry's is never taken for one.
    while(walk + 8 <= size)
    {
        const uint8_t *e      = data + walk;
        uint32_t       length = le16_at(e + 4);

        if(length == 0 || length == 65535) length = 65536;

        uint32_t name_length = filetype ? e[6] : le16_at(e + 6);

        if(length < 8 || length % 4 || walk + length > size || length > 65536 || name_length > EXT4R_NAME_MAX ||
           8 + name_length > length)
            return EXT4R_E_CORRUPT;

        uint32_t inode = le32_at(e);

        if(inode > ext4_get32(&v->fs.sb, inodes_count)) return EXT4R_E_CORRUPT;

        if(walk >= *at && inode && name_length)
        {
            entry->inode  = inode;
            entry->length = (uint8_t)name_length;
            memcpy(entry->name, e + 8, name_length);
            entry->name[name_length] = 0;
            *at                      = walk + length;
            return 1;
        }

        walk += length;
    }

    *at = size;
    return 0;
}

/** The next entry of an inline directory: "." and "..", synthesized, then those in i_block and in "system.data". */
static int next_inline(ext4r_volume *v, uint32_t number, const struct ext4_inode *inode, uint64_t *position,
                       raw_entry *entry)
{
    if(*position < INLINE_POS)
    {
        bool dot = *position == 0;

        entry->inode  = dot ? number : le32_at((const uint8_t *)inode->blocks);
        entry->length = dot ? 1 : 2;
        memcpy(entry->name, dot ? "." : "..", entry->length + 1u);
        (*position)++;
        return 1;
    }

    const uint8_t *rest;
    uint32_t       rest_size;

    inline_rest(v, inode, &rest, &rest_size);

    // Positions after the first two: offsets in the 56 bytes of i_block after the parent, then in the attribute's.
    uint64_t offset = *position - INLINE_POS;
    uint32_t head   = INLINE_BLOCK - 4;

    if(offset < head)
    {
        uint32_t at = (uint32_t)offset;
        int      r  = next_in(v, (const uint8_t *)inode->blocks + 4, head, &at, entry);

        if(r)
        {
            *position = INLINE_POS + at;
            return r;
        }

        offset = head;
    }

    uint32_t at = (uint32_t)(offset - head);

    if(offset - head > rest_size) return 0;

    int r = next_in(v, rest, rest_size, &at, entry);

    *position = INLINE_POS + head + at;
    return r;
}

/** A directory being read: its inode held, and the block last read of it. */
typedef struct
{
    struct ext4_inode_ref ref;
    uint32_t              number;
    uint8_t              *block;
    uint64_t              block_start;  ///< The offset of the block in block, or UINT64_MAX
    uint32_t              block_bytes;
} dir_cursor;

static int cursor_open(ext4r_volume *v, uint32_t directory, dir_cursor *cursor)
{
    memset(cursor, 0, sizeof(*cursor));

    int status = get_inode(v, directory, &cursor->ref);

    if(status != EXT4R_OK) return status;

    cursor->number      = directory;
    cursor->block_start = UINT64_MAX;

    if(type_of(to_le16(cursor->ref.inode->mode)) != EXT4R_DIRECTORY)
        status = EXT4R_E_NOT_DIR;
    else if(to_le32(cursor->ref.inode->flags) & INODE_FLAG_ENCRYPT)
        status = EXT4R_E_ENCRYPTED;
    else if(!is_inline(cursor->ref.inode) && !(cursor->block = ext4_user_malloc(v->block_size)))
        status = EXT4R_E_NO_MEMORY;

    if(status != EXT4R_OK) put_inode(&cursor->ref);

    return status;
}

static void cursor_close(dir_cursor *cursor)
{
    ext4_user_free(cursor->block);
    put_inode(&cursor->ref);
}

/** The next entry of the directory: 1, 0 at the end, or a negative code. */
static int cursor_next(ext4r_volume *v, dir_cursor *cursor, uint64_t *position, raw_entry *entry)
{
    if(is_inline(cursor->ref.inode)) return next_inline(v, cursor->number, cursor->ref.inode, position, entry);

    // A block at a time; positions are byte offsets in the directory.
    uint64_t size = inode_size_of(cursor->ref.inode);

    while(*position < size)
    {
        uint64_t start = *position - *position % v->block_size;

        if(start != cursor->block_start)
        {
            size_t done;
            int    status = read_blocks(v, &cursor->ref, start, cursor->block, v->block_size, &done);

            if(status != EXT4R_OK) return status;

            cursor->block_start = start;
            cursor->block_bytes = (uint32_t)done;
        }

        uint32_t at = (uint32_t)(*position - start);
        int      r  = next_in(v, cursor->block, cursor->block_bytes, &at, entry);

        *position = start + (at < cursor->block_bytes ? at : v->block_size);

        if(r) return r;
    }

    return 0;
}

int ext4r_next(ext4r_volume *v, uint32_t directory, uint64_t *position, ext4r_entry *entry)
{
    dir_cursor cursor;
    raw_entry  raw;
    int        r = cursor_open(v, directory, &cursor);

    if(r != EXT4R_OK) return r;

    r = cursor_next(v, &cursor, position, &raw);
    cursor_close(&cursor);

    if(r <= 0) return r;

    int status = ext4r_stat_inode(v, raw.inode, &entry->stat);

    if(status != EXT4R_OK) return status;

    entry->length = raw.length;
    memcpy(entry->name, raw.name, raw.length + 1u);
    return 1;
}

int ext4r_find(ext4r_volume *v, uint32_t directory, const char *name, size_t length, ext4r_stat *stat)
{
    dir_cursor cursor;
    int        r = cursor_open(v, directory, &cursor);

    if(r != EXT4R_OK) return r;

    uint64_t  position = 0;
    raw_entry raw;
    uint32_t  found = 0;

    if(length && length <= EXT4R_NAME_MAX)
        while((r = cursor_next(v, &cursor, &position, &raw)) > 0)
            if(raw.length == length && !memcmp(raw.name, name, length))
            {
                found = raw.inode;
                break;
            }

    cursor_close(&cursor);

    if(found) return ext4r_stat_inode(v, found, stat);

    return r < 0 ? r : EXT4R_E_NOT_FOUND;
}

static bool is_separator(char c) { return c == '/' || c == '\\'; }

/**
 * Resolves @p path from directory @p start, following symbolic links on the way and, when @p follow, at its end;
 * @p links counts those followed in the whole lookup.
 */
static int resolve(ext4r_volume *v, uint32_t start, const char *path, size_t length, bool follow, unsigned *links,
                   ext4r_stat *stat)
{
    int status = ext4r_stat_inode(v, start, stat);

    if(status != EXT4R_OK) return status;

    size_t at = 0;

    while(at < length)
    {
        while(at < length && is_separator(path[at])) at++;

        if(at == length) break;

        size_t end = at;

        while(end < length && !is_separator(path[end])) end++;

        if(stat->type != EXT4R_DIRECTORY) return EXT4R_E_NOT_DIR;

        uint32_t   directory = stat->inode;
        ext4r_stat child;

        status = ext4r_find(v, directory, path + at, end - at, &child);

        if(status != EXT4R_OK) return status;

        size_t next = end;

        while(next < length && is_separator(path[next])) next++;

        bool last = next == length;

        if(child.type == EXT4R_SYMLINK && (!last || follow))
        {
            if(++*links > MAX_SYMLINKS) return EXT4R_E_LOOP;

            char *target = ext4_user_malloc(4097);

            if(!target) return EXT4R_E_NO_MEMORY;

            int got = ext4r_readlink(v, child.inode, target, 4097);

            if(got < 0)
                status = got;
            else
            {
                bool absolute = got > 0 && target[0] == '/';

                status = resolve(v, absolute ? EXT4R_ROOT : directory, target, (size_t)got, true, links, &child);
            }

            ext4_user_free(target);

            if(status != EXT4R_OK) return status;
        }

        *stat = child;
        at    = end;
    }

    // A path ending in a separator names a directory.
    if(length && is_separator(path[length - 1]) && stat->type != EXT4R_DIRECTORY) return EXT4R_E_NOT_DIR;

    return EXT4R_OK;
}

int ext4r_lookup(ext4r_volume *v, const char *path, unsigned flags, ext4r_stat *stat)
{
    unsigned links = 0;

    size_t length = 0;

    while(path[length]) length++;

    return resolve(v, EXT4R_ROOT, path, length, flags & EXT4R_FOLLOW, &links, stat);
}