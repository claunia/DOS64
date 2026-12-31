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
 * @file mkpkg.c
 * @brief Host tool that makes DOS64's packages from the staged tree (D213).
 *
 * Usage:
 *   mkpkg build --root <stage> --definitions <dir> --source-root <dir> --version <version> --output <dir>
 *               [--sources <file>] [--url <url>] [--level <1-22>] [--symbols <dir> --debug-output <dir>]
 *               [--lists <dir>] [--debug-files <dir>]
 *   mkpkg split --objcopy <llvm-objcopy> --input <file> --output <file> --symbols <dir> [--name <file name>]
 *   mkpkg index --directory <dir> [--title <text>] [--key <private key>]
 *   mkpkg key --private <file> --public <file>
 *   mkpkg sign --key <private key> <file>...
 *   mkpkg install --repository <dir> --root <dir> [package...]
 *
 * build reads every packages/NAME.INI of --definitions, gives each file of the staged tree to the package with the
 * longest path holding it, and fails when a file has none. Each package, NAME.PKG in --output, holds PACKAGE.INI, its
 * files, its components' license texts from --source-root in DOS64\LICENSES\NAME, and SOURCE.TXT there, saying where
 * the source is: --url, and the commits of the repository and its submodules that --sources lists, a line each, the
 * repository's first as "<commit> .", with "modified" on a line of its own when the tree had uncommitted changes.
 *
 * A definition without [Paths] is of files that only the build knows, as a library's of the SDK (D533): NAME.LST in
 * --lists has them, a path a line, and there must be one. Every file it lists must be staged. Without --lists, the
 * build has not made them, and those packages are not made.
 *
 * With --symbols, the symbol tree split writes, build also makes NAME-DBG.PKG in --debug-output for each package
 * whose images have their debug files there (D379): those files at their paths in \DOS64\SYMBOLS, the package
 * depending on NAME at exactly its version. The files of --debug-files' directory NAME, laid out as the drive's root,
 * go in NAME-DBG too: a library's archives with their debugging information (D533). The debug packages are a repository
 * of their own, indexed apart.
 *
 * split stages one file: a PE32+ image with DWARF sections and a CodeView entry is split by llvm-objcopy into
 * --output, without its debugging information, and its debug file in the symbol tree --symbols, at <name>\<GUID><age>\
 * <base name>.DBG, the image's other debug files there going (D379); --name is the image's file name on DOS64, the
 * output's when not given. Any other file is copied as it is.
 *
 * index writes INDEX.INI in --directory, the index of the DOS64 packages (.PKG) and FreeDOS packages (.ZIP) there,
 * and with --key INDEX.SIG, its signature by that private key in PEM, and FILE.SIG beside each package, its own;
 * without --key, the signatures there go, as they may no longer sign what is there. sign signs files on their own, as
 * a package put in a repository by hand. key makes a new ECDSA P-256 key pair in PEM, refusing to write over a private
 * key.
 *
 * install installs the packages named of the repository --repository, every one when none is, with those they need,
 * into --root, a directory taken as a drive's root, recording them in DOS64\PACKAGES as PKG does: the images are made
 * from such directories.
 *
 * Files are compressed with Zstandard at --level, 9 when not given. They are dated by SOURCE_DATE_EPOCH when it is
 * set, so that the same files give the same packages, and by their own times otherwise.
 */

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>

#include <pkg/index.h>
#include <pkg/manifest.h>
#include <pkg/zip.h>

#include "definition.h"
#include "index.h"
#include "install.h"
#include "symbols.h"

#define MAX_DEFINITIONS 256

typedef struct
{
    char  relative[PKG_PATH_MAX];  ///< With backslashes, as in the package.
    char *host;                    ///< Its path on the host.
    int   owner;
    bool  debug;  ///< Of its owner's debug package, and not staged.
} staged;

static staged   *files;
static size_t    file_count, file_capacity;
static long long epoch = -1;  ///< SOURCE_DATE_EPOCH, or -1.

static void die(const char *format, ...) __attribute__((format(printf, 1, 2), noreturn));
static void usage(void) __attribute__((noreturn));

static void die(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    fprintf(stderr, "mkpkg: ");
    vfprintf(stderr, format, arguments);
    fprintf(stderr, "\n");
    va_end(arguments);
    exit(1);
}

