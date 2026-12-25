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
 * @file afpcall_scenarios.h
 * @brief The sessions of the AFP calls' tests, as they were recorded against real servers: the program that recorded
 * them ran these functions on a connection to the server, and the tests run them again on the recorded bytes,
 * checking that every request goes out as it went then and that every reply is read as the server meant it.
 *
 * Each scenario starts after the logon and ends before FPLogout. Its checks go to a Checker, gtest's in the tests.
 */

#ifndef DOS64_TESTS_AFP_AFPCALL_SCENARIOS_H
#define DOS64_TESTS_AFP_AFPCALL_SCENARIOS_H

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "afpcall.h"
#include "afpname.h"
#include "afpproto.h"

/** Where a scenario's checks go. */
struct Checker
{
    virtual ~Checker()                                                = default;
    virtual void Check(bool ok, const char *what, const char *detail) = 0;
};

#define SCENARIO_CHECK(checker, condition, detail) (checker).Check((condition), #condition, (detail))

namespace scenario
{
/** The session buffer of every recorded session: small, so that reads, writes and listings take several requests. */
constexpr size_t BUFFER_SIZE = 4096;

/** content.py's date of every file of the Netatalk volume, 2026-12-24 12:00:00 UTC, in AFP's seconds from 2000. */
constexpr int32_t CONTENT_TIME = 851428800;

/** A name as the server spells it. */
inline std::string Wire(const afp_client *client, const char *utf8)
{
    char   out[AFP_NAME_MAX + 1];
    size_t length = 0;

    if(afp_name_from_utf8(client, utf8, strlen(utf8), out, sizeof(out), &length) != AFP_NO_ERR) return "(bad name)";
    return std::string(out, length);
}

/** The UTF-8 of a name as the server spelled it. */
inline std::string Utf8(const afp_client *client, const char *name, size_t length)
{
    char out[1024];

    if(afp_name_to_utf8(client, name, length, out, sizeof(out)) != AFP_NO_ERR) return "(bad name)";
    return out;
}

/** A directory's whole listing, in pages of at most @p page entries: the entries, by their UTF-8 names. */
struct Listing
{
    const afp_client      *client;
    std::vector<afp_entry> entries;
    std::set<std::string>  names;

    static bool Take(void *context, const afp_entry *entry)
    {
        auto *self = static_cast<Listing *>(context);

        self->entries.push_back(*entry);
        self->names.insert(Utf8(self->client, entry->name, entry->name_length));
        return true;
    }

