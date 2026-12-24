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
 * @file mkntfsimg.c
 * @brief Writes the files of content.h into an NTFS volume that mkntfs made, for the NTFS reader's tests.
 *
 * A host tool that make-image.sh builds and runs; the tests read the image it leaves, kept compressed in the
 * repository. It writes through libntfs-3g, which compresses with LZNT1 the files of a directory marked compressed,
 * and makes Windows' compact files (WOF) itself, compressing their chunks with wimlib's XPRESS and LZX compressors.
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ntfs-3g/types.h>

#include <ntfs-3g/attrib.h>
#include <ntfs-3g/dir.h>
#include <ntfs-3g/inode.h>
#include <ntfs-3g/reparse.h>
#include <ntfs-3g/unistr.h>
#include <ntfs-3g/volume.h>
#include <wimlib.h>

#include "content.h"

static ntfs_volume *vol;

static void fail(const char *what, const char *name)
{
    fprintf(stderr, "mkntfsimg: %s %s: %s\n", what, name, strerror(errno));
    exit(1);
}

static void mark_dirty(ntfs_inode *ni)
{
    NInoSetDirty(ni);
    NInoFileNameSetDirty(ni);
}

/* Opens or creates the directory @p name in @p dir; closes @p dir. */
static ntfs_inode *enter(ntfs_inode *dir, const char *name)
{
    ntfschar *uname = NULL;
    int       ulen  = ntfs_mbstoucs(name, &uname);
    if(ulen < 0) fail("cannot convert", name);
    u64         mref = ntfs_inode_lookup_by_name(dir, uname, ulen);
    ntfs_inode *ni;
    if(mref != (u64)-1)
        ni = ntfs_inode_open(vol, MREF(mref));
    else
    {
        ni = ntfs_create(dir, const_cpu_to_le32(0), uname, (u8)ulen, S_IFDIR);
        if(ni && strcmp(name, "compressed") == 0)
        {
            ni->flags |= FILE_ATTR_COMPRESSED;
            mark_dirty(ni);
        }
    }
    free(uname);
    if(!ni) fail("cannot make directory", name);
    ntfs_inode_close(dir);
    return ni;
}

/* Creates the file at @p path, making its directories, and returns it; @p *parent receives its directory. */
static ntfs_inode *create(const char *path, ntfs_inode **parent)
{
    char        buf[512];
    ntfs_inode *dir = ntfs_inode_open(vol, FILE_root);
    snprintf(buf, sizeof(buf), "%s", path);
    char *name = buf, *slash;
    while((slash = strchr(name, '/')))
    {
        *slash = 0;
        dir    = enter(dir, name);
        name   = slash + 1;
    }
    ntfschar *uname = NULL;
    int       ulen  = ntfs_mbstoucs(name, &uname);
    if(ulen < 0) fail("cannot convert", name);
    ntfs_inode *ni = ntfs_create(dir, const_cpu_to_le32(0), uname, (u8)ulen, S_IFREG);
    free(uname);
    if(!ni) fail("cannot create", path);
    *parent = dir;
    return ni;
}

static void write_at(ntfs_attr *na, uint64_t pos, const uint8_t *data, size_t len, const char *path)
{
    while(len)
    {
        s64 n = ntfs_attr_pwrite(na, (s64)pos, (s64)len, data);
        if(n <= 0) fail("cannot write", path);
        pos += (uint64_t)n;
        data += n;
        len -= (size_t)n;
    }
}

/* Writes the data of a file, leaving holes for the zero runs of sparse files. */
static void write_data(ntfs_inode *ni, const struct ntfs_test_file *f, uint32_t seed)
{
    ntfs_attr *na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
    if(!na) fail("cannot open data of", f->path);
    uint8_t *data = malloc(65536);
    for(uint64_t pos = 0; pos < f->size; pos += 65536)
    {
        size_t len = f->size - pos < 65536 ? (size_t)(f->size - pos) : 65536;
        if(f->kind == NTFS_TEST_SPARSE && (pos / NTFS_TEST_SPARSE_RUN) % 2 == 1) continue;
        ntfs_test_fill(f->kind, seed, pos, data, len);
        write_at(na, pos, data, len, f->path);
    }
    if(na->data_size < (s64)f->size && ntfs_attr_truncate(na, f->size)) fail("cannot extend", f->path);
    free(data);
    ntfs_attr_close(na);
}

