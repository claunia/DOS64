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
 * @file ime.c
 * @brief The input methods: Japanese, Korean and Chinese.
 */

#include <ime/ime.h>
#include <ime/kana.h>

/// BIOS scan codes of the keys the methods use.
#define SCAN_ESC       0x01
#define SCAN_BACKSPACE 0x0E
#define SCAN_ENTER     0x1C
#define SCAN_SPACE     0x39
#define SCAN_F6        0x40
#define SCAN_F7        0x41
#define SCAN_F8        0x42
#define SCAN_F9        0x43
#define SCAN_UP        0x48
#define SCAN_PAGE_UP   0x49
#define SCAN_LEFT      0x4B
#define SCAN_RIGHT     0x4D
#define SCAN_DOWN      0x50
#define SCAN_PAGE_DOWN 0x51
#define SCAN_PAD_ENTER 0xE0

/// DOS/V's key words of the Japanese keyboard's keys (FreeDOS's JP layout gives them).
#define WORD_ALT_GRAVE 0x2900  ///< Alt+` on other layouts, where the Japanese keyboard has its Kanji key.
#define WORD_HANKAKU   0xAF00  ///< Hankaku/Zenkaku.
#define WORD_KANJI     0xB200  ///< Alt+Hankaku/Zenkaku, the Kanji key.
#define WORD_HENKAN    0xA700
#define WORD_MUHENKAN  0xAB00
#define WORD_HIRAGANA  0xB600
#define WORD_KATAKANA  0xB700  ///< Shift+Hiragana.

#define SEGMENT_MAX 12  ///< Kana a conversion segment may have.

/// What a key is to the methods.
typedef struct
{
    uint16_t word;
    uint8_t  character;  ///< 0 for keys without one.
    uint8_t  scan;
    uint8_t  shifts;
    bool     typing;  ///< A character without Ctrl or Alt.
} key;

// ----- UTF-8 -----

