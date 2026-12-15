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
 * @file mkimage.c
 * @brief Host tool that builds DOS64 disk, floppy and CD images from a staging directory.
 *
 * Usage:
 *   mkimage disk   --output <file> --root <dir> [--size <MiB>] [--fs fat12|fat16|fat32|exfat] [--type <hex>]
 *                  [--label <name>]
 *   mkimage floppy --output <file> --root <dir> [--label <name>]
 *   mkimage iso    --output <file> --root <dir> [--label <name>]
 *
 * disk writes an MBR with one partition starting at 1 MiB, of type EFI System (0xEF) for FAT and 0x07 for exFAT
 * unless --type is given. floppy writes a 1.44 MB FAT12 image without a partition table. iso writes an ISO9660 image
 * with Joliet and Rock Ridge names and an El Torito EFI boot image holding the EFI directory of the root.
 *
 * Filesystems are formatted and filled through lib/fs. The ISO9660 image itself is still made by xorriso, until lib/fs
 * can write one. Directories are copied in name order and dated by SOURCE_DATE_EPOCH when it is set, so that the
 * same files give the same images.
 */

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <fs/format.h>
#include <fs/fs.h>

extern char **environ;

#define SECTOR_SIZE      512
#define PARTITION_OFFSET (1024 * 1024)

typedef struct
{
    const char *command;
    const char *output;
    const char *root;
    const char *label;
    unsigned    size_mib;
    const char *fs;  ///< "fat12", "fat16", "fat32" or "exfat"; NULL chooses by size.
    int         type;
} options;

static void usage(void)
{
    fputs("usage: mkimage disk   --output <file> --root <dir> [--size <MiB>] [--fs fat12|fat16|fat32|exfat] "
          "[--type <hex>] [--label <name>]\n"
          "       mkimage floppy --output <file> --root <dir> [--label <name>]\n"
          "       mkimage iso    --output <file> --root <dir> [--label <name>]\n",
          stderr);
}

/** Runs a program and waits for it. Returns true when it exits with status 0. */
static bool run(char *const argv[])
{
    pid_t pid;
    int   status;
    int   err = posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);

    if(err)
    {
        fprintf(stderr, "mkimage: cannot run %s: %s\n", argv[0], strerror(err));
        return false;
    }

    if(waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
    {
        fprintf(stderr, "mkimage: %s failed\n", argv[0]);
        return false;
    }

    return true;
}

// A part of an image file as an fs_device.

typedef struct
{
    int      fd;
    uint64_t offset;  ///< In bytes.
} image_part;

static bool part_read(void *context, uint64_t sector, uint32_t count, void *buffer)
{
    const image_part *p      = context;
    size_t            length = (size_t)count * SECTOR_SIZE;

    return pread(p->fd, buffer, length, (off_t)(p->offset + sector * SECTOR_SIZE)) == (ssize_t)length;
}

static bool part_write(void *context, uint64_t sector, uint32_t count, const void *buffer)
{
    const image_part *p      = context;
    size_t            length = (size_t)count * SECTOR_SIZE;

    return pwrite(p->fd, buffer, length, (off_t)(p->offset + sector * SECTOR_SIZE)) == (ssize_t)length;
}

/** The date of the files: SOURCE_DATE_EPOCH when it is set, otherwise now, in local time. */
static void part_now(fs_time *t)
{
    const char *epoch = getenv("SOURCE_DATE_EPOCH");
    time_t      when  = epoch ? (time_t)strtoll(epoch, NULL, 10) : time(NULL);
    struct tm   local;

    if(epoch)
        gmtime_r(&when, &local);
    else
        localtime_r(&when, &local);

    t->year       = (uint16_t)(local.tm_year + 1900);
    t->month      = (uint8_t)(local.tm_mon + 1);
    t->day        = (uint8_t)local.tm_mday;
    t->hour       = (uint8_t)local.tm_hour;
    t->minute     = (uint8_t)local.tm_min;
    t->second     = (uint8_t)(local.tm_sec > 59 ? 59 : local.tm_sec);
    t->hundredths = 0;
}

