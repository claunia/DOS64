// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file Memory.inc
 * @brief LLVM's page allocation on DOS64's API (D109).
 *
 * DOS64's blocks have no protection to change: a block that may ever hold
 * code is allocated executable, so later protection changes are no-ops.
 */

#include "DOS64.h"
#include "llvm/Support/Alignment.h"
#include "llvm/Support/DataTypes.h"
#include "llvm/Support/Process.h"

namespace llvm {
namespace sys {

MemoryBlock Memory::allocateMappedMemory(size_t NumBytes,
                                         const MemoryBlock *const NearBlock,
                                         unsigned PFlags, std::error_code &EC) {
  EC = std::error_code();
  if (NumBytes == 0)
    return MemoryBlock();

  static const size_t PageSize = Process::getPageSizeEstimate();
  const size_t NumPages = (NumBytes + PageSize - 1) / PageSize;
  // Memory may be made executable later, as JIT code is: always allow it.
  void *Addr =
      dos64_allocate(PageSize * NumPages, DOS64_MEMORY_EXECUTE | DOS64_MEMORY_ZERO);
  if (DOS64_FAILED(Addr)) {
    EC = dos64::errorCode(reinterpret_cast<intptr_t>(Addr));
    return MemoryBlock();
  }

  MemoryBlock Result;
  Result.Address = Addr;
  Result.AllocatedSize = PageSize * NumPages;
  Result.Flags = PFlags;
  return Result;
}

std::error_code Memory::releaseMappedMemory(MemoryBlock &M) {
  if (M.Address == nullptr || M.AllocatedSize == 0)
    return std::error_code();

  int64_t Return = dos64_free(M.Address);
  if (Return < 0)
    return dos64::errorCode(Return);

  M.Address = nullptr;
  M.AllocatedSize = 0;
  return std::error_code();
}

std::error_code Memory::protectMappedMemory(const MemoryBlock &M,
                                            unsigned Flags) {
  if (M.Address == nullptr || M.AllocatedSize == 0)
    return std::error_code();
  if (!Flags)
    return std::error_code(EINVAL, std::generic_category());
  if (Flags & MF_EXEC)
    Memory::InvalidateInstructionCache(M.Address, M.AllocatedSize);
  return std::error_code();
}

// x86 keeps its instruction cache coherent.
void Memory::InvalidateInstructionCache(const void *Addr, size_t Len) {}

} // namespace sys
} // namespace llvm