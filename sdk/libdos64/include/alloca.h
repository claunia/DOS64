// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file alloca.h
 * @brief alloca(), from the SDK's POSIX shim: stack memory, freed when the function returns.
 */

#ifndef DOS64_ALLOCA_H
#define DOS64_ALLOCA_H

#define alloca(size) __builtin_alloca(size)

#endif  // DOS64_ALLOCA_H