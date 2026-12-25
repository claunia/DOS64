// SPDX-License-Identifier: MIT
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Made from VirtualBox's shflsvc.h and Linux's shfl_hostintf.h:
 * Copyright (C) 2006-2026 Oracle and/or its affiliates.
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without
 * restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following
 * conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT.  IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
 * HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
 * WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
/**
 * @file shfl.h
 * @brief VirtualBox's shared folders service, VBoxSharedFolders: its functions, flags and structures, as VirtualBox's
 * MIT-licensed headers give them (D400).
 *
 * The service names its folders' objects by paths below a mapped folder (a root), opens them for a handle, and
 * describes them as IPRT's file system object information: sizes, times in nanoseconds since 1970 (UTC), and a mode
 * that holds Unix's permissions and type and DOS's attributes at once. Strings are SHFLSTRINGs, UTF-8 once
 * SHFL_FN_SET_UTF8 is called. Only what DOS64 uses is here.
 */

#ifndef DOS64_VBOX_SHFL_H
#define DOS64_VBOX_SHFL_H

#include <stdint.h>

#define SHFL_SERVICE "VBoxSharedFolders"

/// Functions.
#define SHFL_FN_QUERY_MAPPINGS 1
#define SHFL_FN_QUERY_MAP_NAME 2
#define SHFL_FN_CREATE         3
#define SHFL_FN_CLOSE          4
#define SHFL_FN_READ           5
#define SHFL_FN_WRITE          6
#define SHFL_FN_LOCK           7
#define SHFL_FN_LIST           8
#define SHFL_FN_INFORMATION    9
#define SHFL_FN_REMOVE         11
#define SHFL_FN_UNMAP_FOLDER   13
#define SHFL_FN_RENAME         14
#define SHFL_FN_FLUSH          15
#define SHFL_FN_SET_UTF8       16
#define SHFL_FN_MAP_FOLDER     17
#define SHFL_FN_QUERY_MAP_INFO 21  ///< VirtualBox 6.0 and later.

#define SHFL_ROOT_NIL   0xFFFFFFFFu
#define SHFL_HANDLE_NIL 0xFFFFFFFFFFFFFFFFull

/// SHFL_FN_QUERY_MAPPINGS's flags: UTF-8, and the folders to mount by themselves alone.
#define SHFL_MF_UTF8      0x00000001u
#define SHFL_MF_AUTOMOUNT 0x00000010u

/// SHFL_FN_QUERY_MAP_INFO's flags: asked for, a drive letter as the mount point; told, what the folder is.
#define SHFL_MIQF_DRIVE_LETTER 0x0000000000000001ull
#define SHFL_MIF_WRITABLE      0x0000000000000001ull
#define SHFL_MIF_AUTO_MOUNT    0x0000000000000002ull
#define SHFL_MIF_HOST_ICASE    0x0000000000000004ull

/// SHFL_FN_CREATE's flags.
#define SHFL_CF_LOOKUP                  0x00000001u
#define SHFL_CF_DIRECTORY               0x00000004u
#define SHFL_CF_ACT_OPEN_IF_EXISTS      0x00000000u
#define SHFL_CF_ACT_FAIL_IF_EXISTS      0x00000010u
#define SHFL_CF_ACT_REPLACE_IF_EXISTS   0x00000020u
#define SHFL_CF_ACT_OVERWRITE_IF_EXISTS 0x00000030u
#define SHFL_CF_ACT_CREATE_IF_NEW       0x00000000u
#define SHFL_CF_ACT_FAIL_IF_NEW         0x00000100u
#define SHFL_CF_ACCESS_READ             0x00001000u
#define SHFL_CF_ACCESS_WRITE            0x00002000u
#define SHFL_CF_ACCESS_READWRITE        0x00003000u
#define SHFL_CF_ACCESS_DENYREAD         0x00004000u
#define SHFL_CF_ACCESS_DENYWRITE        0x00008000u
#define SHFL_CF_ACCESS_ATTR_READ        0x00010000u
#define SHFL_CF_ACCESS_ATTR_WRITE       0x00020000u

/// What SHFL_FN_CREATE did, SHFLCREATERESULT.
#define SHFL_NO_RESULT      0
#define SHFL_PATH_NOT_FOUND 1
#define SHFL_FILE_NOT_FOUND 2
#define SHFL_FILE_EXISTS    3
#define SHFL_FILE_CREATED   4
#define SHFL_FILE_REPLACED  5

/// SHFL_FN_LIST's flags.
#define SHFL_LIST_NONE    0
#define SHFL_LIST_RESTART 2

/// SHFL_FN_INFORMATION's flags.
#define SHFL_INFO_GET    0x00u
#define SHFL_INFO_SET    0x01u
#define SHFL_INFO_SIZE   0x04u
#define SHFL_INFO_FILE   0x08u
#define SHFL_INFO_VOLUME 0x10u

