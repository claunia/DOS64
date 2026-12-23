// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file llvm-config.h
 * @brief What DemangleConfig.h includes from LLVM's generated configuration: nothing it needs, outside LLVM's build.
 *
 * The demangler is compiled into DEBUG alone, statically, so it exports nothing and needs none of LLVM's settings.
 */

#ifndef DOS64_LLVM_DEMANGLE_LLVM_CONFIG_H
#define DOS64_LLVM_DEMANGLE_LLVM_CONFIG_H

#endif