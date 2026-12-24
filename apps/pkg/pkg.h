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
 * @file pkg.h
 * @brief PKG's state: the drive its packages are installed on, its repositories and what they offer.
 */

#ifndef DOS64_PKG_PKG_H
#define DOS64_PKG_PKG_H

#include <stdbool.h>
#include <stdint.h>

#include <pkg/index.h>
#include <pkg/install.h>

#define MAX_REPOSITORIES 32

/**
 * PKG's settings, on the drive DOS64 started from: the repositories, as "name=location" in [Repositories], and those of
 * debug packages in [Debug repositories].
 */
#define PKG_SETTINGS "DOS64\\PKG.INI"

/// The public keys PKG trusts to sign repositories.
#define PKG_KEYS "DOS64\\PKGKEYS"

/// Where the indexes of network repositories, and the packages downloaded from them, are kept.
#define PKG_CACHE "DOS64\\PKGCACHE"

/// DOS64's own repository, used when the network is set up and PKG.INI names none.
#define PKG_DEFAULT_NAME "DOS64"
#define PKG_DEFAULT_URL  "https://claunia.com/dos64/packages"

/// PKG's exit codes.
#define PKG_EXIT_DONE    0
#define PKG_EXIT_ERROR   1
#define PKG_EXIT_SYNTAX  2
#define PKG_EXIT_STOPPED 3

typedef struct
{
    char      name[PKG_NAME_MAX];
    char      location[PKG_PATH_MAX];  ///< A directory, as X:\PACKAGES.
    bool      loaded;                  ///< Its index was read and trusted.
    bool      verified;                ///< Its index's signature was verified; false when unsigned and allowed.
    bool      freedos;                 ///< A FreeDOS repository, with index.gz rather than INDEX.INI.
    bool      files;                   ///< The packages named by their files on the command line, not a repository.
    bool      debug;                   ///< Of debug packages, NAME-DBG, which are not offered with the others.
    pkg_index index;
} repository;

/** A package a repository offers. */
typedef struct
{
    const pkg_index_entry *entry;
    const repository      *from;
} offer;

typedef struct
{
    char       drive;  ///< DOS64's: the packages are installed there.
    pkg_target target;
    pkg_db     db;

    repository repositories[MAX_REPOSITORIES];
    int        repository_count;
    offer     *offers;
    uint32_t   offer_count;
    offer     *debug_offers;  ///< The debug repositories' packages, apart from the offers.
    uint32_t   debug_offer_count;

    // Switches.
    bool yes;             ///< /Y: does not ask.
    bool allow_unsigned;  ///< /UNSIGNED.
    bool force;           ///< /FORCE.
    bool sources;         ///< /SOURCES: FreeDOS's sources too.
    bool refresh;         ///< UPDATE: the network repositories' indexes are fetched again.
    bool debug;           ///< /DEBUG: INSTALL installs debug packages, REPO ADD adds a repository of them.
} pkg_state;

/** The target that installs on @p drive through DOS64's system calls. */
void pkg_dos64_target(pkg_target *target, char *drive);

/** A path on the drive, "C:\path". */
void pkg_full_path(const pkg_state *s, const char *path, char *out, size_t size);

/**
 * Reads the repositories of PKG.INI, or finds \PACKAGES on the drives and DOS64's own when it names none, and with
 * @p indexes their indexes.
 */
void pkg_load_repositories(pkg_state *s, bool quiet, bool indexes);

/** Writes the repositories to PKG.INI; false when it cannot. */
bool pkg_save_repositories(const pkg_state *s);

/** Whether a key of \DOS64\PKGKEYS verifies @p signature, INDEX.SIG's text, of the data whose SHA-256 is @p digest. */
bool pkg_trusted(const pkg_state *s, const uint8_t digest[32], const char *signature);

/** The signature of the package @p file of repository @p r, FILE.SIG's text, from malloc; NULL when it has none. */
char *pkg_fetch_signature(const pkg_state *s, const repository *r, const char *file);

/**
 * The package @p file of repository @p r, as a local path in @p out: the file in a directory, or for a network
 * repository the copy downloaded into the cache, resuming one cut short. False, having said why, when it cannot be had.
 */
