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
 * @file builtin.c
 * @brief The file system drivers built into DOS64.SYS for now: FAT, EXFAT and CDFS on lib/fs, and the old redirector's.
 */

#include "fs/builtin.h"

static int fat_mount(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB, char *pBoot)
{ return fsd_mount(&fs_fat_driver, flag, pvpfsi, pvpfsd, hVPB, pBoot); }

static int exfat_mount(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                       char *pBoot)
{ return fsd_mount(&fs_exfat_driver, flag, pvpfsi, pvpfsd, hVPB, pBoot); }

static int cdfs_mount(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB, char *pBoot)
{ return fsd_mount(&fs_iso9660_driver, flag, pvpfsi, pvpfsd, hVPB, pBoot); }

/** A redirector's share is attached, never mounted: what FS_MOUNT is told of it is only to let it go. */
static int redirector_mount(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                            char *pBoot)
{ return flag == MOUNT_MOUNT ? ERROR_VOLUME_NOT_MOUNTED : fsd_mount(NULL, flag, pvpfsi, pvpfsd, hVPB, pBoot); }

#define LOCAL (FSA_LVL7 | FSA_LARGEFILE | FSA_VERSION(DOS64_IFS_VERSION))

/** Every entry point but FS_MOUNT, which tells the file systems apart, is the adapter's. */
#define ADAPTER                                                                                                       \
    .attach = fsd_attach, .chdir = fsd_chdir, .chgfileptrl = fsd_chgfileptrl, .close = fsd_close,                     \
    .commit = fsd_commit, .copy = fsd_copy, .delete_file = fsd_delete, .exit = fsd_exit,                              \
    .fileattribute = fsd_fileattribute, .fileinfo = fsd_fileinfo, .filelocksl = fsd_filelocksl,                       \
    .findclose = fsd_findclose, .findfirst = fsd_findfirst, .findfromname = fsd_findfromname,                         \
    .findnext = fsd_findnext, .flushbuf = fsd_flushbuf, .fsctl = fsd_fsctl, .fsinfo = fsd_fsinfo, .init = fsd_init,   \
    .ioctl = fsd_ioctl, .mkdir = fsd_mkdir, .move = fsd_move, .newsizel = fsd_newsizel, .opencreate = fsd_opencreate, \
    .pathinfo = fsd_pathinfo, .processname = fsd_processname, .read = fsd_read, .rmdir = fsd_rmdir,                   \
    .shutdown = fsd_shutdown, .verifyuncname = fsd_verifyuncname, .write = fsd_write

static ifs_fsd fat_fsd   = {.name = "FAT", .attribute = LOCAL, .builtin = true, .mount = fat_mount, ADAPTER};
static ifs_fsd exfat_fsd = {.name = "EXFAT", .attribute = LOCAL, .builtin = true, .mount = exfat_mount, ADAPTER};
static ifs_fsd cdfs_fsd  = {.name = "CDFS", .attribute = LOCAL, .builtin = true, .mount = cdfs_mount, ADAPTER};

// The kernel checks sharing modes and locks for the old redirector's shares as it did, besides their server.
ifs_fsd builtin_redirector_fsd = {.name          = "REDIR",
                                  .attribute     = FSA_REMOTE | FSA_LOCK | LOCAL,
                                  .kernel_checks = true,
                                  .builtin       = true,
                                  .mount         = redirector_mount,
                                  ADAPTER};

void builtin_fsds_register(void)
{
    ifs_register(&fat_fsd, "");
    ifs_register(&exfat_fsd, "");
    ifs_register(&cdfs_fsd, "");
    ifs_register(&builtin_redirector_fsd, "");
}