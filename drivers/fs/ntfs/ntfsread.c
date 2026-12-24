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
 * @file ntfsread.c
 * @brief The NTFS reader over Linux's NTFS driver.
 *
 * Mounting goes through the driver's own file system context, as Linux's mount does, read only and with names
 * compared without case. Paths are looked up a name at a time in each directory's index, files are read through
 * their page cache, whose read_folio() decompresses them, and directories are listed through the driver's readdir.
 */

#include "kcompat.h"
#include "kcompat_host.h"

#include "attrib.h"
#include "dir.h"
#include "inode.h"
#include "ntfs.h"
#include "time.h"
#include "volume.h"

#include "ntfsread.h"

struct ntfs_rd_volume
{
    struct block_device  bdev;
    struct address_space bd_mapping;
    struct inode         bd_inode;
    struct super_block  *sb;
    int                  open_files;
};

struct ntfs_rd_file
{
    struct ntfs_rd_volume *volume;
    struct inode          *vi;
};

static struct dos64_ntfs_host the_host;
static bool                   initialised;

int ntfs_rd_init(const struct ntfs_rd_host *host)
{
    if(initialised) return 0;
    the_host.alloc = host->alloc;
    the_host.free  = host->free;
    the_host.log   = host->log;
    dos64_ntfs_set_host(&the_host);
    int err = dos64_ntfs_module_init();
    if(err) return err;
    initialised = true;
    return 0;
}

void ntfs_rd_exit(void)
{
    if(!initialised) return;
    dos64_ntfs_module_exit();
    initialised = false;
}

/* The device's own page cache, which the driver reads compressed clusters through. */
static int bdev_read_folio(struct file *file, struct folio *folio)
{
    (void)file;
    struct block_device *bdev = folio->mapping->host->i_private;
    int                  err  = dos64_ntfs_bdev_read(bdev, (u64)folio_pos(folio), folio_address(folio), PAGE_SIZE);
    if(!err) folio_mark_uptodate(folio);
    folio_unlock(folio);
    return err;
}

static const struct address_space_operations bdev_aops = {
    .read_folio = bdev_read_folio,
};

int ntfs_rd_mount(const struct ntfs_rd_device *device, struct ntfs_rd_volume **volume)
{
    if(!initialised || !dos64_ntfs_fs_type || !device->read || !device->sector_size ||
       !is_power_of_2(device->sector_size) || device->sector_size < 512 || device->sector_size > PAGE_SIZE)
        return NTFS_RD_EINVAL;

    struct ntfs_rd_volume *v = kzalloc(sizeof(*v), GFP_KERNEL);
    if(!v) return NTFS_RD_ENOMEM;
    v->bdev.read               = device->read;
    v->bdev.context            = device->context;
    v->bdev.logical_block_size = device->sector_size;
    v->bdev.bd_block_size      = device->sector_size;
    v->bdev.nr_bytes           = device->sectors * device->sector_size;
    v->bdev.bd_mapping         = &v->bd_mapping;
    v->bdev.bd_inode           = &v->bd_inode;
    v->bd_inode.i_private      = &v->bdev;
    v->bd_inode.i_mapping      = &v->bd_mapping;
    v->bd_inode.i_size         = (loff_t)v->bdev.nr_bytes;
    v->bd_mapping.host         = &v->bd_inode;
    v->bd_mapping.a_ops        = &bdev_aops;
    v->bd_mapping.gfp_mask     = GFP_NOFS;

    struct fs_context fc = {
        .fs_type  = dos64_ntfs_fs_type,
        .sb_flags = SB_RDONLY | SB_NOATIME,
        .purpose  = FS_CONTEXT_FOR_MOUNT,
        .source   = "ntfs",
        .bdev     = &v->bdev,
    };
    int err = fc.fs_type->init_fs_context(&fc);
    if(err)
    {
        kfree(v);
        return err;
    }
    /* DOS compares names without case, as Windows does. */
    NVolClearCaseSensitive((struct ntfs_volume *)fc.s_fs_info);

    err = fc.ops->get_tree(&fc);
    if(fc.s_fs_info && fc.ops->free) fc.ops->free(&fc);
    if(err)
    {
        truncate_inode_pages_final(&v->bd_mapping);
        kfree(v);
        return err == -EINVAL || err == -EIO || err == -ENOMEM ? err : NTFS_RD_EINVAL;
    }
    v->sb   = fc.root->d_sb;
    *volume = v;
    return 0;
}

