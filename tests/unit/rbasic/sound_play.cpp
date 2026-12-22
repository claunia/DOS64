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
 * @file sound_play.cpp
 * @brief Tests of RBASIC's sound: PLAY's language, SOUND and BEEP, the stream of tones and silences they make, and the
 *        queue, against what QBasic 1.1 did.
 *
 * QBasic's errors were read under ON ERROR, its divisors from its writes to the timer, its timing with TIMER around
 * PLAY and from the sound QEMU's speaker made.
 */

#include <gtest/gtest.h>

#include <string>
#include <vector>

extern "C"
{
#include "common/errors.h"
#include "sound/sound.h"
}

namespace
{
/** A sound output that records each change with the music clock's tick it came at. */
struct Recorder
{
    uint32_t                              now = 0;
    std::vector<std::pair<uint32_t, int>> events;  ///< (tick, divisor or 0 for silence)
    rbsnd_output                          out{};

    Recorder()
    {
        out.ctx  = this;
        out.tone = [](void *c, uint16_t d)
        { static_cast<Recorder *>(c)->events.push_back({static_cast<Recorder *>(c)->now, d}); };
        out.silence = [](void *c)
        { static_cast<Recorder *>(c)->events.push_back({static_cast<Recorder *>(c)->now, 0}); };
        out.wait = [](void *c) -> uint32_t
        {
            static_cast<Recorder *>(c)->now++;
            return 1;
        };
    }
};

class RbasicSound : public ::testing::Test
{
protected:
    Recorder    rec;
    rbsnd_state s;

    void SetUp() override { rbsnd_init(&s, &rec.out); }

    int play(const std::string &text, const rbsnd_vars *vars = nullptr)
    { return rbsnd_play(&s, (const uint8_t *)text.data(), text.size(), vars); }

    /** Lets the queue play out, the clock going on. */
    void drain()
    {
        while(s.playing || s.count)
        {
            rec.now++;
            rbsnd_advance(&s, 1);
        }
    }

