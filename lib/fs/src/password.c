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
 * @file password.c
 * @brief Passwords of files and directories: DR-DOS's on FAT12 and FAT16 (D238), DOS64's on the others (D239).
 *
 * FS_PASSWORD_FILE starts with eight bytes, "DOS64PW" and 0x1A, then has a record for each protected entry of its
 * directory, little-endian: the rights word, the length of the name, the salt, the hash, and the name, UTF-8, as the
 * directory has it.
 */

#include <base/string.h>
#include <fs/password.h>

bool fs_drdos_password_field(const char *password, uint8_t field[FS_DRDOS_PASSWORD_LENGTH])
{
    bool something = false;
    int  i         = 0;

    for(; i < FS_DRDOS_PASSWORD_LENGTH && password[i]; i++)
    {
        uint8_t c = (uint8_t)password[i];

        if(c >= 'a' && c <= 'z') c = (uint8_t)(c - 'a' + 'A');
        if(c != ' ') something = true;

        field[i] = c;
    }

    for(; i < FS_DRDOS_PASSWORD_LENGTH; i++) field[i] = ' ';

    return something;
}

uint16_t fs_drdos_password_hash(const uint8_t field[FS_DRDOS_PASSWORD_LENGTH])
{
    uint8_t reversed[FS_DRDOS_PASSWORD_LENGTH];
    uint8_t sum = 0;

    for(int i = 0; i < FS_DRDOS_PASSWORD_LENGTH; i++)
    {
        reversed[FS_DRDOS_PASSWORD_LENGTH - 1 - i] = field[i];
        sum                                        = (uint8_t)(sum + field[i]);
    }

    bool blank = true;

    for(int i = 0; i < FS_DRDOS_PASSWORD_LENGTH; i++)
        if(field[i] != 0 && field[i] != ' ') blank = false;

    if(blank && sum == 0) return 0;

    uint16_t hash = 0;

    for(int w = 0; w < FS_DRDOS_PASSWORD_LENGTH / 2; w++)
    {
        uint16_t word  = (uint16_t)((reversed[2 * w] ^ sum) | (reversed[2 * w + 1] ^ sum) << 8);
        unsigned shift = 4 - (unsigned)w;

        hash ^= (uint16_t)(word << shift | word >> (16 - shift));
    }

    return hash ? hash : 1;
}

static const uint8_t magic[8] = {'D', 'O', 'S', '6', '4', 'P', 'W', 0x1A};

#define RECORD_FIXED (2 + 2 + FS_PASSWORD_SALT + FS_PASSWORD_HASH)

/** A directory's password file, in memory. */
typedef struct
{
    uint8_t *data;
    size_t   size;
    size_t   capacity;
    bool     exists;
    fs_entry entry;
} password_file;

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

bool fs_password_drdos_volume(fs_volume *volume)
{ return volume->driver->set_drdos_password && volume->driver->set_drdos_password(volume, NULL, 0, 0) == FS_OK; }

/** The root, which has no entry: the FAT driver names it "\\", the others leave it without a name. */
static bool is_root(const fs_entry *entry) { return !entry->name[0] || (entry->name[0] == '\\' && !entry->name[1]); }

bool fs_password_is_file(const char *name) { return !nls_utf8_casecmp(name, FS_PASSWORD_FILE); }

static void unload(fs_volume *volume, password_file *f)
{
    if(f->data) volume->device.free(f->data);

    f->data = NULL;
}

/** Reads @p directory's password file; an empty one when there is none. */
static fs_status load(fs_volume *volume, const fs_entry *directory, password_file *f)
{
    base_memset(f, 0, sizeof(*f));

    fs_status status = fs_lookup(volume, directory, FS_PASSWORD_FILE, &f->entry);

    if(status == FS_NOT_FOUND) return FS_OK;
    if(status != FS_OK) return status;

    f->exists = true;

    if(f->entry.size < sizeof(magic) || f->entry.size > 0x100000) return FS_CORRUPT;

    f->capacity = f->size = (size_t)f->entry.size;

    if(!(f->data = volume->device.allocate(f->capacity))) return FS_NO_MEMORY;

    fs_file *file;
    size_t   done = 0;

    if((status = volume->driver->file_open(volume, &f->entry, &file)) != FS_OK) return status;

    status = volume->driver->file_read(file, 0, f->data, f->size, &done);
    volume->driver->file_close(file);

    if(status == FS_OK && (done != f->size || base_memcmp(f->data, magic, sizeof(magic)))) status = FS_CORRUPT;

    return status;
}

