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
 * @file keyfile_tests.cpp
 * @brief Unit tests for DOS64's KEYBOARD.SYS: finding layouts and building them for a code page.
 */

#include <fstream>
#include <iterator>
#include <vector>

#include <gtest/gtest.h>

#include <kbd/keyfile.h>

namespace
{

const std::vector<uint8_t> &keyboard_file()
{
    static const std::vector<uint8_t> file = []
    {
        std::ifstream in(DOS64_KEYBOARD_SYS, std::ios::binary);

        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }();

    return file;
}

/** Builds a layout's layer for a code page; fails the test when the layout is missing. */
kbd_layout build(const char *name, uint16_t codepage, uint16_t id = 0, unsigned layer = 0)
{
    const kbd_file_layout *record = nullptr;
    kbd_layout             layout{};

    EXPECT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), name, id, &record), KBD_FILE_OK) << name;

    if(record) kbd_file_build(record, layer, nls_codepage_find(codepage), &layout);

    return layout;
}

constexpr uint32_t ALT_GR = KBD_ALT | KBD_RIGHT_ALT_DOWN;

/** Types a dead key and then a key, as the keyboard driver does: the character they give together, or 0. */
uint8_t compose(const kbd_layout &layout, uint8_t dead_key, uint32_t dead_flags, uint8_t key, uint32_t flags = 0)
{
    int     dead = kbd_dead_key(&layout, dead_key, dead_flags);
    uint8_t result;

    EXPECT_GE(dead, 0);

    return kbd_compose(&layout, dead, (uint8_t)kbd_translate(&layout, key, flags), &result) ? result : 0;
}

}  // namespace

TEST(KeyFile, FindsLayoutsByNameAndId)
{
    const std::vector<uint8_t> &file   = keyboard_file();
    const kbd_file_layout      *layout = nullptr;

    ASSERT_FALSE(file.empty());

    for(const char *name : {"US", "UK", "GR", "FR", "IT", "SP", "LA", "PO", "SF", "SG", "SU", "SV", "NO",
                            "DK", "BE", "NL", "CF", "BR", "CZ", "SL", "HU", "PL", "YU", "RU", "TR"})
        EXPECT_EQ(kbd_file_find(file.data(), file.size(), name, 0, &layout), KBD_FILE_OK) << name;

    EXPECT_EQ(kbd_file_find(file.data(), file.size(), "gr", 129, &layout), KBD_FILE_OK);
    EXPECT_EQ(kbd_file_find(file.data(), file.size(), "DE", 0, &layout), KBD_FILE_OK);
    EXPECT_EQ(kbd_file_find(file.data(), file.size(), "GR", 999, &layout), KBD_FILE_NO_ID);
    EXPECT_EQ(kbd_file_find(file.data(), file.size(), "XX", 0, &layout), KBD_FILE_NO_LAYOUT);
    EXPECT_EQ(kbd_file_find(file.data(), 12, "GR", 0, &layout), KBD_FILE_BAD);

    ASSERT_EQ(kbd_file_find(file.data(), file.size(), "UK", 168, &layout), KBD_FILE_OK);
    EXPECT_TRUE(kbd_file_has_codepage(layout, 437));
    EXPECT_FALSE(kbd_file_has_codepage(layout, 866));
}

TEST(KeyFile, ChecksRecords)
{
    const kbd_file_layout *layout = nullptr;

    ASSERT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), "GR", 0, &layout), KBD_FILE_OK);
    EXPECT_TRUE(kbd_file_check(layout, layout->size));
    EXPECT_FALSE(kbd_file_check(layout, layout->size - 1));

    std::vector<uint8_t> copy((const uint8_t *)layout, (const uint8_t *)layout + layout->size);
    auto                *damaged = (kbd_file_layout *)copy.data();

    damaged->dead_count = 200;
    EXPECT_FALSE(kbd_file_check(damaged, copy.size()));
}

