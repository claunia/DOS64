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
 * @file mixer.h
 * @brief MIXER.EXE's settings: MIXER.INI's volumes and devices, read, written and matched to the cards there are.
 */

#ifndef DOS64_MIXER_H
#define DOS64_MIXER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define MIXER_CONTROLS 5   ///< DOS64_AUDIO_VOLUME_MASTER to _CD.
#define MIXER_CARDS    8   ///< Cards MIXER.INI keeps.
#define MIXER_NAME     64  ///< A card's name, as the kernel gives it, with its terminator.

    /** A card's volumes, as MIXER.INI keeps them: each control's left and right, 0 to 100, when it has it. */
    typedef struct
    {
        char    name[MIXER_NAME];
        bool    has[MIXER_CONTROLS];
        uint8_t volume[MIXER_CONTROLS][2];
    } mixer_card;

    typedef struct
    {
        uint8_t    system[2];      ///< The system volume, left and right.
        int        output, input;  ///< The cards chosen to play and to record, from 0, or -1 for the kernel's choice.
        mixer_card cards[MIXER_CARDS];
        unsigned   count;
    } mixer_settings;

    /** The controls' names in MIXER.INI, by DOS64_AUDIO_VOLUME_*. */
    extern const char *const mixer_control_names[MIXER_CONTROLS];

    /** Empty settings: the system volume full, the kernel's devices, no cards. */
    void mixer_settings_init(mixer_settings *settings);

    /** Reads MIXER.INI's @p text (@p length bytes) into @p settings, which it initializes first. */
    void mixer_settings_parse(const char *text, size_t length, mixer_settings *settings);

    /** Writes @p settings as MIXER.INI into @p out: its length, or 0 when it does not fit in @p size. */
    size_t mixer_settings_write(const mixer_settings *settings, char *out, size_t size);

    /**
     * Matches the cards of @p settings to the @p count devices named @p names, in order: each device takes the first
     * card not yet taken with its name. @p card_of_device gets each device's card, or -1.
     */
    void mixer_settings_match(const mixer_settings *settings, const char *const *names, unsigned count,
                              int *card_of_device);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MIXER_H