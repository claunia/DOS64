// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file calerf.h
 * @brief The error function and its complement for doubles, from W. J. Cody's
 * rational Chebyshev approximations (Math. Comp. 23, 1969; CALERF).
 *
 * Within a few units in the last place: 4 for erf() and 7 for erfc(), against
 * correctly rounded results, where LLVM libc's own functions are correctly
 * rounded. The coefficients are Cody's.
 */

#ifndef LLVM_LIBC_SRC_MATH_GENERIC_CALERF_H
#define LLVM_LIBC_SRC_MATH_GENERIC_CALERF_H

#include "src/__support/FPUtil/BasicOperations.h"
#include "src/__support/FPUtil/NearestIntegerOperations.h"
#include "src/__support/macros/config.h"
#include "src/__support/math/exp.h"

namespace LIBC_NAMESPACE_DECL {
namespace calerf {

// |x| <= 0.46875: erf(x) = x * A(x^2) / B(x^2).
constexpr double A[5] = {3.16112374387056560e00, 1.13864154151050156e02,
                         3.77485237685302021e02, 3.20937758913846947e03,
                         1.85777706184603153e-1};
constexpr double B[4] = {2.36012909523441209e01, 2.44024637934444173e02,
                         1.28261652607737228e03, 2.84423683343917062e03};
// 0.46875 < |x| <= 4: erfc(x) = exp(-x^2) * C(x) / D(x).
constexpr double C[9] = {
    5.64188496988670089e-1, 8.88314979438837594e00, 6.61191906371416295e01,
    2.98635138197400131e02, 8.81952221241769090e02, 1.71204761263407058e03,
    2.05107837782607147e03, 1.23033935479799725e03, 2.15311535474403846e-8};
constexpr double D[8] = {1.57449261107098347e01, 1.17693950891312499e02,
                         5.37181101862009858e02, 1.62138957456669019e03,
                         3.29079923573345963e03, 4.36261909014324716e03,
                         3.43936767414372164e03, 1.23033935480374942e03};
// |x| > 4: erfc(x) = exp(-x^2) / x * (1 / sqrt(pi) + P(1/x^2) / x^2 Q(1/x^2)).
constexpr double P[6] = {3.05326634961232344e-1, 3.60344899949804439e-1,
                         1.25781726111229246e-1, 1.60837851487422766e-2,
                         6.58749161529837803e-4, 1.63153871373020978e-2};
constexpr double Q[5] = {2.56852019228982242e00, 1.87295284992346725e00,
                         5.27905102951428412e-1, 6.05183413124413191e-2,
                         2.33520497626869185e-3};
constexpr double INV_SQRT_PI = 5.6418958354775628695e-1;

// erf(x) for |x| <= 0.46875.
LIBC_INLINE double erf_small(double x) {
  double y = fputil::abs(x);
  double ysq = y > 0x1p-53 ? y * y : 0;
  double num = A[4] * ysq, den = ysq;
  for (int i = 0; i < 3; i++) {
    num = (num + A[i]) * ysq;
    den = (den + B[i]) * ysq;
  }
  return x * (num + A[3]) / (den + B[3]);
}

// exp(-y^2), with y^2 split so that its rounding error does not grow.
LIBC_INLINE double exp_minus_square(double y) {
  double head = fputil::trunc(y * 16) / 16;
  double rest = (y - head) * (y + head);
  return math::exp(-head * head) * math::exp(-rest);
}

// erfc(y) for y > 0.46875.
LIBC_INLINE double erfc_large(double y) {
  if (y <= 4) {
    double num = C[8] * y, den = y;
    for (int i = 0; i < 7; i++) {
      num = (num + C[i]) * y;
      den = (den + D[i]) * y;
    }
    return exp_minus_square(y) * (num + C[7]) / (den + D[7]);
  }
  if (y >= 27.3) // Below half the smallest subnormal double from 27.226.
    return 0;
  double ysq = 1 / (y * y);
  double num = P[5] * ysq, den = ysq;
  for (int i = 0; i < 4; i++) {
    num = (num + P[i]) * ysq;
    den = (den + Q[i]) * ysq;
  }
  double result = (INV_SQRT_PI - ysq * (num + P[4]) / (den + Q[4])) / y;
  if (y < 26.5)
    return exp_minus_square(y) * result;
  // erfc(y) is subnormal from 26.55: exp(-y^2) is computed times e^416, so
  // that only the last product is rounded to a subnormal. head has at most 9
  // significant bits, so that 416 - head * head is exact.
  double head = fputil::trunc(y * 16) / 16;
  double rest = (y - head) * (y + head);
  return math::exp(416 - head * head) * math::exp(-rest) * result *
         math::exp(-416.0);
}

} // namespace calerf
} // namespace LIBC_NAMESPACE_DECL

#endif // LLVM_LIBC_SRC_MATH_GENERIC_CALERF_H