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
 * @file groups.h
 * @brief The merger of a package's group shortcuts into MAXVIEW's settings (D470).
 *
 * A package names in its manifest's [Groups] section the shortcuts it adds to MAXVIEW's program groups.
 * pkg_install() merges them into MAXVIEW.INI when the package is installed and pkg_remove() takes them out
 * when it is removed, so PKG and SETUP get the behavior from lib/pkg alone. The merger itself works on the
 * file's text, which the host's unit tests exercise directly.
 */

#ifndef DOS64_PKG_GROUPS_H
#define DOS64_PKG_GROUPS_H

#include <pkg/manifest.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Where MAXVIEW's settings are, the file a package's group shortcuts are merged into (D470).
#define PKG_MAXVIEW_INI "DOS64\\SAPPHIRE\\MAXVIEW.INI"

    /**
     * Merges a package's group shortcuts into MAXVIEW.INI's text. With @p remove false, each shortcut of
     * @p manifest is appended to the [GroupN] section whose Name names its group, that section created at
     * the end when no group has that name; a shortcut whose command the group already holds is left alone,
     * so installing twice changes nothing. With @p remove true, each shortcut is taken out of its group by
     * its command, and a group left without shortcuts is removed with its section. Everything else in the
     * text is kept byte for byte, and new lines use the file's own line ending, CRLF when it has none.
     *
     * The result is written to @p out, which may be @p text itself, and its length to @p out_length (0
     * when a remove emptied the text). Returns false only when the result does not fit in @p size.
     */
    bool pkg_groups_merge(const char *text, size_t length, const pkg_manifest *manifest, bool remove,
                          char *out, size_t size, size_t *out_length);

#ifdef __cplusplus
}
#endif

#endif // DOS64_PKG_GROUPS_H