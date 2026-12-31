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
 * @file mztest.c
 * @brief Runtime test of the SDK's minizip-ng: ZIP archives of files written and extracted by each method, encrypted
 * and not, with their dates and attributes, by its own API and by zlib's minizip's.
 *
 * It works in MZTEST.DIR, in the current directory, which it removes unless its first argument is KEEP, for the
 * archives to be read by another program. Prints "mztest: ok" when everything matches, else what failed; the exit code
 * is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <mz.h>
#include <mz_crypt.h>
#include <mz_os.h>
#include <mz_strm.h>
#include <mz_strm_os.h>
#include <mz_zip.h>
#include <mz_zip_rw.h>
#include <unzip.h>
#include <zip.h>

#define DIRECTORY "MZTEST.DIR"
#define SIZE      (300 * 1024)

/** A name longer than 8.3, with a character of code page 437, the U with diaeresis, and one it lacks, the euro. */
#define LONG_NAME "\xC3\x9C" "ber lange Dateinamen \xE2\x82\xAC.txt"

static unsigned char data[SIZE], back[SIZE];
static int           failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("mztest: %s failed\n", what);
    failures++;
}

static int write_file(const char *path, const void *from, int32_t size)
{
    void *stream = mz_stream_os_create();
    int   ok     = mz_stream_open(stream, path, MZ_OPEN_MODE_CREATE | MZ_OPEN_MODE_WRITE) == MZ_OK &&
             mz_stream_write(stream, from, size) == size;

    ok &= mz_stream_close(stream) == MZ_OK;
    mz_stream_delete(&stream);
    return ok;
}

/** Whether the file has @p size bytes, those of @p with. */
static int same_file(const char *path, const void *with, int32_t size)
{
    void *stream = mz_stream_os_create();
    int   ok     = mz_os_get_file_size(path) == size && mz_stream_open(stream, path, MZ_OPEN_MODE_READ) == MZ_OK &&
             mz_stream_read(stream, back, SIZE) == size && !memcmp(back, with, (size_t)size);

    mz_stream_close(stream);
    mz_stream_delete(&stream);
    return ok;
}

/** Removes a directory and all in it. */
static void remove_tree(const char *path)
{
    DIR           *dir = mz_os_open_dir(path);
    struct dirent *entry;
    char           name[1024];

    while(dir && (entry = mz_os_read_dir(dir)))
    {
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        snprintf(name, sizeof(name), "%s\\%s", path, entry->d_name);

        if(mz_os_is_dir(name) == MZ_OK)
            remove_tree(name);
        else
        {
            mz_os_set_file_attribs(name, 0);
            mz_os_unlink(name);
        }
    }

    if(dir) mz_os_close_dir(dir);

    mz_os_unlink(path);
}

