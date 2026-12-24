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
 * @file iso9660.c
 * @brief The CD filesystems, read only: ISO9660, the High Sierra Format before it, and CD-i's.
 *
 * Volumes are found through the volume descriptor set from block 16: ISO9660's primary volume descriptor ("CD001"),
 * which wins when a disc has more than one kind, High Sierra's ("CDROM", eight bytes further on) or CD-i's file
 * structure volume descriptor ("CD-I "). Entry ids are the first logical block of a file or directory's data, after any
 * extended attribute record, and an entry's position is the byte offset of its directory record in the parent
 * directory. Directory sizes travel in the entries, as the records hold them. Names lose their ";1" version and a
 * trailing dot. Associated files are skipped; interleaved files are not supported.
 *
 * High Sierra's directory records are ISO9660's but for their flags, one byte earlier, and their dates, without the
 * offset from GMT; its root directory is the one its descriptor names, or, when that record is wrong, its path
 * table's first. CD-i's (the Green Book's) records are big endian only, their flags hold only the hidden bit, and the
 * system area after the name gives the attributes, which tell directories; its descriptor names no root directory,
 * found as the first entry of its path table, and its names and label are ISO 8859-1. CD-i discs are Mode 2: the
 * device's 2048-byte sectors are the user data of Form 1 sectors, which hold the disc label, the path table, the
 * directories and data files. Form 2 sectors, of real-time files, cannot be read as 2048-byte sectors, and CD-DA files
 * are audio, not data: opening one fails.
 *
 * The High Sierra and CD-i reading is ported from Aaru's ISO9660 filesystem (Aaru.Filesystems/ISO9660: Super.cs,
 * Dir.cs, PathTable.cs, Date.cs, File.cs, Mode2.cs, Consts/HighSierra.cs, Consts/CDi.cs, Structs/HighSierra.cs and
 * Structs/CDi.cs, at commit 408813240dad16e580fb807e81ac3b3722a20eed), LGPL-2.1-or-later, by the same author.
 */

#include <base/string.h>

#include <fs/fs.h>
#include <fs/names.h>

#include "aliases.h"

#define BLOCK_SIZE 2048

#define FLAG_HIDDEN     0x01
#define FLAG_DIRECTORY  0x02
#define FLAG_ASSOCIATED 0x04
#define FLAG_MORE       0x80  ///< More extents of the same file follow.

#define CDI_ATTR_AUDIO     0x4000  ///< CD-i: the file is CD-DA audio, not data.
#define CDI_ATTR_DIRECTORY 0x8000

#define MULTI_EXTENT_ID (1ull << 32)  ///< In entry ids: the file has more than one extent.
#define AUDIO_ID        (1ull << 33)  ///< In entry ids: a CD-i CD-DA file, which cannot be read as data.
#define EXTENTS_MAX     65536

#define RECORD_MIN 34  ///< A directory record with a one-byte name.

/** What a volume descriptor set describes. */
typedef enum
{
    FORMAT_ISO9660,
    FORMAT_HIGH_SIERRA,
    FORMAT_CDI
} cd_format;

typedef struct
{
    fs_volume common;

    cd_format format;

    uint32_t device_per_block;  ///< Device sectors in a logical block.
    uint32_t blocks;            ///< Volume space size.
    uint32_t root_extent;
    uint32_t root_size;
    uint32_t serial;
    char     label[64];        ///< UTF-8, from Joliet.
    uint8_t  label_bytes[32];  ///< The primary descriptor's label, in the code page, read in the active one (D052).
    uint8_t  label_length;     ///< Bytes in label_bytes; 0 when the label is Joliet's or there is none.
    bool     joliet;           ///< Names come from the Joliet tree, in UCS-2.
    bool     rock_ridge;       ///< Names come from the Rock Ridge entries of the primary tree.
    uint32_t susp_skip;        ///< Bytes to skip at the start of every System Use field.
} iso_volume;

struct fs_dir
{
    iso_volume *volume;
    uint32_t    extent;
    uint32_t    size;
    uint32_t    offset;  ///< Of the next record.
    uint8_t    *block;
    uint32_t    cached;  ///< Logical block held in block, or UINT32_MAX.

    fs_alias_list aliases;  ///< The short names given so far in this listing.
};

typedef struct
{
    uint32_t block;
    uint32_t size;
} extent;

struct fs_file
{
    iso_volume *volume;
    extent     *extents;  ///< The data in order; single when there is one extent.
    uint32_t    count;
    extent      single;
    uint64_t    size;
    uint8_t    *block;
    uint32_t    cached;
};

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint32_t get32_be(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3]; }

