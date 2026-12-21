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
 * @file wificfg.h
 * @brief NET.CFG's Wi-Fi sections (D296): the syntax of their lines, which the kernel reads to join the networks
 * saved, and the edits of NET.CFG's text with which NET and CONFIGURE save, forget and order them.
 *
 *     Wi-Fi                                         ; a section of networks to join, at the left margin
 *         Bind RTL8XXXU                             ; optional: the adapter, by its driver; #2 for its second
 *         Network "Claunia.com" Passphrase "correct horse battery"
 *         Network "Cafe ""Central"""                ; an open network: no passphrase
 *
 * A name or a passphrase is written between double quotes, a quote within it doubled; one with no blank, quote or
 * semicolon may be written without them. Every other byte is kept as it is, those of 80h and up too, as names are
 * bytes; control characters cannot be written, so a name or passphrase that has one cannot be saved. ';' starts a
 * comment outside quotes, as '#' does as a line's first character past its blanks. Keywords may be in any case; names
 * and passphrases are compared byte for byte.
 *
 * An adapter joins the networks of the section whose Bind names it, or else of the first section without Bind: in
 * the file's order, the first one heard. Nothing here calls the system, so that the kernel and the host's tests build
 * the syntax (line.c), and NET, CONFIGURE and the tests the edits (edit.c), which use the C library.
 */

#ifndef DOS64_WIFICFG_WIFICFG_H
#define DOS64_WIFICFG_WIFICFG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define WIFICFG_SSID_MAX       32   ///< A network's name, in bytes.
#define WIFICFG_PASSPHRASE_MAX 64   ///< A passphrase, in characters: WPA2's 63, its 64 hexadecimal digits, WPA3's 64.
#define WIFICFG_DRIVER         16   ///< A driver's name, with its terminator, as NET.CFG's other sections take it.
#define WIFICFG_LINE           256  ///< The longest Network line wificfg_format_network() writes, with its null.

    /** A network saved: its name, and its passphrase, none for an open network. */
    typedef struct
    {
        uint8_t ssid[WIFICFG_SSID_MAX];
        uint8_t ssid_length;                             ///< 1 to 32.
        uint8_t passphrase_length;                       ///< 0 for an open network.
        char    passphrase[WIFICFG_PASSPHRASE_MAX + 1];  ///< passphrase_length characters, and a null.
    } wificfg_network;

    /// The syntax (line.c).

    /**
     * The length of @p line without its comment, its line end, and the blanks before them: ';' starts a comment
     * outside double quotes, '#' as the first character past the line's blanks.
     */
    size_t wificfg_content(const char *line, size_t length);

    /** Whether the content of a line, as wificfg_content() leaves it, starts a Wi-Fi section: "Wi-Fi", unindented. */
    bool wificfg_is_section(const char *line, size_t length);

    /** Whether the first word of a line, past its blanks, is @p keyword, in any case. */
    bool wificfg_keyword(const char *line, size_t length, const char *keyword);

    /**
     * Reads a Network line's content, Network "name" [Passphrase "passphrase"], into @p network: NULL, or what is
     * wrong with it, as "Network name missing or longer than 32 bytes".
     */
    const char *wificfg_parse_network(const char *line, size_t length, wificfg_network *network);

    /**
     * Reads a Bind line's content, Bind driver [#n]: the driver in upper case into @p driver, and n, 1 to 255, 1
     * without it, into @p number. NULL, or what is wrong with it.
     */
    const char *wificfg_parse_bind(const char *line, size_t length, char driver[WIFICFG_DRIVER], uint8_t *number);

    /** Whether @p length bytes can be written as a name or passphrase: at least one, and no control character. */
    bool wificfg_writable(const void *text, size_t length);

    /**
     * Writes @p network's line, indented by four blanks, with its null: its length, or 0 when its name or passphrase
     * is empty, too long or cannot be written, or @p size is too small.
     */
    size_t wificfg_format_network(const wificfg_network *network, char *out, size_t size);

    /// The edits of NET.CFG's text (edit.c): each gives a new text, malloc()'s, every other line kept as it was, with
    /// the line ends the text had, CR LF for a text that had none. NULL when memory runs out.

    /**
     * The networks of the section an adapter joins, in their order, the first @p max into @p networks: how many there
     * are. The adapter is the @p number th, from 1, of driver @p driver; a NULL @p driver takes the first section
     * without Bind, the one for every adapter.
     */
    unsigned wificfg_list(const char *text, size_t length, const char *driver, unsigned number,
                          wificfg_network *networks, unsigned max);

    /**
     * Saves @p network in the section the adapter joins, as wificfg_list() finds it: on the line of the network of
     * its name, or a new one after the section's last network; a new section without Bind at the end of the text
     * when there is none. NULL too when the network cannot be written.
     */
    char *wificfg_save(const char *text, size_t length, const char *driver, unsigned number,
                       const wificfg_network *network, size_t *result_length);

    /**
     * Removes the lines of the network named @p ssid from every Wi-Fi section, and the sections that keep no line but
     * blank ones: their number in @p removed.
     */
    char *wificfg_forget(const char *text, size_t length, const uint8_t *ssid, size_t ssid_length, unsigned *removed,
                         size_t *result_length);

    /**
     * Makes @p networks, in their order, the networks of the first section without Bind, in the place of those it
     * had; the section is added at the end when there is none, and taken out when it is left with no line but blank
     * ones. Networks that cannot be written are left out.
     */
    char *wificfg_set_networks(const char *text, size_t length, const wificfg_network *networks, unsigned count,
                               size_t *result_length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_WIFICFG_WIFICFG_H