/** Where @p name's record starts, or the file's size when it has none; f->size when the file is damaged too. */
static size_t find(const password_file *f, const char *name)
{
    for(size_t at = f->data ? sizeof(magic) : f->size; at + RECORD_FIXED <= f->size;)
    {
        size_t length = get16(f->data + at + 2);
        char   kept[FS_NAME_MAX];

        if(at + RECORD_FIXED + length > f->size || length >= sizeof(kept)) break;

        base_memcpy(kept, f->data + at + RECORD_FIXED, length);
        kept[length] = '\0';

        if(!nls_utf8_casecmp(kept, name)) return at;

        at += RECORD_FIXED + length;
    }

    return f->size;
}

static void drop(password_file *f, const char *name)
{
    size_t at = find(f, name);

    if(at >= f->size) return;

    size_t length = RECORD_FIXED + get16(f->data + at + 2);

    base_memmove(f->data + at, f->data + at + length, f->size - at - length);
    f->size -= length;
}

static fs_status append_with(void *(*allocate)(size_t), void (*release)(void *), password_file *f, const char *name,
                             const uint8_t *record)
{
    size_t length = base_strlen(name);
    size_t needed = (f->size ? f->size : sizeof(magic)) + RECORD_FIXED + length;

    if(length >= FS_NAME_MAX) return FS_NAME_INVALID;

    if(needed > f->capacity)
    {
        uint8_t *grown = allocate(needed);

        if(!grown) return FS_NO_MEMORY;

        if(f->size) base_memcpy(grown, f->data, f->size);

        if(f->data) release(f->data);

        f->data     = grown;
        f->capacity = needed;
    }

    if(!f->size)
    {
        base_memcpy(f->data, magic, sizeof(magic));
        f->size = sizeof(magic);
    }

    base_memcpy(f->data + f->size, record, RECORD_FIXED);
    put16(f->data + f->size + 2, (uint16_t)length);
    base_memcpy(f->data + f->size + RECORD_FIXED, name, length);
    f->size += RECORD_FIXED + length;
    return FS_OK;
}

static fs_status append(fs_volume *volume, password_file *f, const char *name, const uint8_t *record)
{ return append_with(volume->device.allocate, volume->device.free, f, name, record); }

/** Writes the file back: removed when no record is left, made hidden and system when new. */
static fs_status store(fs_volume *volume, const fs_entry *directory, password_file *f)
{
    const fs_driver *d = volume->driver;

    if(f->size <= sizeof(magic)) return f->exists ? d->remove(volume, &f->entry) : FS_OK;

    if(!d->create || !d->file_write) return FS_READ_ONLY;

    fs_status status = FS_OK;

    if(!f->exists) status = d->create(volume, directory, FS_PASSWORD_FILE, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, &f->entry);

    if(status != FS_OK) return status;

    f->exists = true;

    fs_file *file;
    size_t   done = 0;

    if((status = d->file_open(volume, &f->entry, &file)) != FS_OK) return status;

    status = d->file_truncate(file, 0);

    if(status == FS_OK) status = d->file_write(file, 0, f->data, f->size, &done);
    if(status == FS_OK && done != f->size) status = FS_NO_SPACE;

    d->file_close(file);
    return status;
}