TEST(KeyFile, GermanLayout)
{
    kbd_layout de = build("GR", 850);

    EXPECT_TRUE(de.has_alt_gr);
    EXPECT_EQ(kbd_translate(&de, 0x15, 0), 0x2C7A);               // The Y key gives z, with Z's scan code
    EXPECT_EQ(kbd_translate(&de, 0x2C, KBD_LEFT_SHIFT), 0x1559);  // and the Z key Y
    EXPECT_EQ(kbd_translate(&de, 0x15, KBD_CAPS_LOCK), 0x2C5A);
    EXPECT_EQ(kbd_translate(&de, 0x10, ALT_GR), 0x1040);           // AltGr+Q: @
    EXPECT_EQ(kbd_translate(&de, 0x0C, 0), 0x0CE1);                // sharp s in code page 850
    EXPECT_EQ(kbd_translate(&de, 0x27, KBD_LEFT_SHIFT), 0x2799);   // O umlaut
    EXPECT_EQ(kbd_translate(&de, 0x03, KBD_RIGHT_SHIFT), 0x0322);  // "
    EXPECT_EQ(kbd_translate(&de, 0x15, KBD_CTRL), 0x2C1A);         // Ctrl+Z on the Y key

    // Circumflex and acute are dead keys; with Space they give themselves.
    EXPECT_EQ(kbd_translate(&de, 0x29, 0), 0);
    EXPECT_EQ(compose(de, 0x29, 0, 0x12), 0x88);                  // e circumflex
    EXPECT_EQ(compose(de, 0x29, 0, 0x16, KBD_LEFT_SHIFT), 0xEA);  // U circumflex
    EXPECT_EQ(compose(de, 0x29, 0, KEY_SPACE), '^');
    EXPECT_EQ(compose(de, 0x0D, 0, 0x1E), 0xA0);               // a acute
    EXPECT_EQ(compose(de, 0x0D, KBD_LEFT_SHIFT, 0x1E), 0x85);  // a grave
    EXPECT_EQ(compose(de, 0x29, 0, 0x2D), 0);                  // x has no circumflex

    // Code page 858 has the euro sign where 850 has a dotless i; 850 has none.
    EXPECT_EQ(kbd_translate(&de, 0x12, ALT_GR), 0);
    kbd_layout euro = build("GR", 858);

    EXPECT_EQ(kbd_translate(&euro, 0x12, ALT_GR), 0x12D5);
}

TEST(KeyFile, FrenchLayout)
{
    kbd_layout fr = build("FR", 850);

    EXPECT_EQ(kbd_translate(&fr, 0x10, 0), 0x1E61);  // The Q key gives a, with A's scan code
    EXPECT_EQ(kbd_translate(&fr, 0x1E, 0), 0x1071);
    EXPECT_EQ(kbd_translate(&fr, 0x27, 0), 0x326D);  // m beside l
    EXPECT_EQ(kbd_translate(&fr, 0x03, 0), 0x0382);  // e acute on the 2 key
    EXPECT_EQ(kbd_translate(&fr, 0x03, KBD_LEFT_SHIFT), 0x0332);
    EXPECT_EQ(kbd_translate(&fr, 0x03, KBD_CAPS_LOCK), 0x0332);  // Caps Lock shifts the top row
    EXPECT_EQ(kbd_translate(&fr, 0x0B, ALT_GR), 0x0B40);         // AltGr+0: @
    EXPECT_EQ(compose(fr, 0x1A, 0, 0x12), 0x88);                 // circumflex e
    EXPECT_EQ(compose(fr, 0x1A, KBD_LEFT_SHIFT, 0x17), 0x8B);    // diaeresis i
}

TEST(KeyFile, CodePageWithoutTheCharacters)
{
    // Code page 437 lacks the acute accent itself, but has a acute.
    kbd_layout de = build("GR", 437);
    uint8_t    result;

    EXPECT_EQ(compose(de, 0x0D, 0, 0x1E), 0xA0);
    EXPECT_FALSE(kbd_compose(&de, kbd_dead_key(&de, 0x0D, 0), ' ', &result));
}