bool pkg_fetch(const pkg_state *s, const repository *r, const char *file, char *out, size_t size);

/**
 * Adds PATH %PATH%;X:\FREEDOS\BIN to AUTOEXEC.BAT when a FreeDOS package is installed and it lacks the line, or takes
 * the line out when none is: 1 when added, 2 when taken out, 0 when it was as it should be, -1 when it cannot be
 * written.
 */
int pkg_freedos_path(const pkg_state *s);

/**
 * Adds PATH %PATH%;X:\APPS\BIN to AUTOEXEC.BAT when an installed package has files in \APPS\BIN, the additional
 * programs' executables (D247), and it lacks the line, or takes the line out when none has; returns as
 * pkg_freedos_path.
 */
int pkg_apps_path(const pkg_state *s);

/**
 * The lines of @p size bytes of @p text, CONFIG.SYS's or with @p autoexec AUTOEXEC.BAT's, with those that load a
 * driver an upgrade renamed (SMB.SYS, now SMB.IFS, D392) rewritten to load the new one, from malloc; @p changed gets
 * how many were. NULL when there is no memory.
 */
char *pkg_rename_drivers(const char *text, size_t size, bool autoexec, size_t *out_size, unsigned *changed);

/**
 * Rewrites DOS64's CONFIG.SYS and AUTOEXEC.BAT as pkg_rename_drivers() says, after DOS64 is installed: @p results gets
 * for each the lines changed, 0 for none, or -1 when it cannot be read or written. True when any was changed.
 */
int pkg_renamed_drivers(const pkg_state *s, int results[2]);

/**
 * Adds to CONFIG.SYS the IFS= lines of FAT.IFS, EXFAT.IFS, UDF.IFS and CDFS.IFS that it lacks, at its start, the
 * drive's own file system's first, once DOS64 is upgraded from a version that read those file systems itself (D392): 1
 * when lines were added, 0 when it had them all, -1 when it cannot be written.
 */
int pkg_file_systems(const pkg_state *s);

/**
 * The text of the file at @p location, a path or an http:// or https:// address, from malloc; NULL, having said why
 * when it could not be fetched, when it cannot be had.
 */
char *pkg_read_location(const pkg_state *s, const char *location);

/**
 * Says something to the user, as printf() does: on the console, or to the hook while PKG's screens are open, which
 * shows it in their way.
 */
void pkg_out(const char *format, ...) __attribute__((format(printf, 1, 2)));

/** Where pkg_out() sends its text instead of the console, when set. */
extern void (*pkg_out_hook)(const char *text);

/** How far a step has got, @p done of @p total, under @p what: to the hook when set, else on the console's line. */
void pkg_show_progress(const char *what, uint64_t done, uint64_t total);

/** Where pkg_show_progress() goes instead of the console, when set. */
extern void (*pkg_progress_hook)(const char *what, uint64_t done, uint64_t total);

/**
 * Adds the repository @p name at @p location to PKG.INI, with @p debug as one of debug packages, or with an FDNPKG.CFG
 * every repository it names, as @p name-GROUP; false, having said why, when it cannot.
 */
bool pkg_add_repository(const char *name, const char *location, bool debug);

/** Takes the repository @p name out of PKG.INI; false, having said why, when it cannot. */
bool pkg_remove_repository(const char *name);

/**
 * Installs or upgrades @p names, and the packages they need, as PKG INSTALL does: after asking, unless /Y; a
 * PKG_EXIT_* code.
 */
int pkg_install_names(const char *const *names, uint32_t count);

/** Removes @p names as PKG REMOVE does: after asking, unless /Y; a PKG_EXIT_* code. */
int pkg_remove_names(char **names, int count);

/**
 * Reads the repositories and their indexes again, freeing those read before, with @p refresh fetching the network's
 * again, as UPDATE does; and the records of the installed packages.
 */
void pkg_reload(pkg_state *s, bool refresh);

/** PKG's screens, PKG without a command: the packages to look through, mark, install, upgrade and remove. */
int pkg_tui(pkg_state *s);

/** The newest offer of @p name, or NULL. */
const offer *pkg_find_offer(const pkg_state *s, const char *name);

#endif  // DOS64_PKG_PKG_H