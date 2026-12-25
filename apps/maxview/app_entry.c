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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file app_entry.c
 * @brief MAXVIEW's .APP entry point: app_main(), sap_init(), the desktop loop, sap_exit() (D343, D403).
 *
 * A .APP is its own format (D343, D403), neither an executable nor a DLL: SAPPHIRE.EXE maps this image into its
 * address space with DOS64_SYS_LOAD_MODULE and calls dos64_sap_start from sapcrt1.cpp on the same thread, passing
 * the sap_host_api function table. app_main takes the table, sap_init() connects through it, and sap_exit()
 * disconnects.
 */

#include <dos64.h>

#include <sapphire/sapphire.h>

/** MAXVIEW's main loop, in main.c: everything but the screen setup and the host connection. */
int maxview_main(sap_handle *h);

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls. The host passes the sap_host_api function
 *  table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;

    int result = maxview_main(h);

    sap_exit(h);

    return result;
}
