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
 * @file pkg.c
 * @brief PKG: installs, upgrades, removes and lists DOS64's and FreeDOS's packages, from the command line (D213).
 */

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <base/crc32.h>
#include <dos64.h>
#include <efiboot/efiboot.h>
#include <pkg/resolve.h>

#include "fdnpkg.h"
#include "http.h"
#include "pkg.h"

static pkg_state s;

void (*pkg_out_hook)(const char *text);
void (*pkg_progress_hook)(const char *what, uint64_t done, uint64_t total);

void pkg_out(const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);

    if(pkg_out_hook)
    {
        char text[1024];

        vsnprintf(text, sizeof(text), format, arguments);
        pkg_out_hook(text);
    }
    else
    {
        vprintf(format, arguments);
        fflush(stdout);
    }

    va_end(arguments);
}

void pkg_show_progress(const char *what, uint64_t done, uint64_t total)
{
    if(pkg_progress_hook)
    {
        pkg_progress_hook(what, done, total);
        return;
    }

    printf("\r%s: %u%%", what, total ? (unsigned)(done * 100 / total) : 100);
    fflush(stdout);
}

/** "12 MB", "340 KB". */
static const char *amount(uint64_t bytes)
{
    static char texts[4][24];
    static int  next;
    char       *t = texts[next++ % 4];

    if(bytes >= 10u * 1024 * 1024)
        snprintf(t, 24, "%llu MB", (unsigned long long)((bytes + 512 * 1024) >> 20));
    else
        snprintf(t, 24, "%llu KB", (unsigned long long)((bytes + 1023) >> 10));

    return t;
}

/** A package's size as amount() gives it, or "?" when its index does not say, as FreeDOS's does not. */
static const char *size_of(const pkg_index_entry *e) { return e->crc_only ? "?" : amount(e->size); }

static bool ask(const char *question)
{
    char answer[16];

    if(s.yes) return true;

    pkg_out("%s (Y/N)? ", question);
    return fgets(answer, sizeof(answer), stdin) && toupper((unsigned char)answer[0]) == 'Y';
}

/** The drive DOS64 started from: COMSPEC's. */
static char boot_drive(void)
{
    const char *comspec = getenv("COMSPEC");

    return comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? (char)toupper((unsigned char)comspec[0])
                                                                              : 'C';
}

// ----- What is installed and what is offered, as resolving sees it

static pkg_info *installed_infos(void)
{
    pkg_info *infos = calloc(s.db.count + 1, sizeof(pkg_info));

    for(uint32_t i = 0; infos && i < s.db.count; i++) infos[i] = pkg_info_of(&s.db.records[i].manifest);

    return infos;
}

/** What resolving sees of @p count offers. */
static pkg_info *infos_of(const offer *offers, uint32_t count)
{
    pkg_info *infos = calloc(count + 1, sizeof(pkg_info));

    for(uint32_t i = 0; infos && i < count; i++)
    {
        const pkg_index_entry *e = offers[i].entry;

        snprintf(infos[i].name, sizeof(infos[i].name), "%s", e->name);
        snprintf(infos[i].version, sizeof(infos[i].version), "%s", e->version);
        infos[i].depends        = e->depends;
        infos[i].depend_count   = e->depend_count;
        infos[i].conflicts      = e->conflicts;
        infos[i].conflict_count = e->conflict_count;
    }

    return infos;
}

static pkg_info *offered_infos(void) { return infos_of(s.offers, s.offer_count); }

// ----- Installing one package from its repository

typedef struct
{
    int64_t handle;
} package_file;

static bool read_at(void *context, uint64_t offset, void *buffer, size_t size)
{
    package_file *f = context;

    return dos64_seek(f->handle, (int64_t)offset, DOS64_SEEK_SET) >= 0 &&
           dos64_read(f->handle, buffer, size) == (int64_t)size;
}

/**
 * Whether the package's file is the one the index names, by its size and SHA-256, which go to @p digest, or by its
 * CRC-32 when that is all the index gives; its size goes to @p size.
 */
static bool as_indexed(int64_t handle, const pkg_index_entry *e, uint8_t digest[32], uint64_t *size)
{
    uint8_t *buffer = malloc(1 << 16);
    void    *state  = pkg_sha256_start();
    uint32_t crc    = 0;
    int64_t  got    = 0;

    *size = 0;

    if(!buffer || !state)
    {
        free(buffer);

        if(state) pkg_sha256_finish(state, digest);

        return false;
    }

    dos64_seek(handle, 0, DOS64_SEEK_SET);

    while((got = dos64_read(handle, buffer, 1 << 16)) > 0)
    {
        pkg_sha256_add(state, buffer, (size_t)got);
        crc = base_crc32(crc, buffer, (size_t)got);
        *size += (uint64_t)got;
    }

    pkg_sha256_finish(state, digest);
    free(buffer);

    if(got != 0) return false;

    return e->crc_only ? crc == e->crc32 : *size == e->size && !memcmp(digest, e->sha256, 32);
}

typedef struct
{
    const char *name;
    unsigned    shown;
} progress_line;

static bool show_progress(void *context, const char *path, uint64_t done, uint64_t total)
{
    progress_line *p       = context;
    unsigned       percent = total ? (unsigned)(done * 100 / total) : 100;

    (void)path;

    if(percent != p->shown) pkg_show_progress(p->name, done, total);

    p->shown = percent;
    return true;
}

static void list_paths(const char *heading, const pkg_paths *paths)
{
    if(!paths->count) return;

    pkg_out("%s\n", heading);

    for(uint32_t i = 0; i < paths->count; i++) pkg_out("  %c:\\%s\n", s.drive, paths->paths[i]);
}

