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
 * @file arctest.c
 * @brief Runtime test of the SDK's libarchive: a directory archived in each format, through each compression, by name,
 * by handle and in memory, comes back with its names, data, dates and attributes; what is damaged, encrypted with
 * another password or not there is refused; and no temporary file stays.
 *
 * It works in ARCTEST.DIR, in the current directory, which it removes unless its first argument is KEEP, for another
 * program to read the archives. Prints "arctest: ok" when everything matches, else what failed; the exit code is the
 * number of failures.
 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <archive.h>
#include <archive_entry.h>
#include <dos64.h>

#define DIRECTORY "ARCTEST.DIR"
#define SIZE      (700 * 1024)
#define PASSWORD  "DOS64 rules"

/** A name longer than 8.3, with an n with tilde, of code page 437, and a euro sign, which it lacks. */
#define LONG_NAME "Un a\xC3\xB1o por 5 \xE2\x82\xAC.txt"

/** What the tests archive, below ARCTEST.DIR. */
static const struct source
{
    const char *path;
    size_t      size;
    unsigned    attributes;
} sources[] = {
    {      "SRC/DATA.BIN",  SIZE,                        DOS64_ATTR_ARCHIVE},
    {         "SRC/EMPTY",     0,                        DOS64_ATTR_ARCHIVE},
    {  "SRC/READONLY.TXT",  1000, DOS64_ATTR_ARCHIVE | DOS64_ATTR_READ_ONLY},
    {"SRC/SUB/" LONG_NAME, 12345,                        DOS64_ATTR_ARCHIVE},
};

#define SOURCES (sizeof(sources) / sizeof(sources[0]))

static const dos64_time dated = {.year = 1994, .month = 7, .day = 14, .hour = 6, .minute = 22, .second = 30};

static unsigned char data[SIZE], back[SIZE + 1], memory[4 * SIZE];
static int           failures;

static void check(int ok, const char *what, const char *name)
{
    if(ok) return;

    printf("arctest: %s failed: %s\n", name, what);
    failures++;
}

static int write_file(const char *path, const void *from, size_t size)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);
    int     ok     = handle >= 0 && (!size || dos64_write(handle, from, size) == (int64_t)size);

    if(handle >= 0) dos64_close(handle);

    return ok;
}

/** Whether the file has @p size bytes, those of the data. */
static int same_file(const char *path, size_t size)
{
    int64_t handle = dos64_open(path, DOS64_OPEN_READ, 0);
    int     ok     = handle >= 0 && dos64_read(handle, back, SIZE + 1) == (int64_t)size && !memcmp(back, data, size);

    if(handle >= 0) dos64_close(handle);

    return ok;
}

/** Removes a directory and all in it. */
static void remove_tree(const char *path)
{
    dos64_find_data found;
    char            name[1024];

    snprintf(name, sizeof(name), "%s\\*.*", path);

    for(;;)
    {
        // From the start each time, as what was found is gone.
        int64_t search = dos64_find_first(name, DOS64_ATTR_DIRECTORY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM, &found);
        int64_t more   = search;

        while(more >= 0 && (!strcmp(found.name, ".") || !strcmp(found.name, "..")))
            more = dos64_find_next(search, &found);

        if(search >= 0) dos64_find_close(search);

        if(more < 0) break;

        char inside[1024];

        snprintf(inside, sizeof(inside), "%s\\%s", path, found.name);

        if(found.info.attributes & DOS64_ATTR_DIRECTORY)
            remove_tree(inside);
        else
        {
            dos64_set_attributes(inside, 0);

            if(dos64_delete(inside) < 0) break;
        }
    }

    dos64_rmdir(path);
}

/** How many of libarchive's temporary files there are. */
static int temporary_files(void)
{
    const char     *directory = getenv("TEMP") ? getenv("TEMP") : getenv("TMP");
    char            pattern[512];
    dos64_find_data found;
    int             count = 0;

    snprintf(pattern, sizeof(pattern), "%s\\LA*.TMP", directory && *directory ? directory : ".");

    int64_t search = dos64_find_first(pattern, 0, &found);

    for(int64_t more = search; more >= 0; more = dos64_find_next(search, &found)) count++;

    if(search >= 0) dos64_find_close(search);

    return count;
}

