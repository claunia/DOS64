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
 * @file testprog.c
 * @brief A minimal Sapphire program for integration testing: connects to the host through the bindings, draws,
 * disconnects. Statically linked into SAPPHIRE.EXE for the first integration test; later a .APP of its own (D343).
 */

#include <stdio.h>

#include <sapphire/sapphire.h>

/** The test program's entry point, run as a C11 thread by the host. */
int testprog_main(void *arg)
{
    (void)arg;

    sap_handle *h = sap_init();

    if(!h)
    {
        printf("testprog: sap_init failed (no host)\n");
        return 1;
    }

    printf("testprog: connected to host\n");

    /* Draw something through the bindings. */
    sap_surface *screen = sap_draw_screen(h);

    sap_draw_fill(h, screen, (sap_rect){10, 10, 200, 100}, SAP_BLUE);
    sap_draw_frame(h, screen, (sap_rect){10, 10, 200, 100}, 2, SAP_WHITE);
    sap_draw_line(h, screen, 10, 10, 210, 110, SAP_RED);
    sap_draw_line(h, screen, 210, 10, 10, 110, SAP_YELLOW);
    sap_draw_flush(h, (sap_rect){0, 0, 320, 200});

    printf("testprog: drawing done\n");

    sap_exit(h);

    printf("testprog: disconnected\n");

    return 0;
}