fs_status fs_password_get(fs_volume *volume, const fs_entry *directory, const fs_entry *entry, fs_password *out)
{
    base_memset(out, 0, sizeof(*out));

    if(entry->drdos_rights)
    {
        out->rights     = entry->drdos_rights;
        out->drdos      = true;
        out->drdos_hash = entry->drdos_hash;
        return FS_OK;
    }

    // The root has no entry, and so no password.
    if(is_root(entry) || fs_password_drdos_volume(volume)) return FS_OK;

    password_file f;
    fs_status     status = load(volume, directory, &f);

    if(status == FS_OK)
    {
        size_t at = find(&f, entry->name);

        if(at < f.size)
        {
            out->rights = get16(f.data + at);
            base_memcpy(out->salt, f.data + at + 4, FS_PASSWORD_SALT);
            base_memcpy(out->hash, f.data + at + 4 + FS_PASSWORD_SALT, FS_PASSWORD_HASH);
        }
    }

    unload(volume, &f);
    return status;
}

/** The salted hash of a password field. */
static void salted(const uint8_t field[FS_DRDOS_PASSWORD_LENGTH], const uint8_t salt[FS_PASSWORD_SALT],
                   uint8_t hash[FS_PASSWORD_HASH])
{ fs_pbkdf2_sha256(field, FS_DRDOS_PASSWORD_LENGTH, salt, FS_PASSWORD_SALT, FS_PASSWORD_ITERATIONS, hash); }

bool fs_password_matches(const fs_password *kept, const char *password)
{
    uint8_t field[FS_DRDOS_PASSWORD_LENGTH];

    if(!kept->rights || !password || !fs_drdos_password_field(password, field)) return false;

    if(kept->drdos) return fs_drdos_password_hash(field) == kept->drdos_hash;

    uint8_t hash[FS_PASSWORD_HASH], differ = 0;

    salted(field, kept->salt, hash);

    for(int i = 0; i < FS_PASSWORD_HASH; i++) differ |= hash[i] ^ kept->hash[i];

    return !differ;
}

fs_status fs_password_set(fs_volume *volume, const fs_entry *directory, const fs_entry *entry, uint16_t rights,
                          const char *password, const uint8_t salt[FS_PASSWORD_SALT])
{
    uint8_t field[FS_DRDOS_PASSWORD_LENGTH];

    if(is_root(entry) || fs_password_is_file(entry->name)) return FS_NAME_INVALID;
    if(rights && !fs_drdos_password_field(password, field)) return FS_NAME_INVALID;

    if(fs_password_drdos_volume(volume))
        return volume->driver->set_drdos_password(volume, entry, rights ? fs_drdos_password_hash(field) : 0, rights);

    password_file f;
    fs_status     status = load(volume, directory, &f);

    if(status == FS_OK)
    {
        drop(&f, entry->name);

        if(rights)
        {
            uint8_t record[RECORD_FIXED];

            put16(record, rights);
            put16(record + 2, 0);
            base_memcpy(record + 4, salt, FS_PASSWORD_SALT);
            salted(field, salt, record + 4 + FS_PASSWORD_SALT);
            status = append(volume, &f, entry->name, record);
        }
    }

    if(status == FS_OK) status = store(volume, directory, &f);

    unload(volume, &f);
    return status;
}

fs_status fs_password_set_level(fs_volume *volume, const fs_entry *directory, const fs_entry *entry, uint16_t rights)
{
    if(!rights) return FS_NAME_INVALID;

    if(entry->drdos_rights) return volume->driver->set_drdos_password(volume, entry, entry->drdos_hash, rights);

    if(is_root(entry) || fs_password_drdos_volume(volume)) return FS_NOT_FOUND;

    password_file f;
    fs_status     status = load(volume, directory, &f);
    size_t        at     = status == FS_OK ? find(&f, entry->name) : f.size;

    if(status == FS_OK && at >= f.size) status = FS_NOT_FOUND;

    if(status == FS_OK)
    {
        put16(f.data + at, rights);
        status = store(volume, directory, &f);
    }

    unload(volume, &f);
    return status;
}

