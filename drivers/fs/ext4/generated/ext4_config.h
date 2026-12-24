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
 * @file ext4_config.h
 * @brief lwext4's configuration for DOS64, which its ext4_config.h includes as generated/ext4_config.h.
 *
 * The ext4 feature set, journal and extents; no messages, no assertions, lwext4's own error codes, which need no C
 * library, and memory from functions the reader's user defines: the kernel's for a driver, the C library's on a host.
 */

#ifndef DOS64_EXT4_GENERATED_EXT4_CONFIG_H
#define DOS64_EXT4_GENERATED_EXT4_CONFIG_H

#include <stddef.h>

#define CONFIG_EXT_FEATURE_SET_LVL    F_SET_EXT4
#define CONFIG_JOURNALING_ENABLE      1
#define CONFIG_EXTENTS_ENABLE         1
#define CONFIG_XATTR_ENABLE           0
#define CONFIG_DEBUG_PRINTF           0
#define CONFIG_DEBUG_ASSERT           0
#define CONFIG_HAVE_OWN_ASSERT        1
#define CONFIG_HAVE_OWN_ERRNO         1
#define CONFIG_HAVE_OWN_OFLAGS        1
#define CONFIG_BLOCK_DEV_ENABLE_STATS 0
#define CONFIG_USE_USER_MALLOC        1

#ifdef __cplusplus
extern "C"
{
#endif

    void *ext4_user_malloc(size_t size);
    void *ext4_user_calloc(size_t count, size_t size);
    void *ext4_user_realloc(void *pointer, size_t size);
    void  ext4_user_free(void *pointer);

#ifdef __cplusplus
}
#endif

#endif