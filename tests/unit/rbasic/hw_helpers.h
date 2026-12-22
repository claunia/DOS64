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
 * @file hw_helpers.h
 * @brief What the hardware model's tests share: a console, a string space, a keyboard, a clock, a joystick, a mouse
 *        and a speaker of their own around a model, and files in memory for BSAVE and BLOAD.
 *
 * The expected values were measured on QBasic 1.1 (MS-DOS 6.22, on QEMU's VGA, with CuteMouse 2.1 loaded) by the
 * programs in qbasic/HW*.BAS, which PEEKed the BIOS's data and the video memory, read the VGA's registers with INP,
 * and ran machine code with CALL ABSOLUTE, writing what they found to files.
 */

#ifndef RBASIC_TESTS_HW_HELPERS_H
#define RBASIC_TESTS_HW_HELPERS_H

#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>

extern "C"
{
#include "graphics/gfx.h"
#include "hw/hw.h"
#include "screen/text.h"
}

/** A model with everything around it. */
struct HwMachine
{
    rbg_screen           g{};
    rbs_console          c{};
    rbrt_heap            heap{};
    std::vector<uint8_t> heap_memory = std::vector<uint8_t>(0x6000);
    rbhw                *hw          = nullptr;

    /* The keyboard and the clock. */
    std::deque<int> keys;
    unsigned        flags   = 0;
    int             flushes = 0;
    uint8_t         scan    = 0;
    uint64_t        us      = 0;  ///< The clock, which advances by step at each reading.
    uint64_t        step    = 0;
    rbs_datetime    time{2026, 12, 22, 5, 3, 7, 9};
    bool            break_after = false;
    int             break_calls = 0;

    /* The joystick. */
    bool     joystick = false;
    int      axes[4]  = {0, 0, 0, 0};
    unsigned buttons = 0, pressed = 0;

    /* The mouse. */
    int               mouse_buttons = 0;
    int               mx = 0, my = 0;
    unsigned          mb = 0;
    std::vector<int>  moves;
    std::vector<bool> shows;

    /* The speaker. */
    std::vector<int> tones;  ///< Each tone's divisor, -1 for a silence.

    rbsnd_output speaker{};

    explicit HwMachine(uint32_t origin = 0x8000)
    {
        rbs_env env{};
        env.keyboard.ctx  = this;
        env.keyboard.read = [](void *ctx, int *key)
        {
            auto *m = (HwMachine *)ctx;
            if(m->keys.empty()) return false;
            *key = m->keys.front();
            m->keys.pop_front();
            return true;
        };
        env.keyboard.wait = [](void *ctx)
        {
            auto *m = (HwMachine *)ctx;
            if(m->keys.empty()) return 13;
            int k = m->keys.front();
            m->keys.pop_front();
            return k;
        };
        env.clock.ctx = this;
        env.clock.now = [](void *ctx, rbs_datetime *now) { *now = ((HwMachine *)ctx)->time; };
        rbg_init(&g);
        rbs_init(&c, &g, &env);
        rbrt_heap_init(&heap, heap_memory.data(), heap_memory.size(), origin);

        speaker.ctx     = this;
        speaker.tone    = [](void *ctx, uint16_t d) { ((HwMachine *)ctx)->tones.push_back(d); };
        speaker.silence = [](void *ctx) { ((HwMachine *)ctx)->tones.push_back(-1); };

        rbhw_env e{};
        e.ctx          = this;
        e.microseconds = [](void *ctx)
        {
            auto *m = (HwMachine *)ctx;
            m->us += m->step;
            return m->us;
        };
        e.key_peek = [](void *ctx, int *key)
        {
            auto *m = (HwMachine *)ctx;
            if(m->keys.empty()) return false;
            *key = m->keys.front();
            return true;
        };
        e.flush_keys = [](void *ctx)
        {
            auto *m = (HwMachine *)ctx;
            m->keys.clear();
            m->flushes++;
        };
        e.shift_flags     = [](void *ctx) { return ((HwMachine *)ctx)->flags; };
        e.set_shift_flags = [](void *ctx, unsigned f) { ((HwMachine *)ctx)->flags = f; };
        e.scan_code       = [](void *ctx) { return ((HwMachine *)ctx)->scan; };
        e.interrupted     = [](void *ctx)
        {
            auto *m = (HwMachine *)ctx;
            m->break_calls++;
            return m->break_after;
        };
        e.joystick.ctx  = this;
        e.joystick.read = [](void *ctx, int a[4], unsigned *b, unsigned *p)
        {
            auto *m = (HwMachine *)ctx;
            if(!m->joystick) return false;
            for(int i = 0; i < 4; i++) a[i] = m->axes[i];
            *b         = m->buttons;
            *p         = m->pressed;
            m->pressed = 0;
            return true;
        };
        e.mouse.ctx     = this;
        e.mouse.buttons = [](void *ctx) { return ((HwMachine *)ctx)->mouse_buttons; };
        e.mouse.state   = [](void *ctx, int *x, int *y, unsigned *b)
        {
            auto *m = (HwMachine *)ctx;
            *x      = m->mx;
            *y      = m->my;
            *b      = m->mb;
        };
        e.mouse.move = [](void *ctx, int x, int y)
        {
            auto *m = (HwMachine *)ctx;
            m->mx   = x;
            m->my   = y;
            m->moves.push_back(x);
            m->moves.push_back(y);
        };
        e.mouse.show = [](void *ctx, bool v) { ((HwMachine *)ctx)->shows.push_back(v); };
        e.speaker    = &speaker;
        hw           = rbhw_new(&c, &heap, &e);
    }

    ~HwMachine()
    {
        rbhw_free(hw);
        rbs_free(&c);
    }

    HwMachine(const HwMachine &)            = delete;
    HwMachine &operator=(const HwMachine &) = delete;

    int peek(uint16_t seg, uint16_t off)
    {
        rbhw_def_seg(hw, true, seg);
        rb_integer v = -1;
        EXPECT_EQ(rbhw_peek(hw, off, &v), RB_OK);
        return v;
    }

    void poke(uint16_t seg, uint16_t off, int v)
    {
        rbhw_def_seg(hw, true, seg);
        EXPECT_EQ(rbhw_poke(hw, off, v), RB_OK);
    }

    int inp(uint16_t port)
    {
        rb_integer v = -1;
        EXPECT_EQ(rbhw_inp(hw, port, &v), RB_OK);
        return v;
    }

    void out(uint16_t port, int v) { EXPECT_EQ(rbhw_out(hw, port, v), RB_OK); }

    /** A graphics controller's register, as OUT &H3CE, i: OUT &H3CF, v. */
    void gc(int i, int v)
    {
        out(0x3CE, i);
        out(0x3CF, v);
    }

    void screen(int mode, int apage = -1, int vpage = -1) { ASSERT_EQ(rbs_screen(&c, mode, apage, vpage), RB_OK); }

    void pset(int x, int y, int color)
    {
        rbg_coord at{(double)x, (double)y, false};
        ASSERT_EQ(rbg_pset(&g, at, true, color, false), RB_OK);
        rbhw_graphics_used(hw);
    }

    long point(int x, int y)
    {
        long v = -2;
        EXPECT_EQ(rbg_point(&g, x, y, &v), RB_OK);
        rbhw_graphics_used(hw);
        return v;
    }
};

/** A drive of files in memory, for BSAVE and BLOAD. */
struct HwFiles
{
    std::map<std::string, std::string> files;
    rbio_host                          host{};

    struct Handle
    { std::string name; };

    HwFiles()
    {
        host.open = [](void *ctx, const char *path, unsigned, rbio_create create, rbio_share, void **handle)
        {
            auto *f = (HwFiles *)ctx;
            if(create == RBIO_OPEN_EXISTING && !f->files.count(path)) return (int)RB_ERR_FILE_NOT_FOUND;
            if(create == RBIO_CREATE) f->files[path].clear();
            *handle = new Handle{path};
            return (int)RB_OK;
        };
        host.close = [](void *, void *handle)
        {
            delete(Handle *)handle;
            return (int)RB_OK;
        };
        host.read = [](void *ctx, void *handle, uint64_t pos, void *buf, size_t len, size_t *got)
        {
            const std::string &s = ((HwFiles *)ctx)->files[((Handle *)handle)->name];
            *got                 = pos >= s.size() ? 0 : std::min(len, s.size() - (size_t)pos);
            if(*got) memcpy(buf, s.data() + pos, *got);
            return (int)RB_OK;
        };
        host.write = [](void *ctx, void *handle, uint64_t pos, const void *buf, size_t len)
        {
            std::string &s = ((HwFiles *)ctx)->files[((Handle *)handle)->name];
            if(s.size() < pos + len) s.resize(pos + len);
            memcpy(&s[pos], buf, len);
            return (int)RB_OK;
        };
    }
};

#endif