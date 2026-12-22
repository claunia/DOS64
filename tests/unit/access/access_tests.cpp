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
 *        off; ToggleKeys's beeps, and Num Lock held to turn it on and off; the Keyboard Response group's SlowKeys,
 *        BounceKeys and RepeatKeys, and the right Shift held to turn it on and off; MouseKeys's pointer and buttons;
 *        what ShowSounds shows for each sound; TimeOut.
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
                static const char *const names[] = {"ON",      "OFF",      "LOW_HIGH",  "HIGH",  "LOW", "CLICK",
                                                    "WARNING", "ON_TWICE", "ON_THRICE", "SHORT", "LONG"};

                static_cast<Filter *>(context)->out.push_back(names[s]);
            },
            [](void *context, uint8_t key) { return static_cast<Filter *>(context)->locks[key]; },
            [](void *context, int32_t dx, int32_t dy, uint8_t buttons)
            {
                char text[32];

                snprintf(text, sizeof(text), "M %d %d %u", dx, dy, buttons);
                static_cast<Filter *>(context)->out.push_back(text);
            },
            this);
    }

    void Sticky(bool two_keys_off = false)
    {
        access_settings s = filter.settings;

        s.sticky              = true;
        s.sticky_two_keys_off = two_keys_off;
        access_set(&filter, &s);
    }

    void Press(uint8_t key) { access_event(&filter, {key, false}, now); }

    /** The Keyboard Response group on, with these settings. */
    void Group(uint32_t rate, uint32_t delay, uint32_t slow, uint32_t bounce)
    {
        filter.settings.response     = true;
        filter.settings.repeat_rate  = rate;
        filter.settings.repeat_delay = delay;
        filter.settings.slow         = slow;
        filter.settings.bounce       = bounce;
    }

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
    EXPECT_FALSE(s.response);
    EXPECT_TRUE(s.response_sound);
    EXPECT_EQ(s.repeat_rate, 1000u);
    EXPECT_EQ(s.repeat_delay, 1000u);
    EXPECT_EQ(s.slow, 1000u);
    EXPECT_TRUE(s.slow_click);
    EXPECT_EQ(s.bounce, 0u);
    EXPECT_FALSE(s.mouse);
    EXPECT_TRUE(s.mouse_sound);
    EXPECT_EQ(s.mouse_speed, 80u);
    EXPECT_EQ(s.mouse_ramp, 1000u);
    EXPECT_FALSE(s.show_note);
    EXPECT_FALSE(s.show_flash);
    EXPECT_FALSE(s.serial);
    EXPECT_EQ(s.serial_port, 1);
    EXPECT_EQ(s.serial_baud, 300u);
    EXPECT_FALSE(s.timeout);
    EXPECT_EQ(s.timeout_minutes, 10u);
    EXPECT_TRUE(s.timeout_sound);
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

TEST(Access, SlowKeys)
{
    Filter f;

    f.Group(0, 1000, 1000, 0);

    // Held long enough, the key is taken, with a click when pressed and another when taken.
    f.Press(A);
    f.Wait(999);
    EXPECT_EQ(f.Take(), (Out{"CLICK"}));
    f.Wait(1);
    EXPECT_EQ(f.Take(), (Out{"CLICK", "+1E"}));
    f.Release(A);
    EXPECT_EQ(f.Take(), (Out{"-1E"}));

    // Bumped, it is not.
    f.filter.settings.slow_click = false;
    f.Press(A);
    f.Wait(500);
    f.Release(A);
    f.Wait(1000);
    EXPECT_EQ(f.Take(), Out{});

    // The keyboard's repeats while it waits change nothing.
    f.Press(A);
    f.Wait(300);
    f.Press(A);
    f.Wait(700);
    EXPECT_EQ(f.Take(), (Out{"+1E"}));
}

