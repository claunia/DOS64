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
 *   mkimage disk   --output <file> --root <dir> [--size <MiB>] [--fat 12|16|32] [--type <hex>] [--label <name>]
 *   mkimage floppy --output <file> --root <dir> [--label <name>]
 *   mkimage iso    --output <file> --root <dir> [--label <name>]
 *
 * disk writes an MBR with one partition starting at 1 MiB, of type EFI System (0xEF) unless --type is given.
 * floppy writes a 1.44 MB FAT12 image without a partition table. iso writes an ISO9660 image with Joliet and Rock
 * Ridge names and an El Torito EFI boot image holding the EFI directory of the root.
 *
 * Until lib/fs can write filesystems, the work is done by mkfs.fat and mcopy (dosfstools and mtools) and xorriso.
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
#include <unistd.h>

extern char **environ;

#define SECTOR_SIZE      512
#define PARTITION_OFFSET (1024 * 1024)
#define MAX_ARGS         64

typedef struct
{
    const char *command;
    const char *output;
    const char *root;
    const char *label;
    unsigned    size_mib;
    unsigned    fat;
    int         type;
} options;

static void usage(void)
{
    fputs("usage: mkimage disk   --output <file> --root <dir> [--size <MiB>] [--fat 12|16|32] [--type <hex>] "
          "[--label <name>]\n"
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

/** Formats @p image as a new FAT filesystem of @p kib KiB. */
static bool make_fat(const char *image, unsigned kib, unsigned fat, const char *label)
{
    char size[16];
    char type[4];

    snprintf(size, sizeof(size), "%u", kib);
    snprintf(type, sizeof(type), "%u", fat);
    unlink(image);

    char *argv[] = {"mkfs.fat", "-C", (char *)image, "-F", type, "-n", (char *)label, size, NULL};

    return run(argv);
}

/** Copies every entry of @p dir into the root directory of the FAT image @p image. */
static bool copy_tree_to_fat(const char *image, const char *dir)
{
    DIR *d = opendir(dir);

    if(!d)
    {
        fprintf(stderr, "mkimage: cannot open %s: %s\n", dir, strerror(errno));
        return false;
    }

    bool           ok = true;
    struct dirent *entry;

    while(ok && (entry = readdir(d)))
    {
        if(!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;

        char path[4096];

        snprintf(path, sizeof(path), "%s/%s", dir, entry->d_name);

        char *argv[] = {"mcopy", "-s", "-Q", "-i", (char *)image, path, "::/", NULL};

        ok = run(argv);
    }

    closedir(d);

    return ok;
}

/** Returns the total size in bytes of the regular files under @p path. */
static uint64_t tree_size(const char *path)
{
    struct stat st;

    if(lstat(path, &st)) return 0;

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

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/**
 * Writes @p output as an MBR disk of @p disk_bytes holding the filesystem image @p partition at 1 MiB. CHS fields
 * are filled with the "beyond CHS" marker, as LBA is used throughout.
 */
static bool assemble_disk(const char *output, const char *partition, uint64_t disk_bytes, uint8_t type)
{
    struct stat st;

    if(stat(partition, &st))
    {
        fprintf(stderr, "mkimage: %s: %s\n", partition, strerror(errno));
        return false;
    }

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
    put_le32(entry + 12, (uint32_t)(st.st_size / SECTOR_SIZE));
    mbr[510] = 0x55;
    mbr[511] = 0xAA;

    FILE *in  = fopen(partition, "rb");
    FILE *out = fopen(output, "wb");
    bool  ok  = in && out;

    if(!ok) fprintf(stderr, "mkimage: cannot open images: %s\n", strerror(errno));

    ok = ok && fwrite(mbr, sizeof(mbr), 1, out) == 1;
    ok = ok && fseeko(out, PARTITION_OFFSET, SEEK_SET) == 0;

    char   buffer[65536];
    size_t n;

    while(ok && (n = fread(buffer, 1, sizeof(buffer), in)) > 0) ok = fwrite(buffer, 1, n, out) == n;

    ok = ok && ftruncate(fileno(out), (off_t)disk_bytes) == 0;

    if(in) fclose(in);
    if(out && fclose(out)) ok = false;

    if(!ok) fprintf(stderr, "mkimage: cannot write %s\n", output);

    return ok;
}

static int make_disk(const options *opt)
{
    unsigned size = opt->size_mib ? opt->size_mib : 64;
    unsigned fat  = opt->fat ? opt->fat : (size >= 512 ? 32 : 16);

    if(size < 2)
    {
        fputs("mkimage: the disk must be at least 2 MiB\n", stderr);
        return 1;
    }

    char partition[4096];

    snprintf(partition, sizeof(partition), "%s.partition.tmp", opt->output);

    unsigned kib = (size - 1) * 1024;
    bool     ok  = make_fat(partition, kib, fat, opt->label) && copy_tree_to_fat(partition, opt->root) &&
                   assemble_disk(opt->output, partition, (uint64_t)size * 1024 * 1024,
                                 (uint8_t)(opt->type >= 0 ? opt->type : 0xEF));

    unlink(partition);

    return ok ? 0 : 1;
}

static int make_floppy(const options *opt)
{
    unlink(opt->output);

    return make_fat(opt->output, 1440, 12, opt->label) && copy_tree_to_fat(opt->output, opt->root) ? 0 : 1;
}

static int make_iso(const options *opt)
{
    char efi_dir[4096];
    char boot_image[4096];

    snprintf(efi_dir, sizeof(efi_dir), "%s/EFI", opt->root);
    snprintf(boot_image, sizeof(boot_image), "%s.efiboot.tmp", opt->output);

    // The El Torito image only needs the EFI directory: the loader reads everything else from the ISO9660 tree.
    uint64_t needed = tree_size(efi_dir);
    unsigned kib    = (unsigned)(needed / 1024 * 5 / 4) + 512;

    if(kib < 1440) kib = 1440;

    bool ok = make_fat(boot_image, kib, 12, "EFIBOOT");

    if(ok)
    {
        char *argv[] = {"mcopy", "-s", "-Q", "-i", boot_image, efi_dir, "::/", NULL};

        ok = run(argv);
    }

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
        else if(!strcmp(arg, "--fat"))
            opt.fat = (unsigned)strtoul(value, NULL, 10);
        else if(!strcmp(arg, "--type"))
            opt.type = (int)strtol(value, NULL, 16);
        else
        {
            usage();
            return 2;
        }
    }

    if(!opt.output || !opt.root || (opt.fat && opt.fat != 12 && opt.fat != 16 && opt.fat != 32))
    {
        usage();
        return 2;
    }

    // mtools refuses filesystems whose geometry does not match a real floppy or disk without this.
    setenv("MTOOLS_SKIP_CHECK", "1", 1);

    if(!strcmp(opt.command, "disk")) return make_disk(&opt);
    if(!strcmp(opt.command, "floppy")) return make_floppy(&opt);
    if(!strcmp(opt.command, "iso")) return make_iso(&opt);

    usage();

    return 2;
}