/** Archives IN, extracts it in @p name's own directory, and compares; @p password is NULL for none. */
static void round_trip(const char *name, uint16_t method, const char *password, uint8_t aes)
{
    char zip[64], out[64], path[128];

    snprintf(zip, sizeof(zip), DIRECTORY "\\%s.ZIP", name);
    snprintf(out, sizeof(out), DIRECTORY "\\%s", name);

    void *writer = mz_zip_writer_create();

    mz_zip_writer_set_compress_method(writer, method);
    mz_zip_writer_set_password(writer, password);
    mz_zip_writer_set_aes(writer, aes);

    int ok = mz_zip_writer_open_file(writer, zip, 0, 0) == MZ_OK &&
             mz_zip_writer_add_path(writer, DIRECTORY "\\IN", DIRECTORY "\\IN", 0, 1) == MZ_OK;

    ok &= mz_zip_writer_close(writer) == MZ_OK;
    mz_zip_writer_delete(&writer);

    void *reader = mz_zip_reader_create();

    if(password)
    {
        // The wrong password first: AES knows it, and the older encryption nearly always.
        mz_zip_reader_set_password(reader, "wrong");
        check(mz_zip_reader_open_file(reader, zip) == MZ_OK &&
                  mz_zip_reader_locate_entry(reader, "DATA.BIN", 1) == MZ_OK &&
                  mz_zip_reader_entry_save_buffer(reader, back, SIZE) != MZ_OK,
              "refusing the wrong password");
        mz_zip_reader_close(reader);
    }

    mz_zip_reader_set_password(reader, password);
    ok = ok && mz_zip_reader_open_file(reader, zip) == MZ_OK;

    mz_zip_file *info = NULL;

    ok = ok && mz_zip_reader_locate_entry(reader, "SUB/" LONG_NAME, 0) == MZ_OK &&
         mz_zip_reader_entry_get_info(reader, &info) == MZ_OK && MZ_HOST_SYSTEM(info->version_madeby) == 0;
    ok = ok && mz_zip_reader_save_all(reader, out) == MZ_OK;
    mz_zip_reader_close(reader);
    mz_zip_reader_delete(&reader);

    snprintf(path, sizeof(path), "%s\\DATA.BIN", out);
    ok = ok && same_file(path, data, SIZE);

    time_t   modified = 0, created = 0, was = 0;
    uint32_t attributes = 0;

    mz_os_get_file_date(path, &modified, NULL, &created);
    mz_os_get_file_date(DIRECTORY "\\IN\\DATA.BIN", &was, NULL, NULL);
    ok = ok && was && modified / 2 == was / 2 && !mz_os_get_file_attribs(path, &attributes) &&
         attributes & DOS64_ATTR_HIDDEN && attributes & DOS64_ATTR_READ_ONLY;
    snprintf(path, sizeof(path), "%s\\SUB\\" LONG_NAME, out);
    ok = ok && same_file(path, "short", 5);
    snprintf(path, sizeof(path), "%s\\EMPTY", out);
    ok = ok && mz_os_is_dir(path) == MZ_OK;
    check(ok, name);
}

/** Published vectors, which a mistake that writing and reading share does not pass. */
static void check_crypt(void)
{
    static const uint8_t derived[] = {0x4b, 0x00, 0x79, 0x01, 0xb7, 0x65, 0x48, 0x9a, 0xbe, 0xad,
                                      0x49, 0xd9, 0x26, 0xf7, 0x21, 0xd0, 0x65, 0xa4, 0x29, 0xc1};
    static const uint8_t sha256[]  = {0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40,
                                      0xde, 0x5d, 0xae, 0x22, 0x23, 0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17,
                                      0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad};
    static const uint8_t block[]   = {0x03, 0x88, 0xda, 0xce, 0x60, 0xb6, 0xa3, 0x92,
                                      0xf3, 0x28, 0xc2, 0xb9, 0x71, 0xb2, 0xfe, 0x78};
    static const uint8_t tag[]     = {0xab, 0x6e, 0x47, 0xd4, 0x2c, 0xec, 0x13, 0xbd,
                                      0xf5, 0x3a, 0x67, 0xb2, 0x12, 0x57, 0xbd, 0xdf};
    static const uint8_t zero[16];
    uint8_t              made[32], text[16] = {0}, made_tag[16];

    // RFC 6070's third.
    check(mz_crypt_pbkdf2((const uint8_t *)"password", 8, (const uint8_t *)"salt", 4, 4096, made, 20) == MZ_OK &&
              !memcmp(made, derived, 20),
          "PBKDF2");

    void *sha = mz_crypt_sha_create();

    mz_crypt_sha_set_algorithm(sha, MZ_HASH_SHA256);
    check(mz_crypt_sha_begin(sha) == MZ_OK && mz_crypt_sha_update(sha, "abc", 3) == 3 &&
              mz_crypt_sha_end(sha, made, sizeof(made)) == MZ_OK && !memcmp(made, sha256, 32),
          "SHA-256");
    mz_crypt_sha_delete(&sha);

    // The GCM specification's test case 2, encrypted, decrypted, and refused with another tag.
    void *aes = mz_crypt_aes_create();

    mz_crypt_aes_set_mode(aes, MZ_AES_MODE_GCM);
    check(mz_crypt_aes_set_encrypt_key(aes, zero, 16, zero, 12) == MZ_OK &&
              mz_crypt_aes_encrypt(aes, NULL, 0, text, 16) == 16 &&
              mz_crypt_aes_encrypt_final(aes, NULL, 0, made_tag, 16) == 0 && !memcmp(text, block, 16) &&
              !memcmp(made_tag, tag, 16),
          "AES-GCM");
    check(mz_crypt_aes_set_decrypt_key(aes, zero, 16, zero, 12) == MZ_OK &&
              mz_crypt_aes_decrypt(aes, NULL, 0, text, 16) == 16 && !memcmp(text, zero, 16) &&
              mz_crypt_aes_decrypt_final(aes, NULL, 0, tag, 16) == 0,
          "AES-GCM's decryption");
    made_tag[0] ^= 1;
    check(mz_crypt_aes_set_decrypt_key(aes, zero, 16, zero, 12) == MZ_OK &&
              mz_crypt_aes_decrypt_final(aes, NULL, 0, made_tag, 16) < 0,
          "refusing AES-GCM's wrong tag");
    mz_crypt_aes_delete(&aes);
}

