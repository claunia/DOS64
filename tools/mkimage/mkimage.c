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
 *                  [--label <name>] [--add <name>=<path>]...
 *   mkimage floppy --output <file> --root <dir> [--label <name>]
 *   mkimage iso    --output <file> --root <dir> [--label <name>] [--add <name>=<path>]...
 *
 * disk writes an MBR with two partitions: the system, starting at 1 MiB and holding everything, of the FAT type its
 * filesystem has unless --type is given, then at the end of the disk an 8 MiB EFI System Partition holding the EFI
 * directory, from which the firmware starts the loader (D039). An exFAT disk, which firmware cannot read, has its EFI
 * System Partition first and the exFAT partition (type 0x07) after it. floppy writes a 1.44 MB FAT12 image
 * without a partition table. iso writes an ISO9660 image with Joliet and Rock Ridge names and an El Torito EFI boot
 * image holding the EFI directory of the root. --add puts a file or a directory of the host in the root of a disk or an
 * ISO too, under the name given, as the images have the packages' repository in \PACKAGES and their own CONFIG.SYS;
 * it may be given several times. Without --size, a disk is as large as its files need on 32 KiB clusters, with a
 * quarter more, and 128 MiB at least, free for the user.
 *
 * Everything is written through lib/fs. Directories are copied in name order and dated by SOURCE_DATE_EPOCH when it
 * is set, so that the same files give the same images. The system files in a volume's root, DOS64.SYS, LOGO.SYS and
 * the mini file system drivers the loader reads beside DOS64.SYS (FAT.MFS, EXFAT.MFS, CDFS.MFS), are read-only, hidden
 * and system, as DOS's IO.SYS and MSDOS.SYS were.
 */

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <fs/format.h>
#include <fs/fs.h>
#include <fs/master.h>

#define SECTOR_SIZE      512
#define PARTITION_OFFSET (1024 * 1024)
#define ESP_SIZE         (8 * 1024 * 1024)  ///< Of exFAT disks.
#define MAX_ADDS         16
#define SIZE_CLUSTER     (32u * 1024)  ///< The cluster a disk's size is reckoned with, the largest it may get.

typedef struct
{
    const char *command;
    const char *output;
    const char *root;
    const char *label;
    unsigned    size_mib;
    const char *fs;  ///< "fat12", "fat16", "fat32" or "exfat"; NULL chooses by size.
    int         type;
    const char *add[MAX_ADDS];  ///< "<name>=<path>": files and directories the root has besides the root's.
    int         adds;
} options;

static void usage(void)
{
    fputs("usage: mkimage disk   --output <file> --root <dir> [--size <MiB>] [--fs fat12|fat16|fat32|exfat] "
          "[--type <hex>] [--label <name>] [--add <name>=<path>]...\n"
          "       mkimage floppy --output <file> --root <dir> [--label <name>]\n"
          "       mkimage iso    --output <file> --root <dir> [--label <name>] [--add <name>=<path>]...\n",
          stderr);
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

/** The system files, read-only, hidden and system in a volume's root. */
static bool system_file(const char *name)
{
    return !strcasecmp(name, "DOS64.SYS") || !strcasecmp(name, "LOGO.SYS") || !strcasecmp(name, "FAT.MFS") ||
           !strcasecmp(name, "EXFAT.MFS") || !strcasecmp(name, "CDFS.MFS");
}

static bool copy_file(fs_volume *volume, const fs_entry *directory, const char *name, const char *path, bool root)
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

    if(ok && root && system_file(name))
        ok = check(volume->driver->set_attributes(volume, &entry, FS_ATTR_READ_ONLY | FS_ATTR_HIDDEN | FS_ATTR_SYSTEM),
                   "cannot set the attributes of", path);

    close(fd);

    return ok;
}

/** Copies the entries of the host directory @p path, in name order, into @p directory of a volume, its root when
 *  @p root. */
static bool copy_tree(fs_volume *volume, const fs_entry *directory, const char *path, bool root)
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
                     copy_tree(volume, &made, child, false);
            }
            else if(S_ISREG(st.st_mode))
                ok = copy_file(volume, directory, name, child, root);
        }

        free(names[i]);
    }

    free(names);

    return ok;
}