    const afp_entry *Find(const std::string &name) const
    {
        for(const afp_entry &entry : entries)
            if(Utf8(client, entry.name, entry.name_length) == name) return &entry;
        return nullptr;
    }
};

inline int32_t ListAll(afp_client *client, uint16_t volume, uint32_t dir, uint16_t page, bool privileges,
                       Listing &listing, int *requests)
{
    uint32_t start = 1;

    listing.client = client;
    *requests      = 0;
    for(;;)
    {
        uint16_t got    = 0;
        int32_t  result = afp_enumerate(client, volume, dir, start, page, afp_file_bitmap(client, privileges),
                                        afp_dir_bitmap(client, privileges), Listing::Take, &listing, &got);

        (*requests)++;
        if(result == AFP_OBJECT_NOT_FOUND) return AFP_NO_ERR;
        if(result != AFP_NO_ERR) return result;
        start += got;
    }
}

/** Opens the volume named @p name of FPGetSrvrParms' list. */
inline int32_t OpenNamed(afp_client *client, Checker &c, const char *name, afp_volume *volume)
{
    int32_t         time = 0;
    afp_volume_name volumes[8];
    size_t          count = 0;

    SCENARIO_CHECK(c, afp_get_srvr_parms(client, &time, volumes, 8, &count) == AFP_NO_ERR, name);
    for(size_t i = 0; i < count && i < 8; i++)
        if(Utf8(client, volumes[i].name, volumes[i].length) == name)
            return afp_open_vol(client, &volumes[i], afp_volume_bitmap(client), nullptr, 0, volume);
    return AFP_OBJECT_NOT_FOUND;
}

/**
 * Netatalk on AFP 3 (3.3 and 3.0), the volume "Netatalk" of tests/lemu/m31-afp's serve.sh: the server's volumes and
 * clock, the volume's parameters, listings, a file's parameters by a decomposed name, a directory and a file created
 * and written, read, locked, truncated in place with its Finder information kept, set, renamed, moved and deleted.
 */
inline void NetatalkAfp3(afp_client *client, Checker &c)
{
    int32_t         time = 0;
    afp_volume_name volumes[8];
    size_t          count = 0;

    SCENARIO_CHECK(c, afp_get_srvr_parms(client, &time, volumes, 8, &count) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, count == 3, "Secret, Mac and Netatalk");

    const afp_volume_name *named = nullptr;

    for(size_t i = 0; i < count && i < 8; i++)
        if(Utf8(client, volumes[i].name, volumes[i].length) == "Netatalk") named = &volumes[i];
    SCENARIO_CHECK(c, named && named->flags == 0, "no password");
    SCENARIO_CHECK(c, time > CONTENT_TIME, "the server's clock, from 2000");
    if(!named) return;

    afp_volume volume;

    SCENARIO_CHECK(c, afp_open_vol(client, named, afp_volume_bitmap(client), nullptr, 0, &volume) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, volume.signature == AFP_VOL_FIXED_DIRID, "");
    SCENARIO_CHECK(c, (volume.attributes & AFP_VOL_SUPPORTS_UNIX_PRIVS) != 0, "");
    SCENARIO_CHECK(c, (volume.attributes & AFP_VOL_SUPPORTS_UTF8_NAMES) != 0, "");
    SCENARIO_CHECK(c, (volume.attributes & AFP_VOL_READ_ONLY) == 0, "");
    SCENARIO_CHECK(c, std::string(volume.name) == "Netatalk", volume.name);

    afp_volume parms;

    SCENARIO_CHECK(c, afp_get_vol_parms(client, volume.id, afp_volume_bitmap(client), &parms) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, parms.id == volume.id, "");
    SCENARIO_CHECK(c, parms.bytes_total > 0 && parms.bytes_free <= parms.bytes_total, "64-bit free space");

    bool    privileges = true;
    Listing root;
    int     requests = 0;

    SCENARIO_CHECK(c, ListAll(client, volume.id, AFP_ROOT_DIR_ID, 100, privileges, root, &requests) == AFP_NO_ERR, "");
    for(const char *name :
        {"Long file name.txt", "Sub Dir", "A name longer than thirty-one characters.txt", "Deep", "large.bin", "Many",
         "Caf\xC3\xA9 cr\xC3\xA8me.txt", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E.txt",
         "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9.txt", "Case", "empty.txt", "Empty dir"})
        SCENARIO_CHECK(c, root.names.count(name) == 1, name);

    const afp_entry *file = root.Find("Long file name.txt");

    SCENARIO_CHECK(c, file && !file->directory && file->data_length == 20, "Hello from Netatalk");
    SCENARIO_CHECK(c, file && file->modified == CONTENT_TIME, "dates count from 2000");
    SCENARIO_CHECK(c, file && file->parent_id == AFP_ROOT_DIR_ID, "");
    SCENARIO_CHECK(c, file && (file->unix_mode & 0777) == 0666, "FPUnixPrivs");

    // A name sent decomposed, as Apple's clients send it, finds the file; its name comes back decomposed.
    afp_entry   entry;
    std::string cafe = Wire(client, "Caf\xC3\xA9 cr\xC3\xA8me.txt");

    SCENARIO_CHECK(c, cafe == "Cafe\xCC\x81 cre\xCC\x80me.txt", "decomposed");
    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, AFP_ROOT_DIR_ID, cafe.data(), cafe.size(),
                                          afp_file_bitmap(client, privileges), afp_dir_bitmap(client, privileges),
                                          &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, entry.data_length == 16 && std::string(entry.name) == cafe, "Un cafe creme");