/// SHFL_FN_REMOVE's and SHFL_FN_RENAME's flags.
#define SHFL_REMOVE_FILE 0x1u
#define SHFL_REMOVE_DIR  0x2u
#define SHFL_RENAME_FILE 0x1u
#define SHFL_RENAME_DIR  0x2u

/// SHFL_FN_LOCK's flags.
#define SHFL_LOCK_CANCEL    0x0u
#define SHFL_LOCK_SHARED    0x1u
#define SHFL_LOCK_EXCLUSIVE 0x2u
#define SHFL_LOCK_NOWAIT    0x0u
#define SHFL_LOCK_PARTIAL   0x0u

/// IPRT's file mode, RTFMODE: Unix's permissions, its type, and DOS's attributes shifted 16 bits up.
#define SHFL_UNIX_WRITE     0000222u  ///< Anyone's write permission.
#define SHFL_UNIX_OWNER_W   0000200u
#define SHFL_UNIX_MASK      0007777u
#define SHFL_TYPE_MASK      0170000u
#define SHFL_TYPE_DIRECTORY 0040000u
#define SHFL_TYPE_FILE      0100000u
#define SHFL_TYPE_SYMLINK   0120000u
#define SHFL_DOS_SHIFT      16
#define SHFL_DOS_READONLY   0x00010000u
#define SHFL_DOS_HIDDEN     0x00020000u
#define SHFL_DOS_SYSTEM     0x00040000u
#define SHFL_DOS_DIRECTORY  0x00100000u
#define SHFL_DOS_ARCHIVED   0x00200000u
#define SHFL_DOS_MASK       0x7FFF0000u

/// SHFLFSOBJATTRADD: the attributes' additional part asked for.
#define SHFL_ATTR_ADD_NOTHING 1
#define SHFL_ATTR_ADD_UNIX    2

/** SHFLSTRING's header: its string, UTF-8 here, and a terminating zero follow it. */
typedef struct
{
    uint16_t size;    ///< Of the string's buffer, its zero included.
    uint16_t length;  ///< Of the string, without its zero.
} shfl_string;

/** SHFLFSOBJINFO: 92 bytes, packed. */
typedef struct __attribute__((packed))
{
    int64_t  size;
    int64_t  allocated;
    int64_t  access_time;  ///< Nanoseconds since 1970-01-01 UTC; 0 when not known, or not to change.
    int64_t  modification_time;
    int64_t  change_time;
    int64_t  birth_time;
    uint32_t mode;        ///< SHFL_UNIX_*, SHFL_TYPE_*, SHFL_DOS_*.
    uint32_t additional;  ///< SHFL_ATTR_ADD_*.
    uint8_t  additional_data[36];
} shfl_object_info;

/** SHFLCREATEPARMS, packed. */
typedef struct __attribute__((packed))
{
    uint64_t         handle;  ///< Out: SHFL_HANDLE_NIL when nothing was opened.
    uint32_t         result;  ///< Out: SHFL_PATH_NOT_FOUND...
    uint32_t         flags;   ///< In: SHFL_CF_*.
    shfl_object_info info;    ///< In: what a new object gets; out: what it is.
} shfl_create_parms;

/** SHFLDIRINFO: its name, a SHFLSTRING, follows; the next entry follows the name's buffer. */
typedef struct __attribute__((packed))
{
    shfl_object_info info;
    uint16_t         short_length;  ///< UTF-16 units of the 8.3 name, 0 without one.
    uint16_t         short_name[14];
    shfl_string      name;
} shfl_dir_info;

/** SHFLVOLINFO. */
typedef struct
{
    int64_t  total_bytes;
    int64_t  available_bytes;
    uint32_t bytes_per_unit;
    uint32_t bytes_per_sector;
    uint32_t serial;
    uint32_t max_component;
    uint8_t  remote, case_sensitive, read_only, unicode, compressed, file_compression;
    uint8_t  padding[2];
} shfl_volume_info;

/** SHFLMAPPING. */
typedef struct
{
    uint32_t status;
    uint32_t root;
} shfl_mapping;

_Static_assert(sizeof(shfl_object_info) == 92, "SHFLFSOBJINFO is 92 bytes");
_Static_assert(sizeof(shfl_create_parms) == 108, "SHFLCREATEPARMS is 108 bytes");
_Static_assert(sizeof(shfl_dir_info) == 126, "SHFLDIRINFO's fixed part is 126 bytes");
_Static_assert(sizeof(shfl_volume_info) == 40, "SHFLVOLINFO is 40 bytes");

#endif  // DOS64_VBOX_SHFL_H