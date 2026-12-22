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
 * @file interp_helpers.h
 * @brief What the checker's and the interpreter's tests share: a host of the machine in memory, and a program run on
 *        it.
 *
 * The host types what the test queues (INPUT's lines, each followed by Enter), has a clock that moves on a thousandth
 * of a second each time it is read, or by the time a SLEEP or the music waits, records the tones the music plays, and
 * gives the files a drive C: on a temporary directory (io_host.h), and has a mouse of two buttons and the keyboard's
 * shift flags for the model of the PC. What a program printed is read back from the
 * console's text page, as QBasic's screen was read when the expected outputs were measured.
 */

#ifndef RBASIC_TESTS_INTERP_HELPERS_H
#define RBASIC_TESTS_INTERP_HELPERS_H

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "io_host.h"

extern "C"
{
#include "check/check.h"
#include "common/errors.h"
#include "front/program.h"
#include "interp/interp.h"
}

/** The machine's host in memory: keyboard, clock, sound and files. */
struct TestHost
{
    std::deque<int>                  keys;             ///< Keys typed: characters, or RBS_KEY_EXT + scan code
    double                           seconds = 43200;  ///< The clock: seconds since midnight
    double                           tick    = 0.001;  ///< How far each reading moves it
    std::vector<std::pair<int, int>> tones;            ///< The music: divisors (0 for a silence), and ticks waited
    std::vector<double>              tone_at;          ///< When each of tones started, by the clock
    std::vector<long>                sleeps;           ///< SLEEP's waits, in milliseconds
    int                              beeps = 0;
    std::unique_ptr<rbio_test::Host> files = std::make_unique<rbio_test::Host>();
    std::vector<std::pair<int, int>> device_events;  ///< ON STRIG's and ON PEN's events to report: device, n
    rbsnd_output                     sound{};
    unsigned                         shift_flags = 0;           ///< The keyboard's flags at 0417h, which programs set
    int                              mouse_x = 0, mouse_y = 0;  ///< A mouse of two buttons, in the screen's units
    std::function<void(TestHost &)>  on_sleep;  ///< What happens while the program sleeps: keys typed, bytes come
    std::vector<rbf_program *>       sources;   ///< The programs CHAIN and RUN file$ loaded, as typed
    std::vector<rbir_program *>      loaded;    ///< And as checked
    bool                             micro    = false;  ///< A clock of microseconds, as DOS64's, which reading leaves
    double                           work     = 0;  ///< Seconds the system works on the way back from the next reading
    bool                             breaking = false;  ///< Ctrl+Break pressed, which the model of the PC sees

    TestHost()                            = default;
    TestHost(const TestHost &)            = delete;
    TestHost &operator=(const TestHost &) = delete;

    ~TestHost()
    {
        for(auto *ir : loaded) rbir_program_free(ir);
        for(auto *p : sources) rbf_program_free(p);
    }

    /** CHAIN and RUN file$: the program from the files' disk, ".BAS" added to a name without an extension. */
    static int load(void *ctx, const char *name, const rbir_program **out)
    {
        auto       *h    = static_cast<TestHost *>(ctx);
        std::string file = name;
        size_t      base = file.find_last_of("\\:");
        if(file.find('.', base == std::string::npos ? 0 : base) == std::string::npos) file += ".BAS";
        if(!h->files->exists(file)) return RB_ERR_FILE_NOT_FOUND;
        std::string  text = h->files->read_file(file);
        rbf_program *p    = rbf_program_new();
        rbf_program_load(p, text.data(), text.size());
        rbir_program *ir = nullptr;
        rbc_error     err;
        if(!rbc_check(p, &ir, &err))
        {
            rbf_program_free(p);
            return RB_ERR_SYNTAX;
        }
        h->sources.push_back(p);
        h->loaded.push_back(ir);
        *out = ir;
        return RB_OK;
    }

    /** The source of a program the machine runs: @p first, or one CHAIN loaded. */
    const rbf_program *source_of(const rbir_program *ir, const rbf_program *first) const
    {
        for(size_t i = 0; i < loaded.size(); i++)
            if(loaded[i] == ir) return sources[i];
        return first;
    }

    /** Types a line and Enter. */
    void type(const std::string &line)
    {
        for(unsigned char ch : line) keys.push_back(ch);
        keys.push_back(13);
    }

    static bool read(void *ctx, int *key)
    {
        auto *h = static_cast<TestHost *>(ctx);
        if(h->keys.empty()) return false;
        *key = h->keys.front();
        h->keys.pop_front();
        return true;
    }

    static void sleep(void *ctx, long ms)
    {
        auto *h = static_cast<TestHost *>(ctx);
        h->sleeps.push_back(ms);
        if(ms > 0) h->seconds += ms / 1000.0;
        if(h->on_sleep) h->on_sleep(*h);
    }

    static void now(void *ctx, rbs_datetime *t)
    {
        auto *h = static_cast<TestHost *>(ctx);
        h->seconds += h->tick;
        long hs      = (long)(h->seconds * 100) % 8640000;
        t->year      = 1994;
        t->month     = 5;
        t->day       = 31;
        t->hour      = (int)(hs / 360000);
        t->minute    = (int)(hs / 6000 % 60);
        t->second    = (int)(hs / 100 % 60);
        t->hundredth = (int)(hs % 100);
        h->seconds += h->work;
        h->work = 0;
    }

    /** The clock of microseconds: the same clock, in microseconds since midnight. */
    static uint64_t microseconds(void *ctx)
    {
        auto    *h  = static_cast<TestHost *>(ctx);
        uint64_t us = (uint64_t)(h->seconds * 1e6);
        h->seconds += h->work;
        h->work = 0;
        return us;
    }

    static void beep(void *ctx) { static_cast<TestHost *>(ctx)->beeps++; }

    static void tone(void *ctx, uint16_t divisor)
    {
        auto *h = static_cast<TestHost *>(ctx);
        h->tones.push_back({divisor, 0});
        h->tone_at.push_back(h->seconds);
    }

    static void silence(void *ctx)
    {
        auto *h = static_cast<TestHost *>(ctx);
        h->tones.push_back({0, 0});
        h->tone_at.push_back(h->seconds);
    }

    static uint32_t wait(void *ctx)
    {
        auto *h = static_cast<TestHost *>(ctx);
        h->seconds += 32 / RBSND_CLOCK_HZ;
        if(!h->tones.empty()) h->tones.back().second += 32;
        return 32;
    }

    static bool device(void *ctx, rbi_device d, int n)
    {
        auto *h = static_cast<TestHost *>(ctx);
        for(auto it = h->device_events.begin(); it != h->device_events.end(); ++it)
            if(it->first == (int)d && it->second == n)
            {
                h->device_events.erase(it);
                return true;
            }
        return false;
    }

    static unsigned get_flags(void *ctx) { return static_cast<TestHost *>(ctx)->shift_flags; }

    static void set_flags(void *ctx, unsigned flags) { static_cast<TestHost *>(ctx)->shift_flags = flags; }

    static bool interrupted(void *ctx) { return static_cast<TestHost *>(ctx)->breaking; }

    static int mouse_buttons(void *) { return 2; }

    static void mouse_state(void *ctx, int *x, int *y, unsigned *buttons)
    {
        auto *h  = static_cast<TestHost *>(ctx);
        *x       = h->mouse_x;
        *y       = h->mouse_y;
        *buttons = 0;
    }

    static void mouse_move(void *ctx, int x, int y)
    {
        auto *h    = static_cast<TestHost *>(ctx);
        h->mouse_x = x;
        h->mouse_y = y;
    }

    rbi_host host()
    {
        rbi_host r              = {};
        r.screen.keyboard.ctx   = this;
        r.screen.keyboard.read  = read;
        r.screen.keyboard.sleep = sleep;
        r.screen.clock.ctx      = this;
        r.screen.clock.now      = now;
        r.screen.beep_ctx       = this;
        r.screen.beep           = beep;
        sound                   = {this, tone, silence, wait};
        r.sound                 = &sound;
        r.files                 = files->io.host;
        r.files_ctx             = files->io.ctx;
        r.device_ctx            = this;
        r.device_event          = device;
        r.hw.ctx                = this;
        r.hw.shift_flags        = get_flags;
        r.hw.set_shift_flags    = set_flags;
        r.hw.mouse              = {this, mouse_buttons, mouse_state, mouse_move, nullptr, nullptr};
        if(micro) r.hw.microseconds = microseconds;
        r.hw.interrupted = interrupted;
        r.load           = load;
        r.load_ctx       = this;
        return r;
    }
};

/** What the console's visible page shows: its rows, the blanks at their ends and the empty rows at the end left out. */
static inline std::string screen_text(rbi_machine *m)
{
    rbs_console   *c     = rbi_console(m);
    const uint8_t *cells = rbs_visible_cells(c);
    std::string    out;
    if(c->mode != 0) return out;
    for(int r = 0; r < c->rows; r++)
    {
        std::string line;
        for(int col = 0; col < c->cols; col++)
        {
            uint8_t ch = cells[(r * c->cols + col) * 2];
            line += ch ? static_cast<char>(ch) : ' ';
        }
        while(!line.empty() && line.back() == ' ') line.pop_back();
        out += line + '\n';
    }
    while(!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

/** A line of a program as QBasic lists it, without its indentation. */
static inline std::string listed_line(const rbf_program *p, uint32_t proc, uint32_t line)
{
    char       *s = rbf_line_list_alloc(p->procs[proc]->lines[line], p->names);
    std::string r(s);
    free(s);
    return r.substr(std::min(r.find_first_not_of(' '), r.size()));
}

/**
 * Checks and runs a program's text, typing @p input to its INPUTs. Returns what its screen shows, then, if it would
 * not run or stopped with an error, `ERROR: message` and `AT: the line`, as QBasic shows them.
 */
static inline std::string run_program(const std::string &text, std::deque<std::string> input = {},
                                      TestHost *given = nullptr)
{
    rbf_program *p = rbf_program_new();
    rbf_program_load(p, text.data(), text.size());
    rbir_program *ir = nullptr;
    rbc_error     err;
    std::string   out;
    if(!rbc_check(p, &ir, &err))
    {
        out = std::string("ERROR: ") + err.text + "\nAT: " + listed_line(p, err.proc, err.line) + "\n";
        rbf_program_free(p);
        return out;
    }
    TestHost  own;
    TestHost &h = given ? *given : own;
    for(const auto &line : input) h.type(line);
    rbi_host     host = h.host();
    rbi_machine *m    = rbi_new(ir, &host, 0);
    rbi_status   st   = rbi_run(m, 100000000);
    out               = screen_text(m);
    if(!out.empty()) out += '\n';
    if(st == RBI_ERROR)
    {
        const rbir_stmt *s = &rbi_program(m)->stmts[rbi_stmt(m)];
        out += std::string("ERROR: ") + rbi_error_text(rbi_error(m)) +
               "\nAT: " + listed_line(h.source_of(rbi_program(m), p), s->proc, s->line) + "\n";
    }
    if(st == RBI_STEPS) out += "TIMEOUT\n";
    if(st == RBI_STOP) out += "STOP\n";
    rbi_free(m);
    rbir_program_free(ir);
    rbf_program_free(p);
    return out;
}

/** Output as a screen shows it: no blanks at the ends of lines, no empty lines at the end, LF line ends. */
static inline std::string trim_output(const std::string &s)
{
    std::string out, line;
    for(size_t i = 0; i <= s.size(); i++)
    {
        if(i == s.size() || s[i] == '\n')
        {
            while(!line.empty() && (line.back() == ' ' || line.back() == '\r')) line.pop_back();
            out += line + '\n';
            line.clear();
        }
        else
            line += s[i];
    }
    while(!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

#endif