/** Splits an --add of "<name>=<path>" into its name, in @p name, and returns its path, or NULL when it is not one. */
static const char *split_add(const char *add, char *name, size_t size)
{
    const char *equals = strchr(add, '=');
    size_t      length = equals ? (size_t)(equals - add) : 0;

    if(!length || length >= size || !equals[1])
    {
        fprintf(stderr, "mkimage: --add %s is not <name>=<path>\n", add);
        return NULL;
    }

    memcpy(name, add, length);
    name[length] = '\0';

    return equals + 1;
}

/** Copies the --add files and directories of @p opt into the root directory @p top of a volume. */
static bool fill_adds(fs_volume *volume, const fs_entry *top, const options *opt)
{
    bool ok = true;

    for(int i = 0; ok && i < opt->adds; i++)
    {
        char        name[256];
        const char *path = split_add(opt->add[i], name, sizeof(name));
        struct stat st;

        if(!path) return false;

        if(stat(path, &st))
        {
            fprintf(stderr, "mkimage: %s: %s\n", path, strerror(errno));
            return false;
        }

        if(S_ISDIR(st.st_mode))
        {
            fs_entry made;

            ok = check(volume->driver->create(volume, top, name, FS_ATTR_DIRECTORY, &made), "cannot create", path) &&
                 copy_tree(volume, &made, path, false);
        }
        else
            ok = copy_file(volume, top, name, path, true);
    }

    return ok;
}

/** Mounts a freshly formatted device and copies @p root into it, and the --add files of @p opt when it is given. */
static bool fill(fs_device *device, const char *root, const char *copy_as, const options *opt)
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

    ok = ok && copy_tree(volume, &top, root, !copy_as);
    ok = ok && (!opt || fill_adds(volume, &top, opt));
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

typedef struct
{
    uint64_t start;  ///< In bytes.
    uint64_t size;
    uint8_t  type;
} partition;

/**
 * Writes an MBR of up to four partitions, the first one active. CHS fields hold the "beyond CHS" marker, and the disk
 * signature comes from the date, so that the same files give the same disk.
 */
