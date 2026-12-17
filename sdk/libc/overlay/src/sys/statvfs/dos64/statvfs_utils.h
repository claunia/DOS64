// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file statvfs_utils.h
 * @brief What statvfs() and fstatvfs() on DOS64 give: a drive's size and free
 * space, from its DOS64 drive information.
 */

#ifndef LLVM_LIBC_SRC_SYS_STATVFS_DOS64_STATVFS_UTILS_H
#define LLVM_LIBC_SRC_SYS_STATVFS_DOS64_STATVFS_UTILS_H

#include "hdr/limits_macros.h"
#include "include/llvm-libc-types/struct_statvfs.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {
namespace dos64 {

/// Fills @p buf for the drive with letter @p drive. Blocks are clusters; DOS
/// file systems have no inodes, so their counts stand for the free space too.
LIBC_INLINE int fill_statvfs(char drive, struct statvfs *buf) {
  if (drive >= 'a' && drive <= 'z')
    drive = static_cast<char>(drive - 'a' + 'A');
  if (drive < 'A' || drive > 'Z') {
    libc_errno = ENOENT;
    return -1;
  }

  dos64_drive_info info;
  long long result = syscall(DOS64_SYS_DRIVE_INFO,
                             static_cast<unsigned long long>(drive - 'A' + 1),
                             reinterpret_cast<unsigned long long>(&info));
  if (result < 0)
    return posix_result(result);

  *buf = {};
  buf->f_bsize = info.cluster_size;
  buf->f_frsize = info.cluster_size;
  buf->f_blocks = info.clusters;
  buf->f_bfree = info.free_clusters;
  buf->f_bavail = info.free_clusters;
  buf->f_files = info.clusters;
  buf->f_ffree = info.free_clusters;
  buf->f_favail = info.free_clusters;
  buf->f_fsid = info.serial;
  buf->f_namemax = NAME_MAX;
  return 0;
}

} // namespace dos64
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_SYS_STATVFS_DOS64_STATVFS_UTILS_H