static fs_device part_device(image_part *part, uint64_t bytes)
{
    fs_device device = {0};

    device.sector_size = SECTOR_SIZE;
    device.sectors     = bytes / SECTOR_SIZE;
    device.read        = part_read;
    device.write       = part_write;
    device.context     = part;
    device.allocate    = malloc;
    device.free        = free;
    device.codepage    = nls_codepage_find(437);
    device.now         = part_now;

    return device;
}

/** Opens @p path as a new image file of @p bytes, filled with zeros. */
static int create_image(const char *path, uint64_t bytes)
{
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);

    if(fd < 0 || ftruncate(fd, (off_t)bytes))
    {
        fprintf(stderr, "mkimage: cannot create %s: %s\n", path, strerror(errno));

        if(fd >= 0) close(fd);

        return -1;
    }

    return fd;
}

static bool check(fs_status status, const char *what, const char *path)
{
    if(status == FS_OK) return true;

    fprintf(stderr, "mkimage: %s%s%s: %s\n", what, path ? " " : "", path ? path : "", fs_status_text(status));

    return false;
}

static bool copy_file(fs_volume *volume, const fs_entry *directory, const char *name, const char *path)
{
    fs_entry entry;
    fs_file *file;
    int      fd = open(path, O_RDONLY);

    if(fd < 0)
    {
        fprintf(stderr, "mkimage: cannot open %s: %s\n", path, strerror(errno));
        return false;
    }

    bool ok = check(volume->driver->create(volume, directory, name, 0, &entry), "cannot create", path) &&
              check(volume->driver->file_open(volume, &entry, &file), "cannot open", path);

    if(ok)
    {
        static char buffer[1 << 16];
        uint64_t    offset = 0;
        ssize_t     n;

        while(ok && (n = read(fd, buffer, sizeof(buffer))) > 0)
        {
            size_t done;

            ok = check(volume->driver->file_write(file, offset, buffer, (size_t)n, &done), "cannot write", path);
            offset += (uint64_t)n;
        }

        volume->driver->file_close(file);
    }

    close(fd);

    return ok;
}

/** Copies the entries of the host directory @p path, in name order, into @p directory of a volume. */
static bool copy_tree(fs_volume *volume, const fs_entry *directory, const char *path)
{
    struct dirent **names;
    int             count = scandir(path, &names, NULL, alphasort);

    if(count < 0)
    {
        fprintf(stderr, "mkimage: cannot open %s: %s\n", path, strerror(errno));
        return false;
    }

    bool ok = true;

    for(int i = 0; i < count; i++)
    {
        const char *name = names[i]->d_name;
        char        child[4096];
        struct stat st;

        if(ok && strcmp(name, ".") && strcmp(name, ".."))
        {
            snprintf(child, sizeof(child), "%s/%s", path, name);

            if(stat(child, &st))
            {
                fprintf(stderr, "mkimage: %s: %s\n", child, strerror(errno));
                ok = false;
            }
            else if(S_ISDIR(st.st_mode))
            {
                fs_entry made;

                ok = check(volume->driver->create(volume, directory, name, FS_ATTR_DIRECTORY, &made), "cannot create",
                           child) &&
                     copy_tree(volume, &made, child);
            }
            else if(S_ISREG(st.st_mode))
                ok = copy_file(volume, directory, name, child);
        }

        free(names[i]);
    }

    free(names);

    return ok;
}

