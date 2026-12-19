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

#define MAX_REPOSITORIES 16

/// PKG's settings, on the drive DOS64 started from: the repositories, as "name=location" in [Repositories].
#define PKG_SETTINGS "DOS64\\PKG.INI"

/// The public keys PKG trusts to sign repositories.
#define PKG_KEYS "DOS64\\PKGKEYS"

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

    // Switches.
    bool yes;             ///< /Y: does not ask.
    bool allow_unsigned;  ///< /UNSIGNED.
    bool force;           ///< /FORCE.
    bool sources;         ///< /SOURCES: FreeDOS's sources too.
} pkg_state;

/** The target that installs on @p drive through DOS64's system calls. */
void pkg_dos64_target(pkg_target *target, char *drive);

/** A path on the drive, "C:\path". */
void pkg_full_path(const pkg_state *s, const char *path, char *out, size_t size);

/** Reads the repositories of PKG.INI, or finds \PACKAGES on the drives when it names none, and their indexes. */
void pkg_load_repositories(pkg_state *s, bool quiet);

/** Writes the repositories to PKG.INI; false when it cannot. */
bool pkg_save_repositories(const pkg_state *s);

/** The newest offer of @p name, or NULL. */
const offer *pkg_find_offer(const pkg_state *s, const char *name);

#endif  // DOS64_PKG_PKG_H