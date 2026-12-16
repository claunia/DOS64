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
 * @file codepage.c
 * @brief Code page 437's table alone, for the loader.
 */

// lib/nls defines nls_codepages and nls_codepage_count in codepages.c alone: defining them here keeps that object, and
// its 99 code pages, out of the loader, which reads its volume in code page 437 (volume.c).
#define NLS_ONLY_CODEPAGE 437

#include "../../lib/nls/src/codepages.c"