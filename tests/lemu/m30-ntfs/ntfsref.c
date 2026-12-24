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
 * @file ntfsref.c
 * @brief Writes the files of the NTFS reader's test image (tests/unit/ntfs/images/content.h) into a directory.
 *
 * A host tool of the M30 NTFS scenario: mkntfsdisk.py builds and runs it, and hashes what it writes, so that DOS64's
 * MD5DEEP can check every file NTFS.IFS reads from the image, and every copy XCOPY makes of them.
 *
 * Usage: ntfsref <directory>
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "content.h"

/** Makes the directories of @p path below @p root, then writes the file. */
static void write_file(const char *root, const char *path, enum ntfs_test_kind kind, uint32_t seed, uint32_t size)
{
    char full[1024];

    snprintf(full, sizeof(full), "%s/%s", root, path);

    for(char *slash = strchr(full + strlen(root) + 1, '/'); slash; slash = strchr(slash + 1, '/'))
    {
        *slash = '\0';
        mkdir(full, 0755);
        *slash = '/';
    }

    FILE    *file = fopen(full, "wb");
    uint8_t *data = malloc(size ? size : 1);

    if(!file || !data)
    {
        fprintf(stderr, "ntfsref: cannot write %s: %s\n", full, strerror(errno));
        exit(1);
    }

    ntfs_test_fill(kind, seed, 0, data, size);
    fwrite(data, 1, size, file);
    fclose(file);
    free(data);
}

int main(int argc, char **argv)
{
    if(argc != 2)
    {
        fprintf(stderr, "usage: ntfsref <directory>\n");
        return 2;
    }

    mkdir(argv[1], 0755);

    for(size_t i = 0; i < sizeof(ntfs_test_files) / sizeof(ntfs_test_files[0]); i++)
        write_file(argv[1], ntfs_test_files[i].path, ntfs_test_files[i].kind, (uint32_t)i, ntfs_test_files[i].size);

    for(unsigned i = 0; i < NTFS_TEST_MANY; i++)
    {
        char path[64], name[32];

        ntfs_test_many_name(i, name, sizeof(name));
        snprintf(path, sizeof(path), "MANY/%s", name);
        write_file(argv[1], path, NTFS_TEST_TEXT, 1000 + i, 50 + i % 100);
    }

    return 0;
}