/** Copies the data of the entry that was read to the one being written. */
static int copy_data(struct archive *from, struct archive *to)
{
    const void *block;
    size_t      size;
    int64_t     offset;
    int         result;

    while((result = archive_read_data_block(from, &block, &size, &offset)) == ARCHIVE_OK)
        if(archive_write_data_block(to, block, size, offset) < ARCHIVE_OK) return 0;

    return result == ARCHIVE_EOF;
}

/** Writes SRC and what is in it to an archive that is open. */
static int archive_source(struct archive *archive)
{
    struct archive       *disk  = archive_read_disk_new();
    struct archive_entry *entry = archive_entry_new();
    int                   ok    = 1, result;

    archive_read_disk_set_standard_lookup(disk);
    archive_read_disk_set_behavior(disk, ARCHIVE_READDISK_NO_TRAVERSE_MOUNTS);

    if(archive_read_disk_open(disk, "SRC") != ARCHIVE_OK) ok = 0;

    while(ok && (result = archive_read_next_header2(disk, entry)) != ARCHIVE_EOF)
    {
        static unsigned char block[10000];
        ssize_t              size;

        archive_read_disk_descend(disk);
        ok = result == ARCHIVE_OK && archive_write_header(archive, entry) == ARCHIVE_OK;

        // Formats that have no holes take no archive_write_data_block().
        while(ok && archive_entry_filetype(entry) == AE_IFREG && (size = archive_read_data(disk, block, sizeof(block))))
            ok = size > 0 && archive_write_data(archive, block, (size_t)size) == size;

        if(ok) ok = archive_write_finish_entry(archive) == ARCHIVE_OK;

        archive_entry_clear(entry);
    }

    if(!ok)
        printf("arctest: %s; %s\n", archive_error_string(archive) ? archive_error_string(archive) : "",
               archive_error_string(disk) ? archive_error_string(disk) : "");

    archive_entry_free(entry);
    archive_read_free(disk);
    return ok;
}

static struct archive *reader(const char *password)
{
    struct archive *archive = archive_read_new();

    archive_read_support_format_all(archive);
    archive_read_support_filter_all(archive);

    if(password) archive_read_add_passphrase(archive, password);

    return archive;
}

/** Extracts an archive that is open below OUT, and compares it with SRC. */
static void check_extracted(struct archive *archive, const char *name, int attributes)
{
    struct archive       *disk = archive_write_disk_new();
    struct archive_entry *entry;
    int                   result, ok = 1, files = 0;

    archive_write_disk_set_options(disk, ARCHIVE_EXTRACT_TIME | ARCHIVE_EXTRACT_PERM | ARCHIVE_EXTRACT_FFLAGS |
                                             ARCHIVE_EXTRACT_SECURE_NODOTDOT);

    while(ok && (result = archive_read_next_header(archive, &entry)) != ARCHIVE_EOF)
    {
        char path[512];

        if(result != ARCHIVE_OK || !archive_entry_pathname(entry))
        {
            ok = 0;
            break;
        }

        // An ISO 9660 file system has its root too.
        snprintf(path, sizeof(path), "OUT/%s", archive_entry_pathname(entry));
        files += archive_entry_filetype(entry) == AE_IFREG;
        archive_entry_copy_pathname(entry, path);
        ok = archive_write_header(disk, entry) == ARCHIVE_OK && copy_data(archive, disk) &&
             archive_write_finish_entry(disk) == ARCHIVE_OK;
    }

    if(!ok)
        printf("arctest: %s; %s\n", archive_error_string(archive) ? archive_error_string(archive) : "",
               archive_error_string(disk) ? archive_error_string(disk) : "");

    check(ok, "extracting it", name);
    check(archive_write_free(disk) == ARCHIVE_OK, "closing the disk", name);
    check(files == (int)SOURCES, "how many files it has", name);

    for(size_t i = 0; i < SOURCES; i++)
    {
        dos64_file_info info = {0};
        char            path[512];

        snprintf(path, sizeof(path), "OUT/%s", sources[i].path);
        check(same_file(path, sources[i].size), sources[i].path, name);

        if(dos64_get_info(path, &info) < 0) continue;

        check(info.modified.year == dated.year && info.modified.month == dated.month &&
                  info.modified.day == dated.day && info.modified.hour == dated.hour &&
                  info.modified.minute == dated.minute && info.modified.second == dated.second,
              "a file's date", name);

        if(attributes)
            check(!((info.attributes ^ sources[i].attributes) & DOS64_ATTR_READ_ONLY), "a file's attributes", name);
    }

    remove_tree("OUT");
}

