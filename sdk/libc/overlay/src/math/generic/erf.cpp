// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file erf.cpp
 * @brief erf() for doubles, which LLVM libc does not have yet (calerf.h).
 */

#include "src/math/erf.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/math/generic/calerf.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(double, erf, (double x)) {
  if (x != x)
    return x + x;
  double y = fputil::abs(x);
  if (y <= 0.46875)
    return calerf::erf_small(x);
  double result = (0.5 - calerf::erfc_large(y)) + 0.5;
  return x < 0 ? -result : result;
}

} // namespace LIBC_NAMESPACE_DECL