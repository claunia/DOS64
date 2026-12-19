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
 * @file index.h
 * @brief A repository's index, INDEX.INI, and its signature, INDEX.SIG; and FreeDOS's package descriptions, LSM files,
 * from which a FreeDOS package's entry in the index is made.
 *
 * A repository is a directory holding DOS64's packages (NAME.PKG) and FreeDOS's (NAME.ZIP) side by side, and the
 * index, a [Package] section for each:
 *
 *     [Repository]
 *     Title=DOS64 0.1.0
 *
 *     [Package]
 *     Name=SDK
 *     Kind=DOS64
 *     Version=0.1.0
 *     File=SDK.PKG
 *     Size=92105164
 *     SHA256=<64 hexadecimal digits>
 *     Title=DOS64 SDK
 *     Description=clang, lld, ...
 *     Group=Development
 *     Licenses=Apache-2.0 WITH LLVM-exception, ...
 *     Depends=DOS64
 *     Conflicts=
 *
 * INDEX.SIG holds the ECDSA P-256 signature of the index's SHA-256, by the key whose ID it gives: the first 16 bytes,
 * in hexadecimal, of the SHA-256 of the public key's DER form. Each package file is signed too, on its own, in the same
 * way: FILE.SIG beside it, as SDK.PKG.SIG, signs the file's SHA-256, so that a package is checked whatever brought it.
 *
 *     Key=<32 hexadecimal digits>
 *     Signature=<the signature's DER form, in hexadecimal>
 *
 * A FreeDOS repository is one group of FreeDOS's packages in a directory, as 1.3/base, with NAME.zip and index.gz, its
 * index in gzip: a line "FD-REPOv1", the build time, the group and the number of packages, separated by tabs, then a
 * line for each package with its name, version, description and its file's CRC-32 in hexadecimal. It gives neither
 * the file's size nor its SHA-256 nor any dependencies, and is not signed.
 */

#ifndef DOS64_PKG_INDEX_H
#define DOS64_PKG_INDEX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <pkg/manifest.h>
#include <pkg/zip.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define PKG_INDEX_FILE     "INDEX.INI"
#define PKG_SIGNATURE_FILE "INDEX.SIG"

/// A FreeDOS repository's index, as FreeDOS's servers name it.
#define PKG_FREEDOS_INDEX_FILE "index.gz"