void ntfs_rd_unmount(struct ntfs_rd_volume *volume)
{
    if(!volume) return;
    volume->sb->s_flags &= ~SB_ACTIVE;
    dos64_ntfs_fs_type->kill_sb(volume->sb);
    truncate_inode_pages_final(&volume->bd_mapping);
    kfree(volume);
}

int ntfs_rd_volume_info(struct ntfs_rd_volume *volume, struct ntfs_rd_volume_info *info)
{
    struct ntfs_volume *vol = NTFS_SB(volume->sb);

    memset(info, 0, sizeof(*info));
    if(vol->volume_label) strscpy(info->label, (const char *)vol->volume_label, sizeof(info->label));
    info->serial        = vol->serial_no;
    info->cluster_size  = vol->cluster_size;
    info->clusters      = (u64)vol->nr_clusters;
    info->major_version = vol->major_ver;
    info->minor_version = vol->minor_ver;
    if(!NVolFreeClusterKnown(vol)) dos64_ntfs_run_pending_work();
    if(!NVolFreeClusterKnown(vol)) get_nr_free_clusters(vol);
    s64 free_clusters   = atomic64_read(&vol->free_clusters);
    info->free_clusters = free_clusters > 0 ? (u64)free_clusters : 0;
    return 0;
}

void ntfs_rd_volume_label(struct ntfs_rd_volume *volume, char *label, size_t size, uint64_t *serial)
{
    struct ntfs_volume *vol = NTFS_SB(volume->sb);

    if(size) label[0] = '\0';
    if(vol->volume_label && size) strscpy(label, (const char *)vol->volume_label, size);
    *serial = vol->serial_no;
}

static u64 ntfs_time(struct timespec64 ts) { return le64_to_cpu(utc2ntfs(ts)); }

static void describe(struct inode *vi, struct ntfs_rd_info *info)
{
    struct ntfs_inode *ni = NTFS_I(vi);

    memset(info, 0, sizeof(*info));
    info->mft_record = ni->mft_no;
    info->attributes = le32_to_cpu(ni->flags) & 0xffffu;
    /* A compact file is a plain file to whoever reads it: its reparse point and its empty data are Windows' way of
     * keeping it, as Windows itself hides them. */
    if(NInoWofCompressed(ni)) info->attributes &= ~(NTFS_RD_ATTR_REPARSE | NTFS_RD_ATTR_SPARSE);
    if(S_ISDIR(vi->i_mode))
        info->attributes |= NTFS_RD_ATTR_DIRECTORY;
    else
    {
        info->size = (u64)i_size_read(vi);
        if(NInoNonResident(ni) && (NInoCompressed(ni) || NInoSparse(ni)))
            info->allocated = (u64)ni->itype.compressed.size;
        else if(NInoNonResident(ni))
            info->allocated = (u64)ni->allocated_size;
        else
            info->allocated = 0;
    }
    info->creation    = ntfs_time(ni->i_crtime);
    info->last_write  = ntfs_time(inode_get_mtime(vi));
    info->last_access = ntfs_time(inode_get_atime(vi));
    info->mft_change  = ntfs_time(inode_get_ctime(vi));
}

