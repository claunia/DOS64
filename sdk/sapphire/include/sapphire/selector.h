// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file selector.h
 * @brief The file selector: the host's common dialog for choosing a file (D402).
 *
 * The selector is the host's, so every program shows the same dialog and none carries its own
 * copy: a modal window with a directory field, the directory's entries in a list — directories
 * first, then the files that match a pattern — and OK and Cancel buttons, as GEM's. Choosing a
 * directory navigates into it; choosing a file gives the program its full path. A path typed in
 * the field and confirmed with OK navigates or chooses, whichever it names.
 *
 * Programs include <sapphire/sapphire.h> and this header, and link the bindings (sdk/sapphire).
 */

#ifndef DOS64_SDK_SAPPHIRE_SELECTOR_H
#define DOS64_SDK_SAPPHIRE_SELECTOR_H

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /**
     * Shows the host's file selector and waits for the user. @p title is the dialog's title,
     * @p dir the directory shown first (NULL for the root of the current drive), @p pattern an
     * optional DOS wildcard ("*.APP") the listed files must match, NULL or empty for every file.
     * Returns 1 when a file was chosen, with its full path copied into @p out_path (up to
     * @p out_size bytes, always terminated), 0 when the user cancelled, and 0 when the host is
     * too old to have the selector. The file exists: a path the user types that names none is
     * refused.
     */
    int sap_file_selector(sap_handle *h, const char *title, const char *dir, const char *pattern,
                          char *out_path, int out_size);

    /**
     * Shows the host's file selector for the name to save a file under, and waits for the user. As
     * sap_file_selector(), but a path the user types that names no file yet, in a directory that
     * exists, is chosen too. A file that exists may be chosen as well: the program asks before
     * writing over it. Returns 1 with the full path in @p out_path, 0 when the user cancelled, and 0
     * when the host is too old to have this selector.
     */
    int sap_file_selector_save(sap_handle *h, const char *title, const char *dir, const char *pattern,
                               char *out_path, int out_size);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SDK_SAPPHIRE_SELECTOR_H */
