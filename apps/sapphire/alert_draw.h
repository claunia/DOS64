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
 * @file alert_draw.h
 * @brief The alert's drawing entry points, with lib/sapphire types (host.c, alert.c and the tests only).
 *
 * host_api.c includes the SDK headers and must not see the lib's types (D343), so these declarations
 * stay out of alert.h.
 */

#ifndef DOS64_SAPPHIRE_ALERT_DRAW_H
#define DOS64_SAPPHIRE_ALERT_DRAW_H

#include <stddef.h>

#include "sap_draw.h"

#ifdef __cplusplus
extern "C"
{
#endif

/** Measures text with a sap_font: the alert_measure_fn with @p ctx as a const sap_font *. */
int alert_measure_font(void *ctx, const char *text, size_t len);

/**
 * Draws the alert icon at @p x, @p y, a @p size square: a filled box in the icon's colour with its
 * glyph centred in white. ALERT_ICON_NOTE and ALERT_ICON_READ are blue with "i" and "?", ALERT_ICON_STOP
 * is red with "X"; any other icon draws nothing.
 */
void alert_draw_icon(sap_surface *s, const sap_font *font, int icon, int x, int y, int size);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SAPPHIRE_ALERT_DRAW_H */