/* Looks a name up in a directory, giving its inode. */
static int lookup(struct ntfs_rd_volume *volume, struct inode *dir, const char *name, int len, struct inode **out)
{
    struct ntfs_volume *vol   = NTFS_SB(volume->sb);
    __le16             *uname = NULL;
    struct ntfs_name   *found = NULL;

    if(!S_ISDIR(dir->i_mode)) return NTFS_RD_ENOTDIR;
    int ulen = ntfs_nlstoucs(vol, name, len, &uname, NTFS_MAX_NAME_LEN);
    if(ulen < 0) return ulen == -ENAMETOOLONG ? NTFS_RD_ENAMETOOLONG : NTFS_RD_ENOENT;
    u64 mref = ntfs_lookup_inode_by_name(NTFS_I(dir), uname, ulen, &found);
    kmem_cache_free(ntfs_name_cache, uname);
    kfree(found);
    if(IS_ERR_MREF(mref)) return MREF_ERR(mref) == -ENOENT ? NTFS_RD_ENOENT : MREF_ERR(mref);
    struct inode *vi = ntfs_iget(volume->sb, MREF(mref));
    if(IS_ERR(vi)) return (int)PTR_ERR(vi);
    *out = vi;
    return 0;
}

static bool is_separator(char c) { return c == '\\' || c == '/'; }

/* The most links a path may go through, as Linux follows at most 40. */
#define MAX_LINKS 40

static int walk(struct ntfs_rd_volume *volume, struct inode *start, const char *path, bool dots, int *links,
                struct inode **out);

/* Gives a directory's parent, read from its $FILE_NAME; the root is its own parent. */
static int parent_of(struct ntfs_rd_volume *volume, struct inode *dir, struct inode **out)
{
    struct ntfs_inode           *ni  = NTFS_I(dir);
    struct ntfs_attr_search_ctx *ctx = ntfs_attr_get_search_ctx(ni, NULL);
    u64                          parent;
    bool                         found = false;

    if(!ctx) return NTFS_RD_ENOMEM;
    while(!found && !ntfs_attr_lookup(AT_FILE_NAME, NULL, 0, 0, 0, NULL, 0, ctx))
    {
        if(ctx->attr->non_resident) continue;
        const struct file_name_attr *fn =
            (const struct file_name_attr *)((const u8 *)ctx->attr + le16_to_cpu(ctx->attr->data.resident.value_offset));
        parent = MREF_LE(fn->parent_directory);
        found  = true;
    }
    ntfs_attr_put_search_ctx(ctx);
    if(!found) return NTFS_RD_EIO;
    struct inode *vi = ntfs_iget(volume->sb, parent);
    if(IS_ERR(vi)) return (int)PTR_ERR(vi);
    *out = vi;
    return 0;
}

/*
 * Follows a symbolic link or junction found in @p dir, replacing @p *vi by what it names, followed to its end. As
 * Linux's driver resolves them: a relative target from the link's directory; an absolute one ("\??\C:\path", "C:\path"
 * or "\path") from the volume's root, whatever its drive letter was, as Windows' system volume is the drive its own
 * links name. A target on another volume (a UNC path, a volume's GUID), one that names nothing, and a loop are ENOENT.
 */
static int follow(struct ntfs_rd_volume *volume, struct inode *dir, struct inode **vi, int *links)
{
    while(S_ISLNK((*vi)->i_mode))
    {
        struct ntfs_inode *ni     = NTFS_I(*vi);
        const char        *target = ni->target;
        struct inode      *start  = dir;
        if(++*links > MAX_LINKS || !target || !*target) return NTFS_RD_ENOENT;
        bool absolute = ni->reparse_tag == IO_REPARSE_TAG_MOUNT_POINT ||
                        (ni->reparse_tag == IO_REPARSE_TAG_SYMLINK && !(ni->reparse_flags & SYMLINK_FLAG_RELATIVE));
        if(absolute)
        {
            if(is_separator(target[0]) && is_separator(target[1]) && !(target[2] == '?' && is_separator(target[3])))
                return NTFS_RD_ENOENT;
            if(is_separator(target[0]) &&
               ((target[1] == '?' && target[2] == '?') || (is_separator(target[1]) && target[2] == '?')) &&
               is_separator(target[3]))
                target += 4;
            if(((target[0] | 0x20) >= 'a' && (target[0] | 0x20) <= 'z') && target[1] == ':')
            {
                if(target[2] && !is_separator(target[2])) return NTFS_RD_ENOENT;
                target += 2;
            }
            else if(!is_separator(target[0]))
                return NTFS_RD_ENOENT;
            start = NTFS_SB(volume->sb)->root_ino;
        }
        else if(is_separator(target[0]))
            return NTFS_RD_ENOENT; /* A WSL link's absolute target is a Linux path. */
        struct inode *to;
        int           err = walk(volume, start, target, true, links, &to);
        if(err) return err == NTFS_RD_ENOMEM || err == NTFS_RD_EIO ? err : NTFS_RD_ENOENT;
        iput(*vi);
        *vi = to;
    }
    return 0;
}