static bool install_offer(const offer *o)
{
    const pkg_index_entry *e = o->entry;
    char                   path[PKG_PATH_MAX * 2], line[PKG_NAME_MAX + PKG_VERSION_MAX + 32];

    if(!pkg_fetch(&s, o->from, e->file, path, sizeof(path))) return false;

    bool downloaded = http_is_url(o->from->location);

    package_file f = {dos64_open(path, DOS64_OPEN_READ, 0)};

    if(f.handle < 0)
    {
        pkg_out("%s cannot be read\n", path);
        return false;
    }

    uint8_t  digest[32];
    uint64_t size;

    if(!as_indexed(f.handle, e, digest, &size))
    {
        dos64_close(f.handle);
        pkg_out("%s is not the package its repository's index describes: it is not installed\n", path);

        // A download that went wrong is fetched again from its start next time.
        if(http_is_url(o->from->location)) dos64_delete(path);
        return false;
    }

    // The package's own signature, FILE.SIG, by a key of PKGKEYS; none only when told, a wrong one never.
    char *signature  = pkg_fetch_signature(&s, o->from, e->file);
    bool  was_signed = signature != NULL;
    bool  trusted    = was_signed ? pkg_trusted(&s, digest, signature) : s.allow_unsigned;

    free(signature);

    if(!trusted)
    {
        dos64_close(f.handle);
        pkg_out(was_signed ? "%s: its signature does not verify with a key of \\%s: it is not installed\n"
                           : "%s is not signed, and is installed only with /UNSIGNED\n",
                e->file, PKG_KEYS);
        return false;
    }

    pkg_zip zip;

    if(pkg_zip_open(&zip, read_at, &f, size) != PKG_ZIP_OK)
    {
        dos64_close(f.handle);
        pkg_out("%s is damaged\n", path);
        return false;
    }

    bool          upgrade  = pkg_db_find(&s.db, e->name) != NULL;
    progress_line progress = {line, 101};
    pkg_options   options  = {show_progress, &progress, s.force, s.sources};
    pkg_report    report;

    snprintf(line, sizeof(line), "%s %s %s",
             upgrade && pkg_version_compare(e->version, pkg_db_find(&s.db, e->name)->manifest.version) > 0
                 ? "Upgrading"
                 : "Installing",
             e->name, e->version);

    pkg_status status = pkg_install(&s.target, &s.db, &zip, e->kind, e->name, &options, &report);

    pkg_zip_close(&zip);
    dos64_close(f.handle);

    // A package downloaded is not kept once installed.
    if(downloaded && status == PKG_OK) dos64_delete(path);

    if(status == PKG_OK)
        pkg_out("\r%s: done\n", line);
    else
        pkg_out("\r%s: %s%s%s\n", line, pkg_message(status), report.failed[0] ? ": " : "", report.failed);

    list_paths("These files are in the way, of another package or of none (/FORCE writes over those of none):",
               &report.conflicts);
    list_paths("These configuration files you changed are kept; their new versions are beside them, as .NEW:",
               &report.renewed);
    list_paths("These files the new version no longer has are kept, as you changed them:", &report.kept);
    pkg_report_free(&report);
    return status == PKG_OK;
}

/**
 * After DOS64 is installed or upgraded: its loader, \EFI\BOOT\BOOTX64.EFI, where the firmware starts it, on the EFI
 * System partition of the drive's disk, and its boot entry updated, as SYS does.
 */
static void place_loader(void)
{
    char  path[32];
    FILE *in;

    snprintf(path, sizeof(path), "%c:\\EFI\\BOOT\\BOOTX64.EFI", s.drive);

    if(!(in = fopen(path, "rb")))
    {
        pkg_out("%s cannot be read: the loader the firmware starts is not updated\n", path);
        return;
    }

    size_t   capacity = 1 << 20, size = 0, got;
    uint8_t *loader = malloc(capacity);

    while(loader && (got = fread(loader + size, 1, capacity - size, in)) > 0)
        if((size += got) == capacity)
        {
            uint8_t *bigger = realloc(loader, capacity *= 2);

            if(!bigger) free(loader);

            loader = bigger;
        }

    fclose(in);

    if(!loader)
    {
        pkg_out("There is not enough memory to update the loader\n");
        return;
    }

    efiboot_placed placed;
    efiboot_status status = efiboot_place(s.drive, loader, size, true, false, &placed);

    free(loader);

    switch(status)
    {
        case EFIBOOT_OK:
            if(placed.esp)
                pkg_out(placed.unchanged ? "The loader on the EFI System partition is up to date.\n"
                                         : "The loader on the EFI System partition is updated.\n");

            if(placed.entry) pkg_out("UEFI boot entry Boot%04X, \"%s\"\n", placed.number, placed.description);

            break;
        case EFIBOOT_NEEDS_ESP:
            pkg_out("%c: is exFAT and its disk has no EFI System partition: FDISK /ESP, then SYS %c:\n", s.drive,
                    s.drive);
            break;
        case EFIBOOT_ENTRY:
            pkg_out("The UEFI boot entry could not be written\n");
            break;
        default:
            pkg_out("The loader could not be written on the EFI System partition: SYS %c: writes it\n", s.drive);
            break;
    }
}

/** Says what @p status, pkg_file_systems()'s, did to CONFIG.SYS. */
static void file_systems_added(int status)
{
    if(status > 0)
        pkg_out("%c:\\CONFIG.SYS now loads FAT.IFS, EXFAT.IFS, UDF.IFS and CDFS.IFS, which read its disks\n", s.drive);
    else if(status < 0)
        pkg_out(
            "%c:\\CONFIG.SYS cannot be written: add IFS= lines for %c:\\DOS64\\FAT.IFS, EXFAT.IFS, UDF.IFS, CDFS.IFS\n",
            s.drive, s.drive);
}

/** Says what @p status, pkg_freedos_path's or pkg_apps_path's, did to AUTOEXEC.BAT's line for @p directory. */
static void path_changed(int status, const char *directory)
{
    switch(status)
    {
        case 1:
            pkg_out("%c:\\AUTOEXEC.BAT now adds %c:\\%s to the PATH; until DOS64 starts again, type\n"
                    "PATH %%PATH%%;%c:\\%s\n",
                    s.drive, s.drive, directory, s.drive, directory);
            break;
        case 2:
            pkg_out("%c:\\AUTOEXEC.BAT no longer adds %c:\\%s to the PATH\n", s.drive, s.drive, directory);
            break;
        case -1:
            pkg_out("%c:\\AUTOEXEC.BAT cannot be written: add PATH %%PATH%%;%c:\\%s to it\n", s.drive, s.drive,
                    directory);
            break;
    }
}

/**
 * After installing or removing: \FREEDOS\BIN in AUTOEXEC.BAT's PATH while FreeDOS packages are installed (D214), and
 * \APPS\BIN while additional programs are (D247).
 */
static void search_paths(void)
{
    path_changed(pkg_freedos_path(&s), "FREEDOS\\BIN");
    path_changed(pkg_apps_path(&s), "APPS\\BIN");
}

