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
 * @file udf.c
 * @brief The UDF reader: mounting, names, entries, directories and files over libudfread's layers.
 *
 * libudfread's layers, with DOS64's patches, read the descriptors, map the partitions and read file entries and
 * directories; this file gives them blocks from the device's sectors, finds the logical block size, and turns what
 * they read into entries: UTF-8 names and MS-DOS names from OSTA CS0, MS-DOS attributes, and times.
 */

#include "udf.h"

#include <string.h>

#include "ecma167.h"
#include "udf_fs.h"
#include "udf_volume.h"
#include "udfenv.h"

struct udfr_volume
{
    struct udf_fs       fs;
    udfread_block_input input;  // Its blocks, from the device's sectors.
    udf_log             log;
    udfr_device         device;
    uint32_t            sectors_per_block;
    uint32_t            blocks;  // 0 when not known.
    uint16_t            revision;
    uint32_t            serial;
    struct long_ad      root;
    char                label[UDFR_NAME_MAX];
};

struct udfr_dir
{
    udfr_volume           *volume;
    struct udf_dir_entries entries;
    uint32_t               next;
};

struct udfr_file
{
    udfr_volume       *volume;
    struct file_entry *fe;
    uint8_t           *block;  // One block, for reads that do not cover whole blocks.
};

// The volume of a block input.
static udfr_volume *volume_of(udfread_block_input *input)
{ return (udfr_volume *)((char *)input - offsetof(udfr_volume, input)); }

static int input_read(udfread_block_input *input, uint32_t lba, void *buf, uint32_t nblocks, int flags)
{
    (void)flags;
    udfr_volume *volume = volume_of(input);

    if(!nblocks) return 0;
    if(volume->blocks && ((uint64_t)lba + nblocks > volume->blocks))
    {
        if(lba >= volume->blocks) return 0;
        nblocks = volume->blocks - lba;
    }

    uint64_t sector = (uint64_t)lba * volume->sectors_per_block;
    uint32_t count  = nblocks * volume->sectors_per_block;
    return volume->device.read(volume->device.context, sector, count, buf) ? (int)nblocks : 0;
}

static uint32_t input_size(udfread_block_input *input) { return volume_of(input)->blocks; }

/** Whether block @p lba holds an Anchor Volume Descriptor Pointer recorded for that block. */
static bool is_anchor(udfr_volume *volume, uint32_t lba, uint8_t *buffer)
{
    if(input_read(&volume->input, lba, buffer, 1, 0) != 1) return false;
    if(decode_descriptor_tag(buffer, volume->fs.ecma.block_size) != ECMA_AnchorVolumeDescriptorPointer) return false;
    return (uint32_t)(buffer[12] | buffer[13] << 8 | buffer[14] << 16 | (uint32_t)buffer[15] << 24) == lba;
}

/**
 * Finds the logical block size: the one of 512 to 4096 bytes, a multiple of the sector size, at which an anchor is
 * found in block 256, the last block or 256 blocks before it (UDF 2.60 2.2.3), its own address in its tag.
 */