/** A record's bytes, from a password. */
static void record_of(const fs_password *password, uint8_t record[RECORD_FIXED])
{
    put16(record, password->rights);
    put16(record + 2, 0);
    base_memcpy(record + 4, password->salt, FS_PASSWORD_SALT);
    base_memcpy(record + 4 + FS_PASSWORD_SALT, password->hash, FS_PASSWORD_HASH);
}

fs_status fs_password_file_find(const uint8_t *data, size_t size, const char *name, fs_password *out)
{
    password_file f = {(uint8_t *)data, size, size, size != 0, {0}};

    base_memset(out, 0, sizeof(*out));

    if(!size) return FS_OK;

    if(size < sizeof(magic) || base_memcmp(data, magic, sizeof(magic))) return FS_CORRUPT;

    size_t at = find(&f, name);

    if(at < f.size)
    {
        out->rights = get16(data + at);
        base_memcpy(out->salt, data + at + 4, FS_PASSWORD_SALT);
        base_memcpy(out->hash, data + at + 4 + FS_PASSWORD_SALT, FS_PASSWORD_HASH);
    }

    return FS_OK;
}

fs_status fs_password_file_edit(const uint8_t *data, size_t size, const char *name, const char *new_name,
                                const fs_password *record, void *(*allocate)(size_t), void (*release)(void *),
                                uint8_t **out, size_t *out_size)
{
    password_file f;

    base_memset(&f, 0, sizeof(f));
    *out      = NULL;
    *out_size = 0;

    if(size && (size < sizeof(magic) || base_memcmp(data, magic, sizeof(magic)))) return FS_CORRUPT;

    if(size)
    {
        if(!(f.data = allocate(size))) return FS_NO_MEMORY;

        base_memcpy(f.data, data, size);
        f.size = f.capacity = size;
    }

    if(name) drop(&f, name);

    fs_status status = FS_OK;

    if(record && new_name)
    {
        uint8_t bytes[RECORD_FIXED];

        drop(&f, new_name);
        record_of(record, bytes);
        status = append_with(allocate, release, &f, new_name, bytes);
    }

    // Nothing but the magic left: the file goes.
    if(status != FS_OK || f.size <= sizeof(magic))
    {
        if(f.data) release(f.data);

        return status;
    }

    *out      = f.data;
    *out_size = f.size;
    return FS_OK;
}

fs_status fs_password_make(uint16_t rights, const char *password, const uint8_t salt[FS_PASSWORD_SALT],
                           fs_password *out)
{
    uint8_t field[FS_DRDOS_PASSWORD_LENGTH];

    base_memset(out, 0, sizeof(*out));

    if(!fs_drdos_password_field(password, field)) return FS_NAME_INVALID;

    out->rights = rights;
    base_memcpy(out->salt, salt, FS_PASSWORD_SALT);
    salted(field, salt, out->hash);
    return FS_OK;
}

fs_status fs_password_forget(fs_volume *volume, const fs_entry *directory, const char *name)
{ return fs_password_move(volume, directory, name, NULL, NULL); }

fs_status fs_password_move(fs_volume *volume, const fs_entry *from, const char *name, const fs_entry *to,
                           const char *new_name)
{
    if(fs_password_drdos_volume(volume) || fs_password_is_file(name)) return FS_OK;

    password_file f;
    fs_status     status = load(volume, from, &f);
    size_t        at     = status == FS_OK ? find(&f, name) : f.size;
    uint8_t       record[RECORD_FIXED];

    // Nothing to move: the file is not even written.
    if(status != FS_OK || at >= f.size)
    {
        unload(volume, &f);
        return status;
    }

    base_memcpy(record, f.data + at, RECORD_FIXED);
    drop(&f, name);

    bool same = to && from->id == to->id;

    if(same) status = append(volume, &f, new_name, record);
    if(status == FS_OK) status = store(volume, from, &f);

    unload(volume, &f);

    if(status != FS_OK || !to || same) return status;

    if((status = load(volume, to, &f)) == FS_OK)
    {
        drop(&f, new_name);
        status = append(volume, &f, new_name, record);
    }

    if(status == FS_OK) status = store(volume, to, &f);

    unload(volume, &f);
    return status;
}