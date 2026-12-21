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
 * @file setup.h
 * @brief SETUP's state, shared by its installation on DOS64 (setup.c) and its screens (ui.c).
 */

#ifndef DOS64_SETUP_SETUP_H
#define DOS64_SETUP_SETUP_H

#include <stdbool.h>
#include <stdint.h>

#include <dos64.h>
#include <ioctl.h>

#include "install.h"
#include "layout.h"

#define SETUP_MAX_DISKS 16

/// SETUP's exit codes.
#define SETUP_DONE    0  ///< DOS64 is installed.
#define SETUP_ERROR   1  ///< Something went wrong; the message says what.
#define SETUP_SYNTAX  2  ///< A switch or a parameter is wrong.
#define SETUP_STOPPED 3  ///< The user left Setup, or stopped it.

/** A disk DOS64 can be installed on, as FDISK numbers them. */
typedef struct
{
    uint8_t         number;  ///< DOS64_DISK_FIRST and up.
    dos64_disk_info info;
    char            model[DOS64_DISK_MODEL_SIZE];  ///< As the disk names itself; "" when it does not.
    layout_disk    *table;
    bool            source;  ///< It holds the drive SETUP runs from.
} setup_disk;

/** A partition of the chosen disk, as SETUP shows it. */
typedef struct
{
    const part_entry *entry;
    char              letter;          ///< Its drive letter, or 0.
    char              filesystem[16];  ///< What is on it, when it has a letter.
    char              label[64];
    bool              source;  ///< It is the drive SETUP runs from.
} setup_partition;

typedef struct
{
    char       source;  ///< The drive SETUP runs from, with DOS64's files.
    setup_disk disks[SETUP_MAX_DISKS];
    int        disk_count;

    // What the user chose.
    int           disk;  ///< Index in disks.
    layout_choice choice;
    bool          boot_entry;    ///< A UEFI boot entry is made.
    bool          make_default;  ///< It goes first in BootOrder.
    install_set   packages;      ///< The repository's packages, those to install chosen.
    bool          mono;

    // The chosen disk's free space and partitions.
    layout_region   regions[LAYOUT_MAX_REGIONS];
    uint32_t        region_count;
    setup_partition partitions[LAYOUT_MAX_PARTITIONS];
    uint32_t        partition_count;

    // What happened.
    layout_plan plan;
    bool        boot_entry_failed;
    bool        loader_own;  ///< The loader is in \EFI\DOS64: the EFI System partition's \EFI\BOOT is another system's.
    char        error[300];
} setup_state;

/** How the installation shows its progress, and whether to go on: false stops it. */
typedef bool (*setup_progress)(void *context, const char *step, const char *path, uint64_t done, uint64_t total);

/** Reads the chosen disk's free space and partitions, after its table, into the state. */
void setup_scan_disk(setup_state *s);

/** "disk 2 (QEMU HARDDISK)": disk @p index as FDISK numbers it, with its model when it has one. */
const char *setup_disk_name(const setup_state *s, int index);

/** The partition of the state's list numbered @p number, or NULL. */
const setup_partition *setup_partition_numbered(const setup_state *s, uint32_t number);

/** The size, in sectors, that the system partition has as chosen: the partition's, or the room for a new one. */
uint64_t setup_target_sectors(const setup_state *s);

/** The file system a volume of @p sectors gets unless told: FAT32 when it fits, else FAT16. */
layout_fs setup_default_fs(const setup_state *s, uint64_t sectors);

/** Whether DOS64 can go where chosen with @p fs, its files kept or not as @p keep says, as the screens offer it. */
bool setup_possible(const setup_state *s, layout_fs fs, bool keep);

/** Plans the installation as chosen; false with the reason in s->error. */
bool setup_plan(setup_state *s);

/** Installs DOS64 as planned; false with the reason in s->error, or when @p progress stopped it. */
bool setup_install(setup_state *s, setup_progress progress, void *context, bool *stopped);

/** A message for a layout status. */
const char *setup_layout_message(layout_status status);

/** Runs the screens; SETUP's exit code. */
int setup_ui(setup_state *s);

#endif  // DOS64_SETUP_SETUP_H