TEST(Access, BounceKeys)
{
    Filter f;

    f.Group(0, 1000, 0, 1000);
    f.Tap(A);
    f.Wait(500);
    f.Tap(A);  // Too soon: left out, with its release.
    f.Wait(1000);
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E", "+1E", "-1E"}));

    // Other keys are not held back.
    f.Wait(1000);
    f.Tap(A);
    f.Tap(0x30);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E", "+30", "-30"}));

    // SlowKeys on leaves BounceKeys out.
    f.Group(0, 1000, 300, 1000);
    f.filter.settings.slow_click = false;
    f.Press(A);
    f.Wait(300);
    f.Release(A);
    f.Press(A);
    f.Wait(300);
    f.Release(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E", "+1E", "-1E"}));
}

TEST(Access, RepeatKeys)
{
    Filter f;

    f.Group(500, 1000, 0, 0);
    f.Press(A);
    f.Wait(400);
    f.Press(A);  // The keyboard's own repeat is left out.
    f.Wait(599);
    EXPECT_EQ(f.Take(), (Out{"+1E"}));
    f.Wait(1);
    EXPECT_EQ(f.Take(), (Out{"+1E"}));
    f.Wait(500);
    EXPECT_EQ(f.Take(), (Out{"+1E"}));
    f.Release(A);
    f.Wait(2000);
    EXPECT_EQ(f.Take(), (Out{"-1E"}));

    // Modifiers do not repeat; with the rate off, nothing does.
    f.Press(KEY_LEFT_CTRL);
    f.Wait(3000);
    f.Release(KEY_LEFT_CTRL);
    f.filter.settings.repeat_rate = 0;
    f.Press(A);
    f.Press(A);
    f.Wait(3000);
    f.Release(A);
    EXPECT_EQ(f.Take(), (Out{"+1D", "-1D", "+1E", "-1E"}));
}

TEST(Access, RightShiftHeld)
{
    Filter f;

    f.Press(KEY_RIGHT_SHIFT);
    f.Wait(3999);
    EXPECT_EQ(f.Take(), (Out{"+36"}));
    f.Wait(1);
    EXPECT_EQ(f.Take(), (Out{"WARNING"}));
    f.Wait(4000);
    EXPECT_TRUE(f.filter.settings.response);
    EXPECT_EQ(f.Take(), (Out{"ON"}));
    EXPECT_EQ(f.filter.settings.slow, 1000u);

    f.Wait(4000);
    EXPECT_EQ(f.Take(), (Out{"ON_TWICE"}));
    EXPECT_EQ(f.filter.settings.repeat_rate, 0u);
    EXPECT_EQ(f.filter.settings.slow, 0u);
    EXPECT_EQ(f.filter.settings.bounce, 1000u);

    f.Wait(4000);
    EXPECT_EQ(f.Take(), (Out{"ON_THRICE"}));
    EXPECT_EQ(f.filter.settings.slow, 2000u);
    EXPECT_EQ(f.filter.settings.bounce, 0u);

    f.Wait(10000);
    f.Release(KEY_RIGHT_SHIFT);
    EXPECT_EQ(f.Take(), (Out{"-36"}));

    // Held 8 seconds again, the group goes off, and stays off however long it is held. SlowKeys, at 2 seconds now,
    // takes the right Shift itself after 2 seconds.
    f.Press(KEY_RIGHT_SHIFT);
    f.Wait(20000);
    EXPECT_FALSE(f.filter.settings.response);
    EXPECT_EQ(f.Take(), (Out{"CLICK", "CLICK", "+36", "WARNING", "OFF"}));
}

/** Left Alt, left Shift and Num Lock, held together. */
void MouseKeysSwitch(Filter &f)
{
    f.Press(KEY_LEFT_ALT);
    f.Press(KEY_LEFT_SHIFT);
    f.Tap(KEY_NUM_LOCK);
    f.Release(KEY_LEFT_SHIFT);
    f.Release(KEY_LEFT_ALT);
}

TEST(Access, MouseKeysOnAndOff)
{
    Filter f;

    MouseKeysSwitch(f);
    EXPECT_TRUE(f.filter.settings.mouse);
    EXPECT_EQ(f.Take(), (Out{"+38", "+2A", "M 0 0 0", "ON", "-2A", "-38"}));  // Num Lock is not passed on.

    MouseKeysSwitch(f);
    EXPECT_FALSE(f.filter.settings.mouse);
    EXPECT_EQ(f.Take(), (Out{"+38", "+2A", "OFF", "-45", "-2A", "-38"}));

    // With StickyKeys, one after the other: the latched modifiers are let go.
    f.Sticky();
    f.Tap(KEY_LEFT_ALT);
    f.Tap(KEY_LEFT_SHIFT);
    f.Take();
    f.Tap(KEY_NUM_LOCK);
    EXPECT_TRUE(f.filter.settings.mouse);
    EXPECT_EQ(f.Take(), (Out{"M 0 0 0", "ON", "-2A", "-38"}));
}

TEST(Access, MouseKeysMoves)
{
    Filter f;

    MouseKeysSwitch(f);
    f.Take();

    // A tap moves a pixel.
    f.Tap(KEY_KEYPAD_6);
    EXPECT_EQ(f.Take(), (Out{"M 1 0 0"}));

    // Held, it speeds up to 80 pixels a second in a second: 40 pixels in the first second, 80 in the next.
    f.Press(KEY_KEYPAD_1);
    f.Wait(1000);
    f.Release(KEY_KEYPAD_1);

    int32_t x = 0, y = 0;

    for(const std::string &event : f.Take())
    {
        int      dx, dy;
        unsigned b;

        ASSERT_EQ(sscanf(event.c_str(), "M %d %d %u", &dx, &dy, &b), 3) << event;
        x += dx;
        y += dy;
    }

    EXPECT_EQ(x, -41);
    EXPECT_EQ(y, 41);

    f.Press(KEY_KEYPAD_8);
    f.Wait(2000);
    f.Release(KEY_KEYPAD_8);
    y = 0;

    for(const std::string &event : f.Take())
    {
        int      dx, dy;
        unsigned b;

        sscanf(event.c_str(), "M %d %d %u", &dx, &dy, &b);
        y += dy;
    }

    EXPECT_EQ(y, -121);

    // The keyboard's repeats of a key held add nothing.
    f.Press(KEY_KEYPAD_4);
    f.Press(KEY_KEYPAD_4);
    f.Release(KEY_KEYPAD_4);
    EXPECT_EQ(f.Take(), (Out{"M -1 0 0"}));
}

TEST(Access, MouseKeysButtons)
{
    Filter f;

    MouseKeysSwitch(f);
    f.Take();

    // 5 holds the left button while it is held.
    f.Press(KEY_KEYPAD_5);
    f.Release(KEY_KEYPAD_5);
    EXPECT_EQ(f.Take(), (Out{"M 0 0 1", "M 0 0 0"}));

    // - makes it the right; * both.
    f.Tap(KEY_KEYPAD_MINUS);
    f.Tap(KEY_KEYPAD_5);
    f.Tap(0x37);
    f.Tap(KEY_KEYPAD_5);
    EXPECT_EQ(f.Take(), (Out{"M 0 0 2", "M 0 0 0", "M 0 0 3", "M 0 0 0"}));

    // 0 holds it down, while the pointer moves; the period lets it go.
    f.Tap(KEY_KEYPAD_SLASH);
    f.Tap(KEY_KEYPAD_0);
    f.Tap(KEY_KEYPAD_2);
    f.Tap(KEY_KEYPAD_PERIOD);
    EXPECT_EQ(f.Take(), (Out{"M 0 0 1", "M 0 1 1", "M 0 0 0"}));

    // + clicks twice.
    f.Tap(KEY_KEYPAD_PLUS);
    f.Wait(500);
    EXPECT_EQ(f.Take(), (Out{"M 0 0 1", "M 0 0 0", "M 0 0 1", "M 0 0 0"}));
}

TEST(Access, MouseKeysNumLockGivesThePadBack)
{
    Filter f;

    MouseKeysSwitch(f);
    f.Take();

    // Num Lock gives the keypad back, without changing its lock, and takes it again.
    f.Tap(KEY_NUM_LOCK);
    f.Tap(KEY_KEYPAD_6);
    EXPECT_EQ(f.Take(), (Out{"+4D", "-4D"}));
    EXPECT_FALSE(f.locks[KEY_NUM_LOCK]);

    f.Tap(KEY_NUM_LOCK);
    f.Tap(KEY_KEYPAD_6);
    EXPECT_EQ(f.Take(), (Out{"M 1 0 0"}));

    // Keys that are not the keypad's go on.
    f.Tap(A);
    EXPECT_EQ(f.Take(), (Out{"+1E", "-1E"}));

    // Turned off, a button 0 held is let go.
    f.Tap(KEY_KEYPAD_0);
    f.Take();
    MouseKeysSwitch(f);
    EXPECT_EQ(f.Take(), (Out{"+38", "+2A", "M 0 0 0", "OFF", "-45", "-2A", "-38"}));
}

TEST(Access, ShowSoundsSymbols)
{
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_ON), ACCESS_SHOWN_UP);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_ON_THRICE), ACCESS_SHOWN_UP);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_OFF), ACCESS_SHOWN_DOWN);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_HIGH), ACCESS_SHOWN_HIGH);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_LOW_HIGH), ACCESS_SHOWN_HIGH);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_LOW), ACCESS_SHOWN_LOW);
    EXPECT_EQ(access_sound_shown(ACCESS_SOUND_CLICK), ACCESS_SHOWN_NONE);

    // The note, then an arrow up or down, a solid dot or a hollow one, or nothing.
    const uint8_t expected[][2] = {
        { ' ',  ' '},
        {0x0E, 0x18},
        {0x0E, 0x19},
        {0x0E, 0x07},
        {0x0E, 0x09},
        {0x0E,  ' '}
    };

    for(int shown = ACCESS_SHOWN_NONE; shown <= ACCESS_SHOWN_OTHER; shown++)
    {
        uint8_t glyphs[2];

        access_shown_glyphs((access_shown)shown, glyphs);
        EXPECT_EQ(glyphs[0], expected[shown][0]) << shown;
        EXPECT_EQ(glyphs[1], expected[shown][1]) << shown;
    }
}

