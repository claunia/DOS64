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
 * @file access_tests.cpp
 * @brief Tests of the keyboard's access aids: StickyKeys's latching, locking, chords, sounds, and turning it on and
 *        off; ToggleKeys's beeps, and Num Lock held to turn it on and off.
 */

#include <cstdio>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "console/access.h"

namespace
{

/** A filter, with what it gives out as text: "+2A" for a press, "-2A" for a release, and the sounds' names. */
struct Filter
{
    access_filter            filter;
    std::vector<std::string> out;
    uint64_t                 now = 0;
    bool                     locks[256]{}, held[256]{};  ///< The layout's locks, and the lock keys it has down.

    Filter()
    {
        access_init(
            &filter,
            [](void *context, kbd_event e)
            {
                char text[8];

                snprintf(text, sizeof(text), "%c%02X", e.released ? '-' : '+', e.key);

                Filter *f = static_cast<Filter *>(context);

                f->out.push_back(text);

                // As the layout: a lock key turns its lock on or off when pressed, not when it repeats.
                if(!e.released && !f->held[e.key]) f->locks[e.key] = !f->locks[e.key];

                f->held[e.key] = !e.released;
            },
            [](void *context, access_sound s)
            {
                static const char *const names[] = {"ON", "OFF", "LOW_HIGH", "HIGH", "LOW", "CLICK"};

                static_cast<Filter *>(context)->out.push_back(names[s]);
            },
            [](void *context, uint8_t key) { return static_cast<Filter *>(context)->locks[key]; }, this);
    }

    void Sticky(bool two_keys_off = false)
    {
        access_settings s = filter.settings;

        s.sticky              = true;
        s.sticky_two_keys_off = two_keys_off;
        access_set(&filter, &s);
    }

    void Press(uint8_t key) { access_event(&filter, {key, false}, now); }

    /** Lets @p milliseconds pass, a tick each. */
    void Wait(uint64_t milliseconds)
    {
        for(uint64_t i = 0; i < milliseconds; i++) access_tick(&filter, ++now);
    }

    void Release(uint8_t key) { access_event(&filter, {key, true}, now); }

    void Tap(uint8_t key)
    {
        Press(key);
        Release(key);
    }

    /** What it gave out since the last call. */
    std::vector<std::string> Take()
    {
        std::vector<std::string> taken;

        taken.swap(out);
        return taken;
    }
};

using Out = std::vector<std::string>;

constexpr uint8_t A = 0x1E;

TEST(Access, Defaults)
{
    access_settings s;

    access_defaults(&s);

    EXPECT_FALSE(s.sticky);
    EXPECT_TRUE(s.sticky_sound_on_off);
    EXPECT_TRUE(s.sticky_sound_modifier);
    EXPECT_FALSE(s.sticky_click);
    EXPECT_TRUE(s.sticky_two_keys_off);
    EXPECT_TRUE(s.sticky_lock);
    EXPECT_FALSE(s.toggle);
    EXPECT_TRUE(s.toggle_sound_on_off);
}

TEST(Access, OffPassesEverything)
{
    Filter f;

    f.Press(KEY_LEFT_SHIFT);
    f.Press(KEY_LEFT_SHIFT);  // The keyboard's repeat.
    f.Tap(A);
    f.Release(KEY_LEFT_SHIFT);

    EXPECT_EQ(f.Take(), (Out{"+2A", "+2A", "+1E", "-1E", "-2A"}));
}

TEST(Access, Latch)
{
    Filter f;

    f.Sticky();
    f.Tap(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH"}));

    // The next key has Shift down, and Shift goes up after it.
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-2A", "-1E"}));

    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E"}));
}

TEST(Access, SeveralModifiersAtOnce)
{
    Filter f;

    f.Sticky();
    f.Tap(KEY_LEFT_CTRL);
    f.Tap(KEY_LEFT_ALT);
    f.Take();

    f.Tap(KEY_DELETE);
    EXPECT_EQ(f.Take(), (Out{"+D3", "-1D", "-38", "-D3"}));
}

TEST(Access, LockAndUnlock)
{
    Filter f;

    f.Sticky();
    f.Tap(KEY_LEFT_SHIFT);
    f.Tap(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH", "HIGH"}));

    f.Tap(A);
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E", "+1E", "-1E"}));

    f.Tap(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"-2A", "LOW"}));
}

TEST(Access, WithoutLockingASecondPressLetsGo)
{
    Filter f;

    f.Sticky();
    f.filter.settings.sticky_lock = false;
    f.Tap(KEY_LEFT_SHIFT);
    f.Tap(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH", "-2A", "LOW"}));
}

TEST(Access, SoundsAsSet)
{
    Filter f;

    f.Sticky();
    f.filter.settings.sticky_sound_modifier = false;
    f.filter.settings.sticky_click          = true;
    f.Tap(KEY_LEFT_SHIFT);
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"CLICK", "+2A", "CLICK", "+1E", "-2A", "-1E"}));
}

