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
 * @file apps.h
 * @brief MAXVIEW's programs list: the applications configured, their document types, whether they take parameters,
 *        and the icon sets that show them and their documents.
 *
 * Its entries are those of ViewMAX's [Programs] list: a kind, two icons, an application's name or a pattern, and its
 * document types.
 */

#ifndef MAXVIEW_APPS_H
#define MAXVIEW_APPS_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define APPS_MAX     64  ///< ViewMAX configured about fifty.
#define APPS_TYPES   8   ///< Document types an application takes.
#define APPS_NAME    256
#define APPS_GENERIC -1  ///< No icon set of its own: the generic icons.

    typedef struct
    {
        bool parameters;            ///< It takes parameters: the Open Application dialog asks for them.
        int  app_icon;              ///< The icon set of the application, or APPS_GENERIC.
        int  doc_icon;              ///< The icon set of its documents, or APPS_GENERIC.
        char name[APPS_NAME];       ///< The application's name, as EDIT.EXE, or a pattern, as *.EXE.
        char types[APPS_TYPES][4];  ///< Its documents' types, as TXT.
        int  type_count;
    } app;

    typedef struct
    {
        app list[APPS_MAX];
        int count;
    } app_list;

    /** DOS64's programs list: programs of the types that run, and DOS64's programs that open documents. */
    void apps_defaults(app_list *l);

    /** The configured application named @p name (a file name, without its folder), or NULL. A pattern, as *.EXE,
     *  matches too when @p patterns. */
    app *apps_find(app_list *l, const char *name, bool patterns);

    /** The application that opens documents of @p name's type, the last one configured, or NULL. */
    app *apps_for_document(app_list *l, const char *name);

    /** Configures application @p a by its name, replacing what it had, as the last configured. False when the list is
     *  full. */
    bool apps_configure(app_list *l, const app *a);

    /** Removes the configuration of application @p name; false when it had none. */
    bool apps_remove(app_list *l, const char *name);

    /** An entry as a line of ViewMAX's [Programs] list, as "(P:14,14) EDIT.EXE *.TXT,*.INI". */
    void apps_format(const app *a, char *out, size_t size);

    /** Reads such a line; false when it is not one. */
    bool apps_parse(const char *line, app *a);

#ifdef __cplusplus
}
#endif

#endif  // MAXVIEW_APPS_H