    std::string sub = Wire(client, "Sub Dir");

    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, AFP_ROOT_DIR_ID, sub.data(), sub.size(),
                                          afp_file_bitmap(client, privileges), afp_dir_bitmap(client, privileges),
                                          &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, entry.directory && entry.parent_id == AFP_ROOT_DIR_ID, "Sub Dir");

    Listing inner;

    SCENARIO_CHECK(c, ListAll(client, volume.id, entry.node_id, 100, privileges, inner, &requests) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, inner.names.size() == 1 && inner.names.count("inner.txt") == 1, "by directory ID");

    // Reading at an offset, in two requests: large.bin's bytes 1,000,000 on are SHA-256 of the 4-byte 31250.
    std::string large = Wire(client, "large.bin");
    uint16_t    fork  = 0;

    SCENARIO_CHECK(c,
                   afp_open_fork(client, volume.id, AFP_ROOT_DIR_ID, large.data(), large.size(), AFP_ACCESS_READ, 0,
                                 &fork, nullptr) == AFP_NO_ERR,
                   "");

    std::vector<uint8_t> data(4200);
    size_t               got = 0;

    SCENARIO_CHECK(c, afp_read(client, fork, 1000000, data.data(), data.size(), &got) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, got == 4200, "two requests of the buffer");

    const uint8_t digest[16] = {0x9C, 0x04, 0x68, 0xA1, 0xB2, 0x7C, 0xF0, 0x4D,
                                0x68, 0x42, 0xA2, 0x99, 0x4F, 0x14, 0x92, 0xC1};

    SCENARIO_CHECK(c, memcmp(data.data(), digest, 16) == 0, "large.bin's bytes");
    SCENARIO_CHECK(c, afp_read(client, fork, 2999000, data.data(), data.size(), &got) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, got == 1000, "a read past the end is cut short");
    SCENARIO_CHECK(c, afp_close_fork(client, fork) == AFP_NO_ERR, "");

    // A directory and a file in it, by its ID.
    std::string made = Wire(client, "Cr\xC3\xA9\xC3\xA9");
    uint32_t    dir  = 0;

    SCENARIO_CHECK(c, afp_create_dir(client, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size(), &dir) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, dir > AFP_ROOT_DIR_ID, "");

    std::string name = Wire(client, "Fichier.txt");

    SCENARIO_CHECK(c, afp_create_file(client, volume.id, dir, name.data(), name.size(), false) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_create_file(client, volume.id, dir, name.data(), name.size(), false) == AFP_OBJECT_EXISTS,
                   "a soft create of an existing file");

    // Its Finder information, as a Macintosh would leave it.
    afp_entry set = {};

    memcpy(set.finder_info, "TEXTttxt", 8);
    SCENARIO_CHECK(c,
                   afp_set_parms(client, AFP_SET_FILE_PARMS, volume.id, dir, name.data(), name.size(),
                                 AFP_FD_FINDER_INFO, &set) == AFP_NO_ERR,
                   "");

    uint16_t other = 0;

    SCENARIO_CHECK(c,
                   afp_open_fork(client, volume.id, dir, name.data(), name.size(),
                                 AFP_ACCESS_READ | AFP_ACCESS_WRITE | AFP_ACCESS_DENY_WRITE,
                                 afp_file_bitmap(client, privileges), &fork, &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, entry.data_length == 0 && entry.parent_id == dir, "");
    SCENARIO_CHECK(c,
                   afp_open_fork(client, volume.id, dir, name.data(), name.size(), AFP_ACCESS_WRITE, 0, &other,
                                 nullptr) == AFP_DENY_CONFLICT,
                   "deny write");

    std::vector<uint8_t> pattern(4200);

    for(size_t i = 0; i < pattern.size(); i++) pattern[i] = (uint8_t)(i * 7 + i / 256);

    size_t written = 0;

    SCENARIO_CHECK(c, afp_write(client, fork, 0, pattern.data(), pattern.size(), &written) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, written == 4200, "two requests of the buffer");
    SCENARIO_CHECK(c, afp_flush_fork(client, fork) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_get_fork_parms(client, fork, AFP_FILE_EXT_DATA_FORK_LEN, &entry) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, entry.data_length == 4200, "");
    SCENARIO_CHECK(c, afp_read(client, fork, 0, data.data(), data.size(), &got) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, got == 4200 && memcmp(data.data(), pattern.data(), 4200) == 0, "read back");

    // Locks on the fork, an overlapping one refused.
    SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, false, 100, 50) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, false, 120, 10) == AFP_RANGE_OVERLAP, "");
    SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, true, 100, 50) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, true, 100, 50) == AFP_RANGE_NOT_LOCKED, "");

    // Truncated in place: the Finder information stays.
    SCENARIO_CHECK(c, afp_set_fork_length(client, fork, 5) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_get_fork_parms(client, fork, AFP_FILE_EXT_DATA_FORK_LEN, &entry) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, entry.data_length == 5, "");
    SCENARIO_CHECK(c, afp_close_fork(client, fork) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, dir, name.data(), name.size(),
                                          AFP_FD_FINDER_INFO | AFP_FILE_EXT_DATA_FORK_LEN, 0, &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, memcmp(entry.finder_info, "TEXTttxt", 8) == 0 && entry.data_length == 5, "kept");

    // Attributes and dates.
    set.attributes = AFP_ATTR_SET_CLEAR | AFP_ATTR_INVISIBLE;
    set.modified   = CONTENT_TIME + 60;
    SCENARIO_CHECK(c,
                   afp_set_parms(client, AFP_SET_FILE_DIR_PARMS, volume.id, dir, name.data(), name.size(),
                                 AFP_FD_ATTRIBUTES | AFP_FD_MOD_DATE, &set) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, dir, name.data(), name.size(),
                                          afp_file_bitmap(client, privileges), 0, &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, (entry.attributes & AFP_ATTR_INVISIBLE) && entry.modified == CONTENT_TIME + 60, "set");
    set.attributes = AFP_ATTR_INVISIBLE;
    SCENARIO_CHECK(c,
                   afp_set_parms(client, AFP_SET_FILE_PARMS, volume.id, dir, name.data(), name.size(),
                                 AFP_FD_ATTRIBUTES, &set) == AFP_NO_ERR,
                   "");
    set.modified = CONTENT_TIME + 120;
    SCENARIO_CHECK(c,
                   afp_set_parms(client, AFP_SET_DIR_PARMS, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size(),
                                 AFP_FD_MOD_DATE, &set) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size(), 0,
                                          afp_dir_bitmap(client, privileges), &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, entry.directory && entry.modified == CONTENT_TIME + 120 && entry.node_id == dir, "");
    SCENARIO_CHECK(c, Utf8(client, entry.name, entry.name_length) == "Cr\xC3\xA9\xC3\xA9", "composed");

    // Renamed, moved and renamed, deleted.
    std::string renamed = Wire(client, "Renamed.txt");
    std::string moved   = Wire(client, "Moved \xC3\xA9.txt");

    SCENARIO_CHECK(
        c, afp_rename(client, volume.id, dir, name.data(), name.size(), renamed.data(), renamed.size()) == AFP_NO_ERR,
        "");
    SCENARIO_CHECK(c,
                   afp_move_and_rename(client, volume.id, dir, renamed.data(), renamed.size(), AFP_ROOT_DIR_ID,
                                       moved.data(), moved.size()) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, AFP_ROOT_DIR_ID, moved.data(), moved.size(),
                                          AFP_FD_FINDER_INFO | AFP_FILE_EXT_DATA_FORK_LEN, 0, &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, memcmp(entry.finder_info, "TEXTttxt", 8) == 0 && entry.data_length == 5, "moved whole");
    SCENARIO_CHECK(c, afp_delete(client, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size()) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_delete(client, volume.id, AFP_ROOT_DIR_ID, moved.data(), moved.size()) == AFP_NO_ERR, "");
    SCENARIO_CHECK(
        c, afp_delete(client, volume.id, AFP_ROOT_DIR_ID, moved.data(), moved.size()) == AFP_OBJECT_NOT_FOUND, "");
    SCENARIO_CHECK(c, afp_flush(client, volume.id) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, afp_close_vol(client, volume.id) == AFP_NO_ERR, "");
}

