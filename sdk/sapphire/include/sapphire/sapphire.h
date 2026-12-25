// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sapphire.h
 * @brief Sapphire, DOS64's library for graphical programs (D251, D269, D343, D402): drawing, windows and events,
 * controls and resources, as GEM's VDI and AES gave theirs, with an API of its own.
 *
 * Programs include <sapphire/sapphire.h> and link the bindings (sdk/sapphire), which reach the host, SAPPHIRE.EXE,
 * over an in-process pipe (D253). Programs never carry the components; the host holds them (lib/sapphire).
 *
 * sap_init() connects to the host and gives the sap_handle every other call takes; it returns NULL when the host is
 * not there (D343). sap_exit() disconnects.
 *
 * The layers, each with its header:
 * - <sapphire/draw.h>: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 * - <sapphire/window.h>: windows with their parts, the desktop, and one wait for every event.
 * - <sapphire/control.h>: trees of objects, menus, dialogs, alerts.
 * - <sapphire/resource.h>: the .rsrc trees and .icon sections of D344.
 */

#ifndef DOS64_SDK_SAPPHIRE_SAPPHIRE_H
#define DOS64_SDK_SAPPHIRE_SAPPHIRE_H

#ifdef __cplusplus
extern "C"
{
#endif

    /** The connection to the host, which sap_init() gives and sap_exit() takes back. */
    typedef struct sap_handle sap_handle;

    /** Connects to the host, SAPPHIRE.EXE. Returns NULL when the host is not there: a Sapphire program run without
     *  the host says so and exits (D343). */
    sap_handle *sap_init(void);

    /** Disconnects from the host. */
    void sap_exit(sap_handle *h);

#ifdef __cplusplus
}
#endif

#include <sapphire/draw.h>
#include <sapphire/window.h>
#include <sapphire/control.h>
#include <sapphire/resource.h>

#endif  // DOS64_SDK_SAPPHIRE_SAPPHIRE_H