/*
 * Walks @p path from the directory @p start, following the links on the way and at its end. ".." names go to the
 * parent when @p dots, as links' targets have them, and are refused otherwise.
 */
static int walk(struct ntfs_rd_volume *volume, struct inode *start, const char *path, bool dots, int *links,
                struct inode **out)
{
    struct inode *vi = igrab(start);
    if(!vi) return NTFS_RD_EIO;

    while(*path)
    {
        while(is_separator(*path)) path++;
        int len = 0;
        while(path[len] && !is_separator(path[len])) len++;
        if(!len) break;
        struct inode *child;
        int           err;
        if(len == 1 && path[0] == '.')
        {
            path += len;
            continue;
        }
        if(len == 2 && path[0] == '.' && path[1] == '.')
            err = dots ? parent_of(volume, vi, &child) : NTFS_RD_EINVAL;
        else
        {
            err = lookup(volume, vi, path, len, &child);
            if(!err)
            {
                err = follow(volume, vi, &child, links);
                if(err) iput(child);
            }
        }
        iput(vi);
        if(err) return err;
        vi = child;
        path += len;
    }
    *out = vi;
    return 0;
}

int ntfs_rd_open(struct ntfs_rd_volume *volume, const char *path, struct ntfs_rd_file **file)
{
    struct inode *vi;
    int           links = 0;
    int           err   = walk(volume, NTFS_SB(volume->sb)->root_ino, path, false, &links, &vi);
    if(err) return err;
    if(!S_ISDIR(vi->i_mode) && !S_ISREG(vi->i_mode))
    {
        iput(vi);
        return NTFS_RD_ENOENT;
    }

    struct ntfs_rd_file *f = kzalloc(sizeof(*f), GFP_KERNEL);
    if(!f)
    {
        iput(vi);
        return NTFS_RD_ENOMEM;
    }
    f->volume = volume;
    f->vi     = vi;
    volume->open_files++;
    *file = f;
    return 0;
}

void ntfs_rd_close(struct ntfs_rd_file *file)
{
    if(!file) return;
    file->volume->open_files--;
    iput(file->vi);
    kfree(file);
}

int ntfs_rd_stat(struct ntfs_rd_file *file, struct ntfs_rd_info *info)
{
    describe(file->vi, info);
    return 0;
}

int ntfs_rd_read(struct ntfs_rd_file *file, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    struct inode *vi  = file->vi;
    u8           *out = buffer;

    *done = 0;
    if(S_ISDIR(vi->i_mode)) return NTFS_RD_EISDIR;
    u64 size = (u64)i_size_read(vi);
    if(offset >= size) return 0;
    if(length > size - offset) length = (size_t)(size - offset);

    while(length)
    {
        struct folio *folio = read_mapping_folio(vi->i_mapping, (pgoff_t)(offset >> PAGE_SHIFT), NULL);
        if(IS_ERR(folio)) return (int)PTR_ERR(folio);
        size_t in    = offset_in_folio(folio, offset);
        size_t chunk = min_t(size_t, length, PAGE_SIZE - in);
        memcpy_from_folio(out, folio, in, chunk);
        folio_put(folio);
        out += chunk;
        offset += chunk;
        length -= chunk;
        *done += chunk;
    }
    return 0;
}