static char *read_text(const char *path)
{
    FILE *in = fopen(path, "rb");

    if(!in) return NULL;

    fseek(in, 0, SEEK_END);

    long  size = ftell(in);
    char *text = size >= 0 ? malloc((size_t)size + 1) : NULL;

    fseek(in, 0, SEEK_SET);

    if(text && fread(text, 1, (size_t)size, in) != (size_t)size)
    {
        free(text);
        text = NULL;
    }

    if(text) text[size] = '\0';

    fclose(in);
    return text;
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/** Adds the files under @p host, whose path in the tree is @p relative, in name order, but the Finder's .DS_Store. */
static void walk(const char *host, const char *relative)
{
    DIR *dir = opendir(host);

    if(!dir) die("cannot read %s: %s", host, strerror(errno));

    char         **names = NULL;
    size_t         count = 0;
    struct dirent *e;

    while((e = readdir(dir)))
    {
        if(!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;

        // The Finder's, which a Mac leaves in each folder it shows, are never DOS64's.
        if(!strcmp(e->d_name, ".DS_Store")) continue;

        names          = realloc(names, (count + 1) * sizeof(char *));
        names[count++] = strdup(e->d_name);
    }

    closedir(dir);
    qsort(names, count, sizeof(char *), by_name);

    for(size_t i = 0; i < count; i++)
    {
        char       *path;
        char        inner[PKG_PATH_MAX];
        struct stat st;

        if(asprintf(&path, "%s/%s", host, names[i]) < 0) die("not enough memory");

        if(snprintf(inner, sizeof(inner), "%s%s%s", relative, relative[0] ? "\\" : "", names[i]) >= (int)sizeof(inner))
            die("a path is too long: %s", path);

        if(stat(path, &st) != 0) die("cannot read %s: %s", path, strerror(errno));

        if(S_ISDIR(st.st_mode))
        {
            walk(path, inner);
            free(path);
        }
        else
        {
            if(file_count == file_capacity)
            {
                file_capacity = file_capacity ? file_capacity * 2 : 4096;
                files         = realloc(files, file_capacity * sizeof(staged));
            }

            staged *f = &files[file_count++];

            snprintf(f->relative, sizeof(f->relative), "%s", inner);
            f->host  = path;
            f->owner = -1;
            f->debug = false;
        }

        free(names[i]);
    }

    free(names);
}

/** A file's size and SHA-256. */
static void hash_file(const char *path, uint64_t *size, uint8_t digest[32])
{
    FILE *in = fopen(path, "rb");

    if(!in) die("cannot read %s: %s", path, strerror(errno));

    void         *state = pkg_sha256_start();
    unsigned char buffer[1 << 16];
    size_t        got;

    *size = 0;

    while((got = fread(buffer, 1, sizeof(buffer), in)) > 0)
    {
        pkg_sha256_add(state, buffer, got);
        *size += got;
    }

    if(ferror(in)) die("cannot read %s", path);

    fclose(in);
    pkg_sha256_finish(state, digest);
}

static pkg_zip_time time_of(time_t when)
{
    struct tm t;

    if(epoch >= 0)
    {
        time_t e = (time_t)epoch;

        gmtime_r(&e, &t);
    }
    else
        localtime_r(&when, &t);

    return (pkg_zip_time){(uint16_t)(t.tm_year + 1900), (uint8_t)(t.tm_mon + 1), (uint8_t)t.tm_mday,
                          (uint8_t)t.tm_hour,           (uint8_t)t.tm_min,       (uint8_t)t.tm_sec};
}

// ----- Writing an archive to a file

static bool write_at(void *context, uint64_t offset, const void *buffer, size_t size)
{ return pwrite(*(int *)context, buffer, size, (off_t)offset) == (ssize_t)size; }

static bool give_file(void *context, void *buffer, size_t size, size_t *done)
{
    *done = fread(buffer, 1, size, context);
    return !ferror((FILE *)context);
}

typedef struct
{
    const char *text;
    size_t      at, size;
} memory_source;

static bool give_text(void *context, void *buffer, size_t size, size_t *done)
{
    memory_source *m = context;
    size_t         n = m->size - m->at < size ? m->size - m->at : size;

    memcpy(buffer, m->text + m->at, n);
    m->at += n;
    *done = n;
    return true;
}

static void add_text(pkg_zip_writer *w, const char *name, const char *text)
{
    memory_source  m    = {text, 0, strlen(text)};
    pkg_zip_time   when = time_of(time(NULL));
    pkg_zip_status s    = pkg_zip_add(w, name, 0x20, &when, give_text, &m);

    if(s != PKG_ZIP_OK) die("cannot add %s: %s", name, pkg_zip_message(s));
}

static void add_file(pkg_zip_writer *w, const char *name, const char *host)
{
    FILE       *in = fopen(host, "rb");
    struct stat st;

    if(!in || fstat(fileno(in), &st) != 0) die("cannot read %s: %s", host, strerror(errno));

    pkg_zip_time   when = time_of(st.st_mtime);
    pkg_zip_status s    = pkg_zip_add(w, name, 0x20, &when, give_file, in);

    fclose(in);

    if(s != PKG_ZIP_OK) die("cannot add %s: %s", name, pkg_zip_message(s));
}

// ----- Sources

typedef struct
{
    char        commit[48];
    bool        modified;
    pkg_source *list;
    uint32_t    count;
} sources;

static void read_sources(const char *path, sources *s)
{
    memset(s, 0, sizeof(*s));

    if(!path) return;

    char *text = read_text(path);

    if(!text) die("cannot read %s", path);

    for(char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n"))
    {
        char commit[48], where[PKG_PATH_MAX];

        if(!strcmp(line, "modified"))
            s->modified = true;
        else if(sscanf(line, "%47s %511s", commit, where) == 2)
        {
            if(!strcmp(where, "."))
                snprintf(s->commit, sizeof(s->commit), "%s", commit);
            else
            {
                s->list = realloc(s->list, (s->count + 1) * sizeof(pkg_source));
                snprintf(s->list[s->count].path, sizeof(s->list[0].path), "%s", where);
                snprintf(s->list[s->count].commit, sizeof(s->list[0].commit), "%s", commit);
                s->count++;
            }
        }
    }

    free(text);
}

/** SOURCE.TXT: where the package's source is, at which commits. */
static char *source_text(const pkg_manifest *m, const sources *s, const char *url)
{
    size_t size = 4096 + (size_t)s->count * (PKG_PATH_MAX + 64);
    char  *text = malloc(size);
    size_t at   = 0;

    if(!text) die("not enough memory");

    at += (size_t)snprintf(text + at, size - at,
                           "%s %s is made from DOS64's source repository. The license texts beside this file\r\n"
                           "say what may be done with each part of it. Its source, at the commits that made it, is\r\n"
                           "at:\r\n\r\n"
                           "  Repository: %s\r\n"
                           "  Commit:     %s%s\r\n",
                           m->title[0] ? m->title : m->name, m->version,
                           url && url[0] ? url : "(where this package was obtained)",
                           s->commit[0] ? s->commit : "(not known)", s->modified ? ", with changes not committed" : "");

    if(s->count)
    {
        at += (size_t)snprintf(text + at, size - at,
                               "\r\nwith its submodules, the other projects it builds from, at these commits:\r\n\r\n");

        for(uint32_t i = 0; i < s->count; i++)
            at += (size_t)snprintf(text + at, size - at, "  %-40s %s\r\n", s->list[i].path, s->list[i].commit);
    }

    return text;
}

// ----- Building

/** Makes NAME.PKG in @p output of @p count files, with @p d's manifest and licenses. */
static void build_package(const mkpkg_definition *d, staged *const *list, size_t count, const char *source_root,
                          const sources *s, const char *url, const char *output, int level)
{
    pkg_manifest m = d->manifest;

    // The manifest is the definition's, with what the build knows.
    m.files      = NULL;
    m.file_count = m.file_capacity = 0;
    mkpkg_licenses_field(d, m.licenses, sizeof(m.licenses));
    snprintf(m.repository, sizeof(m.repository), "%s", url ? url : "");
    snprintf(m.commit, sizeof(m.commit), "%s", s->commit);
    m.sources      = s->list;
    m.source_count = s->count;

    uint64_t size;
    uint8_t  digest[32];

    for(size_t i = 0; i < count; i++)
    {
        hash_file(list[i]->host, &size, digest);

        if(!pkg_manifest_add_file(&m, list[i]->relative, size, digest, false)) die("not enough memory");
    }

    // The license texts and SOURCE.TXT, which are the package's files too.
    char  path[PKG_PATH_MAX], host[PKG_PATH_MAX * 2];
    char *source = source_text(&m, s, url);

    for(uint32_t i = 0; i < d->license_count; i++)
    {
        mkpkg_license_path(d, &d->licenses[i], path, sizeof(path));
        snprintf(host, sizeof(host), "%s/%s", source_root, d->licenses[i].file);
        hash_file(host, &size, digest);

        if(pkg_manifest_find_file(&m, path)) die("%s: two licenses go to %s", m.name, path);

        if(!pkg_manifest_add_file(&m, path, size, digest, false)) die("not enough memory");
    }

    snprintf(path, sizeof(path), "DOS64\\LICENSES\\%s\\SOURCE.TXT", m.name);
    pkg_sha256(source, strlen(source), digest);
    pkg_manifest_add_file(&m, path, strlen(source), digest, false);

    char *manifest = pkg_manifest_format(&m);
    char  file[PKG_PATH_MAX * 2], temporary[PKG_PATH_MAX * 2 + 8];

    if(!manifest) die("not enough memory");

    snprintf(file, sizeof(file), "%s/%s.PKG", output, m.name);
    snprintf(temporary, sizeof(temporary), "%s.new", file);

    int            fd = open(temporary, O_CREAT | O_TRUNC | O_WRONLY, 0644);
    pkg_zip_writer w;

    if(fd < 0) die("cannot write %s: %s", temporary, strerror(errno));

    if(pkg_zip_create(&w, write_at, &fd, level) != PKG_ZIP_OK) die("not enough memory");

    add_text(&w, PKG_MANIFEST_FILE, manifest);

    for(size_t i = 0; i < count; i++) add_file(&w, list[i]->relative, list[i]->host);

    for(uint32_t i = 0; i < d->license_count; i++)
    {
        mkpkg_license_path(d, &d->licenses[i], path, sizeof(path));
        snprintf(host, sizeof(host), "%s/%s", source_root, d->licenses[i].file);
        add_file(&w, path, host);
    }

    snprintf(path, sizeof(path), "DOS64\\LICENSES\\%s\\SOURCE.TXT", m.name);
    add_text(&w, path, source);

    uint64_t       written;
    pkg_zip_status status = pkg_zip_finish(&w, &written);

    if(status != PKG_ZIP_OK || ftruncate(fd, (off_t)written) != 0 || close(fd) != 0)
        die("cannot write %s: %s", temporary, pkg_zip_message(status));

    if(rename(temporary, file) != 0) die("cannot write %s: %s", file, strerror(errno));

    printf("mkpkg: %s %s, %u files, %llu KiB\n", m.name, m.version, m.file_count,
           (unsigned long long)(written + 1023) / 1024);

    free(manifest);
    free(source);
    free(m.files);
}

// ----- Debug packages and splitting

/** The file name of @p path, after its last slash or backslash. */
static const char *base_name(const char *path)
{
    const char *name = path;

    for(const char *p = path; *p; p++)
        if(*p == '/' || *p == '\\') name = p + 1;

    return name;
}

/**
 * Makes NAME-DBG.PKG in @p output of the debug files in the symbol tree @p symbols of the @p count images of @p d's
 * package, and of the files of its own, or removes an old one when there are none.
 */
static void build_debug_package(const mkpkg_definition *d, int owner, staged *const *list, size_t count,
                                const char *symbols, const char *source_root, const sources *s, const char *url,
                                const char *output, int level)
{
    mkpkg_definition debug = *d;

    if(!mkpkg_debug_manifest(&d->manifest, &debug.manifest)) die("%s: no debug package name fits", d->manifest.name);

    staged  *debug_files = calloc(count + file_count + 1, sizeof(staged));
    staged **debug_list  = calloc(count + file_count + 1, sizeof(staged *));
    size_t   debug_count = 0;

    if(!debug_files || !debug_list) die("not enough memory");

    for(size_t i = 0; i < count; i++)
    {
        mkpkg_image image;
        char        path[PKG_PATH_MAX], relative[PKG_PATH_MAX], *host;
        struct stat st;

        if(!mkpkg_image_read_file(list[i]->host, &image) || !image.key[0]) continue;

        if(!mkpkg_symbol_path(base_name(list[i]->relative), image.key, '/', path, sizeof(path)) ||
           asprintf(&host, "%s/%s", symbols, path) < 0)
            die("a path is too long: %s", list[i]->relative);

        if(stat(host, &st) != 0 || !S_ISREG(st.st_mode))
        {
            free(host);
            continue;
        }

        mkpkg_symbol_path(base_name(list[i]->relative), image.key, '\\', path, sizeof(path));

        if(snprintf(relative, sizeof(relative), "%s\\%s", MKPKG_SYMBOL_TREE, path) >= (int)sizeof(relative))
            die("a path is too long: %s", path);

        // The same image under the same name in two folders has one debug file.
        bool twice = false;

        for(size_t j = 0; j < debug_count && !twice; j++) twice = !strcasecmp(debug_files[j].relative, relative);

        if(twice)
        {
            free(host);
            continue;
        }

        snprintf(debug_files[debug_count].relative, sizeof(debug_files[0].relative), "%s", relative);
        debug_files[debug_count].host = host;
        debug_list[debug_count]       = &debug_files[debug_count];
        debug_count++;
    }

    size_t split = debug_count;

    for(size_t i = 0; i < file_count; i++)
        if(files[i].debug && files[i].owner == owner) debug_list[debug_count++] = &files[i];

    if(debug_count)
        build_package(&debug, debug_list, debug_count, source_root, s, url, output, level);
    else
    {
        char old[PKG_PATH_MAX * 2];

        snprintf(old, sizeof(old), "%s/%s.PKG", output, debug.manifest.name);
        unlink(old);
        printf("mkpkg: %s has no debug files, and %s is not made\n", d->manifest.name, debug.manifest.name);
    }

    for(size_t i = 0; i < split; i++) free(debug_files[i].host);

    free(debug_files);
    free(debug_list);
    mkpkg_debug_manifest_free(&debug.manifest);
}

/** Runs @p arguments, the program first, and dies unless it ends with 0. */
static void run(char *const arguments[])
{
    extern char **environ;
    pid_t         pid;
    int           status;
    int           e = posix_spawnp(&pid, arguments[0], NULL, NULL, arguments, environ);

    if(e != 0) die("cannot run %s: %s", arguments[0], strerror(e));

    if(waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        die("%s failed on %s", arguments[0], arguments[2]);
}

/** Makes @p path and the directories above it. */
static void make_directories(const char *path)
{
    char partial[PKG_PATH_MAX * 2];

    snprintf(partial, sizeof(partial), "%s", path);

    for(char *p = partial + 1; *p; p++)
    {
        if(*p != '/') continue;

        *p = '\0';
        mkdir(partial, 0755);
        *p = '/';
    }

    if(mkdir(partial, 0755) != 0 && errno != EEXIST) die("cannot make %s: %s", partial, strerror(errno));
}

/** Removes @p path, and everything in it when it is a directory. */
static void remove_tree(const char *path)
{
    struct stat st;

    if(lstat(path, &st) != 0) return;

    if(S_ISDIR(st.st_mode))
    {
        DIR           *dir = opendir(path);
        struct dirent *e;

        while(dir && (e = readdir(dir)))
        {
            char *inner;

            if(!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;

            if(asprintf(&inner, "%s/%s", path, e->d_name) < 0) die("not enough memory");

            remove_tree(inner);
            free(inner);
        }

        if(dir) closedir(dir);

        rmdir(path);
    }
    else
        unlink(path);
}

static void copy_file(const char *from, const char *to)
{
    char  temporary[PKG_PATH_MAX * 2 + 8];
    FILE *in = fopen(from, "rb"), *out;

    snprintf(temporary, sizeof(temporary), "%s.new", to);

    if(!in) die("cannot read %s: %s", from, strerror(errno));

    if(!(out = fopen(temporary, "wb"))) die("cannot write %s: %s", temporary, strerror(errno));

    unsigned char buffer[1 << 16];
    size_t        got;

    while((got = fread(buffer, 1, sizeof(buffer), in)) > 0)
        if(fwrite(buffer, 1, got, out) != got) die("cannot write %s", temporary);

    if(ferror(in)) die("cannot read %s", from);

    fclose(in);

    if(fclose(out) != 0 || rename(temporary, to) != 0) die("cannot write %s: %s", to, strerror(errno));
}

/** Stages a file, an image split from its debugging information, which goes to the symbol tree (D379). */
static int split_file(int argc, char **argv)
{
    const char *objcopy = NULL, *input = NULL, *output = NULL, *symbols = NULL, *name = NULL;

    for(int i = 2; i + 1 < argc; i += 2)
        if(!strcmp(argv[i], "--objcopy"))
            objcopy = argv[i + 1];
        else if(!strcmp(argv[i], "--input"))
            input = argv[i + 1];
        else if(!strcmp(argv[i], "--output"))
            output = argv[i + 1];
        else if(!strcmp(argv[i], "--symbols"))
            symbols = argv[i + 1];
        else if(!strcmp(argv[i], "--name"))
            name = argv[i + 1];
        else
            usage();

    if(!objcopy || !input || !output || !symbols) usage();

    if(!name) name = base_name(output);

    mkpkg_image image;

    // What is not an image with debugging information to split is staged as it is.
    if(!mkpkg_image_read_file(input, &image) || !image.key[0] || !image.has_debug_sections)
    {
        copy_file(input, output);
        return 0;
    }

    // The image's tree holds only this build's debug file: the others' GUIDs no longer match anything staged.
    char *directory, *debug_file, path[PKG_PATH_MAX], temporary[PKG_PATH_MAX * 2 + 8];

    if(!mkpkg_symbol_path(name, image.key, '/', path, sizeof(path)) ||
       asprintf(&directory, "%s/%s", symbols, name) < 0 || asprintf(&debug_file, "%s/%s", symbols, path) < 0)
        die("a path is too long: %s", name);

    DIR *dir = opendir(directory);

    if(dir)
    {
        struct dirent *e;

        while((e = readdir(dir)))
        {
            char *old;

            if(!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !strcmp(e->d_name, image.key)) continue;

            if(asprintf(&old, "%s/%s", directory, e->d_name) < 0) die("not enough memory");

            remove_tree(old);
            free(old);
        }

        closedir(dir);
    }

    snprintf(temporary, sizeof(temporary), "%s/%s", directory, image.key);
    make_directories(temporary);

    snprintf(temporary, sizeof(temporary), "%s.new", debug_file);
    run((char *const[]){(char *)objcopy, "--only-keep-debug", (char *)input, temporary, NULL});

    if(rename(temporary, debug_file) != 0) die("cannot write %s: %s", debug_file, strerror(errno));

    snprintf(temporary, sizeof(temporary), "%s.new", output);
    run((char *const[]){(char *)objcopy, "--strip-debug", (char *)input, temporary, NULL});

    // Both keep the image's GUID and age, and the file shipped no debugging information.
    mkpkg_image shipped, debug;

    if(!mkpkg_image_read_file(temporary, &shipped) || strcmp(shipped.key, image.key) || shipped.has_debug_sections)
        die("%s: the image llvm-objcopy stripped lost its CodeView entry or kept its DWARF", input);

    if(!mkpkg_image_read_file(debug_file, &debug) || strcmp(debug.key, image.key) || !debug.has_debug_sections)
        die("%s: its debug file lost its CodeView entry or its DWARF", input);

    if(rename(temporary, output) != 0) die("cannot write %s: %s", output, strerror(errno));

    free(directory);
    free(debug_file);
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: mkpkg build --root <stage> --definitions <dir> --source-root <dir> --version <version>\n"
                    "                   --output <dir> [--sources <file>] [--url <url>] [--level <1-22>]\n"
                    "                   [--symbols <dir> --debug-output <dir>] [--lists <dir>]\n"
                    "                   [--debug-files <dir>]\n"
                    "       mkpkg split --objcopy <llvm-objcopy> --input <file> --output <file> --symbols <dir>\n"
                    "                   [--name <file name>]\n"
                    "       mkpkg index --directory <dir> [--title <text>] [--key <private key>]\n"
                    "       mkpkg key --private <file> --public <file>\n"
                    "       mkpkg sign --key <private key> <file>...\n"
                    "       mkpkg install --repository <dir> --root <dir> [package...]\n");
    exit(2);
}

// ----- Keys and indexes

static mbedtls_entropy_context  entropy;
static mbedtls_ctr_drbg_context drbg;

static void start_random(void)
{
    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&drbg);

    if(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)"mkpkg", 5) != 0)
        die("cannot gather entropy for the key");
}

static void write_text(const char *path, const char *text, mode_t mode)
{
    int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, mode);

    if(fd < 0 || write(fd, text, strlen(text)) != (ssize_t)strlen(text) || close(fd) != 0)
        die("cannot write %s: %s", path, strerror(errno));
}

