// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file drives.c
 * @brief Every drive letter: its kind, file system, label, serial number, free space and model, and the SUBST, JOIN
 * and ASSIGN in effect.
 *
 * DRIVES [/F] leaves out the floppy drives without /F, which would ask for their diskettes.
 */

#include <stdio.h>

#include <dos64.h>

/**
 * The critical-error handler: an empty CD-ROM drive, or a disk that went away, is "not ready". Answering Fail makes
 * the call return an error, which the list shows, where DOS64 would otherwise ask the user "Abort, Retry, Fail?".
 */
static int fail(const dos64_critical_error *error)
{
    (void)error;

    return DOS64_CRITICAL_FAIL;
}

int main(int argc, char **argv)
{
    static const char *const kinds[]  = {"?", "Floppy", "Fixed", "CD-ROM", "RAM", "Network"};
    int                      floppies = argc > 1 && !dos64_stricmp(argv[1], "/F");

    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)fail);

    // Making the current drive current again gives the number of drive letters, LASTDRIVE's.
    int64_t current = dos64_get_drive();
    int64_t letters = dos64_set_drive((int)current);

    printf("Current drive %c:, %lld drive letters\n\n", (int)('A' + current), (long long)letters);
    printf("Drive Kind     File system  Label            Serial     Free of total\n");

    for(int drive = 1; drive <= letters; drive++)
    {
        char letter = (char)('A' + drive - 1);

        // A joined drive is no drive of its own: it is a directory of another.
        char path[DOS64_DIRECTORY_MAX];

        if(dos64_join_path(drive, path, sizeof(path)) >= 0)
        {
            printf("%c:    joined to %s\n", letter, path);
            continue;
        }

        if(!floppies && drive <= 2) continue;

        dos64_drive_info info;
        int64_t          r = dos64_get_drive_info(drive, &info);

        if(r == -DOS64_E_INVALID_DRIVE) continue;

        if(r < 0)
        {
            printf("%c:    not ready (error %lld)\n", letter, (long long)-r);
            continue;
        }

        uint64_t total = info.clusters * info.cluster_size, free = info.free_clusters * info.cluster_size;

        printf("%c:    %-8s %-12s %-16s %04X-%04X %6llu of %llu MB\n", letter, kinds[info.kind <= 5 ? info.kind : 0],
               info.filesystem, info.label[0] ? info.label : "(none)", info.serial >> 16, info.serial & 0xFFFF,
               (unsigned long long)(free >> 20), (unsigned long long)(total >> 20));

        // SUBST and ASSIGN, which DOS's own commands set, as a program sees them.
        if(info.flags & DOS64_DRIVE_FLAG_SUBST && dos64_subst_path(drive, path, sizeof(path)) >= 0)
            printf("      a SUBST drive for %s\n", path);

        int64_t to = dos64_assigned(drive);

        if(to > 0) printf("      ASSIGNed to %c:\n", (int)('A' + to - 1));

        // The model of the disk it is on, as the disk names itself.
        char model[DOS64_DISK_MODEL_SIZE];

        if(dos64_get_disk_model(drive, model, sizeof(model)) >= 0) printf("      on %s\n", model);
    }

    return 0;
}