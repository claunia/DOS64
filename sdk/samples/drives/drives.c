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
 * @brief Every drive letter: its kind, file system, label, serial number, free space, whether it keeps long names and
 * its disk can be removed, its model, and the SUBST, JOIN and ASSIGN in effect; and a removable disk ejected safely.
 *
 * DRIVES [/F] leaves out the floppy drives without /F, which would ask for their diskettes. DRIVES /E d: removes the
 * disk of drive d:, such as a USB flash drive, safely, as EJECT does.
 */

#include <stdio.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

/**
 * Whether a file system keeps long names: "yes", "no", or "?" for ISO 9660, whose Joliet or Rock Ridge extensions
 * have them and whose plain discs do not. DOS64 has no call that says it, so it is told by the file system's name.
 * Programs use long names on every drive all the same: where they are not kept, DOS64 gives the 8.3 name.
 */
static const char *long_names(const char *filesystem)
{
    static const char *const short_only[] = {"High Sierra", "CD-i"};

    for(size_t i = 0; i < sizeof(short_only) / sizeof(short_only[0]); i++)
        if(!strcmp(filesystem, short_only[i])) return "no";

    return strcmp(filesystem, "ISO9660") ? "yes" : "?";
}

/**
 * The critical-error handler: an empty CD-ROM drive, or a disk that went away, is "not ready". Answering Fail makes
 * the call return an error, which the list shows, where DOS64 would otherwise ask the user "Abort, Retry, Fail?".
 */
static int fail(const dos64_critical_error *error)
{
    (void)error;

    return DOS64_CRITICAL_FAIL;
}

/**
 * Removes the disk of @p drive safely: DOS64 writes out and dismounts each of its volumes, tells the disk to eject its
 * media and takes its drive letters away until it comes back. It refuses for the disk DOS64 started from, and while
 * files are open on the disk.
 */
static int eject(const char *argument)
{
    int drive = (argument[0] | 0x20) - 'a' + 1;

    if(drive < 1 || drive > 26 || argument[1] != ':')
    {
        printf("DRIVES /E d:, the drive to eject\n");
        return 1;
    }

    // Drive IOCTLs take a drive, 1 for A:, where the others take a handle.
    dos64_disk_info disk;

    memset(&disk, 0, sizeof(disk));

    if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)(uintptr_t)&disk) < 0 || !disk.removable)
    {
        printf("%c: is not on a removable disk\n", 'A' + drive - 1);
        return 1;
    }

    int64_t r = dos64_ioctl(drive, DOS64_IOCTL_REMOVE_DISK, 0);

    if(r == -DOS64_E_ACCESS_DENIED)
        printf("%c: cannot be removed now: files are open on it, or DOS64 started from it\n", 'A' + drive - 1);
    else if(r < 0)
        printf("%c: could not be removed: error %lld\n", 'A' + drive - 1, (long long)-r);
    else
        printf("%c: was removed safely: its disk can be unplugged\n", 'A' + drive - 1);

    return r < 0;
}

int main(int argc, char **argv)
{
    static const char *const kinds[]  = {"?", "Floppy", "Fixed", "CD-ROM", "RAM", "Network"};
    int                      floppies = argc > 1 && !dos64_stricmp(argv[1], "/F");

    if(argc > 2 && !dos64_stricmp(argv[1], "/E")) return eject(argv[2]);

    dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, (void *)fail);

    // Making the current drive current again gives the number of drive letters, LASTDRIVE's.
    int64_t current = dos64_get_drive();
    int64_t letters = dos64_set_drive((int)current);

    printf("Current drive %c:, %lld drive letters\n\n", (int)('A' + current), (long long)letters);
    printf("Drive Kind     File system  Label            Serial    Long names  Free of total\n");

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

        printf("%c:    %-8s %-12s %-16s %04X-%04X %-4s %8llu of %llu MB\n", letter,
               kinds[info.kind <= 5 ? info.kind : 0], info.filesystem, info.label[0] ? info.label : "(none)",
               info.serial >> 16, info.serial & 0xFFFF, long_names(info.filesystem), (unsigned long long)(free >> 20),
               (unsigned long long)(total >> 20));

        // SUBST and ASSIGN, which DOS's own commands set, as a program sees them.
        if(info.flags & DOS64_DRIVE_FLAG_SUBST && dos64_subst_path(drive, path, sizeof(path)) >= 0)
            printf("      a SUBST drive for %s\n", path);

        int64_t to = dos64_assigned(drive);

        if(to > 0) printf("      ASSIGNed to %c:\n", (int)('A' + to - 1));

        // The model of the disk it is on, as the disk names itself.
        char model[DOS64_DISK_MODEL_SIZE];

        if(dos64_get_disk_model(drive, model, sizeof(model)) >= 0) printf("      on %s\n", model);

        // Whether its disk can be taken away, as a USB flash drive: DRIVES /E removes it safely first.
        dos64_disk_info disk;

        memset(&disk, 0, sizeof(disk));

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)(uintptr_t)&disk) >= 0 && disk.removable)
            printf("      on a removable disk: DRIVES /E %c: ejects it\n", letter);
    }

    return 0;
}