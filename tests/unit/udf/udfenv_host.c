// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file udfenv_host.c
 * @brief The UDF reader's memory on the host, from the C library, as UDF.IFS takes it from the kernel's heap.
 */

#include <stdlib.h>
#include <string.h>

void *udf_env_allocate(size_t size);
void *udf_env_reallocate(void *block, size_t size);
void  udf_env_free(void *block);

void *udf_env_allocate(size_t size) { return calloc(1, size ? size : 1); }

void *udf_env_reallocate(void *block, size_t size) { return realloc(block, size ? size : 1); }

void udf_env_free(void *block) { free(block); }