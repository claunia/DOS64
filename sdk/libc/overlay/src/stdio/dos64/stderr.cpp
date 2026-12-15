// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file stderr.cpp
 * @brief The stderr stream of DOS64, on handle 2.
 */

#include "src/stdio/stderr.h"

#include "hdr/types/FILE.h"
#include "src/__support/File/dos64/file.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"

namespace LIBC_NAMESPACE_DECL {

static Dos64File StdErr(2, nullptr, 0, _IONBF, false,
                        File::ModeFlags(File::OpenMode::APPEND));

LLVM_LIBC_VARIABLE(FILE *, stderr) = reinterpret_cast<FILE *>(&StdErr);

} // namespace LIBC_NAMESPACE_DECL