/**
 * After DOS64 is installed: the lines of CONFIG.SYS and AUTOEXEC.BAT that load a driver it renamed load the new one,
 * SMB.SYS's IFS=...\SMB.IFS (D392).
 */
static void renamed_drivers(void)
{
    static const char *const files[2] = {"CONFIG.SYS", "AUTOEXEC.BAT"};
    int                      results[2];

    pkg_renamed_drivers(&s, results);

    for(int i = 0; i < 2; i++)
        if(results[i] > 0)
            pkg_out("%c:\\%s now loads SMB.IFS, the network client, in place of SMB.SYS\n", s.drive, files[i]);
        else if(results[i] < 0)
            pkg_out("%c:\\%s cannot be written: make its lines of SMB.SYS load SMB.IFS\n", s.drive, files[i]);
}

/** Removes the installed package @p name, saying how it went. */
static bool remove_one(const char *name)
{
    pkg_report report;
    pkg_status status = pkg_remove(&s.target, &s.db, name, NULL, &report);

    pkg_out("Removing %s: %s%s%s\n", name, status == PKG_OK ? "done" : pkg_message(status),
            report.failed[0] ? ": " : "", report.failed);
    list_paths("These files you changed are kept:", &report.kept);
    pkg_report_free(&report);
    return status == PKG_OK;
}

/** Resolves and installs @p wanted, after asking. */
static int install_names(const char *const *wanted, uint32_t count)
{
    pkg_info   *available = offered_infos(), *installed = installed_infos();
    uint32_t   *order = calloc(s.offer_count + 1, sizeof(uint32_t)), order_count = 0;
    pkg_problem problem;
    char        message[300];

    if(!available || !installed || !order)
    {
        pkg_out("There is not enough memory\n");
        return PKG_EXIT_ERROR;
    }

    pkg_resolve_status status = pkg_resolve_install(available, s.offer_count, installed, s.db.count, wanted, count,
                                                    order, &order_count, &problem);

    if(status != PKG_RESOLVE_OK)
    {
        pkg_resolve_message(status, &problem, message, sizeof(message));
        pkg_out("%s\n", message);
        return PKG_EXIT_ERROR;
    }

    // The debug packages installed follow their packages to the versions they get, or go when no debug repository
    // has those.
    pkg_info *installing  = calloc(order_count + 1, sizeof(pkg_info)),
             *debug       = infos_of(s.debug_offers, s.debug_offer_count);
    uint32_t *debug_order = calloc(order_count + 1, sizeof(uint32_t)), debug_count = 0;
    uint32_t *orphans = calloc(order_count + 1, sizeof(uint32_t)), orphan_count = 0;
    offer    *to_install       = calloc(order_count * 2 + 1, sizeof(offer));
    char (*gone)[PKG_NAME_MAX] = calloc(order_count + 1, PKG_NAME_MAX);

    if(!installing || !debug || !debug_order || !orphans || !to_install || !gone)
    {
        free(installing), free(debug), free(debug_order), free(orphans), free(to_install), free(gone);
        pkg_out("There is not enough memory\n");
        return PKG_EXIT_ERROR;
    }

    for(uint32_t i = 0; i < order_count; i++)
    {
        installing[i] = available[order[i]];
        to_install[i] = s.offers[order[i]];
    }

    pkg_resolve_debug(installed, s.db.count, installing, order_count, debug, s.debug_offer_count, debug_order,
                      &debug_count, orphans, &orphan_count);

    for(uint32_t i = 0; i < debug_count; i++) to_install[order_count + i] = s.debug_offers[debug_order[i]];

    for(uint32_t i = 0; i < orphan_count; i++)
        snprintf(gone[i], PKG_NAME_MAX, "%s", s.db.records[orphans[i]].manifest.name);

    order_count += debug_count;

    uint64_t total   = 0;
    bool     unknown = false;

    pkg_out("Packages to install or upgrade:\n");

    for(uint32_t i = 0; i < order_count; i++)
    {
        const pkg_index_entry *e   = to_install[i].entry;
        const pkg_record      *was = pkg_db_find(&s.db, e->name);

        // An upgrade from the version installed, or the same version again, as /FORCE does.
        bool newer = was && pkg_version_compare(e->version, was->manifest.version) > 0;

        pkg_out("  %-16s %-12s %8s  %s%s%s\n", e->name, e->version, size_of(e),
                newer ? "upgrades "
                : was ? "again"
                      : "",
                newer ? was->manifest.version : "", e->kind == PKG_KIND_FREEDOS ? " (FreeDOS)" : "");
        total += e->size;
        unknown = unknown || e->crc_only;
    }

    if(orphan_count)
    {
        pkg_out("Debug packages to remove, as no debug repository has them for the new versions:\n");

        for(uint32_t i = 0; i < orphan_count; i++) pkg_out("  %s\n", gone[i]);
    }

    char question[80];

    // The amount to read is known only when every index gave each package's size.
    if(unknown)
        snprintf(question, sizeof(question), "Install them");
    else
        snprintf(question, sizeof(question), "Install them, %s to read", amount(total));

    if(!ask(question))
    {
        free(installing), free(debug), free(debug_order), free(orphans), free(to_install), free(gone);
        return PKG_EXIT_STOPPED;
    }

    bool ok = true, system = false, placed_dos64 = false;

    // A DOS64 installed before its file systems became drivers: CONFIG.SYS gets their lines once it is upgraded.
    const pkg_record *before   = pkg_db_find(&s.db, PKG_SYSTEM);
    bool              no_ifses = before && !pkg_manifest_find_file(&before->manifest, "DOS64\\FAT.IFS");

    for(uint32_t i = 0; i < order_count && ok; i++)
    {
        const pkg_index_entry *e = to_install[i].entry;

        placed_dos64 = placed_dos64 || !pkg_name_compare(e->name, PKG_SYSTEM);

        // DOS64 upgraded to a newer version, not installed for the first time or again.
        const pkg_record *was = pkg_db_find(&s.db, PKG_SYSTEM);

        system = system || (!pkg_name_compare(e->name, PKG_SYSTEM) && was &&
                            pkg_version_compare(e->version, was->manifest.version) > 0);
        ok     = install_offer(&to_install[i]);
    }

    for(uint32_t i = 0; i < orphan_count && ok; i++) ok = remove_one(gone[i]);

    if(ok && placed_dos64) place_loader();

    if(ok && placed_dos64) renamed_drivers();

    if(ok && placed_dos64 && no_ifses) file_systems_added(pkg_file_systems(&s));

    search_paths();

    if(ok && system) pkg_out("DOS64 was upgraded: restart the computer to start the new version.\n");

    free(available);
    free(installed);
    free(order);
    free(installing), free(debug), free(debug_order), free(orphans), free(to_install), free(gone);
    return ok ? PKG_EXIT_DONE : PKG_EXIT_ERROR;
}