/** Archives SRC in a file, by its name, and extracts it. */
static void round_trip(const char *name, int format, int filter, const char *options, const char *password)
{
    struct archive *archive = archive_write_new();
    int             ok      = archive_write_set_format(archive, format) == ARCHIVE_OK &&
                              archive_write_add_filter(archive, filter) == ARCHIVE_OK;

    if(options) ok = ok && archive_write_set_options(archive, options) == ARCHIVE_OK;

    if(password) ok = ok && archive_write_set_passphrase(archive, password) == ARCHIVE_OK;

    ok = ok && archive_write_open_filename(archive, name) == ARCHIVE_OK && archive_source(archive) &&
         archive_write_close(archive) == ARCHIVE_OK;

    if(!ok) printf("arctest: %s\n", archive_error_string(archive) ? archive_error_string(archive) : "");

    check(ok, "writing it", name);
    archive_write_free(archive);
    check(!temporary_files(), "its temporary files", name);

    if(password)
    {
        struct archive_entry *entry;

        archive = reader("another password");
        ok      = archive_read_open_filename(archive, name, 10240) == ARCHIVE_OK;

        while(ok && archive_read_next_header(archive, &entry) == ARCHIVE_OK)
            if(archive_entry_size(entry) == SIZE) check(archive_read_data(archive, back, SIZE) < 0, "a password", name);

        archive_read_free(archive);
    }

    archive = reader(password);
    ok      = archive_read_open_filename(archive, name, 10240) == ARCHIVE_OK;
    check(ok, "opening it", name);

    if(ok) check_extracted(archive, name, 1);

    archive_read_free(archive);
}

/** The first archive, read and written by handle, as a FILE, from memory, in parts and with wide names. */
static void check_ways(void)
{
    struct archive       *archive = archive_write_new();
    struct archive_entry *entry;
    int64_t               handle = dos64_open("HANDLE.TAR", DOS64_OPEN_WRITE | DOS64_OPEN_CREATE, 0);
    size_t                used   = 0;

    archive_write_set_format_pax_restricted(archive);
    check(archive_write_open_fd(archive, (int)handle) == ARCHIVE_OK && archive_source(archive) &&
              archive_write_close(archive) == ARCHIVE_OK,
          "writing to a handle", "HANDLE.TAR");
    archive_write_free(archive);
    check(dos64_close(handle) >= 0, "the handle, which stays open", "HANDLE.TAR");

    handle  = dos64_open("HANDLE.TAR", DOS64_OPEN_READ, 0);
    archive = reader(NULL);
    check(archive_read_open_fd(archive, (int)handle, 10240) == ARCHIVE_OK, "reading from a handle", "HANDLE.TAR");
    check_extracted(archive, "HANDLE.TAR", 1);
    archive_read_free(archive);
    check(dos64_close(handle) >= 0, "the handle, which stays open", "HANDLE.TAR");

    // The headers alone, which skips the data, from a FILE and then by name.
    for(int by_name = 0; by_name < 2; by_name++)
    {
        FILE *file  = by_name ? NULL : fopen("HANDLE.TAR", "rb");
        int   files = 0;

        archive = reader(NULL);
        check((by_name ? archive_read_open_filename_w(archive, L"HANDLE.TAR", 512)
                       : archive_read_open_FILE(archive, file)) == ARCHIVE_OK,
              by_name ? "opening it by a wide name" : "opening a FILE", "HANDLE.TAR");

        while(archive_read_next_header(archive, &entry) == ARCHIVE_OK) files++;

        check(files == (int)SOURCES + 2, "listing it", "HANDLE.TAR");
        archive_read_free(archive);

        if(file) fclose(file);
    }

    // In two files, as one.
    dos64_file_info info = {0};

    dos64_get_info("HANDLE.TAR", &info);

    size_t size = (size_t)info.size;

    handle = dos64_open("HANDLE.TAR", DOS64_OPEN_READ, 0);
    check(size <= sizeof(memory) && dos64_read(handle, memory, size) == (int64_t)size &&
              write_file("PART.1", memory, 100000) && write_file("PART.2", memory + 100000, size - 100000),
          "splitting it", "HANDLE.TAR");
    dos64_close(handle);

    const char *parts[] = {"PART.1", "PART.2", NULL};

    archive = reader(NULL);
    check(archive_read_open_filenames(archive, parts, 10240) == ARCHIVE_OK, "opening it", "PART.1 and PART.2");
    check_extracted(archive, "PART.1 and PART.2", 1);
    archive_read_free(archive);

    archive = archive_write_new();
    archive_write_set_format_zip(archive);
    check(archive_write_open_memory(archive, memory, sizeof(memory), &used) == ARCHIVE_OK && archive_source(archive) &&
              archive_write_close(archive) == ARCHIVE_OK,
          "writing it", "a ZIP archive in memory");
    archive_write_free(archive);
    archive = reader(NULL);
    check(archive_read_open_memory(archive, memory, used) == ARCHIVE_OK, "opening it", "a ZIP archive in memory");
    check_extracted(archive, "a ZIP archive in memory", 1);
    archive_read_free(archive);
}