/** Netatalk on AFP 3.0: FPEnumerateExt's listing, and a read. */
inline void NetatalkAfp30(afp_client *client, Checker &c)
{
    afp_volume volume;

    SCENARIO_CHECK(c, OpenNamed(client, c, "Netatalk", &volume) == AFP_NO_ERR, "");

    Listing inner;
    int     requests = 0;

    // Sub Dir by its name from the root.
    std::string sub = Wire(client, "Sub Dir");
    afp_entry   entry;

    SCENARIO_CHECK(c,
                   afp_get_file_dir_parms(client, volume.id, AFP_ROOT_DIR_ID, sub.data(), sub.size(), 0, AFP_FD_NODE_ID,
                                          &entry) == AFP_NO_ERR,
                   "");
    SCENARIO_CHECK(c, ListAll(client, volume.id, entry.node_id, 100, false, inner, &requests) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, inner.names.count("inner.txt") == 1 && inner.entries[0].data_length == 33, "FPEnumerateExt");

    Listing root;

    SCENARIO_CHECK(c, ListAll(client, volume.id, AFP_ROOT_DIR_ID, 5, false, root, &requests) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, root.names.count("Caf\xC3\xA9 cr\xC3\xA8me.txt") == 1 && requests > 2, "pages of five");
    SCENARIO_CHECK(c, afp_close_vol(client, volume.id) == AFP_NO_ERR, "");
}

