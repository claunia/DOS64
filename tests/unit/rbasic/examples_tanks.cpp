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
 * @file examples_tanks.cpp
 * @brief TANKS.BAS, RBASIC's example program: it loads, every line parses, the checker takes it, and it runs a turn.
 *
 * The example comes with RBASIC (apps/rbasic/examples), so a change to the language's parts that stopped it from
 * loading or running would ship a broken example; these tests catch that. The game is played on DOS64 by a LEMU
 * scenario (tests/lemu/m26-tanks).
 */

#include <filesystem>
#include <fstream>
#include <sstream>

#include <gtest/gtest.h>

#include "interp_helpers.h"

namespace fs = std::filesystem;

namespace
{
std::string tanks_text()
{
    fs::path path = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "apps" / "rbasic" /
                    "examples" / "TANKS.BAS";
    std::ifstream      in(path, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

/** TANKS.BAS loaded and checked as it is, CALL ABSOLUTE and its mouse included, freed with the test. */
struct Tanks
{
    rbf_program  *prog = nullptr;
    rbir_program *ir   = nullptr;
    rbc_error     err{};
    bool          checked = false;

    Tanks() { load(tanks_text()); }

    bool load(const std::string &text)
    {
        prog = rbf_program_new();
        if(!text.empty() && rbf_program_load(prog, text.data(), text.size())) checked = rbc_check(prog, &ir, &err);
        return checked;
    }

    ~Tanks()
    {
        if(ir) rbir_program_free(ir);
        rbf_program_free(prog);
    }

    std::string where() const
    {
        if(checked) return "";
        return std::string(err.text ? err.text : "?") + " at " + listed_line(prog, err.proc, err.line);
    }
};
}  // namespace

TEST(ExamplesTanks, LoadsAndChecks)
{
    Tanks t;
    ASSERT_FALSE(tanks_text().empty());
    EXPECT_TRUE(t.checked) << t.where();
}

TEST(ExamplesTanks, NoLineHasASyntaxError)
{
    Tanks t;
    ASSERT_TRUE(t.checked) << t.where();
    for(uint32_t p = 0; p < t.prog->nprocs; p++)
        for(uint32_t l = 0; l < t.prog->procs[p]->nlines; l++)
            EXPECT_EQ(t.prog->procs[p]->lines[l]->error, RBF_MSG_NONE) << listed_line(t.prog, p, l);
}

/**
 * Types keys as a player does: one at a time, each when the game waits for one at a `k$ = INKEY$` (the game empties the
 * keyboard before each turn, so keys typed ahead would be lost).
 */
struct Player
{
    TestHost             *host = nullptr;
    std::deque<int>       keys;
    std::vector<uint32_t> waits;  ///< The statements that read a key

    Player(TestHost *h, const Tanks &t, std::deque<int> k) : host(h), keys(std::move(k))
    {
        for(uint32_t i = 0; i < t.ir->nstmts; i++)
            if(listed_line(t.prog, t.ir->stmts[i].proc, t.ir->stmts[i].line) == "k$ = INKEY$") waits.push_back(i);
    }

    static bool hook(void *ctx, uint32_t stmt)
    {
        auto *p = static_cast<Player *>(ctx);
        if(!p->keys.empty() && p->host->keys.empty() &&
           std::find(p->waits.begin(), p->waits.end(), stmt) != p->waits.end())
        {
            p->host->keys.push_back(p->keys.front());
            p->keys.pop_front();
        }
        return false;
    }
};

/**
 * A round against the computer: 2 on the title screen, Space fires the red tank's first shot, the computer answers and
 * wins the round, Space leaves its box, the computer fires first in the next round, then Esc and Y leave the match and
 * 3 quits. The test's clock moves a millisecond at each reading, so the flights and
 * pauses run on it; the mouse stays still, so the game is played from the keyboard.
 */
TEST(ExamplesTanks, PlaysATurnAgainstTheComputer)
{
    Tanks t;
    ASSERT_TRUE(t.checked) << t.where();
    TestHost     h;
    Player       player(&h, t, {'2', ' ', ' ', 27, 'Y', '3'});
    rbi_host     host = h.host();
    rbi_machine *m    = rbi_new(t.ir, &host, 0);
    ASSERT_EQ(player.waits.size(), 2u);
    rbi_set_hook(m, Player::hook, &player);
    rbi_status  st = rbi_run(m, 200000000);
    std::string at;
    if(st == RBI_ERROR || st == RBI_STEPS)
    {
        const rbir_stmt *s = &t.ir->stmts[rbi_stmt(m)];
        at                 = listed_line(t.prog, s->proc, s->line);
    }
    EXPECT_EQ(st, RBI_END) << (st == RBI_ERROR ? rbi_error_text(rbi_error(m)) : "steps") << " at " << at;
    EXPECT_TRUE(player.keys.empty());
    EXPECT_EQ(screen_text(m), "Thank you for playing TANKS.");
    // Three shots: the red tank's and the computer's two. Each shot's report starts with SOUND 110.
    int shots = 0;
    for(const auto &tone : h.tones)
        if(tone.first == RBSND_TONE_CLOCK / 110) shots++;
    EXPECT_EQ(shots, 3);
    rbi_free(m);
}

/**
 * Ctrl+Break and Continue, again and again: the same round, broken every so many statements wherever the game is (in
 * its waits for a key, in MouseCall's CALL ABSOLUTE, which the model of the PC breaks, in its flights and sounds), as
 * the IDE breaks it, and run on from where it stopped each time, as F5 does. The game ends as it does unbroken.
 */
TEST(ExamplesTanks, GoesOnAfterEachCtrlBreak)
{
    Tanks t;
    ASSERT_TRUE(t.checked) << t.where();

    struct Breaker
    {
        Player    player;
        TestHost *host;
        uint64_t  marks = 0, every = 0;

        static bool hook(void *ctx, uint32_t stmt)
        {
            auto *b = static_cast<Breaker *>(ctx);
            Player::hook(&b->player, stmt);
            // Ctrl+Break is pressed while a statement runs, and seen at the next mark, as the IDE's hook sees it
            if(b->host->breaking)
            {
                b->host->breaking = false;
                return true;
            }
            if(++b->marks % b->every == 0) b->host->breaking = true;
            return false;
        }
    };

    // Every so many statements, a few periods apart, so that the breaks fall in different places each time
    for(uint64_t every : {997u, 263u, 61u, 7u})
    {
        TestHost     h;
        Breaker      b{Player(&h, t, {'2', ' ', ' ', 27, 'Y', '3'}), &h, 0, every};
        rbi_host     host = h.host();
        rbi_machine *m    = rbi_new(t.ir, &host, 0);
        rbi_set_hook(m, Breaker::hook, &b);
        int        breaks = 0;
        rbi_status st;
        while((st = rbi_run(m, 200000000)) == RBI_BREAK) breaks++;
        EXPECT_EQ(st, RBI_END) << (st == RBI_ERROR ? rbi_error_text(rbi_error(m)) : "steps") << " every " << every;
        EXPECT_GT(breaks, 100);
        EXPECT_TRUE(b.player.keys.empty());
        EXPECT_EQ(screen_text(m), "Thank you for playing TANKS.") << "every " << every;
        rbi_free(m);
    }
}