    /** The recorded stream as "tick:divisor" items. */
    std::string stream()
    {
        std::string out;
        for(auto &e : rec.events) out += std::to_string(e.first) + ":" + std::to_string(e.second) + " ";
        return out;
    }
};

TEST_F(RbasicSound, ErrorsAsQBasicGivesThem)
{
    struct
    {
        const char *text;
        int         err;
    } cases[] = {
        {       "T31", 5},
        {       "T32", 0},
        {      "T255", 0},
        {      "T256", 5},
        {        "L0", 5},
        {        "L1", 0},
        {       "L64", 0},
        {       "L65", 5},
        {        "O0", 0},
        {        "O6", 0},
        {        "O7", 5},
        {        "N0", 0},
        {       "N84", 0},
        {       "N85", 5},
        {         "Z", 5},
        {        "MX", 5},
        {         "X", 5},
        {       "C#-", 5},
        {        "P0", 0},
        {        "P1", 0},
        {       "P64", 0},
        {       "P65", 5},
        {        "C0", 0},
        {        "C1", 0},
        {       "C64", 0},
        {       "C65", 5},
        {      "MBMF", 0},
        {          "", 0},
        {     "  C  ", 0},
        {         "c", 0},
        {">>>>>>>>>>", 0},
        {"<<<<<<<<<<", 0},
        {       "C;D", 0},
        {       "C D", 0},
        {       "C,D", 5},
        {        "C#", 0},
        {        "C+", 0},
        {        "C-", 5},
        {        "B#", 5},
        {      "O0C-", 5},
        {      "O6B+", 5},
        {       "C..", 0},
        {      "C...", 0},
        {       "P4.", 0},
        {       "N1.", 0},
        {      "N1L4", 0},
        {         "T", 5},
        {         "L", 5},
        {         "O", 5},
        {         "N", 5},
        {         "P", 5},
        {"MNMLMSMFMB", 0},
        {         "Q", 5},
        {     "T 120", 0},
        {       "L 4", 0},
        {       "O 3", 0},
        {       "N 4", 0},
        {       "O+3", 0},
        {    "T120.5", 5},
        {      "C4.5", 5},
        {        "TA", 5},
        {     "L4C8.", 0},
        {        "ML", 0},
        {         "M", 5},
        {       "MLX", 5},
        {      "O6>C", 0},
        {      "O0<C", 0},
        {         "H", 5},
        {      "O3D-", 0},
        {      "O3E-", 0},
        {      "O3E#", 5},
        {      "O3E+", 5},
        {      "O3F-", 5},
        {      "O3F#", 0},
        {      "O3G-", 0},
        {      "O3A-", 0},
        {      "O3B-", 0},
        {      "O3B+", 5},
        {      "O3C+", 0},
    };

    for(auto &c : cases)
    {
        SCOPED_TRACE(c.text);
        rbsnd_stop(&s);
        s.background = true;
        s.tempo      = 255;
        s.length     = 64;
        s.octave     = 4;
        EXPECT_EQ(play(c.text), c.err);
    }
}

TEST_F(RbasicSound, NotesDivisorsAsQBasicProgramsThem)
{
    /* What QBasic wrote to the timer for N1 to N84, octave 0's C to octave 6's B. */
    EXPECT_EQ(rbsnd_note_divisor(1), 18356);
    EXPECT_EQ(rbsnd_note_divisor(34), 2711);
    EXPECT_EQ(rbsnd_note_divisor(49), 1139);
    EXPECT_EQ(rbsnd_note_divisor(84), 150);
    EXPECT_EQ(rbsnd_hz_divisor(37), 32248);
    EXPECT_EQ(rbsnd_hz_divisor(100), 11931);
    EXPECT_EQ(rbsnd_hz_divisor(1000), 1193);
    EXPECT_EQ(rbsnd_hz_divisor(20000), 59);
    EXPECT_EQ(rbsnd_hz_divisor(32766), 36);
    EXPECT_EQ(rbsnd_hz_divisor(32767), 36);
    EXPECT_EQ(rbsnd_hz_divisor(440), 2711);
    /* Notes by name and octave, with > and < stopping at the ends. */
    s.background = true;

    struct
    {
        const char *text;
        int         divisor;
    } notes[] = {
        { "O0C", 18356},
        {"O0<C", 18356},
        { "O6B",   150},
        {"O6>C",   285},
        {"O3C#",  2153},
        {"O3D-",  2153},
        {"O3D#",  1918},
        {"O3E-",  1918},
        {"O3F#",  1612},
        {"O3G-",  1612},
        {"O3A-",  1435},
        {"O3B-",  1280},
        {"O3C+",  2153},
        { "O3A",  1355},
        { "O2A",  2711},
        { "O4A",   677},
        {"O3>A",   677},
        {"O3<A",  2711}
    };

    for(auto &n : notes)
    {
        SCOPED_TRACE(n.text);
        rbsnd_stop(&s);
        rec.events.clear();
        ASSERT_EQ(play(n.text), RB_OK);
        rbsnd_advance(&s, 1);
        ASSERT_FALSE(rec.events.empty());
        EXPECT_EQ(rec.events[0].second, n.divisor);
    }
}

TEST_F(RbasicSound, DurationsInTicksOfTheMusicClock)
{
    /* A whole note at T120 is 1200 ticks, as QBasic counts them; MN plays 7/8 of it, MS 3/4, ML all. */
    s.background = true;
    ASSERT_EQ(play("MLT120L1C"), RB_OK);
    drain();
    EXPECT_EQ(stream(), "1:1139 1201:0 ");
    rec.events.clear();
    rec.now = 0;
    ASSERT_EQ(play("MNT120L4CP4MSC"), RB_OK);
    drain();
    EXPECT_EQ(stream(), "1:1139 263:0 301:0 601:1139 826:0 901:0 ");
}

TEST_F(RbasicSound, NoteLengthsTemposAndDots)
{
    struct
    {
        int      tempo, length, dots;
        uint32_t ticks;
    } cases[] = {
        {120,  1, 0, 1200},
        {120,  2, 0,  600},
        {120,  4, 0,  300},
        {120,  8, 0,  150},
        {120, 16, 0,   75},
        {120, 64, 0,   18},
        {120, 32, 0,   37},
        {120,  7, 0,  171},
        { 32,  4, 0, 1125},
        {255,  4, 0,  141},
        {200,  4, 0,  180},
        {100,  4, 0,  360},
        {121,  4, 0,  297},
        {120,  4, 1,  450},
        {120,  4, 3,  562},
        {255,  1, 0,  564},
    };

    for(auto &c : cases)
    {
        SCOPED_TRACE(std::to_string(c.tempo) + " " + std::to_string(c.length) + " " + std::to_string(c.dots));
        rbsnd_stop(&s);
        rec.events.clear();
        rec.now          = 0;
        s.background     = true;
        std::string text = "ML T" + std::to_string(c.tempo) + " L" + std::to_string(c.length) + " C" +
                           std::string((size_t)c.dots, '.');
        ASSERT_EQ(play(text), RB_OK);
        drain();
        ASSERT_EQ(rec.events.size(), 2u);
        EXPECT_EQ(rec.events[1].first - rec.events[0].first, c.ticks);
    }
}

TEST_F(RbasicSound, SoundAndItsLimits)
{
    EXPECT_EQ(rbsnd_sound(&s, 36, 1), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_sound(&s, 37, 0), RB_OK);
    EXPECT_EQ(rbsnd_sound(&s, 32767, 0), RB_OK);
    EXPECT_EQ(rbsnd_sound(&s, 37, 65536), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_sound(&s, 37, -1), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_sound(&s, 0, 0), RB_OK);
    EXPECT_EQ(rbsnd_sound(&s, -1, 0), RB_OK);
    s.background = true;
    EXPECT_EQ(rbsnd_sound(&s, 100, 65535.5), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_sound(&s, 37, 65535.4), RB_OK);
    rbsnd_advance(&s, 1);
    rb_integer n;
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 0);
    EXPECT_TRUE(s.playing);
    /* A duration of 0 stops what plays. */
    EXPECT_EQ(rbsnd_sound(&s, 100, 0), RB_OK);
    EXPECT_FALSE(s.playing);
    rec.events.clear();
    rec.now = 0;
    /* SOUND's ticks of TIMER are 600 / 18.2 ticks of the music clock each. */
    EXPECT_EQ(rbsnd_sound(&s, 1000, 36.4), RB_OK);
    drain();
    std::vector<std::pair<uint32_t, int>> expect = {
        {   1, 1193},
        {1201,    0}
    };
    EXPECT_EQ(rec.events, expect);
}