/** A file with a hole, whose data is written to a handle, not at its start. */
static void check_hole(void)
{
    struct archive       *archive = archive_write_new();
    struct archive_entry *entry   = archive_entry_new();

    archive_write_set_format_pax(archive);
    archive_entry_set_pathname(entry, "HOLE");
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_perm(entry, 0644);
    archive_entry_set_size(entry, 300000);
    archive_entry_sparse_add_entry(entry, 0, 1000);
    archive_entry_sparse_add_entry(entry, 200000, 1000);

    memset(memory, 0, 300000);
    memcpy(memory, data, 1000);
    memcpy(memory + 200000, data, 1000);
    check(archive_write_open_filename_w(archive, L"HOLE.TAR") == ARCHIVE_OK &&
              archive_write_header(archive, entry) == ARCHIVE_OK && archive_write_data(archive, memory, 300000) >= 0 &&
              archive_write_close(archive) == ARCHIVE_OK,
          "writing it", "HOLE.TAR");
    archive_write_free(archive);
    archive_entry_free(entry);

    int64_t handle = dos64_open("HOLE", DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, 0);

    dos64_write(handle, "start", 5);
    archive = reader(NULL);
    check(archive_read_open_filename(archive, "HOLE.TAR", 10240) == ARCHIVE_OK &&
              archive_read_next_header(archive, &entry) == ARCHIVE_OK &&
              archive_read_data_into_fd(archive, (int)handle) == ARCHIVE_OK,
          "its data to a handle", "HOLE.TAR");
    archive_read_free(archive);
    check(dos64_seek(handle, 0, DOS64_SEEK_SET) == 0 && dos64_read(handle, back, SIZE) == 300005 &&
              !memcmp(back, "start", 5) && !memcmp(back + 5, memory, 300000),
          "the zeros of its hole", "HOLE.TAR");
    dos64_close(handle);
}

/** Dates that archives have in UTC: in the hour that summer time skipped in Europe in 2026, and after 2038. */
static void check_dates(void)
{
    static const struct
    {
        const char *name;
        int         format;
    } formats[] = {
        {"ISO 9660", ARCHIVE_FORMAT_ISO9660},
        {    "WARC",    ARCHIVE_FORMAT_WARC},
        {     "xar",     ARCHIVE_FORMAT_XAR},
    };

    static const time_t dates[] = {1774751400, 2225859720};

    for(size_t i = 0; i < sizeof(formats) / sizeof(formats[0]); i++)
        for(size_t j = 0; j < sizeof(dates) / sizeof(dates[0]); j++)
        {
            struct archive       *archive = archive_write_new();
            struct archive_entry *entry   = archive_entry_new();
            size_t                used    = 0;
            int                   found   = 0;

            archive_write_set_format(archive, formats[i].format);
            archive_entry_set_pathname(entry, "DATED");
            archive_entry_set_filetype(entry, AE_IFREG);
            archive_entry_set_perm(entry, 0644);
            archive_entry_set_size(entry, 10);
            archive_entry_set_mtime(entry, dates[j], 0);
            check(archive_write_open_memory(archive, memory, sizeof(memory), &used) == ARCHIVE_OK &&
                      archive_write_header(archive, entry) == ARCHIVE_OK &&
                      archive_write_data(archive, data, 10) == 10 && archive_write_close(archive) == ARCHIVE_OK,
                  "writing a date", formats[i].name);
            archive_write_free(archive);
            archive_entry_free(entry);

            archive = reader(NULL);
            archive_read_open_memory(archive, memory, used);

            while(archive_read_next_header(archive, &entry) == ARCHIVE_OK)
            {
                if(!archive_entry_pathname(entry) || strcmp(archive_entry_pathname(entry), "DATED")) continue;

                found = 1;
                check(archive_entry_mtime(entry) == dates[j], j ? "a date after 2038" : "a date in the hour skipped",
                      formats[i].name);
            }

            check(found, "reading a date", formats[i].name);
            archive_read_free(archive);
        }
}