static udfr_status find_block_size(udfr_volume *volume)
{
    static const uint32_t sizes[] = {512, 1024, 2048, 4096};
    uint8_t              *buffer  = udf_env_allocate(4096);

    if(!buffer) return UDFR_NO_MEMORY;

    for(int pass = 0; pass < 2; pass++)
        for(size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
        {
            // The sector size first, as UDF records on most media.
            uint32_t size = sizes[i];
            if((pass == 0) != (size == volume->device.sector_size) || size < volume->device.sector_size ||
               size % volume->device.sector_size)
                continue;

            volume->fs.ecma.block_size = size;
            volume->sectors_per_block  = size / volume->device.sector_size;
            volume->blocks             = volume->device.sectors / volume->sectors_per_block > UINT32_MAX
                                             ? UINT32_MAX
                                             : (uint32_t)(volume->device.sectors / volume->sectors_per_block);

            bool found = is_anchor(volume, 256, buffer);
            if(!found && volume->blocks > 257)
                found =
                    is_anchor(volume, volume->blocks - 1, buffer) || is_anchor(volume, volume->blocks - 257, buffer);
            if(found)
            {
                udf_env_free(buffer);
                return UDFR_OK;
            }
        }

    udf_env_free(buffer);
    return UDFR_NOT_UDF;
}

// Names.

/** The UTF-16 units of a File Identifier in OSTA CS0 (UDF 2.60 2.1.1): 8 or 16 bits each, big-endian. */
static size_t cs0_units(const uint8_t *cs0, size_t length, uint16_t *units)
{
    size_t count = 0;

    if(length < 1) return 0;
    if(cs0[0] == 8)
        for(size_t i = 1; i < length; i++) units[count++] = cs0[i];
    else if(cs0[0] == 16)
        for(size_t i = 1; i + 1 < length; i += 2) units[count++] = (uint16_t)(cs0[i] << 8 | cs0[i + 1]);
    return count;
}

/** UTF-16 units as UTF-8 in @p out of @p size bytes; a lone surrogate or a NUL becomes U+FFFD. */
static void units_utf8(const uint16_t *units, size_t count, char *out, size_t size)
{
    size_t at = 0;

    for(size_t i = 0; i < count; i++)
    {
        uint32_t c = units[i];

        if(c >= 0xd800 && c <= 0xdbff && i + 1 < count && units[i + 1] >= 0xdc00 && units[i + 1] <= 0xdfff)
            c = 0x10000 + ((c - 0xd800) << 10) + (units[++i] - 0xdc00);
        else if((c >= 0xd800 && c <= 0xdfff) || c == 0)
            c = 0xfffd;

        char   bytes[4];
        size_t n;
        if(c < 0x80)
        {
            bytes[0] = (char)c;
            n        = 1;
        }
        else if(c < 0x800)
        {
            bytes[0] = (char)(0xc0 | c >> 6);
            bytes[1] = (char)(0x80 | (c & 0x3f));
            n        = 2;
        }
        else if(c < 0x10000)
        {
            bytes[0] = (char)(0xe0 | c >> 12);
            bytes[1] = (char)(0x80 | (c >> 6 & 0x3f));
            bytes[2] = (char)(0x80 | (c & 0x3f));
            n        = 3;
        }
        else
        {
            bytes[0] = (char)(0xf0 | c >> 18);
            bytes[1] = (char)(0x80 | (c >> 12 & 0x3f));
            bytes[2] = (char)(0x80 | (c >> 6 & 0x3f));
            bytes[3] = (char)(0x80 | (c & 0x3f));
            n        = 4;
        }

        if(at + n >= size) break;
        memcpy(out + at, bytes, n);
        at += n;
    }
    out[at] = 0;
}

/** @p length bytes of UTF-8 as UTF-16 units, at most @p max; 0 for text that is not UTF-8 or does not fit. */
static size_t utf8_units(const char *text, size_t length, uint16_t *units, size_t max)
{
    const uint8_t *p     = (const uint8_t *)text;
    const uint8_t *end   = p + length;
    size_t         count = 0;

    while(p < end)
    {
        uint32_t c;
        int      more;

        if(*p < 0x80)
        {
            c    = *p;
            more = 0;
        }
        else if((*p & 0xe0) == 0xc0)
        {
            c    = *p & 0x1f;
            more = 1;
        }
        else if((*p & 0xf0) == 0xe0)
        {
            c    = *p & 0x0f;
            more = 2;
        }
        else if((*p & 0xf8) == 0xf0)
        {
            c    = *p & 0x07;
            more = 3;
        }
        else
            return 0;
        p++;
        while(more--)
        {
            if(p >= end || (*p & 0xc0) != 0x80) return 0;
            c = c << 6 | (*p++ & 0x3f);
        }

        if(c >= 0x10000)
        {
            if(count + 2 > max) return 0;
            units[count++] = (uint16_t)(0xd800 + ((c - 0x10000) >> 10));
            units[count++] = (uint16_t)(0xdc00 + ((c - 0x10000) & 0x3ff));
        }
        else
        {
            if(count + 1 > max) return 0;
            units[count++] = (uint16_t)c;
        }
    }
    return count;
}

/** A UTF-16 unit in upper case, for ASCII and Latin-1. */
static uint16_t fold(uint16_t c)
{
    if((c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7)) return (uint16_t)(c - 0x20);
    return c;
}

/** CRC-ITU-T (UDF 2.60 6.5) of UTF-16 units, each taken most significant byte first. */
static uint16_t units_crc(const uint16_t *units, size_t count)
{
    uint16_t crc = 0;

    for(size_t i = 0; i < count; i++)
        for(int half = 0; half < 2; half++)
        {
            crc ^= (uint16_t)((half ? units[i] & 0xff : units[i] >> 8) << 8);
            for(int bit = 0; bit < 8; bit++) crc = (uint16_t)(crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1);
        }
    return crc;
}

/** Whether MS-DOS can show @p c in a name: printable ASCII but for the characters names may not hold. */
static bool dos_legal(uint16_t c)
{
    static const char illegal[] = "\\/:*?\"<>|;^,&+=[]";

    if(c < 0x20 || c > 0x7e) return false;
    for(size_t i = 0; i < sizeof(illegal) - 1; i++)
        if(c == (uint8_t)illegal[i]) return false;
    return true;
}

static uint16_t dos_upper(uint16_t c) { return c >= 'a' && c <= 'z' ? (uint16_t)(c - 0x20) : c; }

/** Whether a name without an extension is that of an MS-DOS device. */
static bool dos_device(const char *name)
{
    static const char *const devices[] = {"CON", "PRN", "AUX", "NUL", "CLOCK$"};
    size_t                   length    = strlen(name);

    for(size_t i = 0; i < sizeof(devices) / sizeof(devices[0]); i++)
        if(length == strlen(devices[i]) && !memcmp(name, devices[i], length)) return true;
    return length == 4 && (!memcmp(name, "COM", 3) || !memcmp(name, "LPT", 3)) && name[3] >= '1' && name[3] <= '9';
}

void udfr_dos_name(const uint16_t *name, size_t length, char *dos)
{
    static const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ#_~-@";
    char              ext[4];
    size_t            ext_length = 0, name_length = length, i;
    bool              crc_needed = false;

    // The extension: what follows the last period, its first three characters.
    size_t dot = length;
    while(dot > 0 && name[dot - 1] != '.') dot--;
    if(dot > 0)
    {
        name_length = dot - 1;
        for(i = dot; i < length && ext_length < 3; i++)
        {
            uint16_t c = dos_upper(name[i]);
            if(c == ' ')
            {
                crc_needed = true;
                continue;
            }
            if(!dos_legal(c))
            {
                // A run of characters MS-DOS cannot show becomes one underscore.
                crc_needed = true;
                c          = '_';
                while(i + 1 < length && !dos_legal(name[i + 1])) i++;
            }
            ext[ext_length++] = (char)c;
        }
        if(i < length || ext_length == 0) crc_needed = true;
    }

    // The name: its first eight characters, without spaces and periods, the CRC after the fourth if it is needed.
    size_t at = 0, crc_at = 0;
    bool   overlaid = false;
    for(i = 0; i < name_length && at < 8; i++)
    {
        uint16_t c = dos_upper(name[i]);
        if(c == ' ' || c == '.')
        {
            crc_needed = true;
            continue;
        }
        if(!dos_legal(c))
        {
            crc_needed = true;
            c          = '_';
            while(i + 1 < name_length && !dos_legal(name[i + 1])) i++;
        }
        dos[at++] = (char)c;
        if(8 - at >= 4)
            crc_at = at;
        else if(!overlaid)
        {
            overlaid = true;
            crc_at   = at - 1;
        }
    }
    if(i < name_length || i == 0) crc_needed = true;

    if(!crc_needed && ext_length == 0)
    {
        dos[at]    = 0;
        crc_needed = dos_device(dos);
    }

    if(crc_needed)
    {
        uint16_t crc = units_crc(name, length);
        at           = crc_at;
        dos[at++]    = '#';
        dos[at++]    = digits[crc / (41 * 41)];
        dos[at++]    = digits[crc % (41 * 41) / 41];
        dos[at++]    = digits[crc % 41];
    }

    if(ext_length)
    {
        dos[at++] = '.';
        memcpy(dos + at, ext, ext_length);
        at += ext_length;
    }
    dos[at] = 0;
}

// Entries.

/** A timestamp of ECMA 167 1/7.3. */
static void decode_time(const uint8_t *p, udfr_time *time)
{
    uint16_t type_zone = (uint16_t)(p[0] | p[1] << 8);
    int16_t  zone      = (int16_t)(type_zone & 0xfff);

    if(zone & 0x800) zone = (int16_t)(zone - 0x1000);

    // Type 1 is a local time, with its offset when it is not -2047; 0, UTC, is taken as it is.
    time->offset     = (type_zone >> 12) == 1 ? zone : 0;
    time->year       = (uint16_t)(p[2] | p[3] << 8);
    time->month      = p[4];
    time->day        = p[5];
    time->hour       = p[6];
    time->minute     = p[7];
    time->second     = p[8];
    time->hundredths = p[9];
    if(!time->month || !time->day) memset(time, 0, sizeof(*time));
}

/** What an entry takes from its file entry. */
static void fill_from_fe(udfr_entry *entry, const struct file_entry *fe)
{
    entry->file_type = fe->file_type;
    entry->size      = fe->length;
    decode_time(fe->modification_time, &entry->modified);
    decode_time(fe->access_time, &entry->accessed);
    if(fe->extended)
        decode_time(fe->creation_time, &entry->created);
    else
        entry->created = entry->modified;

    if(fe->file_type == ECMA_FT_DIR) entry->attributes |= UDFR_ATTR_DIRECTORY;
    if(fe->icb_flags & 0x0020) entry->attributes |= UDFR_ATTR_ARCHIVE;
    if(fe->icb_flags & 0x0400) entry->attributes |= UDFR_ATTR_SYSTEM;
    // Read-only when no one may write it: the write bits of others, the group and the owner (ECMA 167 4/14.9.5).
    if(!(fe->permissions & (1u << 1 | 1u << 6 | 1u << 11))) entry->attributes |= UDFR_ATTR_READ_ONLY;
}

static uint64_t icb_id(const struct long_ad *icb) { return (uint64_t)icb->partition << 32 | icb->lba; }

static struct long_ad id_icb(const udfr_volume *volume, uint64_t id)
{
    struct long_ad icb = {0};
    icb.partition      = (uint16_t)(id >> 32);
    icb.lba            = (uint32_t)id;
    icb.length         = volume->fs.ecma.block_size;
    return icb;
}

/** An entry from the identifier @p fid of a directory: its names, and what its file entry says. */
static udfr_status make_entry(udfr_volume *volume, const struct udf_file_identifier *fid, uint32_t position,
                              udfr_entry *entry)
{
    uint16_t units[256];
    size_t   count = cs0_units(fid->filename, fid->filename_len, units);

    memset(entry, 0, sizeof(*entry));
    units_utf8(units, count, entry->name, sizeof(entry->name));
    udfr_dos_name(units, count, entry->dos_name);
    entry->id       = icb_id(&fid->icb);
    entry->position = position;
    if(fid->characteristic & CHAR_FLAG_HIDDEN) entry->attributes |= UDFR_ATTR_HIDDEN;
    if(fid->characteristic & CHAR_FLAG_DIR) entry->attributes |= UDFR_ATTR_DIRECTORY;

    struct file_entry *fe = udf_read_file_entry(&volume->fs, &fid->icb);
    if(!fe) return UDFR_CORRUPT;
    fill_from_fe(entry, fe);
    free_file_entry(&fe);
    return UDFR_OK;
}

// The volume.

/**
 * A number for the volume from its Volume Set Identifier, whose first 16 characters UDF asks to be the hexadecimal
 * digits of a unique number (UDF 2.60 2.2.2.5): its two halves exclusive-ored, or, when they are not hexadecimal
 * digits, the identifier's bytes hashed with FNV-1a.
 */
static uint32_t volume_serial(const struct primary_volume_descriptor *pvd)
{
    uint16_t units[128];
    size_t   length = pvd->volume_set_identifier[127];
    size_t   count  = cs0_units(pvd->volume_set_identifier, length < 127 ? length : 127, units);
    uint64_t number = 0;
    size_t   i      = 0;

    for(; i < 16 && i < count; i++)
    {
        uint16_t c = units[i];
        uint32_t digit;

        if(c >= '0' && c <= '9')
            digit = c - '0';
        else if((c | 0x20) >= 'a' && (c | 0x20) <= 'f')
            digit = (c | 0x20) - 'a' + 10;
        else
            break;
        number = number << 4 | digit;
    }
    if(i == 16) return (uint32_t)(number >> 32) ^ (uint32_t)number;

    uint32_t hash = 2166136261u;
    for(i = 0; i < 128; i++) hash = (hash ^ pvd->volume_set_identifier[i]) * 16777619u;
    return hash;
}

udfr_status udfr_mount(const udfr_device *device, udfr_volume **out)
{
    if(!device || !device->read || !out || !device->sector_size || device->sector_size > 4096 ||
       (device->sector_size & (device->sector_size - 1)))
        return UDFR_INVALID;

    udfr_volume                  *volume = udf_env_allocate(sizeof(*volume));
    struct volume_descriptor_set *vds    = udf_env_allocate(sizeof(*vds));
    struct file_set_descriptor    fsd;
    struct long_ad                fsd_location;
    udfr_status                   status;

    if(!volume || !vds)
    {
        udf_env_free(volume);
        udf_env_free(vds);
        return UDFR_NO_MEMORY;
    }

    volume->device     = *device;
    volume->input.read = input_read;
    volume->input.size = device->sectors ? input_size : NULL;
    if(device->log)
    {
        volume->log.level  = UDFREAD_LOG_ERROR;
        volume->log.ctx    = device->log_context;
        volume->log.logger = device->log;
        volume->fs.ecma.lc = &volume->log;
    }

    status = find_block_size(volume);
    if(status != UDFR_OK) goto fail;

    status = UDFR_NOT_UDF;
    if(udf_probe_volume(&volume->fs.ecma, &volume->input) < 0) goto fail;

    status = UDFR_CORRUPT;
    if(udf_read_vds(&volume->fs.ecma, &volume->input, UDFREAD_PARTITION_FIRST, vds) < 0) goto fail;

    status = UDFR_UNSUPPORTED;
    if(udf_validate_logical_volume(&volume->fs.ecma, &vds->lvd, &fsd_location) < 0) goto fail;
    volume->revision =
        (uint16_t)(vds->lvd.domain_id.identifier_suffix[0] | vds->lvd.domain_id.identifier_suffix[1] << 8);

    {
        uint16_t units[32];
        size_t   count = cs0_units(vds->pvd.volume_identifier, vds->pvd.volume_identifier_length, units);
        units_utf8(units, count, volume->label, sizeof(volume->label));
    }
    volume->serial = volume_serial(&vds->pvd);

    status = UDFR_CORRUPT;
    if(udf_parse_partition_maps(&volume->fs.ecma, &volume->input, vds, &volume->fs.part) < 0) goto fail;

    volume->fs.input = &volume->input;
    if(udf_load_partitions(&volume->fs) < 0 || udf_find_root_dir(&volume->fs, &fsd_location, &fsd) < 0) goto fail;
    volume->root = fsd.root_icb;

    udf_env_free(vds);
    *out = volume;
    return UDFR_OK;

fail:
    udf_free_partitions(&volume->fs.part);
    udf_env_free(vds);
    udf_env_free(volume);
    return status;
}

void udfr_unmount(udfr_volume *volume)
{
    if(!volume) return;
    udf_free_partitions(&volume->fs.part);
    udf_env_free(volume);
}

const char *udfr_label(const udfr_volume *volume) { return volume->label; }

uint16_t udfr_revision(const udfr_volume *volume) { return volume->revision; }

uint32_t udfr_block_size(const udfr_volume *volume) { return volume->fs.ecma.block_size; }

uint32_t udfr_serial(const udfr_volume *volume) { return volume->serial; }

udfr_status udfr_root(udfr_volume *volume, udfr_entry *entry)
{
    memset(entry, 0, sizeof(*entry));
    entry->id         = icb_id(&volume->root);
    entry->attributes = UDFR_ATTR_DIRECTORY;

    struct file_entry *fe = udf_read_file_entry(&volume->fs, &volume->root);
    if(!fe) return UDFR_CORRUPT;
    fill_from_fe(entry, fe);
    free_file_entry(&fe);
    return entry->file_type == ECMA_FT_DIR ? UDFR_OK : UDFR_CORRUPT;
}

/** Reads the identifiers of a directory. */
static udfr_status read_directory(udfr_volume *volume, const udfr_entry *directory, struct udf_dir_entries *entries)
{
    memset(entries, 0, sizeof(*entries));
    if(!(directory->attributes & UDFR_ATTR_DIRECTORY)) return UDFR_NOT_DIRECTORY;

    struct long_ad icb = id_icb(volume, directory->id);
    if(udf_read_dir(&volume->fs, &icb, entries) < 0)
    {
        udf_clean_dir_entries(entries);
        return UDFR_CORRUPT;
    }
    return UDFR_OK;
}

/** The entry named by @p length bytes of @p name in @p directory, as udfr_lookup() finds it. */
static udfr_status lookup(udfr_volume *volume, const udfr_entry *directory, const char *name, size_t length,
                          udfr_entry *entry)
{
    struct udf_dir_entries entries;
    udfr_status            status = read_directory(volume, directory, &entries);

    if(status != UDFR_OK) return status;

    // The names compared as UTF-16, the one wanted and each entry's, in memory of the heap, not of the stack.
    uint16_t *wanted = udf_env_allocate(2 * 256 * sizeof(uint16_t));
    if(!wanted)
    {
        udf_clean_dir_entries(&entries);
        return UDFR_NO_MEMORY;
    }
    uint16_t *units        = wanted + 256;
    size_t    wanted_count = utf8_units(name, length, wanted, 256);

    // As recorded, then ignoring case, then by MS-DOS name.
    status = UDFR_NOT_FOUND;
    for(int pass = 0; pass < 3 && status == UDFR_NOT_FOUND && wanted_count; pass++)
        for(uint32_t i = 0; i < entries.num_entries; i++)
        {
            const struct udf_file_identifier *fid   = &entries.files[i];
            size_t                            count = cs0_units(fid->filename, fid->filename_len, units);
            bool                              match;

            if(pass < 2)
            {
                match = count == wanted_count;
                for(size_t j = 0; match && j < count; j++)
                    match = pass ? fold(units[j]) == fold(wanted[j]) : units[j] == wanted[j];
            }
            else
            {
                char dos[UDFR_DOS_NAME];
                udfr_dos_name(units, count, dos);
                match = wanted_count == strlen(dos);
                for(size_t j = 0; match && j < wanted_count; j++) match = dos_upper(wanted[j]) == (uint8_t)dos[j];
            }

            if(match)
            {
                status = make_entry(volume, fid, i, entry);
                break;
            }
        }

    udf_env_free(wanted);
    udf_clean_dir_entries(&entries);
    return status;
}

udfr_status udfr_lookup(udfr_volume *volume, const udfr_entry *directory, const char *name, udfr_entry *entry)
{ return lookup(volume, directory, name, strlen(name), entry); }

udfr_status udfr_find(udfr_volume *volume, const char *path, udfr_entry *entry)
{
    udfr_status status = udfr_root(volume, entry);

    while(status == UDFR_OK && *path)
    {
        while(*path == '\\' || *path == '/') path++;
        const char *name = path;
        while(*path && *path != '\\' && *path != '/') path++;
        size_t length = (size_t)(path - name);

        if(!length || (length == 1 && name[0] == '.')) continue;
        if(!(entry->attributes & UDFR_ATTR_DIRECTORY)) return UDFR_NOT_DIRECTORY;
        status = lookup(volume, entry, name, length, entry);
    }
    return status;
}

udfr_status udfr_dir_open(udfr_volume *volume, const udfr_entry *directory, udfr_dir **out)
{
    udfr_dir *dir = udf_env_allocate(sizeof(*dir));

    if(!dir) return UDFR_NO_MEMORY;
    udfr_status status = read_directory(volume, directory, &dir->entries);
    if(status != UDFR_OK)
    {
        udf_env_free(dir);
        return status;
    }
    dir->volume = volume;
    *out        = dir;
    return UDFR_OK;
}

udfr_status udfr_dir_read(udfr_dir *dir, udfr_entry *entry)
{
    if(dir->next >= dir->entries.num_entries) return UDFR_END;
    uint32_t i = dir->next++;
    return make_entry(dir->volume, &dir->entries.files[i], i, entry);
}

void udfr_dir_seek(udfr_dir *dir, uint32_t position) { dir->next = position; }

void udfr_dir_close(udfr_dir *dir)
{
    if(!dir) return;
    udf_clean_dir_entries(&dir->entries);
    udf_env_free(dir);
}

// Files.

udfr_status udfr_open(udfr_volume *volume, const udfr_entry *entry, udfr_file **out)
{
    if(entry->attributes & UDFR_ATTR_DIRECTORY) return UDFR_IS_DIRECTORY;

    struct long_ad     icb = id_icb(volume, entry->id);
    struct file_entry *fe  = udf_read_file_entry(&volume->fs, &icb);
    if(!fe) return UDFR_CORRUPT;
    if(fe->file_type == ECMA_FT_DIR)
    {
        free_file_entry(&fe);
        return UDFR_IS_DIRECTORY;
    }
    if(fe->file_type == ECMA_FT_SYMLINK)
    {
        free_file_entry(&fe);
        return UDFR_UNSUPPORTED;
    }

    udfr_file *file = udf_env_allocate(sizeof(*file));
    if(!file || !(file->block = udf_env_allocate(volume->fs.ecma.block_size)))
    {
        udf_env_free(file);
        free_file_entry(&fe);
        return UDFR_NO_MEMORY;
    }
    file->volume = volume;
    file->fe     = fe;
    *out         = file;
    return UDFR_OK;
}

udfr_status udfr_read(udfr_file *file, uint64_t offset, void *buffer, size_t bytes, size_t *done)
{
    struct udf_fs           *fs   = &file->volume->fs;
    const struct file_entry *fe   = file->fe;
    uint32_t                 size = fs->ecma.block_size;
    uint8_t                 *out  = buffer;

    *done = 0;
    if(offset >= fe->length) return UDFR_OK;
    if(bytes > fe->length - offset) bytes = (size_t)(fe->length - offset);

    if(fe->content_inline)
    {
        // Small files are recorded in their file entry; what it does not hold reads as zeros.
        uint64_t recorded = fe->u.data.information_length;
        size_t   copy     = offset < recorded ? (size_t)(recorded - offset < bytes ? recorded - offset : bytes) : 0;
        memcpy(out, fe->u.data.content + offset, copy);
        memset(out + copy, 0, bytes - copy);
        *done = bytes;
        return UDFR_OK;
    }

    while(bytes)
    {
        uint32_t block = (uint32_t)(offset / size);
        uint32_t skip  = (uint32_t)(offset % size);

        if(skip || bytes < size)
        {
            // Part of a block, through the block buffer.
            if(udf_read_file_blocks(fs, fe, file->block, block, 1, 0) != 1) return *done ? UDFR_OK : UDFR_IO_ERROR;
            size_t copy = size - skip < bytes ? size - skip : bytes;
            memcpy(out, file->block + skip, copy);
            out += copy;
            offset += copy;
            bytes -= copy;
            *done += copy;
            continue;
        }

        // Whole blocks, straight into the caller's buffer.
        uint32_t count = bytes / size > UINT32_MAX ? UINT32_MAX : (uint32_t)(bytes / size);
        uint32_t got   = udf_read_file_blocks(fs, fe, out, block, count, 0);
        if(!got) return *done ? UDFR_OK : UDFR_IO_ERROR;
        out += (size_t)got * size;
        offset += (uint64_t)got * size;
        bytes -= (size_t)got * size;
        *done += (size_t)got * size;
    }
    return UDFR_OK;
}

void udfr_close(udfr_file *file)
{
    if(!file) return;
    free_file_entry(&file->fe);
    udf_env_free(file->block);
    udf_env_free(file);
}