static uint16_t get16_be(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static void *allocate(iso_volume *v, size_t size) { return v->common.device.allocate(size); }

static void release(iso_volume *v, void *p) { v->common.device.free(p); }

/** Reads whole logical blocks. */
static bool read_blocks(iso_volume *v, uint32_t block, uint32_t count, void *buffer)
{
    const fs_device *d      = &v->common.device;
    uint64_t         sector = (uint64_t)block * v->device_per_block;
    uint64_t         total  = (uint64_t)count * v->device_per_block;

    if(sector + total > d->sectors) return false;

    return d->read(d->context, sector, (uint32_t)total, buffer);
}

/** Loads a logical block into a one-block cache. */
static fs_status cache_block(iso_volume *v, uint8_t *buffer, uint32_t *cached, uint32_t block)
{
    if(*cached == block) return FS_OK;

    if(!read_blocks(v, block, 1, buffer))
    {
        *cached = UINT32_MAX;
        return FS_IO_ERROR;
    }

    *cached = block;

    return FS_OK;
}

/**
 * Recording dates are local time at the place of recording, with ISO9660's offset from GMT in a seventh byte, which
 * High Sierra and CD-i do not have; DOS shows them as they are, so the six bytes all three share are enough.
 */
static void decode_time(const uint8_t *p, fs_time *t)
{
    base_memset(t, 0, sizeof(*t));

    if(!p[1] || !p[2]) return;

    t->year   = (uint16_t)(1900 + p[0]);
    t->month  = p[1];
    t->day    = p[2];
    t->hour   = p[3];
    t->minute = p[4];
    t->second = p[5];
}

/** Where the System Use field of a directory record starts: after the name and its padding byte. */
static uint32_t system_use_start(const uint8_t *r) { return 33 + r[32] + (r[32] % 2 == 0 ? 1 : 0); }

/** Where a directory record's data starts, before any extended attribute record. */
static uint32_t record_extent(const iso_volume *v, const uint8_t *r)
{ return v->format == FORMAT_CDI ? get32_be(r + 6) : get32(r + 2); }

static uint32_t record_size(const iso_volume *v, const uint8_t *r)
{ return v->format == FORMAT_CDI ? get32_be(r + 14) : get32(r + 10); }

/** CD-i's attributes, in the system area after the name: group, owner, then the attributes; 0 when it is missing. */
static uint16_t cdi_attributes(const uint8_t *r)
{
    uint32_t start = system_use_start(r);

    return start + 6 <= r[0] ? get16_be(r + start + 4) : 0;
}

/** A directory record's flags, as ISO9660 has them. */
static uint8_t record_flags(const iso_volume *v, const uint8_t *r)
{
    switch(v->format)
    {
        case FORMAT_HIGH_SIERRA:
            return r[24];
        case FORMAT_CDI:
            return (uint8_t)((r[25] & FLAG_HIDDEN) | (cdi_attributes(r) & CDI_ATTR_DIRECTORY ? FLAG_DIRECTORY : 0));
        default:
            return r[25];
    }
}

/** Converts bytes in the code page to UTF-8. */
static void bytes_to_text(const iso_volume *v, const uint8_t *in, size_t length, char *out, size_t size)
{ nls_codepage_to_utf8(v->common.device.codepage, (const char *)in, length, out, size); }

/** Converts ISO 8859-1, CD-i's characters, to UTF-8. */
static void latin1_to_text(const uint8_t *in, size_t length, char *out, size_t size)
{
    uint16_t units[255];

    if(length > 255) length = 255;

    for(size_t i = 0; i < length; i++) units[i] = in[i];

    if(nls_utf16_to_utf8(units, length, out, size) == (size_t)-1) base_strlcpy(out, "_", size);
}

/** The name of a directory record: "." and ".." for the special ones, otherwise without version and trailing dot. */
static void record_name(const iso_volume *v, const uint8_t *r, char *out, size_t size)
{
    uint32_t       length = r[32];
    const uint8_t *name   = r + 33;

    if(length == 1 && name[0] <= 1)
    {
        base_strlcpy(out, name[0] ? ".." : ".", size);
        return;
    }

    for(uint32_t i = 0; i < length; i++)
        if(name[i] == ';')
        {
            length = i;
            break;
        }

    if(!v->joliet)
    {
        if(length > 1 && name[length - 1] == '.') length--;

        if(v->format == FORMAT_CDI)
            latin1_to_text(name, length, out, size);
        else
            bytes_to_text(v, name, length, out, size);

        return;
    }

    // Joliet names are UCS-2, big endian; the version starts at a ';' character.
    uint16_t units[128];
    uint32_t count = 0;

    for(uint32_t i = 0; i + 1 < r[32] && count < 128; i += 2)
    {
        uint16_t unit = (uint16_t)(name[i] << 8 | name[i + 1]);

        if(unit == ';') break;

        units[count++] = unit;
    }

    if(count > 1 && units[count - 1] == '.') count--;

    if(nls_utf16_to_utf8(units, count, out, size) == (size_t)-1) base_strlcpy(out, "_", size);
}

static void fill_entry(const iso_volume *v, const uint8_t *r, fs_entry *e)
{
    base_memset(e, 0, sizeof(*e));
    record_name(v, r, e->name, sizeof(e->name));
    e->attributes = FS_ATTR_READ_ONLY;

    uint8_t flags = record_flags(v, r);

    if(flags & FLAG_DIRECTORY) e->attributes |= FS_ATTR_DIRECTORY;
    if(flags & FLAG_HIDDEN) e->attributes |= FS_ATTR_HIDDEN;

    e->id   = record_extent(v, r) + r[1];
    e->size = record_size(v, r);

    if(v->format == FORMAT_CDI && !(flags & FLAG_DIRECTORY) && cdi_attributes(r) & CDI_ATTR_AUDIO) e->id |= AUDIO_ID;

    decode_time(r + 18, &e->modified);
    e->created  = e->modified;
    e->accessed = e->modified;
}

/** What the Rock Ridge entries of a directory record say. */
typedef struct
{
    char     name[FS_NAME_MAX];  ///< From NM entries, as recorded (UTF-8 in practice).
    size_t   length;
    bool     has_name;
    bool     relocated;     ///< RE: a directory moved here from deeper down; its child link stands for it.
    bool     extensions;    ///< ER naming Rock Ridge, or the RR entry of early versions.
    bool     sharing;       ///< SP: the System Use Sharing Protocol is in use.
    uint32_t sharing_skip;  ///< SP's skip length.
    uint32_t child;         ///< CL: where a relocated directory is, or 0.
    uint32_t parent;        ///< PL: where the real parent of a relocated directory is, or 0.
} rock_ridge;

static void rock_ridge_entry(const uint8_t *e, uint32_t length, rock_ridge *rr)
{
    if(e[0] == 'N' && e[1] == 'M' && length >= 5)
    {
        // Flags 2 and 4 stand for "." and "..", which keep their names.
        if(e[4] & 0x06) return;

        rr->has_name = true;

        for(uint32_t i = 5; i < length && rr->length + 1 < sizeof(rr->name); i++) rr->name[rr->length++] = (char)e[i];

        rr->name[rr->length] = '\0';
    }
    else if(e[0] == 'R' && e[1] == 'E')
        rr->relocated = true;
    else if(e[0] == 'C' && e[1] == 'L' && length >= 12)
        rr->child = get32(e + 4);
    else if(e[0] == 'P' && e[1] == 'L' && length >= 12)
        rr->parent = get32(e + 4);
    else if(e[0] == 'R' && e[1] == 'R')
        rr->extensions = true;
    else if(e[0] == 'S' && e[1] == 'P' && length >= 7 && e[4] == 0xBE && e[5] == 0xEF)
    {
        rr->sharing      = true;
        rr->sharing_skip = e[6];
    }
    else if(e[0] == 'E' && e[1] == 'R' && length >= 8)
    {
        uint32_t       id_length = e[4];
        const uint8_t *id        = e + 8;

        if(8 + id_length <= length &&
           ((id_length >= 4 && !base_memcmp(id, "RRIP", 4)) || (id_length >= 9 && !base_memcmp(id, "IEEE_1282", 9)) ||
            (id_length >= 10 && !base_memcmp(id, "IEEE_P1282", 10))))
            rr->extensions = true;
    }
}

/** Reads the System Use entries of a record, following continuation areas, after @p skip bytes. */
static fs_status read_rock_ridge(iso_volume *v, const uint8_t *r, uint32_t skip, rock_ridge *rr)
{
    base_memset(rr, 0, sizeof(*rr));

    uint32_t       start  = system_use_start(r) + skip;
    const uint8_t *area   = r + start;
    uint32_t       length = r[0] > start ? r[0] - start : 0;
    uint8_t       *extra  = NULL;
    fs_status      status = FS_OK;

    for(uint32_t areas = 0; areas < 16 && length; areas++)
    {
        uint32_t next_block = 0, next_offset = 0, next_length = 0;

        for(uint32_t at = 0; at + 4 <= length;)
        {
            const uint8_t *e = area + at;
            uint32_t       l = e[2];

            if(l < 4 || at + l > length || (e[0] == 'S' && e[1] == 'T')) break;

            if(e[0] == 'C' && e[1] == 'E' && l >= 28)
            {
                next_block  = get32(e + 4);
                next_offset = get32(e + 12);
                next_length = get32(e + 20);
            }
            else
                rock_ridge_entry(e, l, rr);

            at += l;
        }

        length = 0;

        if(!next_length || next_offset >= BLOCK_SIZE || next_length > BLOCK_SIZE - next_offset) break;

        if(!extra && !(extra = allocate(v, BLOCK_SIZE)))
        {
            status = FS_NO_MEMORY;
            break;
        }

        if(!read_blocks(v, next_block, 1, extra))
        {
            status = FS_IO_ERROR;
            break;
        }

        area   = extra + next_offset;
        length = next_length;
    }

    release(v, extra);

    return status;
}

static fs_status iso_root(fs_volume *volume, fs_entry *entry)
{
    iso_volume *v = (iso_volume *)volume;

    base_memset(entry, 0, sizeof(*entry));
    entry->attributes = FS_ATTR_DIRECTORY | FS_ATTR_READ_ONLY;
    entry->id         = v->root_extent;
    entry->size       = v->root_size;

    return FS_OK;
}

static void iso_dir_close(fs_dir *d);

static fs_status iso_dir_open(fs_volume *volume, const fs_entry *directory, fs_dir **dir)
{
    iso_volume *v = (iso_volume *)volume;

    if(!(directory->attributes & FS_ATTR_DIRECTORY)) return FS_NOT_DIRECTORY;

    fs_dir *d = allocate(v, sizeof(*d));

    if(!d) return FS_NO_MEMORY;

    d->volume  = v;
    d->extent  = (uint32_t)directory->id;
    d->size    = (uint32_t)directory->size;
    d->offset  = 0;
    d->cached  = UINT32_MAX;
    d->aliases = (fs_alias_list){NULL, 0, 0};
    d->block   = allocate(v, BLOCK_SIZE);

    if(!d->block)
    {
        release(v, d);
        return FS_NO_MEMORY;
    }

    // Rock Ridge links to relocated directories do not give their size; their "." record does.
    if(!d->size)
    {
        fs_status status = cache_block(v, d->block, &d->cached, d->extent);

        if(status == FS_OK && d->block[0] < RECORD_MIN) status = FS_CORRUPT;

        if(status != FS_OK)
        {
            iso_dir_close(d);
            return status;
        }

        d->size = record_size(v, d->block);
    }

    *dir = d;

    return FS_OK;
}

/** The short name of an entry: @p candidate (its name, or its ISO9660 name under Rock Ridge), or an alias. */
static fs_status give_short_name(fs_dir *d, fs_entry *entry, const char *candidate)
{ return fs_alias_give(&d->aliases, &d->volume->common.device, entry, candidate); }

/** Steps to the next directory record, and tells where it is in the directory. */
static fs_status next_record(fs_dir *d, const uint8_t **record, uint32_t *position)
{
    while(d->offset < d->size)
    {
        uint32_t  within = d->offset % BLOCK_SIZE;
        fs_status status = cache_block(d->volume, d->block, &d->cached, d->extent + d->offset / BLOCK_SIZE);

        if(status != FS_OK) return status;

        const uint8_t *r      = d->block + within;
        uint32_t       length = r[0];

        // Records do not cross blocks; a zero length ends the records of this one.
        if(length == 0)
        {
            d->offset += BLOCK_SIZE - within;
            continue;
        }

        if(length < RECORD_MIN || within + length > BLOCK_SIZE || (uint32_t)33 + r[32] > length) return FS_CORRUPT;

        *record   = r;
        *position = d->offset;
        d->offset += length;

        return FS_OK;
    }

    return FS_END;
}

/** Fills an entry from its record, with Rock Ridge when the volume has it. Relocated directories are not shown. */
static fs_status describe(fs_dir *d, const uint8_t *r, uint32_t position, fs_entry *entry, bool *shown)
{
    fill_entry(d->volume, r, entry);
    entry->parent   = d->extent;
    entry->position = position;
    *shown          = true;

    if(!d->volume->rock_ridge) return give_short_name(d, entry, entry->name);

    rock_ridge rr;
    fs_status  status = read_rock_ridge(d->volume, r, d->volume->susp_skip, &rr);

    if(status != FS_OK) return status;

    if(rr.relocated)
    {
        *shown = false;
        return FS_OK;
    }

    if(rr.child)
    {
        entry->attributes |= FS_ATTR_DIRECTORY;
        entry->id   = rr.child;
        entry->size = 0;
    }

    if(rr.parent)
    {
        entry->id   = rr.parent;
        entry->size = 0;
    }

    if(!rr.has_name || !rr.length) return give_short_name(d, entry, entry->name);

    // The ISO9660 name becomes the short name when it can be one.
    char iso_name[FS_SHORT_UTF8];

    base_strlcpy(iso_name, entry->name, sizeof(iso_name));
    base_strlcpy(entry->name, rr.name, sizeof(entry->name));

    return give_short_name(d, entry, iso_name);
}

static fs_status iso_dir_read(fs_dir *d, fs_entry *entry)
{
    const uint8_t *r;
    fs_status      status;

    for(;;)
    {
        uint32_t position;
        bool     shown;

        if((status = next_record(d, &r, &position)) != FS_OK) return status;

        uint8_t flags = record_flags(d->volume, r);

        if(flags & FLAG_ASSOCIATED) continue;

        // The root directory shows no "." and "..", as on DOS.
        if(d->extent == d->volume->root_extent && r[32] == 1 && r[33] <= 1) continue;

        if((status = describe(d, r, position, entry, &shown)) != FS_OK) return status;

        // The records of the further extents of a file follow its first one; the entry stands for all of them.
        if(flags & FLAG_MORE) entry->id |= MULTI_EXTENT_ID;

        while(record_flags(d->volume, r) & FLAG_MORE)
        {
            if((status = next_record(d, &r, &position)) != FS_OK) return status == FS_END ? FS_CORRUPT : status;

            entry->size += record_size(d->volume, r);
        }

        if(shown) return FS_OK;
    }
}

static void iso_dir_close(fs_dir *d)
{
    fs_alias_list_free(&d->aliases, &d->volume->common.device);
    release(d->volume, d->block);
    release(d->volume, d);
}

/** Reads the extents of a multi-extent file again from its records in the parent directory. */
static fs_status gather_extents(fs_file *f, const fs_entry *entry)
{
    fs_dir d = {
        f->volume, (uint32_t)entry->parent, UINT32_MAX, (uint32_t)entry->position, f->block, UINT32_MAX, {NULL, 0, 0}
    };
    uint32_t       capacity = 0;
    uint64_t       total    = 0;
    const uint8_t *r;
    uint32_t       position;
    fs_status      status;

    f->count = 0;

    do
    {
        if((status = next_record(&d, &r, &position)) != FS_OK) return status == FS_END ? FS_CORRUPT : status;

        if(f->count == capacity)
        {
            capacity     = capacity ? capacity * 2 : 8;
            extent *more = capacity <= EXTENTS_MAX ? allocate(f->volume, capacity * sizeof(extent)) : NULL;

            if(!more) return capacity <= EXTENTS_MAX ? FS_NO_MEMORY : FS_CORRUPT;

            if(f->count) base_memcpy(more, f->extents, f->count * sizeof(extent));
            if(f->extents != &f->single) release(f->volume, f->extents);

            f->extents = more;
        }

        f->extents[f->count].block = record_extent(f->volume, r) + r[1];
        f->extents[f->count].size  = record_size(f->volume, r);
        total += f->extents[f->count++].size;
    } while(record_flags(f->volume, r) & FLAG_MORE);

    f->cached = UINT32_MAX;

    return total == f->size ? FS_OK : FS_CORRUPT;
}

static void iso_file_close(fs_file *f);

static fs_status iso_file_open(fs_volume *volume, const fs_entry *entry, fs_file **file)
{
    iso_volume *v = (iso_volume *)volume;

    if(entry->attributes & FS_ATTR_DIRECTORY) return FS_IS_DIRECTORY;

    // A CD-DA file's sectors are audio, which a CD-ROM drive's 2048-byte reads cannot give.
    if(entry->id & AUDIO_ID) return FS_UNSUPPORTED;

    fs_file *f = allocate(v, sizeof(*f));

    if(!f) return FS_NO_MEMORY;

    f->volume       = v;
    f->single.block = (uint32_t)entry->id;  // Without the flags above bit 31.
    f->single.size  = (uint32_t)entry->size;
    f->extents      = &f->single;
    f->count        = 1;
    f->size         = entry->size;
    f->cached       = UINT32_MAX;
    f->block        = allocate(v, BLOCK_SIZE);

    if(!f->block)
    {
        release(v, f);
        return FS_NO_MEMORY;
    }

    fs_status status = entry->id & MULTI_EXTENT_ID ? gather_extents(f, entry) : FS_OK;

    if(status != FS_OK)
    {
        iso_file_close(f);
        return status;
    }

    *file = f;

    return FS_OK;
}

static fs_status iso_file_read(fs_file *f, uint64_t offset, void *buffer, size_t length, size_t *done)
{
    uint8_t *out = buffer;

    *done = 0;

    if(offset >= f->size) return FS_OK;

    if(length > f->size - offset) length = (size_t)(f->size - offset);

    while(length)
    {
        // The extent holding the offset.
        uint64_t start = 0;
        uint32_t i     = 0;

        while(i + 1 < f->count && offset >= start + f->extents[i].size) start += f->extents[i++].size;

        uint64_t inside = offset - start;
        uint32_t block  = f->extents[i].block + (uint32_t)(inside / BLOCK_SIZE);
        uint32_t within = (uint32_t)(inside % BLOCK_SIZE);
        size_t   chunk  = length;

        if(inside < f->extents[i].size && chunk > f->extents[i].size - inside)
            chunk = (size_t)(f->extents[i].size - inside);

        // Whole blocks go straight to the caller.
        if(!within && chunk >= BLOCK_SIZE)
        {
            uint32_t count = (uint32_t)(chunk / BLOCK_SIZE);

            if(count > 64) count = 64;

            if(!read_blocks(f->volume, block, count, out)) return FS_IO_ERROR;

            out += (size_t)count * BLOCK_SIZE;
            offset += (uint64_t)count * BLOCK_SIZE;
            length -= (size_t)count * BLOCK_SIZE;
            *done += (size_t)count * BLOCK_SIZE;
            continue;
        }

        fs_status status = cache_block(f->volume, f->block, &f->cached, block);

        if(status != FS_OK) return status;

        size_t part = BLOCK_SIZE - within;

        if(part > chunk) part = chunk;

        base_memcpy(out, f->block + within, part);
        out += part;
        offset += part;
        length -= part;
        *done += part;
    }

    return FS_OK;
}

static void iso_file_close(fs_file *f)
{
    if(f->extents != &f->single) release(f->volume, f->extents);

    release(f->volume, f->block);
    release(f->volume, f);
}

static fs_status iso_info(fs_volume *volume, fs_volume_info *info)
{
    iso_volume *v = (iso_volume *)volume;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type,
                 v->format == FORMAT_HIGH_SIERRA ? "High Sierra"
                 : v->format == FORMAT_CDI       ? "CD-i"
                                                 : "ISO9660",
                 sizeof(info->type));
    if(v->label_length)
        bytes_to_text(v, v->label_bytes, v->label_length, info->label, sizeof(info->label));
    else
        base_strlcpy(info->label, v->label, sizeof(info->label));

    info->serial       = v->serial;
    info->cluster_size = BLOCK_SIZE;
    info->clusters     = v->blocks;

    return FS_OK;
}