TEST(KeyFile, TwoAlphabets)
{
    const kbd_file_layout *record = nullptr;

    ASSERT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), "RU", 0, &record), KBD_FILE_OK);
    EXPECT_EQ(record->codepages[0], 808);  // 866 with the euro, which FreeDOS lists first
    EXPECT_TRUE(kbd_file_has_codepage(record, 866));
    EXPECT_EQ(kbd_file_layers(record, 866), 2u);
    EXPECT_EQ(kbd_file_layers(record, 437), 1u);

    kbd_layout latin = build("RU", 866, 0, 0), cyrillic = build("RU", 866, 0, 1);

    EXPECT_EQ(kbd_translate(&latin, 0x10, 0), 0x1071);     // q
    EXPECT_EQ(kbd_translate(&cyrillic, 0x10, 0), 0x10A9);  // Cyrillic short i in code page 866
}

TEST(KeyFile, LayoutsOfTheNewerCodePages)
{
    // Lithuanian in the Baltic code page 775: a ogonek on the 1 key.
    kbd_layout lt = build("LT", 775), lv = build("LV", 775), mt = build("MT", 853);

    EXPECT_EQ(kbd_translate(&lt, 0x02, 0), 0x02D0);
    EXPECT_EQ(kbd_translate(&lv, 0x1E, ALT_GR), 0x1E83);  // Latvian a macron

    // Maltese in code page 853: a grave with AltGr.
    EXPECT_EQ(kbd_translate(&mt, 0x1E, ALT_GR), 0x1E85);

    // Arabic in code page 864: the Arabic layer has dad on the Q key, while the scan code stays the AZERTY one.
    const kbd_file_layout *record = nullptr;

    ASSERT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), "AR", 462, &record), KBD_FILE_OK);
    EXPECT_EQ(kbd_file_layers(record, 864), 2u);

    kbd_layout arabic = build("AR", 864, 462, 1);

    EXPECT_EQ(kbd_translate(&arabic, 0x10, 0) & 0xFF, 0xD6);

    // Armenian in code page 899, one of FreeDOS's own: Alt+Right Shift chooses the Armenian layer, with piwr on Q.
    ASSERT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), "HY", 0, &record), KBD_FILE_OK);
    EXPECT_EQ(kbd_file_layers(record, 899), 2u);

    kbd_layout armenian = build("HY", 899, 0, 1);

    EXPECT_EQ(kbd_translate(&armenian, 0x10, 0), 0x10F7);
}

TEST(KeyFile, LettersWithMarks)
{
    // Bytes that stand for a letter and its marks (D059) are typed: Lithuanian's tilde dead key with a ogonek in
    // code page 777, and Beninese's breve dead key with open e, open o and u in 30027.
    kbd_layout lt = build("LT", 777), bn = build("BN", 30027);

    EXPECT_EQ(compose(lt, 0x29, KBD_LEFT_SHIFT, 0x02), 0xB5);
    EXPECT_EQ(compose(bn, 0x28, KBD_LEFT_SHIFT, 0x29), 0xE7);
    EXPECT_EQ(compose(bn, 0x28, KBD_LEFT_SHIFT, 0x2B), 0xFC);
    EXPECT_EQ(compose(bn, 0x28, KBD_LEFT_SHIFT, 0x16), 0xF4);
    EXPECT_EQ(compose(bn, 0x28, KBD_LEFT_SHIFT, 0x16, KBD_LEFT_SHIFT), 0xF6);
}

TEST(KeyFile, AzeriCapitalI)
{
    // FreeDOS's Azeri layout types 60258's bytes in its font's order, whose 49h is the dotted capital I: Shift with
    // the I key gives the dotted capital I, F2h for DOS64, and Shift with the dotless i's key the I (D059).
    kbd_layout latin = build("AZ", 60258), cyrillic = build("AZ", 58210);

    EXPECT_EQ(kbd_translate(&latin, 0x17, 0), 0x1769);
    EXPECT_EQ(kbd_translate(&latin, 0x17, KBD_LEFT_SHIFT), 0x17F2);
    EXPECT_EQ(kbd_translate(&latin, 0x17, KBD_CAPS_LOCK), 0x17F2);
    EXPECT_EQ(kbd_translate(&latin, 0x33, 0), 0x33F3);  // Dotless i
    EXPECT_EQ(kbd_translate(&latin, 0x33, KBD_LEFT_SHIFT), 0x3349);
    EXPECT_EQ(kbd_translate(&cyrillic, 0x17, KBD_LEFT_SHIFT), 0x1749) << "58210's font has the I in its place";
}

