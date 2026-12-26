// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file clipboard.h
 * @brief The clipboard: the same information in several named formats at once (D402).
 *
 * The clipboard is the host's, one for every program SAPPHIRE runs, so a copy in one program pastes
 * in another and survives the copying program ending. A copy replaces the clipboard: the program
 * clears it, then offers its data in one or more formats, each named MIME-style (as "text/plain"),
 * so the same information goes in several forms at once — a hyperlink as text/uri-list, text/plain
 * and text/html. The receiving program lists the formats with sap_clipboard_count() and
 * sap_clipboard_name(), and takes the first its own order of preference supports, with
 * sap_clipboard_get(): a notepad asks for text/plain, a word processor text/html first.
 *
 * Programs include <sapphire/sapphire.h> and this header, and link the bindings (sdk/sapphire).
 */

#ifndef DOS64_SDK_SAPPHIRE_CLIPBOARD_H
#define DOS64_SDK_SAPPHIRE_CLIPBOARD_H

#include <stdbool.h>

#include <sapphire/sapphire.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** Empties the clipboard. A copy starts with this, then offers its formats. */
    void sap_clipboard_clear(sap_handle *h);

    /**
     * Offers @p size bytes of @p data under the format @p name (MIME-style, as "text/plain"), copied
     * into the host's store, so the program's buffer can be reused or freed at once. A format of the
     * same name is replaced; a new one is appended while the clipboard has room (8 formats, 64 KB
     * each). Returns false when the name or size is bad, the clipboard is full, or memory runs out.
     */
    bool sap_clipboard_offer(sap_handle *h, const char *name, const void *data, int size);

    /** The number of formats the clipboard holds. */
    int sap_clipboard_count(sap_handle *h);

    /** Format @p index's name, in offer order, or NULL when out of range. */
    const char *sap_clipboard_name(sap_handle *h, int index);

    /**
     * The named format's full size in bytes, 0 when not offered (names match without case, as MIME
     * types do). When @p buffer is not NULL, copies up to @p size bytes of the data into it; the
     * return is always the full size, so a caller sizes its buffer with a first call of NULL, 0 and
     * fetches the data with a second.
     */
    int sap_clipboard_get(sap_handle *h, const char *name, void *buffer, int size);

#ifdef __cplusplus
}
#endif

#endif /* DOS64_SDK_SAPPHIRE_CLIPBOARD_H */
