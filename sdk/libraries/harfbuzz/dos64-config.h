// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64-config.h
 * @brief HarfBuzz's mutexes on DOS64: C11's, so that a program written in C links no C++ library.
 *
 * Included before each of HarfBuzz's sources, which take these for their own.
 */
#pragma once

#include <threads.h>

typedef mtx_t hb_mutex_impl_t;

#define hb_mutex_impl_init(M)   mtx_init((M), mtx_plain)
#define hb_mutex_impl_lock(M)   mtx_lock(M)
#define hb_mutex_impl_unlock(M) mtx_unlock(M)
#define hb_mutex_impl_finish(M) mtx_destroy(M)