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
 * @file debugged.h
 * @brief A debugged program for the tests of DEBUG's breakpoints, conditions and stepping: prog5.exe and lib.dll at the
 * bases they were linked at, the image's file as the program's memory, and a stack of words of 42.
 */

#ifndef DOS64_TESTS_DBGINFO_DEBUGGED_H
#define DOS64_TESTS_DBGINFO_DEBUGGED_H

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "dwexpr.h"
#include "expr.h"
#include "images.h"
#include "source.h"

inline constexpr uint64_t stack_low = 0x10000, stack_high = 0x20000;

/** A session with prog5.exe, and lib.dll when asked, at the bases they were linked at. */
struct program
{
    src_session          session{};
    std::vector<uint8_t> image = read_image("prog5.exe");
    pefile               pe{};

    explicit program(bool with_dll = true)
    {
        pefile_parse(&pe, image.data(), image.size());
        EXPECT_TRUE(src_add_image(&session, image_path("prog5.exe").c_str(), pe.image_base));

        if(with_dll) add_dll();
    }

    void add_dll()
    {
        std::vector<uint8_t> dll = read_image("lib.dll");
        pefile               lib{};

        pefile_parse(&lib, dll.data(), dll.size());
        EXPECT_TRUE(src_add_image(&session, image_path("lib.dll").c_str(), lib.image_base));
        pefile_free(&lib);
    }

    ~program()
    {
        src_clear(&session);
        pefile_free(&pe);
    }

    const dbg_info &info() const { return session.images[0].info; }

    static bool memory(void *user, uint64_t address, void *buffer, size_t size)
    {
        auto *self = static_cast<program *>(user);

        if(address >= stack_low && address + size <= stack_high)
        {
            for(size_t i = 0; i < size; i++) static_cast<uint8_t *>(buffer)[i] = (address + i) % 4 == 0 ? 42 : 0;

            return true;
        }

        size_t         available = 0;
        const uint8_t *bytes     = pefile_at_rva(&self->pe, (uint32_t)(address - self->pe.image_base), &available);

        if(!bytes || available < size) return false;

        memcpy(buffer, bytes, size);
        return true;
    }
};

/**
 * The program stopped at @p rip, with RAX 5 and RBP and RSP in the stack, as DEBUG's evaluator sees it: frame 0, the
 * innermost function at its address. It is not copied, as its env points to its frame.
 */
struct stopped
{
    cfi_frame    frame{};
    dbg_expr_env env{};

    explicit stopped(program &p, uint64_t rip = 0)
    {
        cfi_regs regs{};

        cfi_regs_set(&regs, DW_X86_RAX, 5);
        cfi_regs_set(&regs, DW_X86_RBP, 0x18000);
        cfi_regs_set(&regs, DW_X86_RSP, 0x17000);
        cfi_regs_set(&regs, DW_X86_RA, rip);
        cfi_frame_start(&frame, &regs);

        env.session     = &p.session;
        env.user        = &p;
        env.read_memory = program::memory;
        env.frame       = &frame;
    }

    stopped(const stopped &)            = delete;
    stopped &operator=(const stopped &) = delete;

    /** A breakpoint's condition, as bp_hit() asks DEBUG for it. */
    static bool truth(void *user, const char *text, bool *result, char *error, size_t error_size)
    { return dbg_expr_truth(&static_cast<stopped *>(user)->env, text, result, error, error_size); }
};

/** The number of the line of prog.c that holds @p text. */
inline uint32_t line_of(const char *text)
{
    std::ifstream file(image_path("prog.c"));
    std::string   line;

    for(uint32_t n = 1; std::getline(file, line); n++)
        if(line.find(text) != std::string::npos) return n;

    return 0;
}

/** The first address of a line of prog.c. */
inline uint64_t address_of(const program &p, uint32_t line)
{
    uint64_t found = 0;

    EXPECT_EQ(dbg_line_addresses(&p.info(), "prog.c", line, &found, 1, nullptr), 1u);
    return found;
}

#endif