/**
 * The serial number DOS and Windows show for a CD: the four bytes are sums of every fourth byte of the volume
 * descriptor, highest byte first.
 */
static uint32_t descriptor_serial(const uint8_t *descriptor)
{
    uint8_t sum[4] = {0, 0, 0, 0};

    for(uint32_t i = 0; i < BLOCK_SIZE; i++) sum[i % 4] = (uint8_t)(sum[i % 4] + descriptor[i]);

    return (uint32_t)sum[0] << 24 | (uint32_t)sum[1] << 16 | (uint32_t)sum[2] << 8 | sum[3];
}

/** True for a supplementary volume descriptor of Joliet: UCS-2 level 1, 2 or 3. */
static bool is_joliet(const uint8_t *descriptor)
{
    return descriptor[0] == 2 && descriptor[88] == 0x25 && descriptor[89] == 0x2F &&
           (descriptor[90] == 0x40 || descriptor[90] == 0x43 || descriptor[90] == 0x45);
}

/** Keeps a label of 32 bytes without its trailing spaces: in the code page, or, on CD-i, ISO 8859-1. */
static void keep_label(iso_volume *v, const uint8_t *label)
{
    size_t length = 32;

    while(length && (label[length - 1] == ' ' || label[length - 1] == 0)) length--;

    if(v->format == FORMAT_CDI)
    {
        latin1_to_text(label, length, v->label, sizeof(v->label));
        v->label_length = 0;
        return;
    }

    base_memcpy(v->label_bytes, label, length);
    v->label_length = (uint8_t)length;
    v->label[0]     = '\0';
}