/// What a package file's signature is named after: the file's name with this after it.
#define PKG_SIGNATURE_EXTENSION ".SIG"

    typedef enum
    {
        PKG_KIND_DOS64,   ///< NAME.PKG, with its PACKAGE.INI.
        PKG_KIND_FREEDOS  ///< NAME.ZIP, as FreeDOS's repositories have them.
    } pkg_kind;

    /** A package of a repository, as its index lists it. */
    typedef struct
    {
        char            name[PKG_NAME_MAX];
        pkg_kind        kind;
        char            version[PKG_VERSION_MAX];
        char            file[PKG_PATH_MAX];  ///< Relative to the repository.
        uint64_t        size;
        uint8_t         sha256[32];
        uint32_t        crc32;     ///< The file's CRC-32, when only that is known, as FreeDOS's index gives it.
        bool            crc_only;  ///< Only crc32 checks the file: size is 0 and sha256 zeros, as nothing gives them.
        char            title[128];
        char            description[PKG_TEXT_MAX];
        char            group[64];
        char            licenses[PKG_TEXT_MAX];
        pkg_dependency *depends, *conflicts;
        uint32_t        depend_count, conflict_count;
    } pkg_index_entry;

    typedef struct
    {
        char             title[128];
        pkg_index_entry *entries;
        uint32_t         count, capacity;
    } pkg_index;

    void pkg_index_init(pkg_index *index);

    void pkg_index_free(pkg_index *index);

    /** Reads an index; false with what is wrong, and on which line, in @p error. */
    bool pkg_index_parse(const char *text, pkg_index *index, char *error, size_t error_size);

    /** The index as text, from malloc; NULL without memory. */
    char *pkg_index_format(const pkg_index *index);

    /** Adds an entry, a copy of @p entry with its own dependencies; false without memory. */
    bool pkg_index_add(pkg_index *index, const pkg_index_entry *entry);

    /** The entry made from a DOS64 package's manifest, the archive's file, size and SHA-256 aside. */
    void pkg_index_entry_of(const pkg_manifest *manifest, pkg_index_entry *entry);

    /**
     * The entry of the package in @p zip, without its file, size and SHA-256: a DOS64 package's from its PACKAGE.INI,
     * or a FreeDOS package's, named @p name, from its APPINFO\NAME.LSM, or the only LSM file in APPINFO when that has
     * none. False, with why in @p error, when it cannot be read.
     */
    bool pkg_index_entry_of_zip(const pkg_zip *zip, pkg_kind kind, const char *name, pkg_index_entry *entry,
                                char *error, size_t error_size);

    /**
     * Reads a FreeDOS repository's index, index.gz once it is decompressed, into @p index: each package FreeDOS's,
     * named in capitals, its file NAME.zip as the server names it, checked by its CRC-32. False with what is wrong, and
     * on which line, in @p error.
     */
    bool pkg_freedos_index_parse(const char *text, pkg_index *index, char *error, size_t error_size);

    /** Frees what an entry made outside an index holds. */
    void pkg_index_entry_free(pkg_index_entry *entry);

    /** The newest entry named @p name, or NULL. */
    const pkg_index_entry *pkg_index_find(const pkg_index *index, const char *name);

    // ----- FreeDOS's LSM files

    /** What an LSM file says of a package. */
    typedef struct
    {
        char title[128];
        char version[PKG_VERSION_MAX];
        char description[PKG_TEXT_MAX];
        char copying[PKG_TEXT_MAX];  ///< Copying-policy.
        char site[PKG_PATH_MAX];     ///< Primary-site.
    } pkg_lsm;

    /**
     * Reads an LSM file: "Begin3", "Field: value" lines, a value going on in the lines that start with blanks after it,
     * and "End". False when it is not one, or has no version.
     */
    bool pkg_lsm_parse(const char *text, pkg_lsm *lsm);

    // ----- Signatures

    /** The ID of a public key, in PEM or DER, as INDEX.SIG names it, 32 hexadecimal digits; false if it is not one. */
    bool pkg_key_id(const uint8_t *key, size_t size, char id[33]);

    /** Fills @p buffer with random bytes; non-zero on failure, as mbedTLS's RNG callbacks are. */
    typedef int (*pkg_random)(void *context, unsigned char *buffer, size_t size);

    /**
     * Signs @p data with the private key @p key, in PEM, and writes INDEX.SIG's text to @p out, from malloc; false when
     * the key cannot be read or used.
     */
    bool pkg_sign(const uint8_t *data, size_t size, const uint8_t *key, size_t key_size, pkg_random random,
                  void *context, char **out);

    /** Whether INDEX.SIG's @p signature, a string, signs @p data with the public key @p key, in PEM or DER. */
    bool pkg_verify(const uint8_t *data, size_t size, const char *signature, const uint8_t *key, size_t key_size);

    /** As pkg_sign(), for data whose SHA-256 is @p digest, as a package file's, which is not held in memory whole. */
    bool pkg_sign_digest(const uint8_t digest[32], const uint8_t *key, size_t key_size, pkg_random random,
                         void *context, char **out);

    /** As pkg_verify(), for data whose SHA-256 is @p digest. */
    bool pkg_verify_digest(const uint8_t digest[32], const char *signature, const uint8_t *key, size_t key_size);

    /**
     * Makes a new key pair, the private key and the public one in PEM, from malloc; false when it cannot. A host
     * tool's: DOS64 verifies, the build signs.
     */
    bool pkg_make_key(pkg_random random, void *context, char **private_pem, char **public_pem);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_PKG_INDEX_H