/** An mtree specification names files, whose data is on the disk. */
static void check_mtree(void)
{
    struct archive       *archive = reader(NULL);
    struct archive_entry *entry;
    int                   files = 0;

    // The SHA-256 that mbedTLS computed when SRC was written is in the text, with the names.
    check(archive_read_set_option(archive, "mtree", "checkfs", "1") == ARCHIVE_OK &&
              archive_read_open_filename(archive, "SRC.MTR", 10240) == ARCHIVE_OK,
          "opening it", "SRC.MTR");

    while(archive_read_next_header(archive, &entry) == ARCHIVE_OK)
    {
        if(archive_entry_filetype(entry) != AE_IFREG) continue;

        const unsigned char *digest = archive_entry_digest(entry, ARCHIVE_ENTRY_DIGEST_SHA256);
        int64_t              size   = archive_entry_size(entry);
        int                  some   = 0;

        for(int i = 0; digest && i < 32; i++) some |= digest[i];

        files++;
        check(some, "a SHA-256", "SRC.MTR");
        check(size <= SIZE && archive_read_data(archive, back, SIZE) == size && !memcmp(back, data, (size_t)size),
              "a file's data", "SRC.MTR");
    }

    check(files == (int)SOURCES, "how many files it has", "SRC.MTR");
    archive_read_free(archive);

    static const char missing[] = "#mtree\nSRC/NOTHERE type=file optional\nSRC/DATA.BIN type=dir\n";

    write_file("BAD.MTR", missing, sizeof(missing) - 1);
    archive = reader(NULL);
    archive_read_set_option(archive, "mtree", "checkfs", "1");
    check(archive_read_open_filename(archive, "BAD.MTR", 10240) == ARCHIVE_OK &&
              archive_read_next_header(archive, &entry) == ARCHIVE_WARN,
          "a file for a directory", "BAD.MTR");
    archive_read_free(archive);
}

/** Only what is newer than a file. */
static void check_match(void)
{
    struct archive       *match = archive_match_new(), *disk = archive_read_disk_new();
    struct archive_entry *entry = archive_entry_new();
    dos64_time            later = dated;

    write_file("SRC/NEWER", data, 10);
    write_file("OLDER", data, 10);
    dos64_set_times("OLDER", NULL, &dated, NULL);
    later.day++;
    dos64_set_times("SRC/NEWER", NULL, &later, NULL);
    check(archive_match_include_file_time(match, ARCHIVE_MATCH_MTIME | ARCHIVE_MATCH_NEWER, "OLDER") == ARCHIVE_OK &&
              archive_read_disk_set_matching(disk, match, NULL, NULL) == ARCHIVE_OK &&
              archive_read_disk_open(disk, "SRC/*") == ARCHIVE_OK,
          "asking for it", "archive_match");

    int names = 0, newer = 0;

    while(archive_read_next_header2(disk, entry) == ARCHIVE_OK)
    {
        if(archive_entry_filetype(entry) == AE_IFREG)
        {
            names++;
            newer += !strcmp(archive_entry_pathname(entry), "SRC/NEWER");
        }
    }

    check(names == 1 && newer == 1, "a file newer than another", "archive_match");
    check(archive_match_include_file_time(match, ARCHIVE_MATCH_MTIME | ARCHIVE_MATCH_NEWER, "NOTHERE") ==
              ARCHIVE_FAILED,
          "a file that is not there", "archive_match");
    archive_entry_free(entry);
    archive_read_free(disk);
    archive_match_free(match);
    dos64_delete("SRC/NEWER");
}