/** An entry named in code page 437, as DOS's archivers did, extracted by its characters. */
static void check_code_page(void)
{
    mz_zip_file info   = {.filename = "\x81\x9C.TXT", .compression_method = MZ_COMPRESS_METHOD_STORE};
    void       *writer = mz_zip_writer_create();
    int         ok     = mz_zip_writer_open_file(writer, DIRECTORY "\\437.ZIP", 0, 0) == MZ_OK &&
             mz_zip_writer_add_buffer(writer, "437", 3, &info) == MZ_OK;

    ok &= mz_zip_writer_close(writer) == MZ_OK;
    mz_zip_writer_delete(&writer);

    void *reader = mz_zip_reader_create();

    mz_zip_reader_set_encoding(reader, MZ_ENCODING_CODEPAGE_437);
    ok = ok && mz_zip_reader_open_file(reader, DIRECTORY "\\437.ZIP") == MZ_OK &&
         mz_zip_reader_save_all(reader, DIRECTORY "\\437") == MZ_OK;
    mz_zip_reader_close(reader);
    mz_zip_reader_delete(&reader);
    check(ok && same_file(DIRECTORY "\\437\\\xC3\xBC\xC2\xA3.TXT", "437", 3), "a name in code page 437");
}

/** zlib's minizip's API, and an archive that another entry is added to. */
static void check_compat(void)
{
    zip_fileinfo info = {0};
    zipFile      zip  = zipOpen64(DIRECTORY "\\OLD.ZIP", APPEND_STATUS_CREATE);
    int          ok   = zip &&
             zipOpenNewFileInZip64(zip, "first", &info, NULL, 0, NULL, 0, NULL, Z_DEFLATED, 9, 1) == ZIP_OK &&
             zipWriteInFileInZip(zip, data, SIZE) == ZIP_OK && zipCloseFileInZip(zip) == ZIP_OK;

    ok = zip && zipClose(zip, "a comment") == ZIP_OK && ok;
    zip = zipOpen64(DIRECTORY "\\OLD.ZIP", APPEND_STATUS_ADDINZIP);
    ok  = ok && zip && zipOpenNewFileInZip64(zip, "second", &info, NULL, 0, NULL, 0, NULL, 0, 0, 0) == ZIP_OK &&
         zipWriteInFileInZip(zip, "two", 3) == ZIP_OK && zipCloseFileInZip(zip) == ZIP_OK;
    ok = zip && zipClose(zip, NULL) == ZIP_OK && ok;

    unzFile           unz = unzOpen64(DIRECTORY "\\OLD.ZIP");
    unz_global_info64 global;

    memset(back, 0, sizeof(back));
    ok = ok && unz && unzGetGlobalInfo64(unz, &global) == UNZ_OK && global.number_entry == 2 &&
         unzLocateFile(unz, "first", 1) == UNZ_OK && unzOpenCurrentFile(unz) == UNZ_OK &&
         unzReadCurrentFile(unz, back, SIZE) == SIZE && !memcmp(back, data, SIZE) &&
         unzCloseCurrentFile(unz) == UNZ_OK && unzLocateFile(unz, "second", 1) == UNZ_OK &&
         unzOpenCurrentFile(unz) == UNZ_OK && unzReadCurrentFile(unz, back, SIZE) == 3 && !memcmp(back, "two", 3);

    if(unz) unzClose(unz);

    check(ok, "minizip's old API");
}

