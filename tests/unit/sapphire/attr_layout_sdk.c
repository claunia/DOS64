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
 * @file attr_layout_sdk.c
 * @brief Exports the SDK header's sap_text_attr layout and constants for the mirror test.
 *
 * The mirror of the host's private header, which attr_layout_lib.c exports; host_api_tests.cpp
 * compares the two (D403).
 */

#include <stddef.h>

#include <sapphire/sapphire.h>

const unsigned long sap_attr_sdk_size = sizeof(sap_text_attr);

const unsigned long sap_attr_sdk_offsets[] = {
    offsetof(sap_text_attr, effects),
    offsetof(sap_text_attr, rotation),
    offsetof(sap_text_attr, alignment),
    offsetof(sap_text_attr, box_width),
    offsetof(sap_text_attr, encoding),
    offsetof(sap_text_attr, codepage),
};

const unsigned long sap_attr_sdk_offset_count =
    sizeof(sap_attr_sdk_offsets) / sizeof(sap_attr_sdk_offsets[0]);

const unsigned long sap_attr_sdk_constants[] = {
    SAP_TEXT_BOLD,       SAP_TEXT_LIGHT,  SAP_TEXT_ITALIC, SAP_TEXT_UNDERLINED, SAP_TEXT_OUTLINED,
    SAP_TEXT_ROTATE_0,   SAP_TEXT_ROTATE_90, SAP_TEXT_ROTATE_180, SAP_TEXT_ROTATE_270,
    SAP_TEXT_ALIGN_LEFT, SAP_TEXT_ALIGN_CENTER, SAP_TEXT_ALIGN_RIGHT, SAP_TEXT_JUSTIFY,
    SAP_TEXT_ENCODING_DEFAULT, SAP_TEXT_ENCODING_CODEPAGE, SAP_TEXT_ENCODING_UTF8,
};

const unsigned long sap_attr_sdk_constant_count =
    sizeof(sap_attr_sdk_constants) / sizeof(sap_attr_sdk_constants[0]);
