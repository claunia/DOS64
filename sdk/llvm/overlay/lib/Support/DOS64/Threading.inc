// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Threading.inc
 * @brief LLVM's thread queries on DOS64 (D109).
 *
 * Only used when LLVM is built with threads. DOS64's threads are C11 fibers on
 * one processor (D113): they never run at the same time, have no names and
 * no priorities.
 */

#include <threads.h>

uint64_t llvm::get_threadid() {
  return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(thrd_current()));
}

uint32_t llvm::get_max_thread_name_length() { return 0; }

void llvm::set_thread_name(const Twine &Name) {}

void llvm::get_thread_name(SmallVectorImpl<char> &Name) { Name.clear(); }

llvm::SetThreadPriorityResult
llvm::set_thread_priority(ThreadPriority Priority) {
  return SetThreadPriorityResult::SUCCESS;
}

static int computeHostNumHardwareThreads() { return 1; }

void llvm::ThreadPoolStrategy::apply_thread_strategy(
    unsigned ThreadPoolNum) const {}

llvm::BitVector llvm::get_thread_affinity_mask() { return {}; }

unsigned llvm::get_cpus() { return 1; }

int llvm::get_physical_cores() { return 1; }