// ----- Packages named by their files

/** Whether @p word names a package's file rather than a package: a name has no path, drive or extension. */
static bool is_file(const char *word) { return strpbrk(word, "\\:.") != NULL; }

/** Hashes the open file @p handle into @p entry's size and SHA-256. */
static bool hash_file(int64_t handle, pkg_index_entry *entry)
{
    pkg_index_entry any = {.crc_only = true};
    uint8_t         digest[32];

    // Read as checking it does; it is checked against nothing, so what that answers is not asked.
    as_indexed(handle, &any, digest, &entry->size);
    memcpy(entry->sha256, digest, 32);
    return dos64_seek(handle, 0, DOS64_SEEK_END) == (int64_t)entry->size;
}

/** Adds the package in the file @p path to the files' repository @p r; its name goes to @p name. */
static bool add_file(repository *r, const char *path, char *name, size_t name_size)
{
    const char *base = path;

    for(const char *p = path; *p; p++)
        if(*p == '\\' || *p == ':' || *p == '/') base = p + 1;

    const char *dot    = strrchr(base, '.');
    bool        dos64  = dot && !dos64_stricmp(dot, ".PKG");
    size_t      length = dot ? (size_t)(dot - base) : strlen(base);
    char        stem[PKG_NAME_MAX], error[200];

    if(length >= sizeof(stem))
    {
        pkg_out("%s: the name is too long for a package's\n", path);
        return false;
    }

    // FreeDOS's package is named as its file is, in capitals as DOS64 shows names.
    for(size_t i = 0; i < length; i++) stem[i] = (char)toupper((unsigned char)base[i]);

    stem[length] = '\0';

    package_file f = {dos64_open(path, DOS64_OPEN_READ, 0)};

    if(f.handle < 0)
    {
        pkg_out("%s cannot be read\n", path);
        return false;
    }

    pkg_index_entry e;
    pkg_zip         zip;
    bool            ok = false;

    memset(&e, 0, sizeof(e));

    if(!hash_file(f.handle, &e) || pkg_zip_open(&zip, read_at, &f, e.size) != PKG_ZIP_OK)
        pkg_out("%s is not a package: DOS64's .PKG or FreeDOS's .ZIP\n", path);
    else
    {
        uint64_t size = e.size;
        uint8_t  sha[32];

        memcpy(sha, e.sha256, 32);

        if(!pkg_index_entry_of_zip(&zip, dos64 ? PKG_KIND_DOS64 : PKG_KIND_FREEDOS, stem, &e, error, sizeof(error)))
            pkg_out("%s: %s\n", path, error);
        else if(!pkg_name_valid(e.name))
            pkg_out("%s: a package's name is letters, digits, - and _\n", path);
        else
        {
            e.size = size;
            memcpy(e.sha256, sha, 32);
            snprintf(e.file, sizeof(e.file), "%s", path);
            snprintf(name, name_size, "%s", e.name);
            ok = pkg_index_add(&r->index, &e);

            if(!ok) pkg_out("There is not enough memory\n");
        }

        pkg_zip_close(&zip);
    }

    pkg_index_entry_free(&e);
    dos64_close(f.handle);
    return ok;
}

/**
 * Makes the packages named by their files in @p names offers of a repository of their own, the only offers of their
 * names, and puts their names in place of the files' in @p names. False, having said why, when one cannot be read.
 */
static bool offer_files(char **names, int count, char (*held)[PKG_NAME_MAX])
{
    bool any = false;

    for(int i = 0; i < count && !any; i++) any = is_file(names[i]);

    if(!any) return true;

    if(s.repository_count >= MAX_REPOSITORIES)
    {
        pkg_out("There are too many repositories\n");
        return false;
    }

    repository *r = &s.repositories[s.repository_count++];

    memset(r, 0, sizeof(*r));
    snprintf(r->name, sizeof(r->name), "(file)");
    r->files = r->loaded = true;

    for(int i = 0; i < count; i++)
    {
        if(!is_file(names[i])) continue;

        if(!add_file(r, names[i], held[i], PKG_NAME_MAX)) return false;

        names[i] = held[i];
    }

    // A package named by its file is installed from it, whatever version the repositories have.
    uint32_t kept = 0;

    for(uint32_t i = 0; i < s.offer_count; i++)
        if(!pkg_index_find(&r->index, s.offers[i].entry->name)) s.offers[kept++] = s.offers[i];

    offer *bigger = realloc(s.offers, (kept + r->index.count) * sizeof(offer));

    if(!bigger)
    {
        pkg_out("There is not enough memory\n");
        return false;
    }

    s.offers      = bigger;
    s.offer_count = kept;

    for(uint32_t i = 0; i < r->index.count; i++) s.offers[s.offer_count++] = (offer){&r->index.entries[i], r};

    return true;
}

// ----- The commands

