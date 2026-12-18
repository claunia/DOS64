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
 * @file mbedtls_host.c
 * @brief The memory mbedTLS's driver configuration asks for, from the C library, for the host's tests: SMB.SYS gets it
 * from the kernel through libmbedcrypto_driver.
 */

#include <stdlib.h>

void *dos64_mbedtls_calloc(size_t count, size_t size) { return calloc(count, size); }

void dos64_mbedtls_free(void *block) { free(block); }