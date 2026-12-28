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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file theme_layout_lib.c
 * @brief Exports the host's own sap_theme layout and preset constants for the mirror test.
 *
 * The host reads a program's sap_theme in the program's memory (D403), so the SDK's header must
 * mirror the host's private one field for field. This file compiles against the host's header and
 * exports its layout; theme_layout_sdk.c exports the SDK header's, and host_api_tests.cpp compares
 * the two, so a drift between the headers fails a test instead of corrupting memory in the VM.
 */

#include <stddef.h>

#include "sap_theme.h"

const unsigned long sap_theme_lib_size = sizeof(sap_theme);

const unsigned long sap_theme_lib_offsets[] = {
    offsetof(sap_theme, text),
    offsetof(sap_theme, paper),
    offsetof(sap_theme, mnemonic),
    offsetof(sap_theme, highlight),
    offsetof(sap_theme, shadow),
    offsetof(sap_theme, desktop_pattern),
    offsetof(sap_theme, desktop_fg),
    offsetof(sap_theme, desktop_bg),
    offsetof(sap_theme, face_pattern),
    offsetof(sap_theme, face_fg),
    offsetof(sap_theme, face_bg),
    offsetof(sap_theme, title_pattern),
    offsetof(sap_theme, title_fg),
    offsetof(sap_theme, title_bg),
    offsetof(sap_theme, inactive_pattern),
    offsetof(sap_theme, inactive_fg),
    offsetof(sap_theme, inactive_bg),
    offsetof(sap_theme, info_pattern),
    offsetof(sap_theme, info_fg),
    offsetof(sap_theme, info_bg),
    offsetof(sap_theme, track_pattern),
    offsetof(sap_theme, track_fg),
    offsetof(sap_theme, track_bg),
};

const unsigned long sap_theme_lib_offset_count =
    sizeof(sap_theme_lib_offsets) / sizeof(sap_theme_lib_offsets[0]);

const unsigned long sap_theme_lib_constants[] = {
    SAP_THEME_PRESET_DEFAULT, SAP_THEME_PRESET_VIEWMAX, SAP_THEME_PRESET_FREEGEM, SAP_THEME_PRESET_MONOCHROME,
    SAP_THEME_PRESET_COLOR, SAP_THEME_PRESET_LCD_PLASMA, SAP_THEME_PRESET_BRIGHT, SAP_THEME_PRESET_PASTEL,
    SAP_THEME_PRESET_PASTURE, SAP_THEME_PRESET_TRAD, SAP_THEME_PRESET_SUNSET, SAP_THEME_PRESET_COUNT,
};

const unsigned long sap_theme_lib_constant_count =
    sizeof(sap_theme_lib_constants) / sizeof(sap_theme_lib_constants[0]);