static bool write_mbr(int fd, const partition *partitions, int count)
{
    uint8_t mbr[SECTOR_SIZE] = {0};
    fs_time t;

    part_now(&t);
    put_le32(mbr + 440, (uint32_t)(t.year * 0x01000193u ^ (uint32_t)(t.month << 24 | t.day << 16 | t.hour << 8) ^
                                   (uint32_t)(t.minute << 6 | t.second) * 0x9E3779B1u));

    for(int i = 0; i < count; i++)
    {
        uint8_t *entry = mbr + 446 + 16 * i;

        entry[0] = partitions[i].type != 0xEF ? 0x80 : 0;  // Active, so legacy tools treat it as the system partition.
        entry[1] = 0xFE;
        entry[2] = 0xFF;
        entry[3] = 0xFF;
        entry[4] = partitions[i].type;
        entry[5] = 0xFE;
        entry[6] = 0xFF;
        entry[7] = 0xFF;
        put_le32(entry + 8, (uint32_t)(partitions[i].start / SECTOR_SIZE));
        put_le32(entry + 12, (uint32_t)(partitions[i].size / SECTOR_SIZE));
    }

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

/** The MBR type of the FAT volume formatted at @p offset, from its boot sector. */
static uint8_t fat_type(int fd, uint64_t offset, uint64_t size)
{
    uint8_t sector[SECTOR_SIZE];

    if(pread(fd, sector, sizeof(sector), (off_t)offset) != (ssize_t)sizeof(sector)) return 0x06;

    if(!memcmp(sector + 82, "FAT32", 5)) return 0x0C;
    if(!memcmp(sector + 54, "FAT12", 5)) return 0x01;

    return size < 32u << 20 ? 0x04 : 0x06;
}

/** Writes the EFI System Partition at @p start: the EFI directory alone. */
static bool make_esp(int fd, const options *opt, uint64_t start)
{
    char       efi_dir[4096];
    image_part esp    = {fd, start};
    fs_device  device = part_device(&esp, ESP_SIZE);

    snprintf(efi_dir, sizeof(efi_dir), "%s/EFI", opt->root);
    return format(&device, NULL, "EFI", start / SECTOR_SIZE) && fill(&device, efi_dir, "EFI", NULL);
}

/** The bytes the files under @p path take on clusters of SIZE_CLUSTER, a directory taking one cluster at least. */
static uint64_t clustered_size(const char *path)
{
    struct stat st;

    if(stat(path, &st)) return 0;

    if(!S_ISDIR(st.st_mode)) return ((uint64_t)st.st_size + SIZE_CLUSTER - 1) / SIZE_CLUSTER * SIZE_CLUSTER;

    uint64_t       total = SIZE_CLUSTER;
    DIR           *d     = opendir(path);
    struct dirent *entry;

    if(!d) return total;

    while((entry = readdir(d)))
    {
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        char child[4096];

        snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        total += clustered_size(child);
    }

    closedir(d);

    return total;
}

/** The size of a disk without --size, in MiB: its files, with a quarter more, and 128 MiB at least, free. */
static unsigned disk_size(const options *opt)
{
    uint64_t needed = clustered_size(opt->root);

    for(int i = 0; i < opt->adds; i++)
    {
        char        name[256];
        const char *path = split_add(opt->add[i], name, sizeof(name));

        if(path) needed += clustered_size(path);
    }

    uint64_t spare = needed / 4 > (128u << 20) ? needed / 4 : 128u << 20;

    return (unsigned)((needed + spare + ESP_SIZE + PARTITION_OFFSET + (1u << 20) - 1) >> 20);
}

static int make_disk(const options *opt)
{
    unsigned size  = opt->size_mib ? opt->size_mib : disk_size(opt);
    bool     exfat = opt->fs && !strcmp(opt->fs, "exfat");

    if(size < 10u)
    {
        fprintf(stderr, "mkimage: the disk must be at least 10 MiB\n");
        return 1;
    }

    uint64_t bytes = (uint64_t)size << 20;
    int      fd    = create_image(opt->output, bytes);

    if(fd < 0) return 1;

    // exFAT: the EFI System Partition first, then the system. FAT: the system first, the EFI System Partition last.
    uint64_t  esp_start = exfat ? PARTITION_OFFSET : bytes - ESP_SIZE;
    uint64_t  start     = exfat ? PARTITION_OFFSET + ESP_SIZE : PARTITION_OFFSET;
    uint64_t  length    = exfat ? bytes - start : bytes - ESP_SIZE - start;
    partition esp       = {esp_start, ESP_SIZE, 0xEF};

    image_part data   = {fd, start};
    fs_device  device = part_device(&data, length);
    bool       ok     = make_esp(fd, opt, esp_start) && format(&device, opt->fs, opt->label, start / SECTOR_SIZE) &&
                        fill(&device, opt->root, NULL, opt);

    partition system = {start, length,
                        (uint8_t)(opt->type >= 0 ? opt->type
                                  : exfat        ? 0x07
                                                 : fat_type(fd, start, length))};
    partition parts[2];

    parts[0] = exfat ? esp : system;
    parts[1] = exfat ? system : esp;
    ok       = ok && write_mbr(fd, parts, 2);
    ok       = close(fd) == 0 && ok;

    return ok ? 0 : 1;
}

static int make_floppy(const options *opt)
{
    int        fd   = create_image(opt->output, 1474560);
    image_part part = {fd, 0};

    if(fd < 0) return 1;

    fs_device device = part_device(&part, 1474560);
    bool      ok     = format(&device, "fat12", opt->label, 0) && fill(&device, opt->root, NULL, NULL);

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

/** Reads a host file for the ISO9660 writer; the context is its path. */
static bool read_host_file(void *context, uint64_t offset, void *buffer, size_t length)
{
    int fd = open(context, O_RDONLY);

    if(fd < 0) return false;

    bool ok = pread(fd, buffer, length, (off_t)offset) == (ssize_t)length;

    close(fd);

    if(!ok) fprintf(stderr, "mkimage: cannot read %s\n", (const char *)context);

    return ok;
}

static bool write_image(void *context, uint64_t block, uint32_t count, const void *data)
{
    size_t length = (size_t)count * 2048;

    return pwrite(*(int *)context, data, length, (off_t)(block * 2048)) == (ssize_t)length;
}

/** The paths the tree's files read from, freed once the image is written. */
typedef struct
{
    char **paths;
    size_t count;
    size_t capacity;
} path_list;

static char *keep_path(path_list *list, const char *path)
{
    if(list->count == list->capacity)
    {
        size_t capacity = list->capacity ? list->capacity * 2 : 64;
        char **paths    = realloc(list->paths, capacity * sizeof(char *));

        if(!paths) return NULL;

        list->paths    = paths;
        list->capacity = capacity;
    }

    char *copy = strdup(path);

    if(copy) list->paths[list->count++] = copy;

    return copy;
}

/** Adds the entries of the host directory @p path, in name order, to a directory of the ISO9660 tree. */
static bool add_tree(fs_iso_tree *tree, fs_iso_node *directory, const char *path, path_list *paths)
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
                fs_iso_node *made = fs_iso_add_directory(tree, directory, name);

                if(!made) fprintf(stderr, "mkimage: cannot add %s\n", child);

                ok = made && add_tree(tree, made, child, paths);
            }
            else if(S_ISREG(st.st_mode))
            {
                char *kept = keep_path(paths, child);

                ok = kept && fs_iso_add_file(tree, directory, name, (uint64_t)st.st_size, read_host_file, kept, false);

                if(!ok) fprintf(stderr, "mkimage: cannot add %s\n", child);
            }
        }

        free(names[i]);
    }

    free(names);

    return ok;
}