/** Mounts a freshly formatted device and copies @p root into it. */
static bool fill(fs_device *device, const char *root, const char *copy_as)
{
    fs_volume *volume;
    fs_entry   top;

    if(!check(fs_mount(device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, NULL}, &volume),
              "cannot mount the new filesystem", NULL))
        return false;

    bool ok = check(volume->driver->root(volume, &top), "cannot open the root directory", NULL);

    // With copy_as, the root directory itself goes in under that name.
    if(ok && copy_as)
        ok = check(volume->driver->create(volume, &top, copy_as, FS_ATTR_DIRECTORY, &top), "cannot create", copy_as);

    ok = ok && copy_tree(volume, &top, root);
    ok = check(volume->driver->flush(volume), "cannot flush", NULL) && ok;

    fs_unmount(volume);

    return ok;
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/** Writes an MBR with one partition from 1 MiB to the end. CHS fields hold the "beyond CHS" marker. */
static bool write_mbr(int fd, uint64_t disk_bytes, uint8_t type)
{
    uint8_t  mbr[SECTOR_SIZE] = {0};
    uint8_t *entry            = mbr + 446;

    entry[0] = 0x80;  // Active, so legacy tools treat it as the system partition.
    entry[1] = 0xFE;
    entry[2] = 0xFF;
    entry[3] = 0xFF;
    entry[4] = type;
    entry[5] = 0xFE;
    entry[6] = 0xFF;
    entry[7] = 0xFF;
    put_le32(entry + 8, PARTITION_OFFSET / SECTOR_SIZE);
    put_le32(entry + 12, (uint32_t)((disk_bytes - PARTITION_OFFSET) / SECTOR_SIZE));
    mbr[510] = 0x55;
    mbr[511] = 0xAA;

    return pwrite(fd, mbr, sizeof(mbr), 0) == (ssize_t)sizeof(mbr);
}

/** Formats a device as @p fs ("fat12", "fat16", "fat32", "exfat", or NULL for FAT by size). */
static bool format(const fs_device *device, const char *fs, const char *label, uint64_t hidden)
{
    if(fs && !strcmp(fs, "exfat"))
    {
        fs_exfat_format_options o = {.label = label, .hidden = hidden};

        return check(fs_exfat_format(device, &o), "cannot format", NULL);
    }

    fs_fat_format_options o = {.label = label, .hidden = hidden};

    if(fs) o.type = (uint32_t)strtoul(fs + 3, NULL, 10);

    return check(fs_fat_format(device, &o), "cannot format", NULL);
}

static int make_disk(const options *opt)
{
    unsigned size  = opt->size_mib ? opt->size_mib : 64;
    bool     exfat = opt->fs && !strcmp(opt->fs, "exfat");

    if(size < 2)
    {
        fputs("mkimage: the disk must be at least 2 MiB\n", stderr);
        return 1;
    }

    uint64_t   bytes = (uint64_t)size << 20;
    int        fd    = create_image(opt->output, bytes);
    image_part part  = {fd, PARTITION_OFFSET};

    if(fd < 0) return 1;

    fs_device device = part_device(&part, bytes - PARTITION_OFFSET);
    bool ok = write_mbr(fd, bytes,
                        (uint8_t)(opt->type >= 0 ? opt->type
                                  : exfat        ? 0x07
                                                 : 0xEF)) &&
              format(&device, opt->fs, opt->label, PARTITION_OFFSET / SECTOR_SIZE) && fill(&device, opt->root, NULL);

    ok = close(fd) == 0 && ok;

    return ok ? 0 : 1;
}

static int make_floppy(const options *opt)
{
    int        fd   = create_image(opt->output, 1474560);
    image_part part = {fd, 0};

    if(fd < 0) return 1;

    fs_device device = part_device(&part, 1474560);
    bool      ok     = format(&device, "fat12", opt->label, 0) && fill(&device, opt->root, NULL);

    ok = close(fd) == 0 && ok;

    return ok ? 0 : 1;
}