TEST(KeyFile, CapsLockAndCtrlPlanes)
{
    // Swiss German has planes for Caps Lock: u umlaut gives U umlaut, and Shift with it e grave.
    kbd_layout sg = build("SG", 850);

    EXPECT_EQ(kbd_translate(&sg, 0x1A, 0), 0x1A81);
    EXPECT_EQ(kbd_translate(&sg, 0x1A, KBD_CAPS_LOCK), 0x1A9A);
    EXPECT_EQ(kbd_translate(&sg, 0x1A, KBD_CAPS_LOCK | KBD_LEFT_SHIFT), 0x1AD4);
    EXPECT_EQ(kbd_translate(&sg, 0x1A, KBD_LEFT_SHIFT), 0x1A8A);  // e grave without Caps Lock too

    // Its Ctrl plane gives control characters where the US layout's rules give none.
    EXPECT_EQ(kbd_translate(&sg, 0x35, KBD_CTRL | KBD_LEFT_CTRL_DOWN), 0x351F);
    EXPECT_EQ(kbd_translate(&sg, 0x56, KBD_CTRL | KBD_LEFT_CTRL_DOWN), 0x561C);
    EXPECT_EQ(kbd_translate(&sg, 0x15, KBD_CTRL | KBD_LEFT_CTRL_DOWN), 0x2C1A);  // Ctrl+Z on the Z key, scan 2Ch
    EXPECT_EQ(kbd_translate(&sg, 0x15, KBD_ALT | KBD_LEFT_ALT_DOWN), 0x2C00);    // and Alt+Z

    // The Canadian multilingual layout makes the right Ctrl key a shift for a fourth character.
    kbd_layout cf = build("CF", 850, 445);

    EXPECT_EQ(kbd_translate(&cf, 0x02, KBD_CTRL | KBD_RIGHT_CTRL_DOWN), 0x02FB);  // Superscript one
    EXPECT_EQ(kbd_translate(&cf, 0x02, KBD_CTRL | KBD_RIGHT_CTRL_DOWN | KBD_LEFT_SHIFT), 0x02AD);
    EXPECT_EQ(kbd_translate(&cf, 0x10, KBD_CTRL | KBD_LEFT_CTRL_DOWN), 0x1011);  // The left one stays Ctrl
}

TEST(KeyFile, StringsAndDecimalKey)
{
    // Arabic: AltGr with the D key types dad and the tail that ends it, two bytes of code page 864.
    kbd_layout     arabic = build("AR", 864, 462, 1);
    const uint8_t *chars  = nullptr;

    ASSERT_EQ(kbd_string_key(&arabic, 0x10, ALT_GR), 0);
    ASSERT_EQ(kbd_string(&arabic, 0, &chars), 2u);
    EXPECT_EQ(chars[0], 0xEB);
    EXPECT_EQ(chars[1], 0x9F);
    EXPECT_EQ(kbd_translate(&arabic, 0x10, ALT_GR), 0);
    EXPECT_EQ(kbd_string_key(&arabic, 0x10, 0), -1);
    EXPECT_EQ(kbd_string(&arabic, 7, &chars), 0u);

    // Brazil: the keypad's decimal key gives a comma with Num Lock.
    kbd_layout br = build("BR", 850);

    EXPECT_EQ(kbd_translate(&br, 0x53, KBD_NUM_LOCK), 0x532C);
    EXPECT_EQ(kbd_translate(&br, 0x53, 0), 0x5300);
    EXPECT_EQ(kbd_translate(&kbd_layout_us, 0x53, KBD_NUM_LOCK), 0x532E);
}