/** Takes what the volume needs from the primary or the Joliet volume descriptor. */
static bool use_descriptor(iso_volume *v, const uint8_t *pvd)
{
    const uint8_t *root = pvd + 156;

    if((pvd[128] | pvd[129] << 8) != BLOCK_SIZE) return false;

    if(root[0] < RECORD_MIN || !(root[25] & FLAG_DIRECTORY)) return false;

    v->format      = FORMAT_ISO9660;
    v->blocks      = get32(pvd + 80);
    v->root_extent = get32(root + 2) + root[1];
    v->root_size   = get32(root + 10);
    v->serial      = descriptor_serial(pvd);

    v->joliet = pvd[0] == 2;

    if(v->joliet)
    {
        uint16_t units[16];
        size_t   count = 0;

        for(size_t i = 0; i < 16; i++) units[count++] = (uint16_t)(pvd[40 + 2 * i] << 8 | pvd[41 + 2 * i]);

        while(count && (units[count - 1] == ' ' || units[count - 1] == 0)) count--;

        if(nls_utf16_to_utf8(units, count, v->label, sizeof(v->label)) == (size_t)-1) v->label[0] = '\0';

        v->label_length = 0;
    }
    else
        keep_label(v, pvd + 40);

    return v->root_extent < v->blocks || !v->blocks;
}