/** PKG INSTALL /DEBUG: the debug packages of the installed packages @p names, matching their versions. */
static int install_debug(char **names, int count)
{
    pkg_info *debug  = infos_of(s.debug_offers, s.debug_offer_count);
    offer    *list   = calloc((size_t)count + 1, sizeof(offer));
    uint32_t  n      = 0;
    uint64_t  total  = 0;
    int       result = PKG_EXIT_DONE;

    if(!debug || !list)
    {
        free(debug), free(list);
        pkg_out("There is not enough memory\n");
        return PKG_EXIT_ERROR;
    }

    for(int i = 0; i < count && result == PKG_EXIT_DONE; i++)
    {
        // The package, or its debug package by its name.
        char        base[PKG_NAME_MAX], name[PKG_NAME_MAX];
        const char *package = names[i];

        if(!pkg_db_find(&s.db, package) && pkg_is_debug(package, base, sizeof(base))) package = base;

        const pkg_record *r = pkg_db_find(&s.db, package);

        if(!r)
        {
            pkg_out("%s is not installed: install it first, then its debug package\n", package);
            result = PKG_EXIT_ERROR;
            break;
        }

        if(!pkg_debug_name(r->manifest.name, name, sizeof(name)))
        {
            pkg_out("%s has no debug package\n", r->manifest.name);
            result = PKG_EXIT_ERROR;
            break;
        }

        const pkg_record *was   = pkg_db_find(&s.db, name);
        long              found = pkg_debug_find(debug, s.debug_offer_count, r->manifest.name, r->manifest.version);

        if(was && was->complete && !pkg_version_compare(was->manifest.version, r->manifest.version) && !s.force)
        {
            pkg_out("%s %s is installed already\n", was->manifest.name, was->manifest.version);
            continue;
        }

        if(found < 0)
        {
            pkg_out("No debug repository has %s %s, for the version of %s installed\n", name, r->manifest.version,
                    r->manifest.name);
            result = PKG_EXIT_ERROR;
            break;
        }

        list[n++] = s.debug_offers[found];
        total += s.debug_offers[found].entry->size;
    }

    if(result == PKG_EXIT_DONE && n)
    {
        pkg_out("Debug packages to install:\n");

        for(uint32_t i = 0; i < n; i++)
            pkg_out("  %-16s %-12s %8s\n", list[i].entry->name, list[i].entry->version, size_of(list[i].entry));

        char question[80];

        snprintf(question, sizeof(question), "Install them, %s to read", amount(total));

        if(!ask(question))
            result = PKG_EXIT_STOPPED;
        else
            for(uint32_t i = 0; i < n && result == PKG_EXIT_DONE; i++)
                if(!install_offer(&list[i])) result = PKG_EXIT_ERROR;
    }

    free(debug), free(list);
    return result;
}

static int cmd_install(char **names, int count)
{
    if(!count)
    {
        pkg_out("Give the packages to install\n");
        return PKG_EXIT_SYNTAX;
    }

    if(s.debug) return install_debug(names, count);

    char (*held)[PKG_NAME_MAX] = calloc((size_t)count, PKG_NAME_MAX);

    if(!held || !offer_files(names, count, held))
    {
        free(held);
        return PKG_EXIT_ERROR;
    }

    const char **wanted = calloc((size_t)count, sizeof(char *));
    uint32_t     n      = 0;

    for(int i = 0; i < count; i++)
    {
        const offer      *o   = pkg_find_offer(&s, names[i]);
        const pkg_record *was = pkg_db_find(&s.db, names[i]);

        char base[PKG_NAME_MAX];

        if(!o && pkg_is_debug(names[i], base, sizeof(base)))
        {
            pkg_out("%s is a debug package: PKG INSTALL /DEBUG %s installs it\n", names[i], base);
            return PKG_EXIT_ERROR;
        }

        if(!o)
        {
            pkg_out("No repository has %s\n", names[i]);
            return PKG_EXIT_ERROR;
        }

        // What is installed, complete and in the newest version, is left alone.
        if(was && was->complete && pkg_version_compare(was->manifest.version, o->entry->version) >= 0 && !s.force)
        {
            pkg_out("%s %s is installed already\n", was->manifest.name, was->manifest.version);
            continue;
        }

        wanted[n++] = names[i];
    }

    int result = n ? install_names(wanted, n) : PKG_EXIT_DONE;

    free(wanted);
    free(held);
    return result;
}

int pkg_install_names(const char *const *names, uint32_t count) { return install_names(names, count); }

static int cmd_upgrade(char **names, int count)
{
    const char **wanted = calloc(s.db.count + 1, sizeof(char *));
    uint32_t     n      = 0;

    for(uint32_t i = 0; i < s.db.count; i++)
    {
        const pkg_record *r     = &s.db.records[i];
        const offer      *o     = pkg_find_offer(&s, r->manifest.name);
        bool              named = !count;

        for(int j = 0; j < count; j++) named = named || !pkg_name_compare(names[j], r->manifest.name);

        if(named && o && (pkg_version_compare(o->entry->version, r->manifest.version) > 0 || !r->complete))
            wanted[n++] = r->manifest.name;
    }

    if(!n)
    {
        pkg_out("Everything is up to date\n");
        free(wanted);
        return PKG_EXIT_DONE;
    }

    int result = install_names(wanted, n);

    free(wanted);
    return result;
}

static int cmd_remove(char **names, int count)
{
    if(!count)
    {
        pkg_out("Give the packages to remove\n");
        return PKG_EXIT_SYNTAX;
    }

    // Each package with its debug package, when that is installed and not named already: it goes first.
    pkg_info    *installed      = installed_infos();
    const char **list           = calloc((size_t)count * 2 + 1, sizeof(char *));
    char (*debug)[PKG_NAME_MAX] = calloc((size_t)count + 1, PKG_NAME_MAX);
    uint32_t n                  = 0;

    if(!installed || !list || !debug)
    {
        free(installed), free(list), free(debug);
        pkg_out("There is not enough memory\n");
        return PKG_EXIT_ERROR;
    }

    for(int i = 0; i < count; i++)
    {
        bool named = false;

        if(pkg_debug_name(names[i], debug[i], PKG_NAME_MAX) && pkg_db_find(&s.db, debug[i]))
            for(int j = 0; j < count && !named; j++) named = !pkg_name_compare(names[j], debug[i]);
        else
            named = true;

        if(!named) list[n++] = debug[i];

        list[n++] = names[i];
    }

    pkg_problem problem;
    char        message[300];

    pkg_resolve_status status = pkg_resolve_remove_list(installed, s.db.count, list, n, &problem);

    free(installed);

    if(status != PKG_RESOLVE_OK)
    {
        pkg_resolve_message(status, &problem, message, sizeof(message));
        pkg_out("%s\n", message);
        free(list), free(debug);
        return PKG_EXIT_ERROR;
    }

    pkg_out("Packages to remove:");

    for(uint32_t i = 0; i < n; i++) pkg_out(" %s", list[i]);

    pkg_out("\n");

    int result = PKG_EXIT_DONE;

    if(!ask("Remove them"))
        result = PKG_EXIT_STOPPED;
    else
    {
        for(uint32_t i = 0; i < n && result == PKG_EXIT_DONE; i++)
            if(!remove_one(list[i])) result = PKG_EXIT_ERROR;

        search_paths();
    }

    free(list), free(debug);
    return result;
}

int pkg_remove_names(char **names, int count) { return cmd_remove(names, count); }