/** Names and links that XML must escape, and one that it cannot hold, in a xar archive. */
static void check_xar(void)
{
    static const char *const names[] = {"A&B<C>\"D\".TXT", "it's ]]> 100%\tr\xC3\xA9sum\xC3\xA9\n", "\xE2\x82\xAC",
                                        "ab", "\xD0\x96"};
    static const char        user[]  = "R&D <dos64>\t\"\xE2\x82\xAC\"";
    struct archive          *archive = archive_write_new();
    struct archive_entry    *entry   = archive_entry_new();
    size_t                   used    = 0;
    int                      ok      = archive_write_set_format_xar(archive) == ARCHIVE_OK &&
                                       archive_write_open_memory(archive, memory, sizeof(memory), &used) == ARCHIVE_OK;

    for(size_t i = 0; ok && i < sizeof(names) / sizeof(names[0]); i++)
    {
        archive_entry_clear(entry);
        archive_entry_set_pathname(entry, names[i]);
        archive_entry_set_filetype(entry, i ? AE_IFREG : AE_IFLNK);
        archive_entry_set_perm(entry, 0644);
        archive_entry_set_uname(entry, user);

        if(i)
            archive_entry_set_size(entry, (int64_t)i);
        else
            archive_entry_set_symlink(entry, names[1]);

        ok = archive_write_header(archive, entry) == ARCHIVE_OK &&
             (!i || archive_write_data(archive, data, i) == (ssize_t)i);
    }

    ok = ok && archive_write_close(archive) == ARCHIVE_OK;

    if(!ok) printf("arctest: %s\n", archive_error_string(archive) ? archive_error_string(archive) : "");

    check(ok, "writing names", "xar");
    archive_write_free(archive);

    unsigned found = 0;

    archive = reader(NULL);
    archive_read_open_memory(archive, memory, used);

    struct archive_entry *read;

    while(archive_read_next_header(archive, &read) == ARCHIVE_OK)
        for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        {
            if(!archive_entry_pathname(read) || strcmp(archive_entry_pathname(read), names[i])) continue;

            found |= 1U << i;
            check(archive_entry_uname(read) && !strcmp(archive_entry_uname(read), user), "a user's name", "xar");

            if(!i)
                check(archive_entry_symlink(read) && !strcmp(archive_entry_symlink(read), names[1]), "a link", "xar");
        }

    check(found == 31, "reading names", "xar");
    archive_read_free(archive);

    // A table of contents of many blocks, so that names, sizes and dates are where one ends.
    enum
    {
        MANY = 3000
    };

    int next = 0;

    archive = archive_write_new();
    archive_write_set_format_xar(archive);
    ok = archive_write_open_memory(archive, memory, sizeof(memory), &used) == ARCHIVE_OK;

    for(int i = 0; ok && i < MANY; i++)
    {
        char name[64];

        snprintf(name, sizeof(name), "NUMBER %d & \xC3\xB1.TXT", i);
        archive_entry_clear(entry);
        archive_entry_set_pathname(entry, name);
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        archive_entry_set_size(entry, 100 + i % 100);
        archive_entry_set_mtime(entry, 1000000000 + i * 86399, 0);
        ok = archive_write_header(archive, entry) == ARCHIVE_OK &&
             archive_write_data(archive, data + i, (size_t)(100 + i % 100)) == 100 + i % 100;
    }

    check(ok && archive_write_close(archive) == ARCHIVE_OK, "writing many files", "xar");
    archive_write_free(archive);
    archive = reader(NULL);
    ok      = archive_read_open_memory(archive, memory, used) == ARCHIVE_OK;

    while(ok && archive_read_next_header(archive, &read) == ARCHIVE_OK)
    {
        char name[64];
        int  size = 100 + next % 100;

        snprintf(name, sizeof(name), "NUMBER %d & \xC3\xB1.TXT", next);
        ok = archive_entry_pathname(read) && !strcmp(archive_entry_pathname(read), name) &&
             archive_entry_size(read) == size && archive_entry_mtime(read) == 1000000000 + next * 86399 &&
             archive_read_data(archive, back, SIZE) == size && !memcmp(back, data + next, (size_t)size);
        next++;
    }

    if(!ok || next != MANY)
        printf("arctest: file %d: %s\n", next, archive_error_string(archive) ? archive_error_string(archive) : "");

    check(ok && next == MANY, "reading many files", "xar");
    archive_read_free(archive);

    // XML has no way to hold this one.
    archive = archive_write_new();
    archive_write_set_format_xar(archive);
    archive_write_open_memory(archive, memory, sizeof(memory), &used);
    archive_entry_clear(entry);
    archive_entry_set_pathname(entry, "BELL\a");
    archive_entry_set_filetype(entry, AE_IFREG);
    archive_entry_set_size(entry, 0);
    archive_write_header(archive, entry);
    check(archive_write_close(archive) == ARCHIVE_FATAL && archive_error_string(archive), "refusing a name", "xar");
    archive_write_free(archive);
    archive_entry_free(entry);
}