/**
 * Whether a directory starting at @p extent, after @p xattr blocks of extended attributes, is one: its first record is
 * its "." record, which names the same extent. Gives the directory's size from it.
 */
static bool directory_at(iso_volume *v, uint8_t *block, uint32_t extent, uint32_t xattr, uint32_t *size)
{
    if((v->blocks && extent + xattr >= v->blocks) || !read_blocks(v, extent + xattr, 1, block)) return false;

    const uint8_t *r = block;

    if(r[0] < RECORD_MIN || r[32] != 1 || r[33] != 0 || record_extent(v, r) != extent) return false;

    *size = record_size(v, r);

    return *size != 0;
}

/**
 * The root directory as the first entry of a big-endian path table of @p size bytes at block @p table: High Sierra's
 * entries start with the extent, ISO9660's and CD-i's with the name's length. The root's entry has a one-byte name,
 * 0, and is its own parent, 1.
 */
static bool path_table_root(iso_volume *v, uint8_t *block, uint32_t table, uint32_t size)
{
    if(size < 9 || (v->blocks && table >= v->blocks) || !read_blocks(v, table, 1, block)) return false;

    bool     high_sierra = v->format == FORMAT_HIGH_SIERRA;
    uint32_t extent      = high_sierra ? get32_be(block) : get32_be(block + 2);
    uint32_t xattr       = high_sierra ? block[4] : block[1];
    uint32_t name_length = high_sierra ? block[5] : block[0];

    if(name_length != 1 || get16_be(block + 6) != 1 || block[8] != 0) return false;

    if(!directory_at(v, block, extent, xattr, &v->root_size)) return false;

    v->root_extent = extent + xattr;

    return true;
}

