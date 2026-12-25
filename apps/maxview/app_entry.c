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
 * @file app_entry.c
 * @brief MAXVIEW's .APP entry point: sap_init(), the desktop loop, sap_exit() (D343, D403).
 *
 * SAPPHIRE.EXE maps this image into its address space with DOS64_SYS_LOAD_MODULE and starts a C11 thread at this
 * entry point. sap_init() finds the host's pipes, which the host set before starting the thread; sap_exit()
 * disconnects, which ends the host's message loop.
 */

#include <sapphire/sapphire.h>

/** MAXVIEW's main loop, in main.c: everything but the screen setup and the host connection. */
int maxview_main(sap_handle *h);

/** The .APP's entry point, which SAPPHIRE.EXE's thread trampoline calls. */
int app_main(void)
{
    sap_handle *h = sap_init();

    if(!h) return 1;

    int result = maxview_main(h);

    sap_exit(h);

    return result;
}