/* Writes two files a piece at a time each, so that each gets several runs. */
static void write_fragmented(ntfs_inode *a, ntfs_inode *b, const struct ntfs_test_file *fa,
                             const struct ntfs_test_file *fb, uint32_t seed_a, uint32_t seed_b)
{
    ntfs_attr *na = ntfs_attr_open(a, AT_DATA, AT_UNNAMED, 0);
    ntfs_attr *nb = ntfs_attr_open(b, AT_DATA, AT_UNNAMED, 0);
    uint8_t    data[16384];
    for(uint64_t pos = 0; pos < fa->size || pos < fb->size; pos += sizeof(data))
    {
        if(pos < fa->size)
        {
            ntfs_test_fill(fa->kind, seed_a, pos, data, sizeof(data));
            write_at(na, pos, data, sizeof(data), fa->path);
        }
        if(pos < fb->size)
        {
            ntfs_test_fill(fb->kind, seed_b, pos, data, sizeof(data));
            write_at(nb, pos, data, sizeof(data), fb->path);
        }
    }
    ntfs_attr_close(na);
    ntfs_attr_close(nb);
}

static void add_stream(ntfs_inode *ni, const char *name, const uint8_t *data, size_t len)
{
    ntfschar *uname = NULL;
    int       ulen  = ntfs_mbstoucs(name, &uname);
    if(ntfs_attr_add(ni, AT_DATA, uname, (u8)ulen, data, (s64)len)) fail("cannot add stream", name);
    free(uname);
}