/** Writes the ISO9660 image of the root, with Joliet and Rock Ridge names, booting from @p boot_image on UEFI. */
static bool master_iso(const options *opt, const char *boot_image)
{
    fs_iso_tree *tree  = fs_iso_tree_new(malloc, free);
    path_list    paths = {0};
    struct stat  st;
    bool         ok = tree && add_tree(tree, fs_iso_root(tree), opt->root, &paths);

    // Files and directories of the host, in the root under the names given.
    for(int i = 0; ok && i < opt->adds; i++)
    {
        char        name[256];
        const char *path = split_add(opt->add[i], name, sizeof(name));

        ok = path && !stat(path, &st);

        if(path && !ok) fprintf(stderr, "mkimage: %s: %s\n", path, strerror(errno));

        if(ok && S_ISDIR(st.st_mode))
        {
            fs_iso_node *made = fs_iso_add_directory(tree, fs_iso_root(tree), name);

            if(!made) fprintf(stderr, "mkimage: cannot add %s\n", opt->add[i]);

            ok = made && add_tree(tree, made, path, &paths);
        }
        else if(ok)
        {
            char *kept = keep_path(&paths, path);

            ok = kept &&
                 fs_iso_add_file(tree, fs_iso_root(tree), name, (uint64_t)st.st_size, read_host_file, kept, false);

            if(!ok) fprintf(stderr, "mkimage: cannot add %s\n", opt->add[i]);
        }
    }

    ok = ok && !stat(boot_image, &st);

    fs_iso_options o = {.volume_id = opt->label, .joliet = true, .rock_ridge = true};

    part_now(&o.time);

    if(ok)
    {
        char *kept = keep_path(&paths, boot_image);

        o.efi_boot = kept ? fs_iso_add_file(tree, fs_iso_root(tree), "EFIBOOT.IMG", (uint64_t)st.st_size,
                                            read_host_file, kept, true)
                          : NULL;
        ok         = o.efi_boot != NULL;
    }

    int fd = ok ? open(opt->output, O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;

    if(ok && fd < 0) fprintf(stderr, "mkimage: cannot create %s: %s\n", opt->output, strerror(errno));

    if(fd >= 0)
    {
        o.write   = write_image;
        o.context = &fd;
        ok        = check(fs_iso_write(tree, &o), "cannot write", opt->output);
        ok        = close(fd) == 0 && ok;
    }
    else
        ok = false;

    if(tree) fs_iso_tree_free(tree);

    for(size_t i = 0; i < paths.count; i++) free(paths.paths[i]);

    free(paths.paths);

    return ok;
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
    bool ok = format(&device, bytes == 1474560 ? "fat12" : NULL, "EFIBOOT", 0) && fill(&device, efi_dir, "EFI", NULL);

    ok = close(fd) == 0 && ok;
    ok = ok && master_iso(opt, boot_image);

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
        else if(!strcmp(arg, "--add") && opt.adds < MAX_ADDS)
            opt.add[opt.adds++] = value;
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