/**
 * Takes what the volume needs from High Sierra's standard file structure volume descriptor: its fields are ISO9660's
 * eight bytes further on, after the descriptor's own block number, and its root directory record has the flags at 24.
 * A root record that does not lead to the root directory gives way to the path table's.
 */
static bool use_high_sierra(iso_volume *v, const uint8_t *hsvd, uint8_t *block)
{
    const uint8_t *root = hsvd + 180;

    if((hsvd[136] | hsvd[137] << 8) != BLOCK_SIZE) return false;

    if(root[0] < RECORD_MIN || !(root[24] & FLAG_DIRECTORY)) return false;

    v->format      = FORMAT_HIGH_SIERRA;
    v->blocks      = get32(hsvd + 88);
    v->root_extent = get32(root + 2) + root[1];
    v->root_size   = get32(root + 10);
    v->serial      = descriptor_serial(hsvd);
    v->joliet      = false;
    keep_label(v, hsvd + 48);

    uint32_t table      = get32_be(hsvd + 164);  // The mandatory big-endian path table.
    uint32_t table_size = get32(hsvd + 140);
    uint32_t size;

    if(directory_at(v, block, get32(root + 2), root[1], &size)) return true;

    return path_table_root(v, block, table, table_size);
}

/**
 * Takes what the volume needs from CD-i's file structure volume descriptor, big endian, which names no root directory:
 * the first entry of its path table is it.
 */
