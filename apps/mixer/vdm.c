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
 * @file vdm.c
 * @brief The VDM's emulated sound cards in VDM.INI: the settings MIXER's VDM tab changes, read and written (D173).
 *
 * Each setting is a key of a section of VDM.INI, which DOSBox Staging reads when the VDM starts, with the choices
 * DOSBox takes. A value VDM.INI has that is none of them is kept as it is until the user chooses one. Only the
 * settings changed are written, as "key = value" as VDM.INI has them, so its comments and the rest stay as they were.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <shell/ini.h>
#include "mixer.h"

static const vdm_choice sb_types[] = {
    {  "sb16",    "Sound Blaster 16"},
    {"sbpro2", "Sound Blaster Pro 2"},
    {"sbpro1",   "Sound Blaster Pro"},
    {   "sb2",   "Sound Blaster 2.0"},
    {   "sb1",   "Sound Blaster 1.0"},
    {    "gb",        "Game Blaster"},
    {   "ess",      "ESS AudioDrive"},
    {  "none",                "None"},
};

static const vdm_choice sb_bases[] = {
    {"220", "220h"},
    {"240", "240h"},
    {"260", "260h"},
    {"280", "280h"},
    {"2a0", "2A0h"},
    {"2c0", "2C0h"},
    {"2e0", "2E0h"},
    {"300", "300h"},
};

static const vdm_choice sb_irqs[] = {
    { "3",  "3"},
    { "5",  "5"},
    { "7",  "7"},
    { "9",  "9"},
    {"10", "10"},
    {"11", "11"},
    {"12", "12"}
};

static const vdm_choice sb_dmas[] = {
    {"0", "0"},
    {"1", "1"},
    {"3", "3"},
    {"5", "5"},
    {"6", "6"},
    {"7", "7"}
};

static const vdm_choice opl_modes[] = {
    {    "auto", "As the Sound Blaster has it"},
    {    "opl3",                        "OPL3"},
    {    "opl2",                "OPL2 (AdLib)"},
    {"dualopl2",                   "Dual OPL2"},
    {"opl3gold",                   "OPL3 Gold"},
    {    "esfm",                        "ESFM"},
    {     "cms",       "Creative Music System"},
    {    "none",                        "None"},
};

static const vdm_choice on_off[] = {
    {"off", "Off"},
    { "on",  "On"}
};

static const vdm_choice gus_bases[] = {
    {"240", "240h"},
    {"210", "210h"},
    {"220", "220h"},
    {"230", "230h"},
    {"250", "250h"},
    {"260", "260h"}
};

static const vdm_choice gus_irqs[] = {
    { "5",  "5"},
    { "2",  "2"},
    { "3",  "3"},
    { "7",  "7"},
    {"11", "11"},
    {"12", "12"},
    {"15", "15"}
};

static const vdm_choice gus_dmas[] = {
    {"3", "3"},
    {"1", "1"},
    {"5", "5"},
    {"6", "6"},
    {"7", "7"}
};

static const vdm_choice speakers[] = {
    { "impulse",                              "On"},
    {"discrete", "Simple, for programs it garbles"},
    {     "off",                             "Off"}
};

static const vdm_choice midi_devices[] = {
    {"fluidsynth", "FluidSynth (General MIDI)"},
    {      "mt32",              "Roland MT-32"},
    {      "none",                      "None"}
};

static const vdm_choice mt32_models[] = {
    {    "auto", "The best there are ROMs for"},
    {    "mt32",                       "MT-32"},
    {"mt32_old",                  "MT-32, old"},
    {"mt32_new",                  "MT-32, new"},
    {   "cm32l",                      "CM-32L"},
};

vdm_choice vdm_soundfonts[VDM_CHOICES] = {
    {"GeneralUser-GS.sf2", "GeneralUser-GS.sf2"}
};

#define CHOICES(a) a, sizeof(a) / sizeof(a[0])

vdm_setting vdm_settings[VDM_SETTINGS] = {
    {"Sound Blaster", "sblaster", "sbtype", CHOICES(sb_types), 0},
    {"  Address", "sblaster", "sbbase", CHOICES(sb_bases), 0},
    {"  IRQ", "sblaster", "irq", CHOICES(sb_irqs), 2},
    {"  DMA", "sblaster", "dma", CHOICES(sb_dmas), 1},
    {"  High DMA", "sblaster", "hdma", CHOICES(sb_dmas), 3},
    {"FM synthesis", "sblaster", "oplmode", CHOICES(opl_modes), 0},
    {"Gravis Ultrasound", "gus", "gus", CHOICES(on_off), 0},
    {"  Address", "gus", "gusbase", CHOICES(gus_bases), 0},
    {"  IRQ", "gus", "gusirq", CHOICES(gus_irqs), 0},
    {"  DMA", "gus", "gusdma", CHOICES(gus_dmas), 0},
    {"PC speaker", "speaker", "pcspeaker", CHOICES(speakers), 0},
    {"MIDI", "midi", "mididevice", CHOICES(midi_devices), 0},
    {"  Sound font", "fluidsynth", "soundfont", vdm_soundfonts, 1, 0},
    {"  MT-32 model", "mt32", "model", CHOICES(mt32_models), 0},
};

static bool same(const char *a, const char *b)
{
    for(; *a && *b; a++, b++)
        if(tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;

    return !*a && !*b;
}

/** Whether @p value is @p choice: without regard to case, and with or without 0x for an address. */
static bool matches(const char *value, const char *choice)
{
    if((value[0] == '0' && (value[1] == 'x' || value[1] == 'X')) && same(value + 2, choice)) return true;

    return same(value, choice);
}

static bool directive(void *context, const char *section, const char *name, const char *value, unsigned line)
{
    vdm_value *values = context;
    char       text[64];

    (void)line;
    snprintf(text, sizeof(text), "%s", value);
    shell_ini_uncomment(text);

    for(unsigned i = 0; i < VDM_SETTINGS; i++)
    {
        const vdm_setting *s = &vdm_settings[i];

        if(!same(section, s->section) || !same(name, s->key)) continue;

        values[i].chosen = -1;
        snprintf(values[i].other, sizeof(values[i].other), "%s", text);

        for(unsigned c = 0; c < s->count; c++)
            if(matches(text, s->choices[c].value)) values[i].chosen = (int)c;
    }

    return true;
}

void vdm_settings_read(const char *text, size_t length, vdm_value values[VDM_SETTINGS])
{
    for(unsigned i = 0; i < VDM_SETTINGS; i++)
    {
        values[i].chosen   = (int)vdm_settings[i].fallback;
        values[i].other[0] = '\0';
        values[i].changed  = false;
    }

    shell_ini_parse(text, length, directive, values);
}

size_t vdm_settings_write(const char *text, size_t length, const vdm_value values[VDM_SETTINGS], char *out, size_t size)
{
    char  *a = malloc(size), *b = malloc(size);
    size_t used = length;
    bool   ok   = true;

    if(!a || !b || length >= size)
    {
        free(a);
        free(b);
        return 0;
    }

    memcpy(a, text, length);

    for(unsigned i = 0; i < VDM_SETTINGS && ok; i++)
    {
        const vdm_setting *s = &vdm_settings[i];

        if(!values[i].changed || values[i].chosen < 0) continue;

        used = shell_ini_set(a, used, s->section, s->key, s->choices[values[i].chosen].value, true, b, size);
        ok   = used != 0;

        char *swap = a;

        a = b;
        b = swap;
    }

    if(ok) memcpy(out, a, used);

    free(a);
    free(b);
    return ok ? used : 0;
}