int main(int argc, char **argv)
{
    static const struct
    {
        const char *name;
        uint16_t    method;
        const char *password;
        uint8_t     aes;
    } archives[] = {
        {"STORE", MZ_COMPRESS_METHOD_STORE, NULL, 0},      {"DEFLATE", MZ_COMPRESS_METHOD_DEFLATE, NULL, 0},
        {"BZIP2", MZ_COMPRESS_METHOD_BZIP2, NULL, 0},      {"ZSTD", MZ_COMPRESS_METHOD_ZSTD, NULL, 0},
        {"LZMA", MZ_COMPRESS_METHOD_LZMA, NULL, 0},        {"XZ", MZ_COMPRESS_METHOD_XZ, NULL, 0},
        {"PKCRYPT", MZ_COMPRESS_METHOD_DEFLATE, "dos", 0}, {"AES", MZ_COMPRESS_METHOD_DEFLATE, "dos", 1},
    };
    unsigned random = 1;

    // Half of it compresses.
    for(int i = 0; i < SIZE; i++)
    {
        random  = random * 1103515245 + 12345;
        data[i] = i < SIZE / 2 ? (unsigned char)(random >> 16) : (unsigned char)"minizip-ng "[i % 11];
    }

    remove_tree(DIRECTORY);
    check(mz_dir_make(DIRECTORY "\\IN\\SUB") == MZ_OK && mz_dir_make(DIRECTORY "/IN/EMPTY") == MZ_OK, "directories");
    check(write_file(DIRECTORY "\\IN\\DATA.BIN", data, SIZE) &&
              write_file(DIRECTORY "\\IN\\SUB\\" LONG_NAME, "short", 5),
          "writing files");

    time_t then = 1000000000;
    time_t now  = 0;

    check(mz_os_set_file_date(DIRECTORY "\\IN\\DATA.BIN", then, 0, 0) == MZ_OK &&
              mz_os_get_file_date(DIRECTORY "\\IN\\DATA.BIN", &now, NULL, NULL) == MZ_OK && now / 2 == then / 2,
          "a file's date");
    mz_os_set_file_attribs(DIRECTORY "\\IN\\DATA.BIN", DOS64_ATTR_HIDDEN | DOS64_ATTR_READ_ONLY);

    char temporary[260] = "";

    check(mz_os_get_temp_path(temporary, sizeof(temporary), "mz_") == MZ_OK && mz_os_file_exists(temporary) == MZ_OK &&
              mz_os_unlink(temporary) == MZ_OK && mz_os_file_exists(temporary) != MZ_OK,
          "a temporary file");
    check(mz_os_path_same_fs(DIRECTORY, ".") == MZ_OK, "two paths in a drive");
    check(mz_os_unlink("*.*") != MZ_OK, "refusing to delete by wildcards");
    check_crypt();

    for(size_t i = 0; i < sizeof(archives) / sizeof(*archives); i++)
        round_trip(archives[i].name, archives[i].method, archives[i].password, archives[i].aes);

    check_code_page();
    check_compat();

    if(argc < 2 || dos64_stricmp(argv[1], "KEEP")) remove_tree(DIRECTORY);

    if(!failures) printf("mztest: ok\n");

    return failures;
}