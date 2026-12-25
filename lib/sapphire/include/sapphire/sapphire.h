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
 * @brief Sapphire, DOS64's library for graphical programs (D251, D269, D402): drawing, windows and events, controls
 * and resources, as GEM's VDI and AES gave theirs, with an API of its own.
 *
 * The components live in SAPPHIRE.EXE, the host (D343); a program carries only the bindings, which reach the host
 * over an in-process pipe. Programs include <sapphire.h> and link the bindings, never the components.
 *
 * The layers, each with its header:
 * - <sapphire/draw.h>: surfaces, pixels, lines, shapes, fills, bitmaps, text, clipping, the writing modes.
 * - <sapphire/window.h>: windows with their parts, the desktop, and one wait for every event.
 * - <sapphire/control.h>: trees of objects, menus, dialogs, alerts.
 * - <sapphire/resource.h>: the .rsrc trees and .icon sections of D344.
 */

#ifndef DOS64_SAPPHIRE_SAPPHIRE_H
#define DOS64_SAPPHIRE_SAPPHIRE_H

#include <sapphire/draw.h>
#include <sapphire/window.h>
#include <sapphire/control.h>
#include <sapphire/resource.h>

#endif  // DOS64_SAPPHIRE_SAPPHIRE_H
