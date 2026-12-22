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
 * @file interp_music_tests.cpp
 * @brief Background music in the interpreter goes on while the program waits and after END, as QBasic's timer
 *        interrupt plays it: measured on QBasic 1.1 with QEMU's speaker recorded.
 */

#include "interp_helpers.h"

#include <gtest/gtest.h>

/** The tones that sounded, divisors with 0 for a silence, and when, in seconds from @p start. */
static std::vector<std::pair<int, double>> played(const TestHost &h, double start)
{
    std::vector<std::pair<int, double>> r;
    for(size_t i = 0; i < h.tones.size(); i++) r.push_back({h.tones[i].first, h.tone_at[i] - start});
    return r;
}

/** SOUND 440, 36 : SLEEP 3 sounded 2.06 s on QBasic: the tone starts and ends while SLEEP waits. */
TEST(MachineMusic, PlaysWhileSleeping)
{
    TestHost h;
    h.tick       = 0.0001;
    double start = h.seconds;
    EXPECT_EQ(run_program("SOUND 440, 36: SLEEP 3: PRINT \"SLEPT\"\n", {}, &h), "SLEPT\n");
    auto t = played(h, start);
    ASSERT_GE(t.size(), 2u);
    EXPECT_EQ(t[0].first, rbsnd_hz_divisor(440));
    EXPECT_LT(t[0].second, 0.2);
    EXPECT_EQ(t[1].first, 0);
    EXPECT_NEAR(t[1].second, 36 / 18.2065, 0.1);
    ASSERT_EQ(h.sleeps.size() > 1, true);  // SLEEP waited in steps, the music advancing between them
}

/** Music in the background goes on after END: QBasic played its 8 half notes (8.2 s) while it waited for a key. */
TEST(MachineMusic, FinishesAfterEnd)
{
    TestHost h;
    EXPECT_EQ(run_program("PLAY \"MB T120 L2 CDEFGABC\"\nPRINT \"QUEUED\"\n", {}, &h), "QUEUED\n");
    int notes = 0;
    for(auto &t : h.tones)
        if(t.first) notes++;
    EXPECT_EQ(notes, 8);
}

/** SYSTEM leaves at once: the music stops. */
TEST(MachineMusic, StopsAtSystem)
{
    TestHost h;
    EXPECT_EQ(run_program("PLAY \"MB T120 L2 CDEFGABC\"\nSYSTEM\n", {}, &h), "");
    int notes = 0;
    for(auto &t : h.tones)
        if(t.first) notes++;
    EXPECT_LT(notes, 8);
}

/** INPUT lets the music go on while it waits for the line. */
TEST(MachineMusic, PlaysWhileInputWaits)
{
    TestHost h;
    h.tick     = 0.0001;
    bool typed = false;
    h.on_sleep = [&typed](TestHost &t)
    {
        if(!typed && t.seconds > 43201.5)
        {
            t.type("5");
            typed = true;
        }
    };
    double start = h.seconds;
    EXPECT_EQ(run_program("PLAY \"MB T120 L4 CDEF\"\nINPUT x\nPRINT x\n", {}, &h), "? 5\n 5\n");
    std::vector<double> notes;
    for(auto &t : played(h, start))
        if(t.first) notes.push_back(t.second);
    ASSERT_EQ(notes.size(), 4u);
    EXPECT_NEAR(notes[3], 1.5, 0.1);  // the fourth note came while INPUT waited, a second and a half in
}

/**
 * PLAY "MB" then PLAY(0) at once gives the three notes waiting on QBasic, however long the system works as the PLAY
 * reads the clock: DOS64 redraws its screen on the way back from the call that read it, which took 85 ms in QEMU after
 * SCREEN 1, SCREEN 0 and WIDTH 80 (DRAWPLAY), and the music's time starts after it.
 */
TEST(MachineMusic, SystemWorkAfterPlay)
{
    TestHost h;
    h.micro = true;
    h.work  = 0.085;
    EXPECT_EQ(run_program("SCREEN 1\nSCREEN 0\nWIDTH 80\nPLAY \"MB T255 L64 CDE\"\nPRINT PLAY(0)\n", {}, &h), " 3\n");
}

/**
 * TIMER moves in ticks of 55 ms: the tick that comes just after the PLAY is not 55 ms of music. With the system's clock
 * of microseconds, the music has the time that passed.
 */
TEST(MachineMusic, TimerTickAfterPlay)
{
    TestHost h;
    h.micro   = true;
    h.tick    = 0.002;
    // A tick of TIMER starts at noon: the PLAY reads the clock at 12:00:00.009, and the next look at 12:00:00.011
    // finds TIMER a tick later
    h.seconds = 43200.007;
    EXPECT_EQ(run_program("PLAY \"MB T255 L64 CDE\"\nPRINT PLAY(0)\n", {}, &h), " 3\n");
}

static bool break_after_play(void *ctx, uint32_t stmt)
{
    (void)ctx;
    return stmt == 1;
}

/** Number of notes that sounded. */
static int notes_sounded(const TestHost &h)
{
    int notes = 0;
    for(auto &t : h.tones)
        if(t.first) notes++;
    return notes;
}

/*
 * Ctrl+Break during a foreground PLAY does not cut it short: the program stops after it, and QBasic 1.1 played its
 * last note, which still waited in the queue then, while its editor showed the program stopped (7 of 7 half notes
 * heard, the break taken at the second and at the sixth). Background music is the program's to go on with.
 */
TEST(MachineMusic, ForegroundMusicPlaysOutAtABreak)
{
    for(bool background : {false, true})
    {
        TestHost     h;
        rbi_host     host = h.host();
        rbf_program *p    = rbf_program_new();
        std::string  text = std::string("PLAY \"") + (background ? "MB " : "") + "T60 L2 CDEFGAB\"\nPRINT \"after\"\n";
        rbf_program_load(p, text.data(), text.size());
        rbir_program *ir = nullptr;
        rbc_error     err;
        ASSERT_TRUE(rbc_check(p, &ir, &err));
        rbi_machine *m = rbi_new(ir, &host, 0);
        rbi_set_hook(m, break_after_play, nullptr);
        EXPECT_EQ(rbi_run(m, 0), RBI_BREAK);
        int before = notes_sounded(h);
        EXPECT_LT(before, 7);
        rbi_music_play_out(m);
        EXPECT_EQ(notes_sounded(h), background ? before : 7);
        rbi_free(m);
        rbir_program_free(ir);
        rbf_program_free(p);
    }
}