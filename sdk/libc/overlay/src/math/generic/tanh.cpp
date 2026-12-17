// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tanh.cpp
 * @brief tanh() for doubles, which LLVM libc does not have yet: from expm1,
 * and 1 where the result rounds to it.
 */

#include "src/math/tanh.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/__support/math/expm1.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(double, tanh, (double x)) {
  double a = x < 0 ? -x : x;
  double result;

  if (x != x)
    return x + x;
  if (a < 0x1p-55) // tanh(x) is x to within rounding.
    return x;
  if (a < 1) {
    double t = math::expm1(-2 * a);
    result = -t / (t + 2);
  } else if (a < 22) {
    double t = math::expm1(2 * a);
    result = 1 - 2 / (t + 2);
  } else {
    result = 1;
  }
  return x < 0 ? -result : result;
}

} // namespace LIBC_NAMESPACE_DECL