TEST(Access, RepeatsOfAHeldModifierAreNotPresses)
{
    Filter f;

    f.Sticky();
    f.Press(KEY_LEFT_SHIFT);
    f.Press(KEY_LEFT_SHIFT);
    f.Press(KEY_LEFT_SHIFT);
    f.Release(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH"}));
}

TEST(Access, ChordsWorkAsWithout)
{
    Filter f;

    f.Sticky();
    f.Press(KEY_LEFT_SHIFT);
    f.Tap(A);
    f.Tap(A);
    f.Release(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH", "+1E", "-1E", "+1E", "-1E", "-2A"}));

    // A locked modifier held for a chord stays locked.
    f.Tap(KEY_LEFT_SHIFT);
    f.Press(KEY_LEFT_SHIFT);
    f.Tap(A);
    f.Release(KEY_LEFT_SHIFT);
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH", "HIGH", "+1E", "-1E", "+1E", "-1E"}));
}

TEST(Access, ShiftFiveTimesTurnsItOnAndOff)
{
    Filter f;

    for(int i = 0; i < 5; i++) f.Tap(KEY_RIGHT_SHIFT);

    EXPECT_TRUE(f.filter.settings.sticky);
    EXPECT_EQ(f.Take(), (Out{"+36", "-36", "+36", "-36", "+36", "-36", "+36", "-36", "+36", "ON", "-36"}));

    // Another key between starts the count again.
    for(int i = 0; i < 4; i++) f.Tap(KEY_LEFT_SHIFT);

    f.Tap(A);

    for(int i = 0; i < 4; i++) f.Tap(KEY_LEFT_SHIFT);

    EXPECT_TRUE(f.filter.settings.sticky);

    // The fifth locks Shift, latched by the fourth, and StickyKeys goes off: Shift, still held, goes up with its key.
    f.Take();
    f.Tap(KEY_LEFT_SHIFT);
    EXPECT_FALSE(f.filter.settings.sticky);
    EXPECT_EQ(f.Take(), (Out{"HIGH", "OFF", "-2A"}));

    // Without the sound, it turns on silently.
    f.filter.settings.sticky_sound_on_off = false;

    for(int i = 0; i < 5; i++) f.Tap(KEY_LEFT_SHIFT);

    EXPECT_TRUE(f.filter.settings.sticky);

    for(const std::string &event : f.Take()) EXPECT_NE(event, "ON");
}

TEST(Access, TwoKeysAtOnceTurnItOff)
{
    Filter f;

    f.Sticky(true);
    f.Tap(KEY_LEFT_CTRL);
    f.Take();

    // Shift held while A is pressed: StickyKeys goes off and lets the latched Ctrl go.
    f.Press(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"+2A", "LOW_HIGH"}));
    f.Press(A);
    EXPECT_FALSE(f.filter.settings.sticky);
    EXPECT_EQ(f.Take(), (Out{"-1D", "OFF", "+1E"}));

    f.Release(A);
    f.Release(KEY_LEFT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"-1E", "-2A"}));
}

TEST(Access, TurnedOffBySettingsLetsGo)
{
    Filter f;

    f.Sticky();
    f.Tap(KEY_LEFT_ALT);
    f.Tap(KEY_LEFT_CTRL);
    f.Tap(KEY_LEFT_CTRL);
    f.Take();

    access_settings s = f.filter.settings;

    s.sticky = false;
    access_set(&f.filter, &s);
    EXPECT_EQ(f.Take(), (Out{"-1D", "-38"}));
}

TEST(Access, ToggleKeysBeeps)
{
    Filter f;

    // Off, the lock keys are silent.
    f.Tap(KEY_CAPS_LOCK);
    EXPECT_EQ(f.Take(), (Out{"+3A", "-3A"}));

    f.filter.settings.toggle = true;
    f.Tap(KEY_CAPS_LOCK);
    EXPECT_EQ(f.Take(), (Out{"+3A", "LOW", "-3A"}));

    f.Tap(KEY_SCROLL_LOCK);
    EXPECT_EQ(f.Take(), (Out{"+46", "HIGH", "-46"}));

    // The keyboard's repeats of a lock key held change nothing, and beep for nothing.
    f.Press(KEY_NUM_LOCK);
    f.Press(KEY_NUM_LOCK);
    f.Release(KEY_NUM_LOCK);
    EXPECT_EQ(f.Take(), (Out{"+45", "HIGH", "+45", "-45"}));

    // Other keys are silent.
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E"}));
}

TEST(Access, NumLockHeldTurnsToggleKeysOnAndOff)
{
    Filter f;

    f.Press(KEY_NUM_LOCK);
    f.Wait(4999);
    EXPECT_FALSE(f.filter.settings.toggle);
    f.Wait(1);
    EXPECT_TRUE(f.filter.settings.toggle);
    EXPECT_EQ(f.Take(), (Out{"+45", "ON"}));

    // Once, however long it is held after, through the keyboard's repeats.
    f.Press(KEY_NUM_LOCK);
    f.Wait(6000);
    f.Release(KEY_NUM_LOCK);
    EXPECT_EQ(f.Take(), (Out{"+45", "-45"}));

    // Let go too soon, nothing; held again, it goes off, silently without its sound.
    f.Press(KEY_NUM_LOCK);
    f.Wait(3000);
    f.Release(KEY_NUM_LOCK);
    f.Wait(3000);
    EXPECT_TRUE(f.filter.settings.toggle);

    f.filter.settings.toggle_sound_on_off = false;
    f.Take();
    f.Press(KEY_NUM_LOCK);
    f.Wait(5000);
    EXPECT_FALSE(f.filter.settings.toggle);
    EXPECT_EQ(f.Take(), (Out{"+45", "HIGH"}));  // Num Lock's own beep, and no siren.
}

}  // namespace