static void check_errors(void)
{
    struct archive       *archive = reader(NULL);
    struct archive_entry *entry;
    dos64_file_info       info = {0};
    int                   result;

    check(archive_read_open_filename(archive, "NOTHERE", 10240) == ARCHIVE_FATAL && archive_errno(archive) == ENOENT,
          "a file that is not there", "errors");
    archive_read_free(archive);

    // Half of a compressed archive.
    int64_t handle = dos64_open("SRC.TGZ", DOS64_OPEN_READ, 0);

    dos64_get_info("SRC.TGZ", &info);
    dos64_read(handle, memory, (size_t)info.size);
    dos64_close(handle);
    archive = reader(NULL);
    result  = archive_read_open_memory(archive, memory, (size_t)info.size / 2);

    while(result == ARCHIVE_OK && (result = archive_read_next_header(archive, &entry)) == ARCHIVE_OK)
        result = archive_read_data_skip(archive);

    check(result < ARCHIVE_WARN, "half an archive", "errors");
    archive_read_free(archive);

    // Out of the directory it is extracted in.
    archive = archive_write_disk_new();
    entry   = archive_entry_new();
    archive_write_disk_set_options(archive, ARCHIVE_EXTRACT_SECURE_NODOTDOT);
    archive_entry_set_pathname(entry, "OUT/../../ESCAPED");
    archive_entry_set_filetype(entry, AE_IFREG);
    check(archive_write_header(archive, entry) < ARCHIVE_WARN, "a name with two dots", "errors");
    archive_entry_free(entry);
    archive_write_free(archive);

    // DOS64 cannot filter through a program, and says so.
    archive = archive_write_new();
    check(archive_write_add_filter_program(archive, "SORT") < ARCHIVE_WARN && archive_error_string(archive),
          "a program as a filter", "errors");
    archive_write_free(archive);
}