static int make_key(int argc, char **argv)
{
    const char *private_path = NULL, *public_path = NULL;

    for(int i = 2; i + 1 < argc; i += 2)
        if(!strcmp(argv[i], "--private"))
            private_path = argv[i + 1];
        else if(!strcmp(argv[i], "--public"))
            public_path = argv[i + 1];
        else
            usage();

    if(!private_path || !public_path) usage();

    if(access(private_path, F_OK) == 0) die("%s exists: a private key is not written over", private_path);

    char *secret, *public_key;

    start_random();

    if(!pkg_make_key(mbedtls_ctr_drbg_random, &drbg, &secret, &public_key)) die("cannot make the key");

    // The private key is its owner's alone. The public key goes in packages/KEYS, whose files end without a newline.
    size_t length = strlen(public_key);

    while(length && (public_key[length - 1] == '\n' || public_key[length - 1] == '\r')) public_key[--length] = '\0';

    write_text(private_path, secret, 0600);
    write_text(public_path, public_key, 0644);

    char id[33];

    pkg_key_id((const uint8_t *)public_key, strlen(public_key), id);
    printf("mkpkg: key %s: the private key in %s, the public one in %s\n", id, private_path, public_path);
    free(secret);
    free(public_key);
    return 0;
}

/** Signs files on their own: FILE.SIG beside each. */
static int sign_files(int argc, char **argv)
{
    const char *key   = NULL;
    int         first = 0;

    for(int i = 2; i < argc && !first; i++)
        if(!strcmp(argv[i], "--key") && i + 1 < argc)
            key = argv[++i];
        else
            first = i;

    if(!key || !first) usage();

    char *secret = read_text(key);

    if(!secret) die("cannot read %s", key);

    start_random();

    for(int i = first; i < argc; i++)
    {
        uint64_t size;
        uint8_t  digest[32];
        char    *signature, path[PKG_PATH_MAX * 2];

        hash_file(argv[i], &size, digest);

        if(!pkg_sign_digest(digest, (const uint8_t *)secret, strlen(secret), mbedtls_ctr_drbg_random, &drbg,
                            &signature))
            die("%s is not an ECDSA P-256 private key in PEM", key);

        snprintf(path, sizeof(path), "%s%s", argv[i], PKG_SIGNATURE_EXTENSION);
        write_text(path, signature, 0644);
        free(signature);
        printf("mkpkg: %s signed\n", argv[i]);
    }

    free(secret);
    return 0;
}