TEST_F(RbasicSound, TheQueueHolds38Entries)
{
    /* In the background PLAY waits only while the queue is full: 38 notes or pauses wait in it, or 19 notes in MN,
     * whose ending silences take room too. */
    s.background = true;
    ASSERT_EQ(play("MLT255L1" + std::string(40, 'C')), RB_OK);
    rb_integer n;
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 38);
    rbsnd_stop(&s);
    ASSERT_EQ(play("MNT255L1" + std::string(40, 'C')), RB_OK);
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 19);
    rbsnd_stop(&s);
    std::string pauses;
    for(int i = 0; i < 40; i++) pauses += "P1";
    ASSERT_EQ(play("MLT255L1" + pauses), RB_OK);
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 38);
    rbsnd_stop(&s);
    for(int i = 0; i < 60; i++) rbsnd_sound(&s, 1000, .5);
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 38);
}

TEST_F(RbasicSound, PlayCountsWhatWaits)
{
    /* Measured with T64 L1: the count falls as each note or pause starts, the first at the clock's next tick. */
    s.background = true;
    ASSERT_EQ(play("MLT64L1CCC"), RB_OK);
    rb_integer n;
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 3);
    rbsnd_advance(&s, 1);
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 2);
    rbsnd_advance(&s, 2250);
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 1);
    drain();
    rbsnd_notes(&s, 0, &n);
    EXPECT_EQ(n, 0);
}

TEST_F(RbasicSound, ForegroundReturnsWhenTheLastNoteIsNext)
{
    /* Measured on QBasic with T64 L1 (2250 ticks a note): the tick PLAY returned at, for each style. */
    struct
    {
        const char *text;
        uint32_t    at;
    } cases[] = {
        {   "MNC",    0},
        {  "MNCC", 1969},
        { "MNCCC", 4219},
        { "MNCP1", 1969},
        { "MNP1C", 2251},
        {  "MNP1",    0},
        {"MNCP1C", 4501},
        {  "MSCC", 1688},
        { "MSCCC", 3938},
        { "MSCP1", 1688},
        {  "MLCC", 2251},
        { "MLCCC", 4501},
        { "MLCP1", 2251},
        { "MLP1C", 2251},
        {  "MLP1",    0},
        {"MLCP1C", 4501},
    };

    for(auto &c : cases)
    {
        SCOPED_TRACE(c.text);
        rbsnd_init(&s, &rec.out);
        rec.now = 0;
        ASSERT_EQ(play(std::string("T64L1") + c.text), RB_OK);
        EXPECT_EQ(rec.now, c.at);
    }
}

