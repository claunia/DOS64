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
 * @file app.h
 * @brief SAPPHIRE's .APP loading lifecycle: map the image, start its thread, run the host loop, unload (D403).
 */

#ifndef SAPPHIRE_HOST_APP_H
#define SAPPHIRE_HOST_APP_H

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Loads the .APP at @p path into this process's address space, starts its thread, and runs the host's message
     * loop until the program ends. @p screen_pixels is the display's framebuffer, @p width by @p height pixels,
     * @p pitch bytes a row, in the format @p format. Returns the program's exit code, or a negated DOS64_E_* error.
     */
    int app_run(const char *path, void *screen_pixels, int width, int height, int pitch, sap_pixel_format format);

#ifdef __cplusplus
}
#endif

#endif  // SAPPHIRE_HOST_APP_H