/** Returns the total size in bytes of the regular files under @p path, with room for their directories. */
static uint64_t tree_size(const char *path)
{
    struct stat st;

    if(stat(path, &st)) return 0;

    if(!S_ISDIR(st.st_mode)) return (uint64_t)st.st_size;

    uint64_t       total = 0;
    DIR           *d     = opendir(path);
    struct dirent *entry;

    if(!d) return 0;

    while((entry = readdir(d)))
    {
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        char child[4096];

        snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        total += tree_size(child) + 4096;
    }

    closedir(d);

    return total;
}

static int make_iso(const options *opt)
{
    char efi_dir[4096];
    char boot_image[4096];

    snprintf(efi_dir, sizeof(efi_dir), "%s/EFI", opt->root);
    snprintf(boot_image, sizeof(boot_image), "%s.efiboot.tmp", opt->output);

    // The El Torito image only needs the EFI directory: the loader reads everything else from the ISO9660 tree.
    uint64_t bytes = (tree_size(efi_dir) * 5 / 4 + (512u << 10)) / 512 * 512;

    if(bytes < 1474560) bytes = 1474560;

    int        fd   = create_image(boot_image, bytes);
    image_part part = {fd, 0};

    if(fd < 0) return 1;

    fs_device device = part_device(&part, bytes);
    bool      ok = format(&device, bytes == 1474560 ? "fat12" : NULL, "EFIBOOT", 0) && fill(&device, efi_dir, "EFI");

    ok = close(fd) == 0 && ok;

    if(ok)
    {
        char graft_root[4096];
        char graft_boot[4096];

        snprintf(graft_root, sizeof(graft_root), "/=%s", opt->root);
        snprintf(graft_boot, sizeof(graft_boot), "/EFIBOOT.IMG=%s", boot_image);
        unlink(opt->output);

        // The boot image is hidden by its path on the host; the catalogue by its path in the ISO.
        // clang-format off
        char *argv[] = {"xorriso", "-as", "mkisofs", "-quiet", "-o", (char *)opt->output,
                        "-R", "-J", "-joliet-long", "-V", (char *)opt->label,
                        "-e", "/EFIBOOT.IMG", "-no-emul-boot", "-c", "/BOOT.CAT",
                        "-hide", boot_image, "-hide-joliet", boot_image,
                        "-hide", "/BOOT.CAT", "-hide-joliet", "/BOOT.CAT",
                        "-graft-points", graft_root, graft_boot, NULL};
        // clang-format on

        ok = run(argv);
    }

    unlink(boot_image);

    return ok ? 0 : 1;
}

int main(int argc, char *argv[])
{
    options opt = {.label = "DOS64", .type = -1};

    if(argc < 2)
    {
        usage();
        return 2;
    }

    opt.command = argv[1];

    for(int i = 2; i < argc; i += 2)
    {
        const char *arg   = argv[i];
        const char *value = i + 1 < argc ? argv[i + 1] : NULL;

        if(!value)
        {
            usage();
            return 2;
        }

        if(!strcmp(arg, "--output"))
            opt.output = value;
        else if(!strcmp(arg, "--root"))
            opt.root = value;
        else if(!strcmp(arg, "--label"))
            opt.label = value;
        else if(!strcmp(arg, "--size"))
            opt.size_mib = (unsigned)strtoul(value, NULL, 10);
        else if(!strcmp(arg, "--fs"))
            opt.fs = value;
        else if(!strcmp(arg, "--type"))
            opt.type = (int)strtol(value, NULL, 16);
        else
        {
            usage();
            return 2;
        }
    }

    bool known_fs = !opt.fs || !strcmp(opt.fs, "fat12") || !strcmp(opt.fs, "fat16") || !strcmp(opt.fs, "fat32") ||
                    !strcmp(opt.fs, "exfat");

    if(!opt.output || !opt.root || !known_fs)
    {
        usage();
        return 2;
    }

    if(!strcmp(opt.command, "disk")) return make_disk(&opt);
    if(!strcmp(opt.command, "floppy")) return make_floppy(&opt);
    if(!strcmp(opt.command, "iso")) return make_iso(&opt);

    usage();

    return 2;
}