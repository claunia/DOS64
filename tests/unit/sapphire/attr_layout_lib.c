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
 * @file attr_layout_lib.c
 * @brief Exports the host's own sap_text_attr layout and constants for the mirror test.
 *
 * The host reads a program's sap_text_attr in the program's memory (D403), so the SDK's header must
 * mirror the host's private one field for field. This file compiles against the host's header and
 * exports its layout; attr_layout_sdk.c exports the SDK header's, and host_api_tests.cpp compares
 * the two, so a drift between the headers fails a test instead of corrupting memory in the VM.
 */

#include <stddef.h>

#include "sap_font.h"

const unsigned long sap_attr_lib_size = sizeof(sap_text_attr);

const unsigned long sap_attr_lib_offsets[] = {
    offsetof(sap_text_attr, effects),
    offsetof(sap_text_attr, rotation),
    offsetof(sap_text_attr, alignment),
    offsetof(sap_text_attr, box_width),
    offsetof(sap_text_attr, encoding),
    offsetof(sap_text_attr, codepage),
};

const unsigned long sap_attr_lib_offset_count =
    sizeof(sap_attr_lib_offsets) / sizeof(sap_attr_lib_offsets[0]);

const unsigned long sap_attr_lib_constants[] = {
    SAP_TEXT_BOLD,       SAP_TEXT_LIGHT,  SAP_TEXT_ITALIC, SAP_TEXT_UNDERLINED, SAP_TEXT_OUTLINED,
    SAP_TEXT_ROTATE_0,   SAP_TEXT_ROTATE_90, SAP_TEXT_ROTATE_180, SAP_TEXT_ROTATE_270,
    SAP_TEXT_ALIGN_LEFT, SAP_TEXT_ALIGN_CENTER, SAP_TEXT_ALIGN_RIGHT, SAP_TEXT_JUSTIFY,
    SAP_TEXT_ENCODING_DEFAULT, SAP_TEXT_ENCODING_CODEPAGE, SAP_TEXT_ENCODING_UTF8,
};

const unsigned long sap_attr_lib_constant_count =
    sizeof(sap_attr_lib_constants) / sizeof(sap_attr_lib_constants[0]);
