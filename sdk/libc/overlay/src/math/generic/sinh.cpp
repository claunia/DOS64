// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sinh.cpp
 * @brief sinh() for doubles, which LLVM libc does not have yet: from expm1
 * near zero, where exp would lose the small result, and exp elsewhere, halved
 * before squaring where exp alone would overflow.
 */

#include "src/math/sinh.h"
#include "src/__support/FPUtil/FEnvImpl.h"
#include "src/__support/FPUtil/FPBits.h"
#include "src/__support/common.h"
#include "src/__support/macros/config.h"
#include "src/__support/math/exp.h"
#include "src/__support/math/expm1.h"

namespace LIBC_NAMESPACE_DECL {

LLVM_LIBC_FUNCTION(double, sinh, (double x)) {
  double a = x < 0 ? -x : x;
  double result;

  if (x != x)
    return x + x;
  if (a < 0x1p-28) // sinh(x) is x to within rounding.
    return x;
  if (a < 22) {
    double t = math::expm1(a);
    result = a < 1 ? 0.5 * (2 * t - t * t / (t + 1)) : 0.5 * (t + t / (t + 1));
  } else if (a < 709.78) {
    result = 0.5 * math::exp(a);
  } else {
    double w = math::exp(0.5 * a);
    result = (0.5 * w) * w;
    // sinh(x) overflows from 710.48: a range error, which exp only reports
    // itself from 1419.57.
    if (result == fputil::FPBits<double>::inf().get_val() &&
        a != fputil::FPBits<double>::inf().get_val()) {
      fputil::set_errno_if_required(ERANGE);
      fputil::raise_except_if_required(FE_OVERFLOW | FE_INEXACT);
    }
  }
  return x < 0 ? -result : result;
}

} // namespace LIBC_NAMESPACE_DECL