struct list_context
{
    struct dir_context     ctx;
    struct ntfs_rd_volume *volume;
    u64                    dir;
    struct inode          *dir_inode;
    ntfs_rd_dir_fn         fn;
    void                  *context;
    int                    result;
};

/* Finds the short name Windows gave a file in the directory @p dir: its $FILE_NAME of the DOS name space there. */
static size_t short_name_of(struct inode *vi, u64 dir, char *out, size_t size)
{
    struct ntfs_inode           *ni  = NTFS_I(vi);
    struct ntfs_attr_search_ctx *ctx = ntfs_attr_get_search_ctx(ni, NULL);
    size_t                       len = 0;

    out[0] = '\0';
    if(!ctx) return 0;
    while(!ntfs_attr_lookup(AT_FILE_NAME, NULL, 0, 0, 0, NULL, 0, ctx))
    {
        if(ctx->attr->non_resident) continue;
        const struct file_name_attr *fn =
            (const struct file_name_attr *)((const u8 *)ctx->attr + le16_to_cpu(ctx->attr->data.resident.value_offset));
        if(fn->file_name_type != FILE_NAME_DOS || MREF_LE(fn->parent_directory) != dir) continue;
        u8 *name = (u8 *)out;
        int n    = ntfs_ucstonls(ni->vol, fn->file_name, fn->file_name_length, &name, (int)size);
        if(n > 0 && (size_t)n < size)
        {
            out[n] = '\0';
            len    = (size_t)n;
        }
        else
            out[0] = '\0';
        break;
    }
    ntfs_attr_put_search_ctx(ctx);
    return len;
}

static bool list_actor(struct dir_context *ctx, const char *name, int len, loff_t pos, u64 ino, unsigned type)
{
    (void)pos;
    (void)type;
    struct list_context *lc = container_of(ctx, struct list_context, ctx);

    if((len == 1 && name[0] == '.') || (len == 2 && name[0] == '.' && name[1] == '.')) return true;
    struct inode *vi = ntfs_iget(lc->volume->sb, ino);
    if(IS_ERR(vi))
    {
        printk("ntfs: cannot read the record %llu of a directory entry\n", (unsigned long long)ino);
        return true;
    }
    char                  short_name[3 * 12 + 1];
    struct ntfs_rd_dirent entry = {.name = name, .name_len = (size_t)len, .short_name = short_name};
    entry.short_name_len        = short_name_of(vi, lc->dir, short_name, sizeof(short_name));
    /* A link is listed as what it names, under its own names; one that names nothing is left out, as are Linux's
     * devices, FIFOs and sockets that WSL keeps. */
    int links                   = 0;
    if(follow(lc->volume, lc->dir_inode, &vi, &links) || (!S_ISDIR(vi->i_mode) && !S_ISREG(vi->i_mode)))
    {
        iput(vi);
        return true;
    }
    describe(vi, &entry.info);
    iput(vi);
    lc->result = lc->fn(lc->context, &entry);
    return lc->result == 0;
}

int ntfs_rd_list(struct ntfs_rd_file *dir, ntfs_rd_dir_fn fn, void *context)
{
    struct inode *vi = dir->vi;

    if(!S_ISDIR(vi->i_mode) || !vi->i_fop || !vi->i_fop->iterate_shared) return NTFS_RD_ENOTDIR;

    struct file f = {
        .f_inode   = vi,
        .f_mapping = vi->i_mapping,
        .f_op      = vi->i_fop,
        .f_mode    = FMODE_READ,
    };
    struct list_context lc = {
        .ctx       = {.actor = list_actor},
        .volume    = dir->volume,
        .dir       = NTFS_I(vi)->mft_no,
        .dir_inode = vi,
        .fn        = fn,
        .context   = context,
    };
    int err = 0;
    if(vi->i_fop->open) err = vi->i_fop->open(vi, &f);
    if(!err) err = vi->i_fop->iterate_shared(&f, &lc.ctx);
    if(vi->i_fop->release) vi->i_fop->release(vi, &f);
    if(err) return err;
    return lc.result;
}