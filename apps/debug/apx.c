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
 * @file apx.c
 * @brief APX's EVEX map 4: an entry's forms for EVEX.ND, NF and the condition.
 */

#include <stdio.h>
#include <string.h>

#include "tables.h"

/** CCMPcc's and CTESTcc's conditions, EVEX.P2's low four bits: T and F where Jcc has P and NP. */
static const char *const conditions[16] = {"O", "NO", "B", "NB", "Z", "NZ", "BE", "A",
                                           "S", "NS", "T", "F",  "L", "GE", "LE", "G"};

static bool has(const char *flags, const char *flag) { return strstr(flags, flag) != NULL; }

bool x86_apx_form(const char *entry, bool nd, bool nf, int condition, char *out, size_t size)
{
    char        name[48], operands[48] = "", flags[32] = "";
    const char *bar = strchr(entry, '|');

    if(!bar) return false;

    snprintf(name, sizeof(name), "%.*s", (int)(bar - entry), entry);

    const char *second = strchr(bar + 1, '|');

    if(second)
    {
        snprintf(operands, sizeof(operands), "%.*s", (int)(second - bar - 1), bar + 1);
        snprintf(flags, sizeof(flags), "%s", second + 1);
    }
    else
        snprintf(operands, sizeof(operands), "%s", bar + 1);

    char result_name[48], result_operands[64];

    snprintf(result_name, sizeof(result_name), "%s", name);
    snprintf(result_operands, sizeof(result_operands), "%s", operands);

    // The size of the first operand, for a new data destination of its size.
    char size_letters[8] = "";

    snprintf(size_letters, sizeof(size_letters), "%.*s", (int)strcspn(operands + 1, ","), operands + 1);

    if(has(flags, "cc"))
    {
        // CCMPcc and CTESTcc: the condition is EVEX.P2's low four bits, NF among them; no new destination.
        if(nd) return false;

        snprintf(result_name, sizeof(result_name), "%s%s", name, conditions[condition & 15]);
    }
    else if(has(flags, "cf"))
    {
        // CMOVcc: CFCMOVcc loads without ND and NF, stores with NF alone; with ND it is CMOVcc, or with NF too
        // CFCMOVcc, to a new destination.
        const char *cc = name + 4;

        if(!nd && !nf)
            snprintf(result_name, sizeof(result_name), "CFCMOV%s", cc);
        else if(!nd)
        {
            snprintf(result_name, sizeof(result_name), "CFCMOV%s", cc);
            snprintf(result_operands, sizeof(result_operands), "Ev,Gv");
        }
        else
        {
            snprintf(result_name, sizeof(result_name), "%s%s", nf ? "CFCMOV" : "CMOV", cc);
            snprintf(result_operands, sizeof(result_operands), "Bv,%s", operands);
        }
    }
    else
    {
        if(nf && !has(flags, "nf")) return false;

        if(has(flags, "nd1"))
        {
            if(!nd) return false;
        }
        else if(has(flags, "zu"))
        {
            // ND makes SETcc SETZUcc and IMUL IMULZU, which zero the rest of the register.
            if(nd && !strncmp(name, "SET", 3))
                snprintf(result_name, sizeof(result_name), "SETZU%s", name + 3);
            else if(nd)
                snprintf(result_name, sizeof(result_name), "%sZU", name);
        }
        else if(nd)
        {
            if(!has(flags, "nd")) return false;

            snprintf(result_operands, sizeof(result_operands), "B%s,%s", size_letters, operands);
        }
    }

    snprintf(out, size, "%s|%s|%s", result_name, result_operands, flags);
    return true;
}