/* Makes a compact file: its chunks compressed into the WofCompressedData stream, its unnamed data a hole. */
static void write_wof(ntfs_inode *ni, const struct ntfs_test_file *f, uint32_t seed)
{
    static const uint32_t     chunk_sizes[] = {4096, 32768, 8192, 16384};
    static const int          types[]       = {WIMLIB_COMPRESSION_TYPE_XPRESS, WIMLIB_COMPRESSION_TYPE_LZX,
                                               WIMLIB_COMPRESSION_TYPE_XPRESS, WIMLIB_COMPRESSION_TYPE_XPRESS};
    uint32_t                  format        = f->wof - 1;
    uint32_t                  chunk         = chunk_sizes[format];
    struct wimlib_compressor *c;
    if(wimlib_create_compressor(types[format], chunk, 0, &c)) fail("cannot create compressor for", f->path);

    uint32_t count  = (f->size + chunk - 1) / chunk;
    uint8_t *stream = malloc((size_t)count * 4 + f->size + chunk);
    uint8_t *in     = malloc(chunk);
    uint8_t *out    = malloc(chunk);
    size_t   table  = (size_t)(count - 1) * 4;
    size_t   used   = 0;
    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t len = f->size - i * chunk < chunk ? f->size - i * chunk : chunk;
        ntfs_test_fill(f->kind, seed, (uint64_t)i * chunk, in, len);
        size_t n = wimlib_compress(in, len, out, len - 1, c);
        if(i) memcpy(stream + (i - 1) * 4, &(uint32_t){(uint32_t)used}, 4);
        if(n)
            memcpy(stream + table + used, out, n);
        else
        {
            /* A chunk that does not shrink is kept as it is. */
            memcpy(stream + table + used, in, len);
            n = len;
        }
        used += n;
    }
    add_stream(ni, "WofCompressedData", stream, table + used);
    wimlib_free_compressor(c);
    free(stream);
    free(in);
    free(out);

    ntfs_attr *na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
    if(!na || ntfs_attr_truncate(na, f->size)) fail("cannot size", f->path);
    ntfs_attr_close(na);

    struct
    {
        le32 tag;
        le16 length;
        le16 reserved;
        le32 version, provider, provider_version, format;
    } __attribute__((packed)) reparse = {
        const_cpu_to_le32(0x80000017), const_cpu_to_le16(16), 0, const_cpu_to_le32(1), const_cpu_to_le32(2),
        const_cpu_to_le32(1),          cpu_to_le32(format)};

    if(ntfs_set_ntfs_reparse_data(ni, (const char *)&reparse, sizeof(reparse), 0))
        fail("cannot set the reparse point of", f->path);
}

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        fprintf(stderr, "usage: mkntfsimg <image>\n");
        return 2;
    }
    vol = ntfs_mount(argv[1], NTFS_MNT_NONE);
    if(!vol) fail("cannot mount", argv[1]);
    NVolSetCompression(vol);

    size_t nfiles = sizeof(ntfs_test_files) / sizeof(ntfs_test_files[0]);
    for(size_t i = 0; i < nfiles; i++)
    {
        const struct ntfs_test_file *f = &ntfs_test_files[i];
        ntfs_inode                  *dir;
        ntfs_inode                  *ni = create(f->path, &dir);

        if(strcmp(f->path, "frag1.bin") == 0) { /* Written with frag2.bin, once both exist. */ }
        else if(strcmp(f->path, "frag2.bin") == 0)
        {
            ntfs_inode_close_in_dir(ni, dir);
            ntfs_inode_close(dir);
            ntfs_inode *a = ntfs_pathname_to_inode(vol, NULL, ntfs_test_files[i - 1].path);
            ntfs_inode *b = ntfs_pathname_to_inode(vol, NULL, f->path);
            if(!a || !b) fail("cannot open", f->path);
            write_fragmented(a, b, &ntfs_test_files[i - 1], f, (uint32_t)(i - 1), (uint32_t)i);
            ntfs_inode_close(a);
            ntfs_inode_close(b);
            continue;
        }
        else if(f->wof)
            write_wof(ni, f, (uint32_t)i);
        else if(f->size)
            write_data(ni, f, (uint32_t)i);

        if(strcmp(f->path, "streams.txt") == 0)
        {
            uint8_t secret[500];
            memset(secret, 'S', sizeof(secret));
            add_stream(ni, "secret", secret, sizeof(secret));
            add_stream(ni, "Zone.Identifier", (const uint8_t *)"[ZoneTransfer]\r\nZoneId=3\r\n", 26);
        }
        if(strcmp(f->path, "attrlist.txt") == 0)
            for(int s = 0; s < 40; s++)
            {
                char    name[16];
                uint8_t data[100];
                snprintf(name, sizeof(name), "stream%02d", s);
                memset(data, 'a' + s % 26, sizeof(data));
                add_stream(ni, name, data, sizeof(data));
            }
        if(strcmp(f->path, "README.TXT") == 0)
        {
            ni->creation_time         = cpu_to_sle64(NTFS_TEST_TIME_CREATE);
            ni->last_data_change_time = cpu_to_sle64(NTFS_TEST_TIME_WRITE);
            ni->last_mft_change_time  = cpu_to_sle64(NTFS_TEST_TIME_WRITE);
            ni->last_access_time      = cpu_to_sle64(NTFS_TEST_TIME_WRITE);
            ni->flags |= FILE_ATTR_READONLY | FILE_ATTR_ARCHIVE;
            mark_dirty(ni);
        }
        if(strcmp(f->path, "MixedCase.Txt") == 0)
        {
            ni->flags |= FILE_ATTR_HIDDEN | FILE_ATTR_SYSTEM;
            mark_dirty(ni);
        }
        if(strncmp(f->path, "A file with", 11) == 0)
        {
            /* Its short name, as Windows would give it; this closes the file and its directory. */
            if(ntfs_set_ntfs_dos_name(ni, dir, "AFILEW~1.TEX", 12, 0)) fail("cannot set the short name of", f->path);
            continue;
        }
        /* Closed through its directory, which is open: closing it alone would open the directory again to update
         * its entry, and the two copies of the directory would undo each other's changes. */
        ntfs_inode_close_in_dir(ni, dir);
        ntfs_inode_close(dir);
    }

    for(unsigned i = 0; i < NTFS_TEST_MANY; i++)
    {
        char path[64], name[32];
        ntfs_test_many_name(i, name, sizeof(name));
        snprintf(path, sizeof(path), "MANY/%s", name);
        struct ntfs_test_file f = {path, NTFS_TEST_TEXT, 50 + i % 100, 0};
        ntfs_inode           *dir;
        ntfs_inode           *ni = create(path, &dir);
        write_data(ni, &f, 1000 + i);
        ntfs_inode_close_in_dir(ni, dir);
        ntfs_inode_close(dir);
    }

    if(ntfs_umount(vol, FALSE)) fail("cannot unmount", argv[1]);
    return 0;
}