static int cmd_list(bool available, bool upgrades)
{
    if(!available)
    {
        if(!s.db.count) pkg_out("No package is installed\n");

        for(uint32_t i = 0; i < s.db.count; i++)
        {
            const pkg_record *r     = &s.db.records[i];
            const offer      *o     = pkg_find_offer(&s, r->manifest.name);
            bool              newer = o && pkg_version_compare(o->entry->version, r->manifest.version) > 0;

            if(upgrades && !newer) continue;

            pkg_out("%-16s %-12s %-40.40s%s%s\n", r->manifest.name, r->manifest.version, r->manifest.title,
                    r->complete ? "" : " (incomplete)", newer ? " (upgrade)" : "");
        }

        return PKG_EXIT_DONE;
    }

    if(!s.offer_count) pkg_out("No repository offers packages\n");

    for(uint32_t i = 0; i < s.offer_count; i++)
    {
        const pkg_index_entry *e   = s.offers[i].entry;
        const pkg_record      *was = pkg_db_find(&s.db, e->name);

        pkg_out("%-16s %-12s %8s  %-27.27s %s\n", e->name, e->version, size_of(e), e->title,
                !was                                                         ? ""
                : pkg_version_compare(e->version, was->manifest.version) > 0 ? "(upgrade)"
                                                                             : "(installed)");
    }

    return PKG_EXIT_DONE;
}

static void dependencies(const char *label, const pkg_dependency *list, uint32_t count)
{
    char text[PKG_TEXT_MAX];

    pkg_dependencies_format(list, count, text, sizeof(text));

    if(text[0]) pkg_out("%-13s%s\n", label, text);
}

static int cmd_info(char **names, int count)
{
    for(int i = 0; i < count; i++)
    {
        const pkg_record *r = pkg_db_find(&s.db, names[i]);
        const offer      *o = pkg_find_offer(&s, names[i]);

        if(!r && !o)
        {
            pkg_out("%s is neither installed nor in a repository\n", names[i]);
            return PKG_EXIT_ERROR;
        }

        const char *name = r ? r->manifest.name : o->entry->name;

        pkg_out("%sPackage:     %s (%s)\n", i ? "\n" : "", name,
                (r ? r->kind : o->entry->kind) == PKG_KIND_FREEDOS ? "FreeDOS" : "DOS64");
        pkg_out("Title:       %s\n", r ? r->manifest.title : o->entry->title);
        pkg_out("Description: %s\n", r ? r->manifest.description : o->entry->description);
        pkg_out("Group:       %s\n", r ? r->manifest.group : o->entry->group);
        pkg_out("Licenses:    %s\n", r ? r->manifest.licenses : o->entry->licenses);

        if(r)
            pkg_out("Installed:   %s, %u files%s\n", r->manifest.version, r->manifest.file_count,
                    r->complete ? "" : ", incomplete");

        if(o) pkg_out("Available:   %s, %s, from %s\n", o->entry->version, size_of(o->entry), o->from->name);

        dependencies("Depends:", r ? r->manifest.depends : o->entry->depends,
                     r ? r->manifest.depend_count : o->entry->depend_count);
        dependencies("Conflicts:", r ? r->manifest.conflicts : o->entry->conflicts,
                     r ? r->manifest.conflict_count : o->entry->conflict_count);

        if(r && r->manifest.repository[0]) pkg_out("Source:      %s, %s\n", r->manifest.repository, r->manifest.commit);
    }

    return PKG_EXIT_DONE;
}

static bool contains(const char *text, const char *what)
{
    size_t n = strlen(what);

    for(; *text; text++)
        if(!dos64_strnicmp(text, what, n)) return true;

    return false;
}

static int cmd_search(char **words, int count)
{
    int found = 0;

    if(!count)
    {
        pkg_out("Give the words to search for\n");
        return PKG_EXIT_SYNTAX;
    }

    // Every word, in the name, title or description; each package once, its newest offer, or as installed.
    for(uint32_t i = 0; i <= s.offer_count + s.db.count; i++)
    {
        const char *name, *version, *title, *description;

        if(i < s.offer_count)
        {
            const pkg_index_entry *e = s.offers[i].entry;

            if(pkg_find_offer(&s, e->name)->entry != e) continue;

            name = e->name, version = e->version, title = e->title, description = e->description;
        }
        else if(i - s.offer_count < s.db.count)
        {
            const pkg_manifest *m = &s.db.records[i - s.offer_count].manifest;

            if(pkg_find_offer(&s, m->name)) continue;

            name = m->name, version = m->version, title = m->title, description = m->description;
        }
        else
            break;

        bool all = true;

        for(int w = 0; w < count && all; w++)
            all = contains(name, words[w]) || contains(title, words[w]) || contains(description, words[w]);

        if(!all) continue;

        pkg_out("%-16s %-12s %s%s\n", name, version, title, pkg_db_find(&s.db, name) ? " (installed)" : "");
        found++;
    }

    if(!found) pkg_out("No package matches\n");

    return found ? PKG_EXIT_DONE : PKG_EXIT_ERROR;
}

static int cmd_verify(char **names, int count)
{
    int damaged = 0;

    for(uint32_t i = 0; i < s.db.count; i++)
    {
        const pkg_record *r     = &s.db.records[i];
        bool              named = !count;

        for(int j = 0; j < count; j++) named = named || !pkg_name_compare(names[j], r->manifest.name);

        if(!named) continue;

        pkg_report report;

        pkg_verify_files(&s.target, r, &report);
        pkg_out("%-16s %s\n", r->manifest.name,
                !r->complete           ? "incomplete: install it again, or remove it"
                : report.damaged.count ? "changed or missing files:"
                                       : "as installed");

        for(uint32_t j = 0; j < report.damaged.count; j++) pkg_out("  %c:\\%s\n", s.drive, report.damaged.paths[j]);

        damaged += report.damaged.count || !r->complete;
        pkg_report_free(&report);
    }

    return damaged ? PKG_EXIT_ERROR : PKG_EXIT_DONE;
}

static int cmd_files(char **names, int count)
{
    for(int i = 0; i < count; i++)
    {
        const pkg_record *r = pkg_db_find(&s.db, names[i]);

        if(!r)
        {
            pkg_out("%s is not installed\n", names[i]);
            return PKG_EXIT_ERROR;
        }

        for(uint32_t j = 0; j < r->manifest.file_count; j++) pkg_out("%c:\\%s\n", s.drive, r->manifest.files[j].path);
    }

    return count ? PKG_EXIT_DONE : PKG_EXIT_SYNTAX;
}