TEST(Access, TimeOut)
{
    Filter f;

    // StickyKeys on, and TimeOut at 5 minutes, which counts from when it is turned on.
    f.now = 1000000;
    f.Sticky();
    f.Tap(KEY_LEFT_CTRL);
    f.Take();

    access_settings s = f.filter.settings;

    s.timeout         = true;
    s.timeout_minutes = 5;
    access_set(&f.filter, &s);

    // A key at 4 minutes puts it off; so does a mouse at 8.
    f.Wait(4 * 60000);
    f.Tap(A);
    f.Wait(4 * 60000);
    access_activity(&f.filter, f.now);
    f.Wait(5 * 60000 - 1);
    EXPECT_TRUE(f.filter.settings.sticky);
    f.Take();

    // Five minutes with neither: the aids go off, the modifier latched let go, with the siren.
    f.Tap(KEY_LEFT_SHIFT);
    f.Take();
    f.Wait(5 * 60000);
    EXPECT_FALSE(f.filter.settings.sticky);
    EXPECT_EQ(f.Take(), (Out{"-2A", "OFF"}));

    // With nothing on, it stays quiet.
    f.Wait(20 * 60000);
    EXPECT_EQ(f.Take(), Out{});

    // MouseKeys, ToggleKeys and the group go off too, silently without its sound; TimeOut itself stays.
    f.filter.settings.mouse         = true;
    f.filter.settings.toggle        = true;
    f.filter.settings.response      = true;
    f.filter.settings.timeout_sound = false;
    f.Wait(5 * 60000);
    EXPECT_FALSE(f.filter.settings.mouse);
    EXPECT_FALSE(f.filter.settings.toggle);
    EXPECT_FALSE(f.filter.settings.response);
    EXPECT_TRUE(f.filter.settings.timeout);
    EXPECT_EQ(f.Take(), Out{});
}

}  // namespace