static int make_index(int argc, char **argv)
{
    const char *directory = NULL, *title = NULL, *key = NULL;

    for(int i = 2; i + 1 < argc; i += 2)
        if(!strcmp(argv[i], "--directory"))
            directory = argv[i + 1];
        else if(!strcmp(argv[i], "--title"))
            title = argv[i + 1];
        else if(!strcmp(argv[i], "--key"))
            key = argv[i + 1];
        else
            usage();

    if(!directory) usage();

    pkg_index index;
    char      error[PKG_PATH_MAX + 256], path[PKG_PATH_MAX * 2];

    if(!mkpkg_index_directory(directory, title, &index, error, sizeof(error))) die("%s", error);

    char *text = pkg_index_format(&index);

    if(!text) die("not enough memory");

    snprintf(path, sizeof(path), "%s/%s", directory, PKG_INDEX_FILE);
    write_text(path, text, 0644);
    snprintf(path, sizeof(path), "%s/%s", directory, PKG_SIGNATURE_FILE);

    if(key)
    {
        char *secret = read_text(key), *signature;

        if(!secret) die("cannot read %s", key);

        start_random();

        if(!pkg_sign((const uint8_t *)text, strlen(text), (const uint8_t *)secret, strlen(secret),
                     mbedtls_ctr_drbg_random, &drbg, &signature))
            die("%s is not an ECDSA P-256 private key in PEM", key);

        write_text(path, signature, 0644);
        free(signature);

        // Each package on its own too: FILE.SIG signs the SHA-256 the index has of it.
        for(uint32_t i = 0; i < index.count; i++)
        {
            char signed_path[PKG_PATH_MAX * 2 + 8];

            snprintf(signed_path, sizeof(signed_path), "%s/%s%s", directory, index.entries[i].file,
                     PKG_SIGNATURE_EXTENSION);

            if(!pkg_sign_digest(index.entries[i].sha256, (const uint8_t *)secret, strlen(secret),
                                mbedtls_ctr_drbg_random, &drbg, &signature))
                die("cannot sign %s", index.entries[i].file);

            write_text(signed_path, signature, 0644);
            free(signature);
        }

        free(secret);
    }
    else
    {
        // Unsigned: no signature is left that no longer signs what is there.
        unlink(path);

        for(uint32_t i = 0; i < index.count; i++)
        {
            char signed_path[PKG_PATH_MAX * 2 + 8];

            snprintf(signed_path, sizeof(signed_path), "%s/%s%s", directory, index.entries[i].file,
                     PKG_SIGNATURE_EXTENSION);
            unlink(signed_path);
        }
    }

    printf("mkpkg: %s indexes %u packages%s\n", directory, index.count, key ? ", it and each package signed" : "");
    free(text);
    pkg_index_free(&index);
    return 0;
}