static size_t utf8_encode(uint32_t c, char *out)
{
    if(c < 0x80)
    {
        out[0] = (char)c;
        return 1;
    }

    if(c < 0x800)
    {
        out[0] = (char)(0xC0 | c >> 6);
        out[1] = (char)(0x80 | (c & 0x3F));
        return 2;
    }

    if(c < 0x10000)
    {
        out[0] = (char)(0xE0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        return 3;
    }

    out[0] = (char)(0xF0 | c >> 18);
    out[1] = (char)(0x80 | (c >> 12 & 0x3F));
    out[2] = (char)(0x80 | (c >> 6 & 0x3F));
    out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}

/** Decodes the character at @p text; returns its bytes, 1 for a byte that starts none. */
static size_t utf8_decode(const char *text, uint32_t *c)
{
    const uint8_t *b = (const uint8_t *)text;

    if(b[0] < 0x80)
    {
        *c = b[0];
        return 1;
    }

    size_t   length = b[0] >= 0xF0 ? 4 : b[0] >= 0xE0 ? 3 : b[0] >= 0xC0 ? 2 : 1;
    uint32_t value  = length == 4 ? b[0] & 0x07U : length == 3 ? b[0] & 0x0FU : b[0] & 0x1FU;

    if(length == 1)
    {
        *c = 0xFFFD;
        return 1;
    }

    for(size_t i = 1; i < length; i++)
    {
        if((b[i] & 0xC0) != 0x80)
        {
            *c = 0xFFFD;
            return i;
        }

        value = value << 6 | (b[i] & 0x3FU);
    }

    *c = value;
    return length;
}

static size_t text_length(const char *text)
{
    size_t n = 0;

    while(text[n]) n++;

    return n;
}

static bool same_text(const char *a, const char *b)
{
    while(*a && *a == *b) a++, b++;

    return *a == *b;
}

// ----- Candidate lists -----

static void list_clear(ime_list *list)
{
    list->count = 0;
    list->used  = 0;
}

/** Whether the code page can show every character of @p text. */
static bool showable(const ime *m, const char *text, size_t length)
{
    for(size_t at = 0; at < length;)
    {
        uint32_t c;

        at += utf8_decode(text + at, &c);

        if(c == 0xFFFD || (m->can_show && !m->can_show(m->context, c))) return false;
    }

    return length > 0;
}

/** Adds @p length bytes of @p text and then @p suffix (or NULL) as a candidate, unless it is there or cannot show. */
static void list_add(const ime *m, ime_list *list, const char *text, size_t length, const char *suffix)
{
    size_t extra = suffix ? text_length(suffix) : 0;

    if(list->count >= IME_LIST_MAX || list->used + length + extra + 1 > IME_LIST_BYTES) return;

    char *out = list->text + list->used;

    for(size_t i = 0; i < length; i++) out[i] = text[i];

    for(size_t i = 0; i < extra; i++) out[length + i] = suffix[i];

    out[length + extra] = 0;

    if(!showable(m, out, length + extra)) return;

    for(uint16_t i = 0; i < list->count; i++)
        if(same_text(list->items[i], out)) return;

    list->items[list->count++] = out;
    list->used                 = (uint16_t)(list->used + length + extra + 1);
}

/** Adds the characters @p chars as a candidate; returns its index or -1. */
static int list_add_chars(const ime *m, ime_list *list, const uint32_t *chars, size_t count)
{
    char   text[IME_TEXT_MAX * 4 * 2];
    size_t length = 0;

    for(size_t i = 0; i < count && length + 4 < sizeof(text); i++) length += utf8_encode(chars[i], text + length);

    uint16_t before = list->count;

    list_add(m, list, text, length, NULL);

    if(list->count > before) return before;

    // It was there already.
    text[length] = 0;

    for(uint16_t i = 0; i < list->count; i++)
        if(same_text(list->items[i], text)) return i;

    return -1;
}

// ----- Giving characters to the program -----

static void give(ime *m, uint32_t c)
{
    if(m->commit_length < IME_COMMIT_MAX) m->commit[m->commit_length++] = c;
}

static void give_text(ime *m, const char *text)
{
    while(*text)
    {
        uint32_t c;

        text += utf8_decode(text, &c);
        give(m, c);
    }
}

static void clear(ime *m)
{
    m->length         = 0;
    m->pending_length = 0;
    m->converting     = false;
    m->segment_count  = 0;
    m->listing        = false;
    m->choice         = 0;
    m->tone           = 0;
    m->span           = 0;

    for(int i = 0; i < IME_ZHUYIN_PARTS; i++) m->zhuyin[i] = 0;

    ime_hangul_reset(&m->hangul);
    list_clear(&m->list);
}

void ime_init(ime *m, ime_method method, const ime_dict *dict, ime_can_show can_show, void *context)
{
    m->method        = method;
    m->on            = false;
    m->katakana      = false;
    m->dict          = dict;
    m->can_show      = can_show;
    m->context       = context;
    m->commit_length = 0;
    clear(m);
}

bool ime_composing(const ime *m)
{
    return m->length || m->pending_length || m->converting || ime_hangul_current(&m->hangul) || m->zhuyin[0] ||
           m->zhuyin[1] || m->zhuyin[2];
}

// ----- Japanese -----

/** Appends a kana typed, as katakana in katakana mode. */
static void add_text(ime *m, uint32_t c)
{
    if(m->length < IME_TEXT_MAX) m->text[m->length++] = m->katakana ? ime_katakana(c) : c;
}

/** Turns the romaji typed into kana; with @p final all of it. */
static void flush_romaji(ime *m, bool final)
{
    uint32_t kana[IME_PENDING_MAX + 4];
    size_t   length = m->pending_length;
    size_t   made   = ime_romaji(m->pending, &length, final, kana, IME_PENDING_MAX + 4);

    m->pending_length = (uint8_t)length;

    for(size_t i = 0; i < made; i++) add_text(m, kana[i]);
}

/** The hiragana reading of @p length kana from @p start in UTF-8, with @p okuri after it when not 0. */
static size_t reading(const ime *m, size_t start, size_t length, char okuri, char *out)
{
    size_t bytes = 0;

    for(size_t i = start; i < start + length; i++) bytes += utf8_encode(ime_hiragana(m->text[i]), out + bytes);

    if(okuri) out[bytes++] = okuri;

    out[bytes] = 0;
    return bytes;
}

/** The candidates of a reading SKK-JISYO has: without okurigana, and with the last kana as okurigana. */
static const char *okuri_nasi(const ime *m, size_t start, size_t length)
{
    if(length > SEGMENT_MAX) return NULL;

    char   key[SEGMENT_MAX * 4 + 2];
    size_t bytes = reading(m, start, length, 0, key);

    return ime_dict_find(m->dict, key, bytes);
}

static const char *okuri_ari(const ime *m, size_t start, size_t length)
{
    if(length > SEGMENT_MAX) return NULL;

    char okuri = length >= 2 ? ime_okuri_letter(ime_hiragana(m->text[start + length - 1])) : 0;

    if(!okuri) return NULL;

    char   key[SEGMENT_MAX * 4 + 2];
    size_t bytes = reading(m, start, length - 1, okuri, key);

    return ime_dict_find(m->dict, key, bytes);
}

/** Whether the dictionary has a reading for @p length kana from @p start, with or without okurigana. */
static bool known(const ime *m, size_t start, size_t length)
{ return okuri_nasi(m, start, length) || (length >= 2 && okuri_ari(m, start, length)); }

/**
 * Splits the kana from segment @p first on into segments again: into the fewest, a segment being a reading the
 * dictionary has, or one kana it does not have, which counts as two, the longer first segment when they tie.
 */
static void segment_from(ime *m, uint8_t first)
{
    size_t  at = first ? m->segments[first - 1].start + m->segments[first - 1].length : 0;
    uint8_t cost[IME_TEXT_MAX + 1], best[IME_TEXT_MAX + 1];

    cost[m->length] = 0;

    for(size_t i = m->length; i-- > at;)
    {
        size_t most = m->length - i < SEGMENT_MAX ? m->length - i : SEGMENT_MAX;

        cost[i] = (uint8_t)(cost[i + 1] + (known(m, i, 1) ? 1 : 2));
        best[i] = 1;

        // On a tie, the longer first segment.
        for(size_t length = 2; length <= most; length++)
            if(cost[i + length] + 1 <= cost[i] && known(m, i, length))
            {
                cost[i] = (uint8_t)(cost[i + length] + 1);
                best[i] = (uint8_t)length;
            }
    }

    m->segment_count = first;

    while(at < m->length && m->segment_count < IME_SEGMENTS_MAX)
    {
        uint8_t length = m->segment_count + 1 == IME_SEGMENTS_MAX ? (uint8_t)(m->length - at) : best[at];

        m->segments[m->segment_count++] = (ime_segment){(uint8_t)at, length, 0};
        at += length;
    }
}

/**
 * The candidates of a segment: the dictionary's, those with okurigana, then the kana as hiragana, katakana and
 * half-width katakana, whose places go in @p specials. A single kana is most often a particle, and comes as it is
 * first; and a reading of several kana the dictionary writes with one character first is more likely a word with
 * okurigana, whose candidates then come first.
 */
static void segment_candidates(const ime *m, const ime_segment *s, ime_list *list, int16_t specials[3])
{
    uint32_t kana[IME_TEXT_MAX * 2];
    size_t   count = 0;
    char     okuri[8];

    list_clear(list);

    for(size_t i = 0; i < s->length; i++) kana[i] = ime_hiragana(m->text[s->start + i]);

    if(s->length == 1) specials[0] = (int16_t)list_add_chars(m, list, kana, 1);

    const char *without = okuri_nasi(m, s->start, s->length), *with_okuri = okuri_ari(m, s->start, s->length);
    uint32_t    first;
    bool        okuri_first = with_okuri && without && without[utf8_decode(without, &first)] == 0;

    okuri[0] = 0;

    if(with_okuri) okuri[utf8_encode(m->text[s->start + s->length - 1], okuri)] = 0;

    for(int pass = 0; pass < 2; pass++)
    {
        bool okurigana = pass == (okuri_first ? 0 : 1);

        for(const char *c = okurigana ? with_okuri : without; c; c = ime_dict_next(c))
            list_add(m, list, c, text_length(c), okurigana ? okuri : NULL);
    }

    specials[0] = (int16_t)list_add_chars(m, list, kana, s->length);

    for(size_t i = 0; i < s->length; i++) kana[i] = ime_katakana(kana[i]);

    specials[1] = (int16_t)list_add_chars(m, list, kana, s->length);

    for(size_t i = 0; i < s->length; i++)
    {
        uint32_t half[2];
        size_t   made = ime_halfwidth(m->text[s->start + i], half);

        if(!made)
        {
            half[0] = m->text[s->start + i];
            made    = 1;
        }

        for(size_t k = 0; k < made && count < IME_TEXT_MAX * 2; k++) kana[count++] = half[k];
    }

    specials[2] = (int16_t)list_add_chars(m, list, kana, count);

    // The text as it is, should it have characters that are none of these.
    if(!list->count) list_add_chars(m, list, m->text + s->start, s->length);
}

/** Fills the list with the candidates of the segment in focus. */
static void focus_candidates(ime *m)
{
    ime_segment *s = &m->segments[m->focus];

    segment_candidates(m, s, &m->list, m->specials);

    if(s->choice >= m->list.count) s->choice = 0;

    m->choice = s->choice;
}

static void start_conversion(ime *m)
{
    flush_romaji(m, true);

    if(!m->length) return;

    m->converting = true;
    m->focus      = 0;
    m->listing    = false;
    segment_from(m, 0);
    focus_candidates(m);
}

/** Gives the program the converted text, or the kana, and clears the composition. */
static void commit_japanese(ime *m)
{
    flush_romaji(m, true);

    if(m->converting)
    {
        int16_t specials[3];

        for(uint8_t i = 0; i < m->segment_count; i++)
        {
            segment_candidates(m, &m->segments[i], &m->scratch, specials);

            if(m->scratch.count)
                give_text(m, m->scratch.items[m->segments[i].choice < m->scratch.count ? m->segments[i].choice : 0]);
        }
    }
    else
        for(uint8_t i = 0; i < m->length; i++) give(m, m->text[i]);

    clear(m);
}

static void choose_segment(ime *m, int choice)
{
    if(choice < 0 || choice >= m->list.count) return;

    m->segments[m->focus].choice = (uint16_t)choice;
    m->choice                    = (uint16_t)choice;
}

static void move_focus(ime *m, int by)
{
    int focus = m->focus + by;

    if(focus < 0 || focus >= m->segment_count) return;

    m->focus   = (uint8_t)focus;
    m->listing = false;
    focus_candidates(m);
}

static void resize_segment(ime *m, int by)
{
    ime_segment *s      = &m->segments[m->focus];
    int          length = s->length + by;

    if(length < 1 || (length > SEGMENT_MAX && by > 0) || s->start + length > m->length) return;

    s->length  = (uint8_t)length;
    s->choice  = 0;
    m->listing = false;
    segment_from(m, (uint8_t)(m->focus + 1));
    focus_candidates(m);
}

static ime_result typing_japanese(ime *m, const key *k);

static ime_result converting_key(ime *m, const key *k)
{
    bool shift = k->shifts & IME_SHIFT;

    if(!m->list.count)
    {
        m->converting = false;
        return IME_TAKEN;
    }

    if(k->word == WORD_HENKAN || (k->character == ' ' && k->typing) || k->scan == SCAN_DOWN)
    {
        // The third press opens the list, as Japanese front-end processors do.
        if(m->choice >= 1) m->listing = true;

        choose_segment(m, (m->choice + 1) % m->list.count);
        return IME_TAKEN;
    }

    if(m->listing && k->typing && k->character >= '1' && k->character <= '9')
    {
        int choice = m->choice / IME_PAGE * IME_PAGE + (k->character - '1');

        if(choice < m->list.count)
        {
            choose_segment(m, choice);
            m->listing = false;
            move_focus(m, 1);
        }

        return IME_TAKEN;
    }

    if(k->typing && k->character != ' ')
    {
        commit_japanese(m);
        return typing_japanese(m, k);
    }

    switch(k->scan)
    {
        case SCAN_UP:
            choose_segment(m, (m->choice + m->list.count - 1) % m->list.count);
            break;
        case SCAN_PAGE_DOWN:
            if(m->listing)
                choose_segment(m, (m->choice / IME_PAGE + 1) * IME_PAGE < m->list.count
                                      ? (m->choice / IME_PAGE + 1) * IME_PAGE
                                      : m->choice);
            break;
        case SCAN_PAGE_UP:
            if(m->listing && m->choice >= IME_PAGE) choose_segment(m, (m->choice / IME_PAGE - 1) * IME_PAGE);
            break;
        case SCAN_LEFT:
            if(shift)
                resize_segment(m, -1);
            else
                move_focus(m, -1);
            break;
        case SCAN_RIGHT:
            if(shift)
                resize_segment(m, 1);
            else
                move_focus(m, 1);
            break;
        case SCAN_ENTER:
        case SCAN_PAD_ENTER:
            commit_japanese(m);
            break;
        case SCAN_ESC:
        case SCAN_BACKSPACE:
            // Back to the kana, as typed.
            m->converting = false;
            m->listing    = false;
            break;
        case SCAN_F6:
            choose_segment(m, m->specials[0]);
            break;
        case SCAN_F7:
            choose_segment(m, m->specials[1]);
            break;
        case SCAN_F8:
            choose_segment(m, m->specials[2]);
            break;
        default:
            if(k->word == WORD_MUHENKAN) choose_segment(m, m->specials[1]);
            break;
    }

    return IME_TAKEN;
}

/** F6, F7, F8 and Muhenkan on kana not converted yet: the whole of them as hiragana, katakana or half-width. */
static void convert_whole(ime *m, int special)
{
    flush_romaji(m, true);

    if(!m->length) return;

    m->converting    = true;
    m->listing       = false;
    m->focus         = 0;
    m->segment_count = 1;
    m->segments[0]   = (ime_segment){0, m->length, 0};
    focus_candidates(m);
    choose_segment(m, m->specials[special]);
}

static ime_result typing_japanese(ime *m, const key *k)
{
    uint8_t c = k->character;

    // Half-width katakana from Kana Lock, in code page 932.
    if(k->typing && c >= 0xA1 && c <= 0xDF)
    {
        bool     replace;
        uint32_t previous = m->length ? ime_hiragana(m->text[m->length - 1]) : 0;
        uint32_t kana     = ime_from_halfwidth(0xFEC0U + c, previous, &replace);

        flush_romaji(m, true);

        if(replace && m->length) m->length--;

        if(kana) add_text(m, kana);

        return IME_TAKEN;
    }

    if(k->typing && c > ' ' && c < 0x7F)
    {
        char lower = c >= 'A' && c <= 'Z' ? (char)(c + 32) : (char)c;

        if((lower >= 'a' && lower <= 'z') || (lower == '\'' && m->pending_length))
        {
            if(m->pending_length < IME_PENDING_MAX) m->pending[m->pending_length++] = lower;

            flush_romaji(m, false);
        }
        else
        {
            flush_romaji(m, true);
            add_text(m, ime_fullwidth((char)c));
        }

        return IME_TAKEN;
    }

    if(!ime_composing(m)) return IME_PASS;

    if(k->word == WORD_HENKAN || (k->character == ' ' && k->typing))
    {
        start_conversion(m);
        return IME_TAKEN;
    }

    switch(k->scan)
    {
        case SCAN_ENTER:
        case SCAN_PAD_ENTER:
            commit_japanese(m);
            break;
        case SCAN_BACKSPACE:
            if(m->pending_length)
                m->pending_length--;
            else if(m->length)
                m->length--;
            break;
        case SCAN_ESC:
            clear(m);
            break;
        case SCAN_F6:
            convert_whole(m, 0);
            break;
        case SCAN_F7:
            convert_whole(m, 1);
            break;
        case SCAN_F8:
            convert_whole(m, 2);
            break;
        default:
            if(k->word == WORD_MUHENKAN) convert_whole(m, 1);
            break;
    }

    return IME_TAKEN;
}

static ime_result japanese_key(ime *m, const key *k)
{
    if(k->word == WORD_HIRAGANA || k->word == WORD_KATAKANA)
    {
        m->katakana = k->word == WORD_KATAKANA;
        return IME_TAKEN;
    }

    return m->converting ? converting_key(m, k) : typing_japanese(m, k);
}

// ----- Lists of characters: Korean hanja and Chinese -----

/** The first candidate of the page the choice is on. */
static uint16_t page_of(const ime *m) { return (uint16_t)(m->choice / IME_PAGE * IME_PAGE); }

/** Keys that move in a list: returns true when the key was one. */
static bool list_key(ime *m, const key *k)
{
    uint16_t page = page_of(m);

    switch(k->scan)
    {
        case SCAN_PAGE_DOWN:
        case SCAN_DOWN:
            if(page + IME_PAGE < m->list.count) m->choice = page + IME_PAGE;
            return true;
        case SCAN_PAGE_UP:
        case SCAN_UP:
            if(page >= IME_PAGE) m->choice = page - IME_PAGE;
            return true;
        default:
            return false;
    }
}

/** A digit 1 to 9 of the page shown: the candidate, or -1. */
static int digit_choice(const ime *m, const key *k)
{
    if(!k->typing || k->character < '1' || k->character > '9') return -1;

    int choice = page_of(m) + (k->character - '1');

    return choice < m->list.count ? choice : -1;
}

// ----- Korean -----

static void commit_hangul(ime *m)
{
    uint32_t current = ime_hangul_current(&m->hangul);

    if(current) give(m, current);

    ime_hangul_reset(&m->hangul);
    m->listing = false;
}

/** The hanja of the syllable being composed. */
static bool hanja(ime *m)
{
    uint32_t syllable = ime_hangul_current(&m->hangul);
    char     key[5];

    if(syllable < 0xAC00 || syllable > 0xD7A3) return false;

    list_clear(&m->list);

    for(const char *c = ime_dict_find(m->dict, key, utf8_encode(syllable, key)); c; c = ime_dict_next(c))
        list_add(m, &m->list, c, text_length(c), NULL);

    m->choice  = 0;
    m->listing = m->list.count > 0;

    return m->listing;
}

static ime_result korean_key(ime *m, const key *k)
{
    if(m->listing)
    {
        int choice = digit_choice(m, k);

        if(choice >= 0 || k->scan == SCAN_ENTER || (k->character == ' ' && k->typing))
        {
            give_text(m, m->list.items[choice >= 0 ? choice : page_of(m)]);
            ime_hangul_reset(&m->hangul);
            m->listing = false;
            return IME_TAKEN;
        }

        if(list_key(m, k)) return IME_TAKEN;

        m->listing = false;

        if(k->scan == SCAN_ESC) return IME_TAKEN;
    }

    char letter = (char)k->character;

    if(k->typing && ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z')))
    {
        // Shift gives the other jamo of a key; Caps Lock alone does not.
        letter = (char)(letter | 0x20);

        if(k->shifts & IME_SHIFT) letter = (char)(letter - 32);

        uint32_t done = ime_hangul_add(&m->hangul, ime_hangul_jamo(letter));

        if(done) give(m, done);

        return IME_TAKEN;
    }

    if(k->scan == SCAN_BACKSPACE && ime_hangul_backspace(&m->hangul)) return IME_TAKEN;

    if(k->scan == SCAN_F9 && !k->character) return hanja(m) ? IME_TAKEN : IME_PASS;

    commit_hangul(m);

    return IME_PASS;
}

// ----- Chinese -----

/** The characters of a pinyin reading, those of @p tone first when it is not 0. */
static void chinese_candidates(ime *m, const char *pinyin, size_t length, int tone)
{
    list_clear(&m->list);

    for(int pass = tone ? 0 : 1; pass < 2; pass++)
        for(const char *c = ime_dict_find(m->dict, pinyin, length); c; c = ime_dict_next(c))
            if(pass || c[0] == '0' + tone) list_add(m, &m->list, c + 1, text_length(c + 1), NULL);

    m->choice = 0;
}

/** The candidates of the longest beginning of the pinyin typed that is a syllable. */
static void pinyin_candidates(ime *m)
{
    list_clear(&m->list);
    m->span   = 0;
    m->choice = 0;

    for(size_t length = m->pending_length; length > 0; length--)
        if(ime_dict_find(m->dict, m->pending, length))
        {
            chinese_candidates(m, m->pending, length, 0);
            m->span = (uint8_t)length;
            break;
        }

    m->listing = m->list.count > 0;
}

static void commit_chinese(ime *m)
{
    for(uint8_t i = 0; i < m->length; i++) give(m, m->text[i]);

    for(uint8_t i = 0; i < m->pending_length; i++) give(m, (uint8_t)m->pending[i]);

    clear(m);
}

/** Takes candidate @p choice for the pinyin it is for; the characters go to the program once no pinyin is left. */
static void choose_pinyin(ime *m, int choice)
{
    for(const char *c = m->list.items[choice]; *c;)
    {
        uint32_t character;

        c += utf8_decode(c, &character);

        if(m->length < IME_TEXT_MAX) m->text[m->length++] = character;
    }

    for(uint8_t i = m->span; i < m->pending_length; i++) m->pending[i - m->span] = m->pending[i];

    m->pending_length = (uint8_t)(m->pending_length - m->span);

    if(!m->pending_length)
        commit_chinese(m);
    else
        pinyin_candidates(m);
}

static ime_result pinyin_key(ime *m, const key *k)
{
    char c = (char)k->character;

    if(k->typing && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z' && ime_composing(m))))
    {
        if(m->pending_length < IME_PENDING_MAX) m->pending[m->pending_length++] = (char)(c | 0x20);

        pinyin_candidates(m);
        return IME_TAKEN;
    }

    if(!ime_composing(m)) return IME_PASS;

    int choice = digit_choice(m, k);

    if(choice >= 0)
    {
        choose_pinyin(m, choice);
        return IME_TAKEN;
    }

    if(k->typing && c == ' ')
    {
        if(m->list.count)
            choose_pinyin(m, page_of(m));
        else
            commit_chinese(m);

        return IME_TAKEN;
    }

    if(k->typing && (c == '=' || c == '.' || c == '-' || c == ','))
    {
        key moved = *k;

        moved.scan = c == '=' || c == '.' ? SCAN_PAGE_DOWN : SCAN_PAGE_UP;
        list_key(m, &moved);
        return IME_TAKEN;
    }

    if(list_key(m, k)) return IME_TAKEN;

    switch(k->scan)
    {
        case SCAN_ENTER:
        case SCAN_PAD_ENTER:
            commit_chinese(m);
            break;
        case SCAN_BACKSPACE:
            if(m->pending_length)
            {
                m->pending_length--;
                pinyin_candidates(m);
            }
            else if(m->length)
                m->length--;
            break;
        case SCAN_ESC:
            clear(m);
            break;
        default:
            break;
    }

    return IME_TAKEN;
}

static bool zhuyin_empty(const ime *m) { return !m->zhuyin[0] && !m->zhuyin[1] && !m->zhuyin[2]; }

/** The tone ends the syllable: its characters are listed. */
static bool zhuyin_candidates(ime *m, int tone)
{
    char   pinyin[IME_PINYIN_MAX];
    size_t length = ime_zhuyin_pinyin(m->zhuyin, pinyin);

    if(!length) return false;

    chinese_candidates(m, pinyin, length, tone);

    if(!m->list.count) return false;

    m->tone    = (uint8_t)tone;
    m->listing = true;
    return true;
}

static void choose_zhuyin(ime *m, int choice)
{
    give_text(m, m->list.items[choice]);
    clear(m);
}

static ime_result zhuyin_key(ime *m, const key *k)
{
    char c    = (char)k->character;
    int  part = 0;

    if(m->listing)
    {
        int choice = digit_choice(m, k);

        if(choice >= 0)
        {
            choose_zhuyin(m, choice);
            return IME_TAKEN;
        }

        if((k->typing && c == ' ') || k->scan == SCAN_ENTER || k->scan == SCAN_PAD_ENTER)
        {
            choose_zhuyin(m, page_of(m));
            return IME_TAKEN;
        }

        if(list_key(m, k)) return IME_TAKEN;

        if(k->scan == SCAN_ESC || k->scan == SCAN_BACKSPACE)
        {
            m->listing = false;
            m->tone    = 0;
            return IME_TAKEN;
        }

        // The next syllable's first symbol takes the first candidate.
        if(k->typing && ime_zhuyin_symbol(c, &part))
            choose_zhuyin(m, page_of(m));
        else
            return IME_TAKEN;
    }

    bool     plain  = k->typing && !(k->shifts & IME_SHIFT);
    uint32_t symbol = plain ? ime_zhuyin_symbol(c, &part) : 0;
    int      tone   = plain ? ime_zhuyin_tone(c) : 0;

    if(tone && !zhuyin_empty(m))
    {
        zhuyin_candidates(m, tone);
        return IME_TAKEN;
    }

    if(symbol)
    {
        m->zhuyin[part] = symbol;
        return IME_TAKEN;
    }

    if(zhuyin_empty(m)) return IME_PASS;

    if(k->scan == SCAN_BACKSPACE)
    {
        for(int i = IME_ZHUYIN_PARTS - 1; i >= 0; i--)
            if(m->zhuyin[i])
            {
                m->zhuyin[i] = 0;
                break;
            }
    }
    else if(k->scan == SCAN_ESC)
        clear(m);

    return IME_TAKEN;
}

// ----- Turning on and off, and the keys -----

static bool toggles(const ime *m, const key *k)
{
    bool space = k->scan == SCAN_SPACE && !(k->shifts & IME_ALT);

    switch(m->method)
    {
        case IME_JAPANESE:
            return k->word == WORD_ALT_GRAVE || k->word == WORD_KANJI || k->word == WORD_HANKAKU;
        case IME_KOREAN:
            return space && (k->shifts & IME_SHIFT) && !(k->shifts & IME_CTRL);
        case IME_PINYIN:
        case IME_ZHUYIN:
            return space && (k->shifts & IME_CTRL);
        default:
            return false;
    }
}

void ime_off(ime *m)
{
    switch(m->method)
    {
        case IME_JAPANESE:
            commit_japanese(m);
            break;
        case IME_KOREAN:
            commit_hangul(m);
            break;
        case IME_PINYIN:
            commit_chinese(m);
            break;
        default:
            break;
    }

    clear(m);
    m->on = false;
}

ime_result ime_key(ime *m, uint16_t word, uint8_t shifts)
{
    key k = {word, (uint8_t)word, (uint8_t)(word >> 8), shifts, false};

    // Keys of the grey keypad give E0h with their scan code, as INT 16h AH=10h does.
    if(k.character == 0xE0 && k.scan) k.character = 0;

    k.typing = k.character >= ' ' && k.character != 0x7F && !(shifts & (IME_CTRL | IME_ALT));

    m->commit_length = 0;

    if(m->method == IME_NONE) return IME_PASS;

    if(toggles(m, &k))
    {
        if(m->on)
            ime_off(m);
        else
        {
            clear(m);
            m->on       = true;
            m->katakana = false;
        }

        return IME_TAKEN;
    }

    // The Hiragana key turns Japanese on, as hiragana, and Shift with it as katakana.
    if(m->method == IME_JAPANESE && !m->on && (word == WORD_HIRAGANA || word == WORD_KATAKANA))
    {
        clear(m);
        m->on       = true;
        m->katakana = word == WORD_KATAKANA;
        return IME_TAKEN;
    }

    if(!m->on) return IME_PASS;

    switch(m->method)
    {
        case IME_JAPANESE:
            return japanese_key(m, &k);
        case IME_KOREAN:
            return korean_key(m, &k);
        case IME_PINYIN:
            return pinyin_key(m, &k);
        case IME_ZHUYIN:
            return zhuyin_key(m, &k);
        default:
            return IME_PASS;
    }
}

// ----- What is shown -----

static size_t put_cell(ime_cell *out, size_t at, size_t max, uint32_t c, ime_cell_kind kind)
{
    if(at < max) out[at] = (ime_cell){c, kind};

    return at + 1;
}

static size_t put_text(ime_cell *out, size_t at, size_t max, const char *text, ime_cell_kind kind)
{
    while(*text)
    {
        uint32_t c;

        text += utf8_decode(text, &c);
        at = put_cell(out, at, max, c, kind);
    }

    return at;
}

size_t ime_composition(ime *m, ime_cell *out, size_t max, size_t *caret)
{
    size_t at = 0;

    *caret = 0;

    if(m->converting)
    {
        int16_t specials[3];

        for(uint8_t i = 0; i < m->segment_count; i++)
        {
            const ime_list *list   = &m->scratch;
            uint16_t        choice = m->segments[i].choice;

            if(i == m->focus)
            {
                list   = &m->list;
                *caret = at;
            }
            else
                segment_candidates(m, &m->segments[i], &m->scratch, specials);

            if(list->count)
                at = put_text(out, at, max, list->items[choice < list->count ? choice : 0],
                              i == m->focus ? IME_CELL_FOCUS : IME_CELL_CONVERTED);
        }

        return at < max ? at : max;
    }

    for(uint8_t i = 0; i < m->length; i++)
        at = put_cell(out, at, max, m->text[i], m->method == IME_JAPANESE ? IME_CELL_INPUT : IME_CELL_CONVERTED);

    for(uint8_t i = 0; i < m->pending_length; i++) at = put_cell(out, at, max, (uint8_t)m->pending[i], IME_CELL_INPUT);

    for(int i = 0; i < IME_ZHUYIN_PARTS; i++)
        if(m->zhuyin[i]) at = put_cell(out, at, max, m->zhuyin[i], IME_CELL_INPUT);

    if(m->tone > 1) at = put_cell(out, at, max, ime_zhuyin_tone_mark(m->tone), IME_CELL_INPUT);

    uint32_t syllable = ime_hangul_current(&m->hangul);

    if(syllable) at = put_cell(out, at, max, syllable, IME_CELL_INPUT);

    *caret = at < max ? at : max;

    return at < max ? at : max;
}

const ime_list *ime_candidates(const ime *m, uint16_t *chosen)
{
    if(!m->listing || !m->list.count) return NULL;

    *chosen = m->choice;

    return &m->list;
}

const char *ime_mode(const ime *m)
{
    switch(m->method)
    {
        case IME_JAPANESE:
            return m->katakana ? "カナ" : "かな";
        case IME_KOREAN:
            return "한글";
        case IME_PINYIN:
            return "拼音";
        case IME_ZHUYIN:
            return "注音";
        default:
            return "";
    }
}