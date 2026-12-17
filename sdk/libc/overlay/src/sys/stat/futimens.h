// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file futimens.h
 * @brief The declaration of futimens(), which LLVM libc does not have yet.
 */

#ifndef LLVM_LIBC_SRC_SYS_STAT_FUTIMENS_H
#define LLVM_LIBC_SRC_SYS_STAT_FUTIMENS_H

#include "hdr/types/struct_timespec.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

int futimens(int fd, const struct timespec times[2]);

} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_SYS_STAT_FUTIMENS_H