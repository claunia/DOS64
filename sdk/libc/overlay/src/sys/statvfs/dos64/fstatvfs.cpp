// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fstatvfs.cpp
 * @brief fstatvfs() on DOS64: the size and free space of the drive an open file
 * is on.
 */

#include "src/sys/statvfs/fstatvfs.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"
#include "src/sys/statvfs/dos64/statvfs_utils.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, fstatvfs, (int fd, struct statvfs *buf)) {
  dos64_file_info info;
  long long result =
      dos64::syscall(DOS64_SYS_FILE_INFO, static_cast<unsigned long long>(fd),
                     reinterpret_cast<unsigned long long>(&info));
  if (result < 0)
    return dos64::posix_result(result);
  return dos64::fill_statvfs(static_cast<char>('A' + info.drive), buf);
}

} // namespace LIBC_NAMESPACE_DECL