int main(int argc, char **argv)
{
    int keep = argc > 1 && !strcmp(argv[1], "KEEP");

    remove_tree(DIRECTORY);
    check(dos64_mkdir(DIRECTORY) >= 0 && dos64_chdir(DIRECTORY) >= 0 && dos64_mkdir("SRC") >= 0 &&
              dos64_mkdir("SRC\\SUB") >= 0,
          "making it", DIRECTORY);

    // Half of it compresses, and some is zeros, whose blocks zisofs leaves out.
    uint32_t seed = 1;

    for(size_t i = 0; i < SIZE; i++)
    {
        seed    = seed * 1103515245 + 12345;
        data[i] = i & 4096 ? (unsigned char)(seed >> 16) : (unsigned char)(i / 64);

        if(i >= 200000 && i < 350000) data[i] = 0;
    }

    for(size_t i = 0; i < SOURCES; i++)
        check(write_file(sources[i].path, data, sources[i].size) &&
                  dos64_set_times(sources[i].path, NULL, &dated, NULL) >= 0 &&
                  dos64_set_attributes(sources[i].path, sources[i].attributes) >= 0,
              "making it", sources[i].path);

    round_trip("SRC.TGZ", ARCHIVE_FORMAT_TAR_PAX_RESTRICTED, ARCHIVE_FILTER_GZIP, NULL, NULL);
    round_trip("SRC.TBZ", ARCHIVE_FORMAT_TAR_GNUTAR, ARCHIVE_FILTER_BZIP2, NULL, NULL);
    round_trip("SRC.TXZ", ARCHIVE_FORMAT_TAR_USTAR, ARCHIVE_FILTER_XZ, NULL, NULL);
    round_trip("SRC.TL4", ARCHIVE_FORMAT_TAR_PAX_INTERCHANGE, ARCHIVE_FILTER_LZ4, NULL, NULL);
    round_trip("SRC.TZS", ARCHIVE_FORMAT_TAR_PAX_RESTRICTED, ARCHIVE_FILTER_ZSTD, NULL, NULL);
    round_trip("SRC.TLZ", ARCHIVE_FORMAT_TAR_PAX_RESTRICTED, ARCHIVE_FILTER_LZIP, NULL, NULL);
    round_trip("SRC.TZ", ARCHIVE_FORMAT_TAR_PAX_RESTRICTED, ARCHIVE_FILTER_COMPRESS, NULL, NULL);
    round_trip("SRC.CPZ", ARCHIVE_FORMAT_CPIO_SVR4_NOCRC, ARCHIVE_FILTER_LZMA, NULL, NULL);
    round_trip("SRC.ZIP", ARCHIVE_FORMAT_ZIP, ARCHIVE_FILTER_NONE, NULL, NULL);
    round_trip("AES.ZIP", ARCHIVE_FORMAT_ZIP, ARCHIVE_FILTER_NONE, "zip:encryption=aes256", PASSWORD);
    round_trip("OLD.ZIP", ARCHIVE_FORMAT_ZIP, ARCHIVE_FILTER_NONE, "zip:encryption=zipcrypt", PASSWORD);
    round_trip("LZMA2.7Z", ARCHIVE_FORMAT_7ZIP, ARCHIVE_FILTER_NONE, "7zip:compression=lzma2", NULL);
    round_trip("BZIP2.7Z", ARCHIVE_FORMAT_7ZIP, ARCHIVE_FILTER_NONE, "7zip:compression=bzip2", NULL);
    // Not the "useful" permissions of a CD-ROM, which make every file read-only.
    round_trip("SRC.ISO", ARCHIVE_FORMAT_ISO9660, ARCHIVE_FILTER_NONE, "iso9660:rockridge=strict", NULL);
    round_trip("ZISOFS.ISO", ARCHIVE_FORMAT_ISO9660, ARCHIVE_FILTER_NONE, "iso9660:rockridge=strict,zisofs=direct",
               NULL);

    round_trip("SRC.XAR", ARCHIVE_FORMAT_XAR, ARCHIVE_FILTER_NONE, NULL, NULL);
    round_trip("BZIP2.XAR", ARCHIVE_FORMAT_XAR, ARCHIVE_FILTER_NONE, "xar:compression=bzip2,checksum=md5", NULL);
    round_trip("XZ.XAR", ARCHIVE_FORMAT_XAR, ARCHIVE_FILTER_NONE, "xar:compression=xz,toc-checksum=sha256", NULL);
    round_trip("LZMA.XAR", ARCHIVE_FORMAT_XAR, ARCHIVE_FILTER_NONE, "xar:compression=lzma,checksum=sha512", NULL);
    round_trip("STORED.XAR", ARCHIVE_FORMAT_XAR, ARCHIVE_FILTER_NONE, "xar:!compression,!checksum,!toc-checksum", NULL);

    struct archive *archive = archive_write_new();

    check(archive_write_set_format_mtree(archive) == ARCHIVE_OK &&
              archive_write_set_options(archive, "mtree:sha256") == ARCHIVE_OK &&
              archive_write_open_filename(archive, "SRC.MTR") == ARCHIVE_OK && archive_source(archive) &&
              archive_write_close(archive) == ARCHIVE_OK,
          "writing it", "SRC.MTR");
    archive_write_free(archive);

    check_ways();
    check_hole();
    check_dates();
    check_mtree();
    check_match();
    check_xar();
    check_errors();

    dos64_chdir("..");

    if(!keep) remove_tree(DIRECTORY);

    if(!failures) puts("arctest: ok");

    return failures;
}