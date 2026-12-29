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
 * @file main.c
 * @brief WRITE.APP, Sapphire Write: a clean-room recreation of GEM Write 1.0's interface.
 *
 * The menu bar, the document window and the status line follow what GEM Write 1.0 shows, observed
 * running in the MS-DOS 6.22 VM; the decompilation was read only to learn what the original does,
 * as the clean room rule has it, and none of its code is translated or copied. This commit is the
 * skeleton: the entry point and the string resources; the menu bar, the document window and the
 * document come next.
 */

#include "write.h"

#include <stdio.h>
#include <string.h>

#include "write.h"

int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    wt_strings_load(h);

    return 0;
}