/** A Netatalk volume with a password of its own: asked for, refused when wrong, opened when right. */
inline void NetatalkVolumePassword(afp_client *client, Checker &c)
{
    int32_t         time = 0;
    afp_volume_name volumes[8];
    size_t          count = 0;

    SCENARIO_CHECK(c, afp_get_srvr_parms(client, &time, volumes, 8, &count) == AFP_NO_ERR, "");

    const afp_volume_name *secret = nullptr;

    for(size_t i = 0; i < count && i < 8; i++)
        if(Utf8(client, volumes[i].name, volumes[i].length) == "Secret") secret = &volumes[i];
    SCENARIO_CHECK(c, secret && (secret->flags & AFP_SRVR_VOLUME_HAS_PASSWORD), "HasPassword");
    if(!secret) return;

    afp_volume volume;

    SCENARIO_CHECK(
        c, afp_open_vol(client, secret, afp_volume_bitmap(client), nullptr, 0, &volume) == AFP_E_VOLUME_PASSWORD,
        "no password");
    SCENARIO_CHECK(c,
                   afp_open_vol(client, secret, afp_volume_bitmap(client), reinterpret_cast<const uint8_t *>("Wrong"),
                                5, &volume) == AFP_E_VOLUME_PASSWORD,
                   "wrong");
    SCENARIO_CHECK(c,
                   afp_open_vol(client, secret, afp_volume_bitmap(client), reinterpret_cast<const uint8_t *>("VolPw12"),
                                7, &volume) == AFP_NO_ERR,
                   "right");
    SCENARIO_CHECK(c, afp_close_vol(client, volume.id) == AFP_NO_ERR, "");
}

/** What an AFP 2 server holds, and what a scenario does on it. */
struct Afp2Server
{
    const char               *volume;     ///< The volume opened, UTF-8.
    std::vector<const char *> names;      ///< Names its root holds, UTF-8.
    const char               *read_name;  ///< A file of the root read whole, or NULL.
    const char               *read_text;  ///< What it holds.
    const char               *new_dir;    ///< A directory made in the root, or NULL where the user may not write.
    const char               *new_name;   ///< A file made in it, written, read, locked, truncated, renamed, moved.
    const char               *renamed;
};

