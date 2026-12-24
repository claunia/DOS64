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
 * @file kglue.c
 * @brief DOS64's own versions of the parts of Linux's NTFS driver that the reader does not build.
 *
 * The driver's aops.c and iomap.c read files through Linux's iomap layer, bdev-io.c reads the device through bios,
 * and file.c, namei.c and named_stream.c are the VFS's file, directory and stream operations. None of those is built.
 * Here are what the rest of the driver needs of them: the address space operations, whose read_folio() reads a folio
 * of an attribute from its runlist or from its resident value (or hands it to the driver's LZNT1 or WOF
 * decompression), the device reads, and the operation tables, empty, since the reader calls the driver directly.
 */

#include "kcompat.h"
#include "kcompat_host.h"

#include "attrib.h"
#include "inode.h"
#include "iomap.h"
#include "ntfs.h"
#include "stream.h"
#include "volume.h"

/* Reads the resident value of the folio's attribute into it. */
static int read_resident(struct ntfs_inode *ni, struct folio *folio, s64 valid)
{
    struct ntfs_inode           *base_ni = ntfs_base_inode(ni);
    struct ntfs_attr_search_ctx *ctx     = ntfs_attr_get_search_ctx(base_ni, NULL);
    if(!ctx) return -ENOMEM;
    int err = ntfs_attr_lookup(ni->type, ni->name, ni->name_len, CASE_SENSITIVE, 0, NULL, 0, ctx);
    if(!err)
    {
        s64 len = le32_to_cpu(ctx->attr->data.resident.value_length);
        s64 pos = folio_pos(folio);
        if(len > valid) len = valid;
        if(pos < len)
        {
            const u8 *value = (const u8 *)ctx->attr + le16_to_cpu(ctx->attr->data.resident.value_offset);
            memcpy(folio_address(folio), value + pos, (size_t)min_t(s64, len - pos, PAGE_SIZE));
        }
    }
    ntfs_attr_put_search_ctx(ctx);
    return err;
}

/* Reads the folio of a non-resident attribute, run by run; holes stay zero. */
static int read_non_resident(struct ntfs_inode *ni, struct folio *folio, s64 valid)
{
    struct ntfs_volume *vol = ni->vol;
    s64                 pos = folio_pos(folio);
    s64                 end = min_t(s64, pos + (s64)PAGE_SIZE, valid);

    while(pos < end)
    {
        s64                     vcn = (s64)ntfs_bytes_to_cluster(vol, pos);
        s64                     lcn;
        s64                     ofs = pos & vol->cluster_size_mask;
        struct runlist_element *rl;

        down_write(&ni->runlist.lock);
        rl = ntfs_attr_vcn_to_rl(ni, vcn, &lcn);
        if(IS_ERR(rl))
        {
            up_write(&ni->runlist.lock);
            return (int)PTR_ERR(rl);
        }
        s64 run = (s64)ntfs_cluster_to_bytes(vol, rl->length - (vcn - rl->vcn)) - ofs;
        up_write(&ni->runlist.lock);
        if(run <= 0) return -EIO;
        s64 len = min_t(s64, run, end - pos);
        if(lcn >= 0)
        {
            int err = dos64_ntfs_bdev_read(vol->sb->s_bdev, ntfs_cluster_to_bytes(vol, lcn) + (u64)ofs,
                                           (u8 *)folio_address(folio) + (pos - folio_pos(folio)), (size_t)len);
            if(err) return err;
        }
        else if(lcn != LCN_HOLE && lcn != LCN_DELALLOC)
            return -EIO;
        pos += len;
    }
    return 0;
}

/*
 * Reads a folio of an attribute. What lies before the initialised size is read from the volume, what lies after it
 * and after the end of the attribute reads as zeros, as on Windows.
 */
static int dos64_ntfs_read_folio(struct file *file, struct folio *folio)
{
    (void)file;
    struct inode      *vi = folio->mapping->host;
    struct ntfs_inode *ni = NTFS_I(vi);
    int                err;

    /* Only $DATA can be encrypted or compressed; directories' $INDEX_ALLOCATION carries the flags for new files. */
    if(ni->type != AT_INDEX_ALLOCATION)
    {
        if(NInoEncrypted(ni))
        {
            folio_unlock(folio);
            return -EACCES;
        }
        if(NInoWofCompressed(ni)) return ntfs_read_wof_compressed_block(folio);
        if(NInoNonResident(ni) && NInoCompressed(ni)) return ntfs_read_compressed_block(folio);
    }

    folio_zero_range(folio, 0, PAGE_SIZE);
    s64 valid = min_t(s64, i_size_read(vi), ni->initialized_size);
    if(folio_pos(folio) >= valid)
        err = 0;
    else if(NInoNonResident(ni))
        err = read_non_resident(ni, folio, valid);
    else
        err = read_resident(ni, folio, valid);
    if(!err) folio_mark_uptodate(folio);
    folio_unlock(folio);
    return err;
}

const struct address_space_operations ntfs_aops = {
    .read_folio = dos64_ntfs_read_folio,
};

const struct address_space_operations ntfs_mft_aops = {
    .read_folio = dos64_ntfs_read_folio,
};

struct folio *ntfs_read_metadata_folio(struct address_space *mapping, pgoff_t index)
{ return read_mapping_folio(mapping, index, NULL); }

/* The device. */

int ntfs_bdev_read(struct block_device *bdev, char *data, loff_t start, size_t size)
{
    if(start & (SECTOR_SIZE - 1)) return -EINVAL;
    return dos64_ntfs_bdev_read(bdev, (u64)start, data, size);
}

int ntfs_bdev_write(struct super_block *sb, void *buf, loff_t start, size_t size)
{
    (void)sb;
    (void)buf;
    (void)start;
    (void)size;
    return -EROFS;
}

/* The VFS operations, which the reader does not go through. */

const struct file_operations   ntfs_file_ops;
const struct inode_operations  ntfs_file_inode_ops;
const struct inode_operations  ntfs_symlink_inode_operations;
const struct inode_operations  ntfs_special_inode_operations;
const struct inode_operations  ntfs_dir_inode_ops;
const struct file_operations   ntfs_empty_file_ops;
const struct inode_operations  ntfs_empty_inode_ops;
const struct export_operations ntfs_export_ops;
const struct file_operations   ntfs_stream_file_ops;
const struct inode_operations  ntfs_stream_inode_ops;
const struct iomap_write_ops   ntfs_iomap_folio_ops;

long ntfs_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
    (void)filp;
    (void)cmd;
    (void)arg;
    return -ENOTTY;
}

void ntfs_set_default_dentry_ops(struct super_block *sb) { (void)sb; }

int ntfs_seek_iomap_next(const struct iomap_iter *iter, struct iomap *iomap, struct iomap *srcmap)
{
    (void)iter;
    (void)iomap;
    (void)srcmap;
    return -EOPNOTSUPP;
}

int ntfs_dio_zero_range(struct inode *inode, loff_t offset, loff_t length)
{
    (void)inode;
    (void)offset;
    (void)length;
    return -EROFS;
}

/* Named streams: the reader reads only the driver's own, such as WOF's compressed data, which are never removed. */

int ntfs_stream_inode_validate(struct inode *vi) { return ntfs_inode_is_named_stream(NTFS_I(vi)) ? 0 : -EINVAL; }

void ntfs_stream_update_base_time(struct ntfs_inode *base_ni) { (void)base_ni; }

int ntfs_stream_put(struct inode *vi)
{
    atomic_dec(&NTFS_I(vi)->stream_open_count);
    return 0;
}