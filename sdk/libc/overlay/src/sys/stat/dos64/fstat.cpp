// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file fstat.cpp
 * @brief fstat() of a DOS64 handle: a character device or a file.
 */

#include "src/sys/stat/fstat.h"
#include "src/__support/OSUtil/dos64/posix.h"
#include "src/__support/common.h"
#include "src/__support/libc_errno.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(int, fstat, (int fd, struct stat *st)) {
  long long info_bits =
      dos64::syscall(DOS64_SYS_IOCTL, static_cast<unsigned long long>(fd),
                     DOS64_IOCTL_GET_INFO);
  if (info_bits < 0)
    return dos64::posix_result(info_bits);
  dos64_file_info info{};
  bool device = info_bits & DOS64_DEVICE_CHAR;
  if (!device) {
    long long result =
        dos64::syscall(DOS64_SYS_FILE_INFO, static_cast<unsigned long long>(fd),
                       reinterpret_cast<unsigned long long>(&info));
    if (result < 0)
      return dos64::posix_result(result);
  }
  dos64::to_stat(info, device, st);
  return 0;
}

} // namespace LIBC_NAMESPACE_DECL