/**
 * An AFP 2 server: its volumes by their names in the Macintosh encoding, FPEnumerate's listing, FPRead, and where the
 * user may write a directory and a file made, written with FPWrite, locked with FPByteRangeLock, truncated, set,
 * renamed, moved and deleted, the names in the Macintosh encoding nearest the code page.
 */
inline void Afp2(afp_client *client, Checker &c, const Afp2Server &server)
{
    afp_volume volume;

    SCENARIO_CHECK(c, OpenNamed(client, c, server.volume, &volume) == AFP_NO_ERR, server.volume);

    afp_volume parms;

    SCENARIO_CHECK(c, afp_get_vol_parms(client, volume.id, afp_volume_bitmap(client), &parms) == AFP_NO_ERR, "");
    SCENARIO_CHECK(c, parms.signature == AFP_VOL_FIXED_DIRID, "fixed directory IDs");
    SCENARIO_CHECK(c, parms.bytes_total > 0 && parms.bytes_free <= parms.bytes_total, "free space");

    Listing root;
    int     requests = 0;

    SCENARIO_CHECK(c, ListAll(client, volume.id, AFP_ROOT_DIR_ID, 100, false, root, &requests) == AFP_NO_ERR, "");
    for(const char *name : server.names) SCENARIO_CHECK(c, root.names.count(name) == 1, name);

    // A file read whole with FPRead.
    uint16_t  fork = 0;
    afp_entry entry;
    char      data[512];
    size_t    got = 0;

    if(server.read_name)
    {
        std::string read = Wire(client, server.read_name);

        SCENARIO_CHECK(c,
                       afp_open_fork(client, volume.id, AFP_ROOT_DIR_ID, read.data(), read.size(), AFP_ACCESS_READ,
                                     afp_file_bitmap(client, false), &fork, &entry) == AFP_NO_ERR,
                       server.read_name);
        SCENARIO_CHECK(c, entry.data_length == strlen(server.read_text), server.read_name);
        SCENARIO_CHECK(c, afp_read(client, fork, 0, data, sizeof(data), &got) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, std::string(data, got) == server.read_text, server.read_name);
        SCENARIO_CHECK(c, afp_close_fork(client, fork) == AFP_NO_ERR, "");
    }

    // A Long Name holds 31 bytes.
    char   out[AFP_NAME_MAX + 1];
    size_t length = 0;

    SCENARIO_CHECK(c,
                   afp_name_from_utf8(client, "A name longer than thirty-one by", 32, out, sizeof(out), &length) ==
                       AFP_E_NAME_TOO_LONG,
                   "");

    if(server.new_dir)
    {
        std::string made = Wire(client, server.new_dir);
        std::string name = Wire(client, server.new_name);
        uint32_t    dir  = 0;

        SCENARIO_CHECK(c,
                       afp_create_dir(client, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size(), &dir) == AFP_NO_ERR,
                       server.new_dir);
        SCENARIO_CHECK(c, afp_create_file(client, volume.id, dir, name.data(), name.size(), false) == AFP_NO_ERR,
                       server.new_name);
        SCENARIO_CHECK(c,
                       afp_open_fork(client, volume.id, dir, name.data(), name.size(),
                                     AFP_ACCESS_READ | AFP_ACCESS_WRITE | AFP_ACCESS_DENY_WRITE, 0, &fork,
                                     nullptr) == AFP_NO_ERR,
                       "");

        char pattern[300];

        for(size_t i = 0; i < sizeof(pattern); i++) pattern[i] = (char)('A' + i % 26);

        size_t written = 0;

        SCENARIO_CHECK(c, afp_write(client, fork, 0, pattern, sizeof(pattern), &written) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, written == sizeof(pattern), "");
        SCENARIO_CHECK(c, afp_flush_fork(client, fork) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, afp_get_fork_parms(client, fork, AFP_FILE_DATA_FORK_LEN, &entry) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, entry.data_length == sizeof(pattern), "");
        SCENARIO_CHECK(c, afp_read(client, fork, 0, data, sizeof(data), &got) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, got == sizeof(pattern) && memcmp(data, pattern, got) == 0, "read back");
        SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, false, 10, 20) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, true, 10, 20) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, afp_byte_range_lock(client, fork, false, 0x80000000ull, 1) == AFP_E_OUT_OF_RANGE, "");
        SCENARIO_CHECK(c, afp_set_fork_length(client, fork, 10) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, afp_get_fork_parms(client, fork, AFP_FILE_DATA_FORK_LEN, &entry) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, entry.data_length == 10, "truncated");
        SCENARIO_CHECK(c, afp_close_fork(client, fork) == AFP_NO_ERR, "");

        afp_entry set = {};

        set.modified = CONTENT_TIME;
        SCENARIO_CHECK(c,
                       afp_set_parms(client, AFP_SET_FILE_PARMS, volume.id, dir, name.data(), name.size(),
                                     AFP_FD_MOD_DATE, &set) == AFP_NO_ERR,
                       "");
        SCENARIO_CHECK(c,
                       afp_get_file_dir_parms(client, volume.id, dir, name.data(), name.size(),
                                              afp_file_bitmap(client, false), 0, &entry) == AFP_NO_ERR,
                       "");
        SCENARIO_CHECK(c, entry.modified == CONTENT_TIME && entry.data_length == 10, "");
        SCENARIO_CHECK(c, Utf8(client, entry.name, entry.name_length) == server.new_name, server.new_name);

        std::string renamed = Wire(client, server.renamed);

        SCENARIO_CHECK(c,
                       afp_rename(client, volume.id, dir, name.data(), name.size(), renamed.data(), renamed.size()) ==
                           AFP_NO_ERR,
                       server.renamed);
        SCENARIO_CHECK(c,
                       afp_move_and_rename(client, volume.id, dir, renamed.data(), renamed.size(), AFP_ROOT_DIR_ID, "",
                                           0) == AFP_NO_ERR,
                       "");

        Listing moved;

        SCENARIO_CHECK(c, ListAll(client, volume.id, AFP_ROOT_DIR_ID, 100, false, moved, &requests) == AFP_NO_ERR, "");
        SCENARIO_CHECK(c, moved.names.count(server.renamed) == 1, server.renamed);
        SCENARIO_CHECK(c, afp_delete(client, volume.id, AFP_ROOT_DIR_ID, renamed.data(), renamed.size()) == AFP_NO_ERR,
                       "");
        SCENARIO_CHECK(c, afp_delete(client, volume.id, AFP_ROOT_DIR_ID, made.data(), made.size()) == AFP_NO_ERR, "");
    }
    SCENARIO_CHECK(c, afp_close_vol(client, volume.id) == AFP_NO_ERR, "");
}