TEST_F(RbasicSound, ForegroundSoundWaitsForTheOneBefore)
{
    /* Measured with SOUND 1000, 40 (1319 ticks): one or two return at once, a third once the first is over, and PLAY
     * after a SOUND once the SOUND is. */
    struct
    {
        int      sounds;
        bool     play_after;
        uint32_t at;
    } cases[] = {
        {1, false,    0},
        {2, false,    1},
        {3, false, 1320},
        {1,  true, 1320}
    };

    for(auto &c : cases)
    {
        rbsnd_init(&s, &rec.out);
        rec.now = 0;
        for(int i = 0; i < c.sounds; i++) ASSERT_EQ(rbsnd_sound(&s, 1000, 40), RB_OK);
        if(c.play_after) ASSERT_EQ(play("MLT64L1C"), RB_OK);
        EXPECT_EQ(rec.now, c.at);
    }
}

TEST_F(RbasicSound, OnPlayComesAsTheCountFalls)
{
    EXPECT_EQ(rbsnd_on_play(&s, 0), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_on_play(&s, 33), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(rbsnd_on_play(&s, 32), RB_OK);
    EXPECT_EQ(rbsnd_on_play(&s, 3), RB_OK);
    s.background = true;
    ASSERT_EQ(play("MNT255L2CCCCCCCCCC"), RB_OK);
    std::vector<int> at;
    while(s.playing || s.count)
    {
        rec.now++;
        rbsnd_advance(&s, 1);
        if(rbsnd_take_event(&s))
        {
            rb_integer n;
            rbsnd_notes(&s, 0, &n);
            at.push_back(n);
        }
    }
    /* Once, as the count went from 3 to 2. */
    EXPECT_EQ(at, std::vector<int>{2});
}

/** VARPTR$ as the interpreter would make it: a type byte, then an index into the test's variables. */
struct Vars
{
    std::vector<rbsnd_value> values;
    rbsnd_vars               v{};

    Vars()
    {
        v.ctx     = this;
        v.resolve = [](void *ctx, const uint8_t ref[3], rbsnd_value *out)
        {
            auto  *self = static_cast<Vars *>(ctx);
            size_t i    = ref[1] | ref[2] << 8;
            if(i >= self->values.size()) return (int)RB_ERR_ILLEGAL_FUNCTION_CALL;
            *out = self->values[i];
            return (int)RB_OK;
        };
    }

    std::string ref(const rbsnd_value &value)
    {
        values.push_back(value);
        size_t i = values.size() - 1;
        return std::string{(char)(value.is_string ? 3 : 2), (char)(i & 0xFF), (char)(i >> 8)};
    }
};

TEST_F(RbasicSound, VarptrInPlay)
{
    Vars        vars;
    std::string cde = "CDE";
    std::string a   = vars.ref({true, (const uint8_t *)cde.data(), cde.size(), 0});
    std::string t   = vars.ref({false, nullptr, 0, 200});
    std::string low = vars.ref({false, nullptr, 0, 20});
    std::string l   = vars.ref({false, nullptr, 0, 64.7});
    std::string x   = "X" + a;
    std::string b   = vars.ref({true, (const uint8_t *)x.data(), x.size(), 0});
    s.background    = true;
    EXPECT_EQ(play("T255L64X" + a, &vars.v), RB_OK);
    EXPECT_EQ(play("T=" + t + "L64C", &vars.v), RB_OK);
    EXPECT_EQ(s.tempo, 200);
    EXPECT_EQ(play("T=" + low + "L64C", &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(play("T255L=" + l + "C", &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(play("X" + t, &vars.v), RB_ERR_TYPE_MISMATCH);
    EXPECT_EQ(play("T=" + a, &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(play("T=10;", &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(play("T255L64N=" + t, &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
    EXPECT_EQ(play("T255L64N=" + low, &vars.v), RB_OK);
    EXPECT_EQ(play("T255L64X" + b, &vars.v), RB_OK);
    EXPECT_EQ(play("T255L64C" + t, &vars.v), RB_ERR_ILLEGAL_FUNCTION_CALL);
}

TEST_F(RbasicSound, BeepIs800HertzForAQuarterSecond)
{
    EXPECT_EQ(rbsnd_beep(&s), RB_OK);
    std::vector<std::pair<uint32_t, int>> expect = {
        {  1, 1491},
        {151,    0}
    };
    EXPECT_EQ(rec.events, expect);
}
}  // namespace