TEST(KeyFile, KanaLockPlanes)
{
    // Japanese: Kana Lock, user flag 8, gives half-width katakana in code page 932.
    kbd_layout jp = build("JP", 932);

    EXPECT_EQ(kbd_translate(&jp, 0x10, 0), 0x1071);              // q
    EXPECT_EQ(kbd_translate(&jp, 0x10, KBD_KANA_LOCK), 0x10C0);  // Katakana ta
    EXPECT_EQ(kbd_translate(&jp, 0x02, KBD_KANA_LOCK), 0x02C7);  // Katakana nu
}

TEST(KeyFile, KeysBeyondF12)
{
    // Japanese: the keys of the 106-key keyboard give the key codes of the OADG's DOS/V, scan codes alone.
    kbd_layout jp = build("JP", 932);

    EXPECT_EQ(kbd_translate(&jp, KEY_HENKAN, 0), 0xA700);
    EXPECT_EQ(kbd_translate(&jp, KEY_HENKAN, KBD_LEFT_SHIFT), 0xA800);
    EXPECT_EQ(kbd_translate(&jp, KEY_HENKAN, KBD_CTRL | KBD_LEFT_CTRL_DOWN), 0xA900);
    EXPECT_EQ(kbd_translate(&jp, KEY_HENKAN, KBD_ALT | KBD_LEFT_ALT_DOWN), 0xAA00);
    EXPECT_EQ(kbd_translate(&jp, KEY_MUHENKAN, 0), 0xAB00);
    EXPECT_EQ(kbd_translate(&jp, KEY_HIRAGANA, 0), 0xB600);
    EXPECT_EQ(kbd_translate(&jp, 0x29, 0), 0xAF00);  // Hankaku/Zenkaku
    EXPECT_EQ(kbd_translate(&jp, 0x29, KBD_RIGHT_SHIFT), 0xB000);
    EXPECT_EQ(kbd_translate(&jp, KEY_RO, 0), 0x735C);
    EXPECT_EQ(kbd_translate(&jp, KEY_RO, KBD_LEFT_SHIFT), 0x735F);
    EXPECT_EQ(kbd_translate(&jp, KEY_RO, KBD_KANA_LOCK), 0x73DB);  // Katakana ro
    EXPECT_EQ(kbd_translate(&jp, KEY_YEN, 0), 0x7D5C);

    // Alt+Hiragana turns Kana Lock on, and off again when it is on.
    EXPECT_EQ(kbd_command_key(&jp, KEY_HIRAGANA, KBD_ALT | KBD_LEFT_ALT_DOWN), 195);
    EXPECT_EQ(kbd_command_key(&jp, KEY_HIRAGANA, KBD_ALT | KBD_LEFT_ALT_DOWN | KBD_KANA_LOCK), 187);
    EXPECT_EQ(kbd_command_key(&jp, KEY_HIRAGANA, 0), -1);

    // Caps Lock without Shift is the Eisu key, whose release turns Kana Lock off; with Shift it is Caps Lock.
    int command;

    EXPECT_TRUE(kbd_layout_takes(&jp, KEY_CAPS_LOCK, 0));
    EXPECT_EQ(kbd_translate(&jp, KEY_CAPS_LOCK, 0), 0xB300);
    EXPECT_TRUE(kbd_layout_takes(&jp, KEY_CAPS_LOCK, KBD_KANA_LOCK));
    EXPECT_FALSE(kbd_layout_takes(&jp, KEY_CAPS_LOCK, KBD_LEFT_SHIFT));
    EXPECT_FALSE(kbd_layout_takes(&jp, KEY_CAPS_LOCK, KBD_LEFT_SHIFT | KBD_KANA_LOCK));
    EXPECT_FALSE(kbd_layout_takes(&kbd_layout_us, KEY_CAPS_LOCK, 0));
    EXPECT_EQ(kbd_release_key(&jp, KEY_CAPS_LOCK, KBD_KANA_LOCK, &command), 0);
    EXPECT_EQ(command, 187);
    EXPECT_EQ(kbd_release_key(&jp, KEY_CAPS_LOCK, 0, &command), 0);
    EXPECT_EQ(command, -1);
    EXPECT_EQ(kbd_release_key(&jp, 0x10, KBD_KANA_LOCK, &command), 0);

    // Code page 437 has no katakana, but the key codes and Kana Lock stay.
    kbd_layout jp437 = build("JP", 437);

    EXPECT_EQ(kbd_translate(&jp437, KEY_HENKAN, 0), 0xA700);
    EXPECT_EQ(kbd_translate(&jp437, 0x10, KBD_KANA_LOCK), 0);
    EXPECT_EQ(kbd_translate(&jp437, KEY_RO, KBD_KANA_LOCK), 0);
    EXPECT_EQ(kbd_command_key(&jp437, KEY_HIRAGANA, KBD_ALT | KBD_LEFT_ALT_DOWN), 195);

    // Brazil's ABNT keyboard: / and ? beside the right Shift key, and a dot on the keypad.
    kbd_layout br = build("BR", 850);

    EXPECT_EQ(kbd_translate(&br, KEY_RO, 0), 0x732F);
    EXPECT_EQ(kbd_translate(&br, KEY_RO, KBD_LEFT_SHIFT), 0x733F);
    EXPECT_EQ(kbd_translate(&br, KEY_KEYPAD_ABNT, 0), 0x7E2E);
    EXPECT_EQ(kbd_translate(&kbd_layout_us, KEY_RO, 0), 0);
}