static bool use_cdi(iso_volume *v, const uint8_t *fsvd, uint8_t *block)
{
    if(get16_be(fsvd + 130) != BLOCK_SIZE) return false;

    v->format = FORMAT_CDI;
    v->blocks = get32_be(fsvd + 84);
    v->serial = descriptor_serial(fsvd);
    v->joliet = false;
    keep_label(v, fsvd + 40);

    return path_table_root(v, block, get32_be(fsvd + 148), get32_be(fsvd + 136));
}

/** Looks for Rock Ridge in the System Use field of the root directory's "." record. */
static bool detect_rock_ridge(iso_volume *v, uint8_t *block)
{
    rock_ridge rr;

    if(!read_blocks(v, v->root_extent, 1, block) || block[0] < RECORD_MIN) return false;

    if(read_rock_ridge(v, block, 0, &rr) != FS_OK || !rr.sharing || !rr.extensions) return false;

    v->rock_ridge = true;
    v->susp_skip  = rr.sharing_skip;

    return true;
}

static fs_status iso_mount(const fs_device *device, fs_volume **volume)
{
    if(!device->sector_size || device->sector_size > BLOCK_SIZE || BLOCK_SIZE % device->sector_size) return FS_NOT_FS;

    iso_volume *v = device->allocate(sizeof(*v));

    if(!v) return FS_NO_MEMORY;

    base_memset(v, 0, sizeof(*v));
    v->common.driver = &fs_iso9660_driver;
    v->common.device = *device;

    // Short names are read in code page 437 when the device gives none.
    if(!v->common.device.codepage) v->common.device.codepage = nls_codepage_find(437);

    v->device_per_block = BLOCK_SIZE / device->sector_size;

    uint8_t *block = allocate(v, BLOCK_SIZE);

    if(!block)
    {
        release(v, v);
        return FS_NO_MEMORY;
    }

    /*
     * The volume descriptor set starts at block 16 and ends with a terminator. Joliet names win over the primary ones.
     * ISO9660's primary descriptor wins over High Sierra's and CD-i's, which a disc of two kinds may also have.
     */
    fs_status  status = FS_NOT_FS, other_status = FS_NOT_FS;
    iso_volume primary, other;
    uint8_t   *scratch = allocate(v, BLOCK_SIZE);

    if(!scratch)
    {
        release(v, block);
        release(v, v);
        return FS_NO_MEMORY;
    }

    for(uint32_t at = 16; at < 16 + 64; at++)
    {
        if(!read_blocks(v, at, 1, block))
        {
            status = at == 16 ? FS_NOT_FS : FS_IO_ERROR;
            break;
        }

        if(!base_memcmp(block + 9, "CDROM", 5) && block[14] == 1)
        {
            if(block[8] == 255) break;

            if(block[8] == 1 && other_status == FS_NOT_FS)
            {
                iso_volume found = *v;

                other_status = use_high_sierra(&found, block, scratch) ? FS_OK : FS_CORRUPT;
                other        = found;
            }

            continue;
        }

        if(!base_memcmp(block + 1, "CD-I ", 5) && block[6] == 1)
        {
            if(block[0] == 255) break;

            if(block[0] == 1 && other_status == FS_NOT_FS)
            {
                iso_volume found = *v;

                other_status = use_cdi(&found, block, scratch) ? FS_OK : FS_CORRUPT;
                other        = found;
            }

            continue;
        }

        if(base_memcmp(block + 1, "CD001", 5) || block[6] != 1 || block[0] == 255) break;

        if(block[0] == 1 && status == FS_NOT_FS)
        {
            status  = use_descriptor(v, block) ? FS_OK : FS_CORRUPT;
            primary = *v;
        }

        if(status == FS_OK && !v->joliet && is_joliet(block) && !use_descriptor(v, block)) *v = primary;
    }

    release(v, scratch);

    if(status == FS_NOT_FS && other_status != FS_NOT_FS)
    {
        *v     = other;
        status = other_status;
    }
    // Rock Ridge names, in the primary tree, win over Joliet ones: they are longer and keep their case.
    else if(status == FS_OK)
    {
        iso_volume chosen = *v;

        *v = primary;

        if(!detect_rock_ridge(v, block)) *v = chosen;
    }

    release(v, block);

    if(status != FS_OK)
    {
        release(v, v);
        return status;
    }

    *volume = &v->common;

    return FS_OK;
}

static void iso_unmount(fs_volume *volume)
{
    iso_volume *v = (iso_volume *)volume;

    release(v, v);
}

const fs_driver fs_iso9660_driver = {
    .name       = "ISO9660",
    .mount      = iso_mount,
    .unmount    = iso_unmount,
    .info       = iso_info,
    .root       = iso_root,
    .dir_open   = iso_dir_open,
    .dir_read   = iso_dir_read,
    .dir_close  = iso_dir_close,
    .file_open  = iso_file_open,
    .file_read  = iso_file_read,
    .file_close = iso_file_close,
};