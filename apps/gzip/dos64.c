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
 * @file dos64.c
 * @brief What GZIP.EXE takes from gnulib's larger modules, written for DOS64.
 *
 * gzip's version, which its Makefile writes as version.c, and quotearg_n_style_colon(), with which gzip quotes the
 * names in its messages, as gnulib does for a Unix shell: DOS's names are shown as they are.
 */

#include <config.h>

#include "quotearg.h"
#include "version.h"

char const *Version = VERSION;

char *quotearg_n_style_colon(int n, enum quoting_style style, char const *name)
{
    (void)n;
    (void)style;
    return (char *)name;
}