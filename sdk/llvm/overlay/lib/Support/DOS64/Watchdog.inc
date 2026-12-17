// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Watchdog.inc
 * @brief LLVM's watchdog on DOS64 (D109).
 *
 * Nothing interrupts a program on DOS64 when its time runs out: the watchdog
 * does nothing.
 */

namespace llvm {
namespace sys {
Watchdog::Watchdog(unsigned int seconds) {}

Watchdog::~Watchdog() {}
} // namespace sys
} // namespace llvm