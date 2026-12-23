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
     * card not yet taken with its name. A device that has none takes the card at its own place when that card has no
     * name, as in a MIXER.INI written by hand. @p card_of_device gets each device's card, or -1.
     */
    void mixer_settings_match(const mixer_settings *settings, const char *const *names, unsigned count,
                              int *card_of_device);

    /// The VDM's emulated sound cards, as VDM.INI sets them (D173).

#define VDM_CHOICES 16  ///< A setting's choices at most.

    /** A choice of a setting: what VDM.INI says, and what MIXER shows. */
    typedef struct
    {
        const char *value;
        const char *label;
    } vdm_choice;

    /** A setting of VDM.INI that MIXER's VDM tab changes. */
    typedef struct
    {
        const char       *label;
        const char       *section;
        const char       *key;
        const vdm_choice *choices;
        unsigned          count;
        unsigned          fallback;  ///< The choice DOSBox takes when VDM.INI does not say.
    } vdm_setting;

    /** What VDM.INI says of a setting: one of its choices, or another value, kept as it is. */
    typedef struct
    {
        int  chosen;  ///< The choice, or -1 for another value.
        char other[64];
        bool changed;
    } vdm_value;

#define VDM_SETTINGS  14
#define VDM_SOUNDFONT 12  ///< The setting whose choices are the sound fonts there are.

    /** The settings, in the order the tab shows them. */
    extern vdm_setting vdm_settings[VDM_SETTINGS];

    /** The sound font's choices, which MIXER fills with the sound fonts there are, setting its count. */
    extern vdm_choice vdm_soundfonts[VDM_CHOICES];

    /** Reads VDM.INI's @p text into @p values: each setting's choice, its fallback when the file does not say. */
    void vdm_settings_read(const char *text, size_t length, vdm_value values[VDM_SETTINGS]);

    /**
     * Writes VDM.INI's @p text to @p out with the settings changed in @p values set, its comments and other lines kept:
     * the new length, or 0 when @p size is too small.
     */
    size_t vdm_settings_write(const char *text, size_t length, const vdm_value values[VDM_SETTINGS], char *out,
                              size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_MIXER_H