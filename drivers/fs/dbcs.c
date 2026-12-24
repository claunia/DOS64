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
 * @file dbcs.c
 * @brief An installable file system's characters of two bytes: the kernel's, through FSH_QSYSINFO (D392).
 *
 * Each FSD has a copy of lib/nls of its own, built with NLS_DBCS_SYSTEM, which asks nls_dbcs_system() for the pairs of
 * a double-byte code page: they are the ones the kernel read from DBCS.SYS, which it keeps, so a code page's are asked
 * once and kept. A code page whose pairs the kernel has not read yet is asked again the next time.
 */

#include <dos64/ifs.h>
#include <nls/codepage.h>

/// The double-byte code pages DOS64 has: 932, 936, 949 and 950.
#define PAGES 4

static nls_dbcs pages[PAGES];
static unsigned count;

const nls_dbcs *nls_dbcs_system(uint16_t codepage)
{
    for(unsigned i = 0; i < count; i++)
        if(pages[i].codepage == codepage) return &pages[i];

    QSI_DBCS_INFO info = {.usCodePage = codepage};

    if(!codepage || count == PAGES || FSH_QSYSINFO(QSI_DBCS, &info, sizeof(info)) || info.usCodePage != codepage)
        return NULL;

    pages[count] = (nls_dbcs){.codepage     = codepage,
                              .lead_first   = info.bLeadFirst,
                              .lead_last    = info.bLeadLast,
                              .trail_first  = info.bTrailFirst,
                              .trail_last   = info.bTrailLast,
                              .to_unicode   = info.pToUnicode,
                              .from_unicode = info.pFromUnicode,
                              .from_count   = info.cFromUnicode};

    return &pages[count++];
}