// ----- Installing, as the images are made

static int install_packages(int argc, char **argv)
{
    const char *repository = NULL, *root = NULL;
    int         first = argc;

    for(int i = 2; i < argc && first == argc; i++)
        if(!strcmp(argv[i], "--repository") && i + 1 < argc)
            repository = argv[++i];
        else if(!strcmp(argv[i], "--root") && i + 1 < argc)
            root = argv[++i];
        else
            first = i;

    if(!repository || !root) usage();

    char error[PKG_PATH_MAX * 2 + 256];

    if(!mkpkg_install(repository, root, (const char *const *)argv + first, argc - first, error, sizeof(error)))
        die("%s", error);

    return 0;
}

int main(int argc, char **argv)
{
    const char *root = NULL, *definitions = NULL, *source_root = NULL, *version = NULL, *output = NULL;
    const char *sources_file = NULL, *url = NULL, *symbols = NULL, *debug_output = NULL, *lists = NULL;
    const char *own_debug = NULL;
    int         level = 9;

    if(argc >= 2 && !strcmp(argv[1], "index")) return make_index(argc, argv);

    if(argc >= 2 && !strcmp(argv[1], "key")) return make_key(argc, argv);

    if(argc >= 2 && !strcmp(argv[1], "sign")) return sign_files(argc, argv);

    if(argc >= 2 && !strcmp(argv[1], "install")) return install_packages(argc, argv);

    if(argc >= 2 && !strcmp(argv[1], "split")) return split_file(argc, argv);

    if(argc < 2 || strcmp(argv[1], "build")) usage();

    for(int i = 2; i + 1 < argc; i += 2)
    {
        const char *o = argv[i], *v = argv[i + 1];

        if(!strcmp(o, "--root"))
            root = v;
        else if(!strcmp(o, "--definitions"))
            definitions = v;
        else if(!strcmp(o, "--source-root"))
            source_root = v;
        else if(!strcmp(o, "--version"))
            version = v;
        else if(!strcmp(o, "--output"))
            output = v;
        else if(!strcmp(o, "--sources"))
            sources_file = v;
        else if(!strcmp(o, "--url"))
            url = v;
        else if(!strcmp(o, "--level"))
            level = atoi(v);
        else if(!strcmp(o, "--symbols"))
            symbols = v;
        else if(!strcmp(o, "--debug-output"))
            debug_output = v;
        else if(!strcmp(o, "--lists"))
            lists = v;
        else if(!strcmp(o, "--debug-files"))
            own_debug = v;
        else
            usage();
    }

    if(!root || !definitions || !source_root || !version || !output || level < 1 || level > 22 ||
       !symbols != !debug_output)
        usage();

    const char *e = getenv("SOURCE_DATE_EPOCH");

    if(e && *e) epoch = atoll(e);

    // The definitions, in name order.
    static mkpkg_definition defined[MAX_DEFINITIONS];
    uint32_t                count = 0;
    DIR                    *dir   = opendir(definitions);
    struct dirent          *entry;
    char                   *names[MAX_DEFINITIONS];
    uint32_t                name_count = 0;

    if(!dir) die("cannot read %s: %s", definitions, strerror(errno));

    while((entry = readdir(dir)))
    {
        size_t n = strlen(entry->d_name);

        if(n > 4 && !strcasecmp(entry->d_name + n - 4, ".INI"))
        {
            if(name_count == MAX_DEFINITIONS) die("there are more than %d definitions", MAX_DEFINITIONS);

            names[name_count++] = strdup(entry->d_name);
        }
    }

    closedir(dir);
    qsort(names, name_count, sizeof(char *), by_name);

    for(uint32_t i = 0; i < name_count; i++)
    {
        char path[PKG_PATH_MAX * 2], error[256];

        snprintf(path, sizeof(path), "%s/%s", definitions, names[i]);

        char *text = read_text(path);

        if(!text) die("cannot read %s", path);

        if(!mkpkg_definition_parse(text, version, &defined[count], error, sizeof(error))) die("%s: %s", path, error);

        free(text);

        // The files only the build knows are in its list.
        if(!defined[count].path_count && lists)
        {
            char list_path[PKG_PATH_MAX * 2];

            snprintf(list_path, sizeof(list_path), "%s/%s.LST", lists, defined[count].manifest.name);

            char *listed = read_text(list_path);

            if(!listed) die("%s has no [Paths], and the build made no %s", path, list_path);

            if(!mkpkg_definition_add_paths(&defined[count], listed, error, sizeof(error)))
                die("%s: %s", list_path, error);

            if(!defined[count].path_count) die("%s lists no files", list_path);

            // Each is there, and is this package's: the SDK's package would not miss one that is not.
            for(uint32_t j = 0; j < defined[count].path_count; j++)
            {
                char *host;

                if(asprintf(&host, "%s/%s", root, defined[count].paths[j]) < 0) die("not enough memory");

                for(char *c = host + strlen(root); *c; c++)
                    if(*c == '\\') *c = '/';

                if(access(host, F_OK) != 0) die("%s lists %s, which is not staged", list_path, host);

                free(host);
            }

            free(listed);
        }

        free(names[i]);
        count++;
    }

    char error[256];

    if(!mkpkg_paths_distinct(defined, count, error, sizeof(error))) die("%s", error);

    // Every staged file has its package.
    walk(root, "");

    size_t orphans = 0;

    for(size_t i = 0; i < file_count; i++)
    {
        files[i].owner = mkpkg_owner(defined, count, files[i].relative);

        if(files[i].owner < 0 && orphans++ < 20) fprintf(stderr, "mkpkg: no package has %s\n", files[i].relative);
    }

    if(orphans) die("%zu staged files belong to no package: add their paths to a package's [Paths]", orphans);

    // The debug packages' own files, after the staged ones.
    for(uint32_t i = 0; own_debug && i < count; i++)
    {
        size_t      first = file_count;
        char        directory[PKG_PATH_MAX * 2];
        struct stat st;

        snprintf(directory, sizeof(directory), "%s/%s", own_debug, defined[i].manifest.name);

        if(stat(directory, &st) != 0) continue;

        walk(directory, "");

        for(size_t j = first; j < file_count; j++) files[j].owner = (int)i, files[j].debug = true;
    }

    sources s;

    read_sources(sources_file, &s);

    staged **list = malloc((file_count ? file_count : 1) * sizeof(staged *));

    if(!list) die("not enough memory");

    for(uint32_t i = 0; i < count; i++)
    {
        size_t owned = 0;

        for(size_t j = 0; j < file_count; j++)
            if(files[j].owner == (int)i && !files[j].debug) list[owned++] = &files[j];

        // A package the build staged nothing of, as TESTS in a release build, is not made, and an old one goes.
        if(!owned)
        {
            char old[PKG_PATH_MAX * 2];

            snprintf(old, sizeof(old), "%s/%s.PKG", output, defined[i].manifest.name);
            unlink(old);

            if(debug_output)
            {
                snprintf(old, sizeof(old), "%s/%s%s.PKG", debug_output, defined[i].manifest.name, MKPKG_DEBUG_SUFFIX);
                unlink(old);
            }

            printf("mkpkg: %s has no staged files, and is not made\n", defined[i].manifest.name);
            continue;
        }

        build_package(&defined[i], list, owned, source_root, &s, url, output, level);

        if(symbols)
            build_debug_package(&defined[i], (int)i, list, owned, symbols, source_root, &s, url, debug_output, level);
    }

    free(list);

    return 0;
}