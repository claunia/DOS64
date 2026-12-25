// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file saphello.c
 * @brief HELLO.APP: a minimal Sapphire program (D343).
 *
 * Shows an alert, draws text on the screen, and waits for a key. Built as a .APP of the sapphire subsystem
 * (5341h), which COMMAND.COM does not run: start it with `SAPPHIRE HELLO.APP` or from MAXVIEW.
 */

#include <string.h>

#include <sapphire/sapphire.h>

/** The .APP's entry point, which sapcrt1.cpp's dos64_sap_start calls with the host's function table. */
int app_main(const sap_host_api *api)
{
    sap_handle *h = sap_init(api);

    if(!h) return 1;  /* No host: sap_init returns NULL (D343). */

    /* Show an alert dialog. */
    sap_dialog_alert(h, SAP_ICON_NOTE, "Hello, World!\nThis is a Sapphire program.", "&OK", 0);

    /* Draw on the screen. */
    sap_surface *screen = sap_draw_screen(h);

    sap_draw_fill(h, screen, (sap_rect){0, 0, 640, 480}, SAP_LIGHT_GRAY);
    sap_draw_text(h, screen, NULL, 40, 40, "Hello, World!", 13, SAP_BLUE, SAP_LIGHT_GRAY);
    sap_draw_text(h, screen, NULL, 40, 80, "Press any key to exit.", 22, SAP_BLACK, SAP_LIGHT_GRAY);
    sap_draw_flush(h, (sap_rect){0, 0, 640, 480});

    /* Wait for a key press. */
    sap_event e;

    for(;;)
    {
        sap_event_wait(h, &e, 1000);

        if(e.kind == SAP_EVENT_KEY) break;
    }

    sap_exit(h);

    return 0;
}
