// SPDX-License-Identifier: Zlib
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
 * liable for any damages arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose, including commercial applications, and to
 * alter it and redistribute it freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not claim that you wrote the original software.
 *    If you use this software in a product, an acknowledgment in the product documentation would be appreciated but is
 *    not required.
 * 2. Altered source versions must be plainly marked as such, and must not be misrepresented as being the original
 *    software.
 * 3. This notice may not be removed or altered from any source distribution.
 */
/**
 * @file SDL_syslocale.c
 * @brief The user's language on DOS64: LANG, or the language of the country COUNTRY= set.
 */

#include "SDL_internal.h"

#ifdef SDL_PLATFORM_DOS64

#include <dos64.h>

#include "locale/SDL_syslocale.h"

/* DOS's country codes, which are mostly the telephone's, and the locale of each. */
static const struct
{
    Uint16      country;
    const char *locale;
} locales[] = {
    {1, "en_US"},   {2, "fr_CA"},   {3, "es"},      {7, "ru_RU"},   {27, "en_ZA"},  {30, "el_GR"},  {31, "nl_NL"},
    {32, "nl_BE"},  {33, "fr_FR"},  {34, "es_ES"},  {36, "hu_HU"},  {38, "sr_RS"},  {39, "it_IT"},  {40, "ro_RO"},
    {41, "de_CH"},  {42, "cs_CZ"},  {43, "de_AT"},  {44, "en_GB"},  {45, "da_DK"},  {46, "sv_SE"},  {47, "nb_NO"},
    {48, "pl_PL"},  {49, "de_DE"},  {52, "es_MX"},  {54, "es_AR"},  {55, "pt_BR"},  {56, "es_CL"},  {57, "es_CO"},
    {58, "es_VE"},  {60, "ms_MY"},  {61, "en_AU"},  {64, "en_NZ"},  {65, "en_SG"},  {66, "th_TH"},  {81, "ja_JP"},
    {82, "ko_KR"},  {84, "vi_VN"},  {86, "zh_CN"},  {88, "zh_TW"},  {90, "tr_TR"},  {91, "hi_IN"},  {351, "pt_PT"},
    {353, "en_IE"}, {354, "is_IS"}, {358, "fi_FI"}, {359, "bg_BG"}, {370, "lt_LT"}, {371, "lv_LV"}, {372, "et_EE"},
    {375, "be_BY"}, {380, "uk_UA"}, {381, "sr_RS"}, {384, "hr_HR"}, {385, "hr_HR"}, {386, "sl_SI"}, {387, "bs_BA"},
    {389, "mk_MK"}, {421, "sk_SK"}, {785, "ar"},    {886, "zh_TW"}, {972, "he_IL"},
};

bool SDL_SYS_GetPreferredLocales(char *buf, size_t buflen)
{
    const char        *language = SDL_getenv("LANG");
    dos64_country_info country;

    if (language && *language) {
        SDL_strlcpy(buf, language, buflen);

        // A coding system or a variant after the country is not part of a locale.
        char *end = SDL_strpbrk(buf, ".@");

        if (end) {
            *end = '\0';
        }

        return true;
    }

    SDL_zero(country);

    if (dos64_get_country(0, 0, &country) >= 0) {
        for (size_t i = 0; i < SDL_arraysize(locales); i++) {
            if (locales[i].country == country.country) {
                SDL_strlcpy(buf, locales[i].locale, buflen);
                return true;
            }
        }
    }

    return SDL_SetError("The country's language is not known");
}

#endif