static int cmd_owner(char **paths, int count)
{
    for(int i = 0; i < count; i++)
    {
        const char *path = paths[i];

        // A path on the drive, with or without its letter and root.
        if(isalpha((unsigned char)path[0]) && path[1] == ':') path += 2;

        while(*path == '\\' || *path == '/') path++;

        char normal[PKG_PATH_MAX];

        snprintf(normal, sizeof(normal), "%s", path);

        for(char *p = normal; *p; p++)
            if(*p == '/') *p = '\\';

        const pkg_record *r = pkg_db_owner(&s.db, normal);

        pkg_out("%c:\\%s: %s\n", s.drive, normal, r ? r->manifest.name : "no package");
    }

    return count ? PKG_EXIT_DONE : PKG_EXIT_SYNTAX;
}

/** Adds, before saving them, the repositories FDNPKG.CFG at @p location names, as @p prefix-GROUP. */
static bool add_fdnpkg(const char *prefix, const char *location)
{
    char *text = pkg_read_location(&s, location);

    if(!text)
    {
        pkg_out("%s cannot be read\n", location);
        return false;
    }

    char (*locations)[PKG_PATH_MAX] = calloc(MAX_REPOSITORIES, PKG_PATH_MAX);
    int found = locations ? fdnpkg_repositories(text, locations[0], PKG_PATH_MAX, MAX_REPOSITORIES) : 0;

    free(text);

    for(int i = 0; i < found; i++)
    {
        char name[PKG_NAME_MAX];
        bool there = false;

        fdnpkg_repository_name(prefix, locations[i], name, sizeof(name));

        // A repository listed already, by its name or its location, stays as it is.
        for(int j = 0; j < s.repository_count && !there; j++)
            there = !dos64_stricmp(s.repositories[j].name, name) ||
                    !dos64_stricmp(s.repositories[j].location, locations[i]);

        if(there)
        {
            pkg_out("%-16s %s is there already\n", name, locations[i]);
            continue;
        }

        if(s.repository_count == MAX_REPOSITORIES)
        {
            pkg_out("%-16s %s cannot be added: there are %d repositories\n", name, locations[i], MAX_REPOSITORIES);
            continue;
        }

        repository *r = &s.repositories[s.repository_count++];

        memset(r, 0, sizeof(*r));
        snprintf(r->name, sizeof(r->name), "%s", name);
        snprintf(r->location, sizeof(r->location), "%s", locations[i]);
        pkg_out("%-16s %s\n", r->name, r->location);
    }

    free(locations);

    if(!found) pkg_out("%s names no repository (REPO lines)\n", location);

    return found > 0;
}

/** Writes the repositories to PKG.INI, saying so when it cannot. */
static bool save_repositories(void)
{
    if(pkg_save_repositories(&s)) return true;

    pkg_out("%c:\\%s cannot be written\n", s.drive, PKG_SETTINGS);
    return false;
}

bool pkg_add_repository(const char *name, const char *location, bool debug)
{
    size_t length = strlen(location);

    // FreeDOS's FDNPKG.CFG: the repositories its REPO lines name, as NAME-GROUP, none of debug packages.
    if(length > 4 && !dos64_stricmp(location + length - 4, ".CFG"))
    {
        if(debug)
        {
            pkg_out("FreeDOS's repositories have no debug packages\n");
            return false;
        }

        return add_fdnpkg(name, location) && save_repositories();
    }

    if(s.repository_count == MAX_REPOSITORIES || !name[0] || strlen(name) >= PKG_NAME_MAX || !location[0] ||
       length >= PKG_PATH_MAX)
    {
        pkg_out("The repository cannot be added\n");
        return false;
    }

    for(int i = 0; i < s.repository_count; i++)
        if(!dos64_stricmp(s.repositories[i].name, name))
        {
            pkg_out("There is a repository named %s already\n", name);
            return false;
        }

    repository *r = &s.repositories[s.repository_count++];

    memset(r, 0, sizeof(*r));
    snprintf(r->name, sizeof(r->name), "%s", name);
    snprintf(r->location, sizeof(r->location), "%s", location);
    r->debug = debug;

    // Without the separator at its end, as PKG.INI's are read.
    for(size_t n = strlen(r->location); n > 3 && (r->location[n - 1] == '\\' || r->location[n - 1] == '/'); n--)
        r->location[n - 1] = '\0';

    return save_repositories();
}

bool pkg_remove_repository(const char *name)
{
    int i = 0;

    while(i < s.repository_count && dos64_stricmp(s.repositories[i].name, name)) i++;

    if(i == s.repository_count)
    {
        pkg_out("There is no repository named %s\n", name);
        return false;
    }

    pkg_index_free(&s.repositories[i].index);
    memmove(&s.repositories[i], &s.repositories[i + 1], (size_t)(s.repository_count - i - 1) * sizeof(repository));
    s.repository_count--;
    return save_repositories();
}

static int cmd_repositories(char **words, int count)
{
    if(!count || !dos64_stricmp(words[0], "LIST"))
    {
        if(!s.repository_count) pkg_out("No repository: PKG REPO ADD name location adds one\n");

        for(int i = 0; i < s.repository_count; i++)
        {
            const repository *r = &s.repositories[i];

            pkg_out("%-16s %-40s %s%s\n", r->name, r->location,
                    !r->loaded    ? "not usable"
                    : r->verified ? "signed"
                                  : "unsigned",
                    r->debug ? ", debug packages" : "");
        }

        return PKG_EXIT_DONE;
    }

    bool ok;

    if(!dos64_stricmp(words[0], "ADD") && count == 3)
        ok = pkg_add_repository(words[1], words[2], s.debug);
    else if(!dos64_stricmp(words[0], "REMOVE") && count == 2)
        ok = pkg_remove_repository(words[1]);
    else
    {
        pkg_out("PKG REPO [LIST | ADD [/DEBUG] name location | ADD prefix FDNPKG.CFG | REMOVE name]\n");
        return PKG_EXIT_SYNTAX;
    }

    return ok ? PKG_EXIT_DONE : PKG_EXIT_ERROR;
}

