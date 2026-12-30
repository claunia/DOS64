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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file import.h
 * @brief WRITE.APP's importer: GEM Write's .DOC bytes converted into the native model (D494).
 *
 * GEM Write's .DOC/.FMT files are read compatibility only: the importer converts them into the
 * document model at Open — the pre-wrapped display lines joined into logical paragraphs at the
 * 0x14 paragraph-end markers (each interior break restored to the space the wrap consumed, as the
 * original's REFORM module joins), the attribute toggle bytes tracked and emitted as explicit
 * on/off markers, the blank character 0x00 as U+00A0 no-break space, CP437 mapped to UTF-8, and
 * the ".." command lines kept as plain text, as the roadmap has them stored. The .FMT companion's
 * page format and ruler are read separately (fmt.c), as before.
 */

#ifndef WRITE_IMPORT_H
#define WRITE_IMPORT_H

#include <stdbool.h>

#include "doc.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** Loads a GEM Write .DOC file, converted into the native model. Returns false when the file
     *  cannot be read. */
    bool wt_import_doc(wt_doc *d, const char *path);

#ifdef __cplusplus
}
#endif

#endif