TEST(KeyFile, KeyReleases)
{
    // Colemak: Caps Lock is a Backspace typed when the key is released.
    kbd_layout co = build("CO", 850);
    int        command;

    EXPECT_TRUE(kbd_layout_takes(&co, KEY_CAPS_LOCK, 0));
    EXPECT_EQ(kbd_release_key(&co, KEY_CAPS_LOCK, 0, &command), 0x0E08);
    EXPECT_EQ(command, -1);
    EXPECT_EQ(kbd_release_key(&co, KEY_CAPS_LOCK, KBD_CTRL | KBD_LEFT_CTRL_DOWN, &command), 0x0E7F);
}

TEST(KeyFile, SubmappingSwitches)
{
    // Russian: Alt with the right Shift key chooses the Cyrillic layer, and with the left one the Latin layer.
    kbd_layout latin = build("RU", 866, 0, 0), cyrillic = build("RU", 866, 0, 1);
    uint32_t   alt = KBD_ALT | KBD_LEFT_ALT_DOWN;

    EXPECT_EQ(kbd_command_key(&latin, KEY_RIGHT_SHIFT, alt), KBD_COMMAND_LAYER + 1);
    EXPECT_EQ(kbd_command_key(&cyrillic, KEY_LEFT_SHIFT, alt), KBD_COMMAND_LAYER + 0);
    EXPECT_EQ(kbd_command_key(&latin, KEY_RIGHT_SHIFT, 0), -1);

    // Latvian 455 in code page 3012 has three layers, the third chosen with Alt and the left Ctrl key.
    const kbd_file_layout *record = nullptr;

    ASSERT_EQ(kbd_file_find(keyboard_file().data(), keyboard_file().size(), "LV", 455, &record), KBD_FILE_OK);
    EXPECT_EQ(kbd_file_layers(record, 775), 2u);
    EXPECT_EQ(kbd_file_layers(record, 3012), 3u);

    kbd_layout first = build("LV", 3012, 455, 0), third = build("LV", 3012, 455, 2);

    EXPECT_EQ(kbd_command_key(&first, KEY_LEFT_CTRL, alt), KBD_COMMAND_LAYER + 2);
    EXPECT_EQ(kbd_command_key(&first, KEY_RIGHT_SHIFT, alt), KBD_COMMAND_LAYER + 1);
    EXPECT_EQ(kbd_command_key(&third, KEY_LEFT_SHIFT, alt), KBD_COMMAND_LAYER + 0);
}