static int cmd_update(void)
{
    uint32_t upgrades = 0;

    for(int i = 0; i < s.repository_count; i++)
    {
        const repository *r = &s.repositories[i];

        if(r->loaded)
            pkg_out("%-16s %u %spackages, %s\n", r->name, r->index.count, r->debug ? "debug " : "",
                    r->verified ? "signed" : "unsigned");
    }

    for(uint32_t i = 0; i < s.db.count; i++)
    {
        const offer *o = pkg_find_offer(&s, s.db.records[i].manifest.name);

        upgrades += o && pkg_version_compare(o->entry->version, s.db.records[i].manifest.version) > 0;
    }

    pkg_out("%u upgrades: PKG UPGRADE installs them\n", upgrades);
    return PKG_EXIT_DONE;
}

static void usage(void)
{
    pkg_out("Installs, upgrades and removes DOS64's and FreeDOS's packages.\n\n"
            "PKG [/UNSIGNED]\n"
            "PKG INSTALL package|file... [/Y] [/FORCE] [/SOURCES] [/UNSIGNED]\n"
            "PKG INSTALL /DEBUG package... [/Y] [/FORCE] [/UNSIGNED]\n"
            "PKG UPGRADE [package...] [/Y] [/UNSIGNED]\n"
            "PKG REMOVE package... [/Y]\n"
            "PKG LIST [/AVAILABLE | /UPGRADES]\n"
            "PKG INFO package...\n"
            "PKG SEARCH word...\n"
            "PKG VERIFY [package...]\n"
            "PKG FILES package...\n"
            "PKG OWNER file...\n"
            "PKG UPDATE\n"
            "PKG REPO [LIST | ADD [/DEBUG] name location | ADD prefix FDNPKG.CFG |\n"
            "          REMOVE name]\n\n"
            "  /Y          Does not ask before installing or removing.\n"
            "  /FORCE      Writes over files of no package, and installs again.\n"
            "  /SOURCES    Installs a FreeDOS package's sources too.\n"
            "  /UNSIGNED   Uses unsigned repositories and installs unsigned packages.\n"
            "  /AVAILABLE  Lists the packages the repositories offer.\n"
            "  /UPGRADES   Lists the installed packages that have upgrades.\n"
            "  /DEBUG      Installs the debug packages of installed packages, for their\n"
            "              versions; with REPO ADD, adds a repository of debug packages.\n\n"
            "Without a command, PKG opens its screens, to look through the packages, mark\n"
            "them, and install, upgrade or remove them together.\n"
            "A package may be named by its file, as D:\\DEBUG.ZIP, to install it from there.\n"
            "The repositories are in \\DOS64\\PKG.INI, directories or http:// and https://\n"
            "addresses, DOS64's or FreeDOS's; without any, PKG uses \\PACKAGES on the drives\n"
            "that have it, as DOS64's CD does, and when the network is set up, DOS64's own\n"
            "repository. UPDATE fetches the network repositories' indexes again. DOS64\n"
            "itself is upgraded, but never removed. Debug packages, NAME-DBG, are upgraded\n"
            "and removed with their packages.\n");
}

int main(int argc, char **argv)
{
    char *words[64];
    int   count     = 0;
    bool  available = false, upgrades = false;

    if(argc >= 2 && !strcmp(argv[1], "/?"))
    {
        usage();
        return PKG_EXIT_DONE;
    }

    // Without a command, PKG's screens, with the switches they take.
    const char *command = argc >= 2 && argv[1][0] != '/' ? argv[1] : NULL;

    for(int i = command ? 2 : 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!strcmp(a, "/?"))
        {
            usage();
            return PKG_EXIT_DONE;
        }

        if(!dos64_stricmp(a, "/Y"))
            s.yes = true;
        else if(!dos64_stricmp(a, "/FORCE"))
            s.force = true;
        else if(!dos64_stricmp(a, "/SOURCES"))
            s.sources = true;
        else if(!dos64_stricmp(a, "/UNSIGNED"))
            s.allow_unsigned = true;
        else if(!dos64_stricmp(a, "/AVAILABLE"))
            available = true;
        else if(!dos64_stricmp(a, "/UPGRADES"))
            upgrades = true;
        else if(!dos64_stricmp(a, "/DEBUG"))
            s.debug = true;
        else if(a[0] == '/')
        {
            pkg_out("Invalid switch - %s\n", a);
            return PKG_EXIT_SYNTAX;
        }
        else if(count < 64)
            words[count++] = argv[i];
    }

    s.drive = boot_drive();
    pkg_dos64_target(&s.target, &s.drive);

    if(pkg_db_load(&s.target, &s.db) != PKG_OK)
    {
        pkg_out("The records of the installed packages, in %c:\\%s, cannot be read\n", s.drive, PKG_RECORDS);
        return PKG_EXIT_ERROR;
    }

    if(!command)
    {
        if(count)
        {
            pkg_out("Unknown command - %s: PKG /? lists them\n", words[0]);
            return PKG_EXIT_SYNTAX;
        }

        return pkg_tui(&s);
    }

    // Only the commands that offer or install read the repositories' indexes; REPO only changes their list.
    bool repo    = !dos64_stricmp(command, "REPO");
    bool indexes = !repo || !count || !dos64_stricmp(words[0], "LIST");
    bool needs   = dos64_stricmp(command, "FILES") && dos64_stricmp(command, "OWNER") &&
                   dos64_stricmp(command, "VERIFY") && dos64_stricmp(command, "REMOVE");

    s.refresh = !dos64_stricmp(command, "UPDATE");

    if(needs) pkg_load_repositories(&s, !dos64_stricmp(command, "LIST") && !available, indexes);

    if(!dos64_stricmp(command, "INSTALL")) return cmd_install(words, count);
    if(!dos64_stricmp(command, "UPGRADE")) return cmd_upgrade(words, count);
    if(!dos64_stricmp(command, "REMOVE")) return cmd_remove(words, count);
    if(!dos64_stricmp(command, "LIST")) return cmd_list(available, upgrades);
    if(!dos64_stricmp(command, "INFO")) return cmd_info(words, count);
    if(!dos64_stricmp(command, "SEARCH")) return cmd_search(words, count);
    if(!dos64_stricmp(command, "VERIFY")) return cmd_verify(words, count);
    if(!dos64_stricmp(command, "FILES")) return cmd_files(words, count);
    if(!dos64_stricmp(command, "OWNER")) return cmd_owner(words, count);
    if(!dos64_stricmp(command, "UPDATE")) return cmd_update();
    if(!dos64_stricmp(command, "REPO")) return cmd_repositories(words, count);

    pkg_out("Unknown command - %s: PKG /? lists them\n", command);
    return PKG_EXIT_SYNTAX;
}