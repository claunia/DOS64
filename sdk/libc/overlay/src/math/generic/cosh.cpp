// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file cosh.cpp
 * @brief cosh() for doubles, which LLVM libc does not have yet: from expm1
 * near zero, then exp, halved before squaring where exp alone would overflow.
 */

#include "src/math/cosh.h"
#include "src/__support/FPUtil/FEnvImpl.h"
#include "src/__support/FPUtil/FPBits.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/__support/math/exp.h"
#include "src/__support/math/expm1.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(double, cosh, (double x)) {
  double a = x < 0 ? -x : x;

  if (x != x)
    return x + x;
  if (a < 0.3465735902799726547) { // Half of ln 2.
    double t = math::expm1(a);
    return 1 + t * t / (2 * (1 + t));
  }
  if (a < 22) {
    double t = math::exp(a);
    return 0.5 * t + 0.5 / t;
  }
  if (a < 709.78)
    return 0.5 * math::exp(a);
  double w = math::exp(0.5 * a);
  double result = (0.5 * w) * w;
  // cosh(x) overflows from 710.48: a range error, which exp only reports
  // itself from 1419.57.
  if (result == fputil::FPBits<double>::inf().get_val() &&
      a != fputil::FPBits<double>::inf().get_val()) {
    fputil::set_errno_if_required(ERANGE);
    fputil::raise_except_if_required(FE_OVERFLOW | FE_INEXACT);
  }
  return result;
}

} // namespace LIBC_NAMESPACE_DECL