/** Netatalk's volume on AFP 2.2, in Mac Roman: names it cannot hold, or longer than 31 bytes, come mangled. */
inline const Afp2Server NETATALK_22 = {
    "Netatalk",
    {"Long file name.txt", "Caf\xC3\xA9 cr\xC3\xA8me.txt", "Sub Dir", "A name longer than thirt#1A.txt", "Empty dir"},
    "Long file name.txt",
    "Hello from Netatalk\n",
    "Carpeta \xC3\xB1",
    "A\xC3\xB1o nuevo.txt",
    "Ping\xC3\xBC"
    "ino.txt"
};

/** Services for Macintosh's volume DOS64, on Windows 2000 Server and Windows Server 2003. */
inline const Afp2Server SFM_2000 = {
    "DOS64",
    {"Long file name.txt", "Caf\xC3\xA9 cr\xC3\xA8me.txt", "Sub Dir"},
    "Long file name.txt",
    "Hello from SFM\r\n",
    "Carpeta \xC3\xB1",
    "A\xC3\xB1o nuevo.txt",
    "Ping\xC3\xBC"
    "ino.txt"
};
inline const Afp2Server SFM_2003 = {
    "DOS64",
    {"Long file name.txt", "Caf\xC3\xA9 cr\xC3\xA8me.txt", "Sub Dir"},
    "Long file name.txt",
    "Hello from SFM 2003\r\n",
    "Carpeta \xC3\xB1",
    "A\xC3\xB1o nuevo.txt",
    "Ping\xC3\xBC"
    "ino.txt"
};
/** Mac OS 9.1's File Sharing: what each holds, "Hello from Mac OS 9.1" and a carriage return in every file. */
constexpr const char *MAC_TEXT = "Hello from Mac OS 9.1\r";

/** Spanish: the owner's whole disk, and the guest's shared folder; Mac Roman, with code page 850. */
inline const Afp2Server MAC_ES_OWNER = {
    "sin t\xC3\xADtulo",
    {"Desktop Folder", "Carpeta del Sistema", "Comprobaci\xC3\xB3n al apagar", "Noticias de \xC3\xBAltima hora"},
    nullptr,
    nullptr,
    "Carpeta \xC3\xB1",
    "Canci\xC3\xB3n.txt",
    "Ping\xC3\xBC"
    "ino.txt"
};
inline const Afp2Server MAC_ES_GUEST = {
    "macuser (carpeta compartida",
    {"A\xC3\xB1o nuevo.txt", "Caf\xC3\xA9 cr\xC3\xA8me.txt", "Long file name.txt"},
    "A\xC3\xB1o nuevo.txt",
    MAC_TEXT,
    nullptr,
    nullptr,
    nullptr
};

/** Italian: Mac Roman, with code page 850. */
inline const Afp2Server MAC_IT_OWNER = {
    "senza titolo",
    {"Desktop Folder", "Cartella Sistema", "Ultime Novit\xC3\xA0"},
    nullptr,
    nullptr,
    "Prova gi\xC3\xA0",
    "Perch\xC3\xA9.txt",
    "Cos\xC3\xAC.txt"
};
inline const Afp2Server MAC_IT_GUEST = {
    "macuser (cartella condivisa",
    {"Citt\xC3\xA0 gi\xC3\xA0 pi\xC3\xB9.txt", "Long file name.txt"},
    "Citt\xC3\xA0 gi\xC3\xA0 pi\xC3\xB9.txt",
    MAC_TEXT,
    nullptr,
    nullptr,
    nullptr
};

/** Japanese: Mac Japanese, with code page 932 and its pairs. */
constexpr const char *JA_SYSTEM_FOLDER =
    "\xE3\x82\xB7\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xA0\xE3\x83\x95\xE3\x82\xA9\xE3\x83\xAB\xE3\x83\x80";
constexpr const char *JA_ERASE_AT_START = "\xE8\xB5\xB7\xE5\x8B\x95\xE6\x99\x82\xE3\x81\xAB\xE6\xB6\x88\xE5\x8E\xBB\xE3"
                                          "\x81\x99\xE3\x82\x8B\xE9\xA0\x85\xE7\x9B\xAE";

inline const Afp2Server MAC_JA_OWNER = {
    "\xE5\x90\x8D\xE7\xA7\xB0\xE6\x9C\xAA\xE8\xA8\xAD\xE5\xAE\x9A",
    {"Desktop Folder", JA_SYSTEM_FOLDER, JA_ERASE_AT_START},
    nullptr,
    nullptr,
    "\xE3\x83\x95\xE3\x82\xA9\xE3\x83\xAB\xE3\x83\x80",
    "\xE3\x83\x86\xE3\x82\xB9\xE3\x83\x88.txt",
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\xAB\xE5\x90\x8D.txt"
};
inline const Afp2Server MAC_JA_GUEST = {
    "macuser \xE3\x81\xAE\xE5\x85\xB1\xE6\x9C\x89\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\xAB",
    {"Long file name.txt",
      "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\xAB.txt"},
    "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE3\x83\x95\xE3\x82\xA1\xE3\x82\xA4\xE3\x83\xAB.txt",
    MAC_TEXT,
    nullptr,
    nullptr,
    nullptr
};
}  // namespace scenario

#endif  // DOS64_TESTS_AFP_AFPCALL_SCENARIOS_H