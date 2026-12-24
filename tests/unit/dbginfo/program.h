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
 * @file program.h
 * @brief A stopped program for DEBUG's expression and stack tests: images the SDK built, mapped at their bases from
 * their files' sections, a stack of the test's own, and DEBUG's session and frames over them.
 */

#ifndef DOS64_TESTS_DBGINFO_PROGRAM_H
#define DOS64_TESTS_DBGINFO_PROGRAM_H

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "images.h"
#include "inspect.h"
#include "pefile.h"

/** Memory of regions, and the registers DEBUG would set. */
struct fake_program
{
    struct region
    {
        uint64_t             base;
        std::vector<uint8_t> bytes;
    };

    std::vector<region> regions;
    uint64_t            set_register = UINT64_MAX;  ///< The last register written, and its value.
    uint64_t            set_value    = 0;

    region *find(uint64_t address, size_t size)
    {
        for(region &r : regions)
            if(address >= r.base && address - r.base + size <= r.bytes.size()) return &r;

        return nullptr;
    }

    /** Maps the sections of images/@p name at @p base, as the loader would. */
    void map_image(const char *name, uint64_t base)
    {
        std::vector<uint8_t> file = read_image(name);
        pefile               pe{};

        ASSERT_EQ(pefile_parse(&pe, file.data(), file.size()), PEFILE_OK) << name;

        for(uint16_t i = 0; i < pe.section_count; i++)
        {
            const pefile_section *s = &pe.sections[i];

            if(!strncmp(s->name, ".debug", 6)) continue;

            region r{base + s->virtual_address, std::vector<uint8_t>(s->virtual_size)};
            size_t raw = s->raw_size < s->virtual_size ? s->raw_size : s->virtual_size;

            memcpy(r.bytes.data(), file.data() + s->raw_offset, raw);
            regions.push_back(std::move(r));
        }

        pefile_free(&pe);
    }

    region &stack(uint64_t base, size_t size)
    {
        regions.push_back(region{base, std::vector<uint8_t>(size)});
        return regions.back();
    }

    void put(uint64_t address, const void *bytes, size_t size)
    {
        region *r = find(address, size);

        ASSERT_NE(r, nullptr) << std::hex << address;
        memcpy(r->bytes.data() + (address - r->base), bytes, size);
    }

    void put64(uint64_t address, uint64_t value) { put(address, &value, 8); }

    void put32(uint64_t address, uint32_t value) { put(address, &value, 4); }

    template <typename T>
    T get(uint64_t address)
    {
        T       value{};
        region *r = find(address, sizeof(T));

        if(r) memcpy(&value, r->bytes.data() + (address - r->base), sizeof(T));

        return value;
    }

    static bool read(void *user, uint64_t address, void *buffer, size_t size)
    {
        region *r = static_cast<fake_program *>(user)->find(address, size);

        if(!r) return false;

        memcpy(buffer, r->bytes.data() + (address - r->base), size);
        return true;
    }

    static bool write(void *user, uint64_t address, const void *buffer, size_t size)
    {
        region *r = static_cast<fake_program *>(user)->find(address, size);

        if(!r) return false;

        memcpy(r->bytes.data() + (address - r->base), buffer, size);
        return true;
    }

    static bool write_register(void *user, unsigned reg, uint64_t value)
    {
        static_cast<fake_program *>(user)->set_register = reg;
        static_cast<fake_program *>(user)->set_value    = value;
        return true;
    }
};

/** DEBUG's session and commands over a fake program. */
struct debugged
{
    fake_program                 program;
    std::unique_ptr<src_session> session{new src_session()};
    std::unique_ptr<dbg_inspect> inspect{new dbg_inspect()};

    debugged()
    {
        insp_init(inspect.get(), session.get(), &program, fake_program::read, fake_program::write,
                  fake_program::write_register);
    }

    ~debugged()
    {
        stk_forget(&inspect->stack);
        src_clear(session.get());
    }

    void load(const char *name, uint64_t base)
    {
        program.map_image(name, base);
        ASSERT_TRUE(src_add_image(session.get(), image_path(name).c_str(), base)) << name;
        insp_images_changed(inspect.get());
    }

    /** Stops the program at @p rip with @p rsp, and @p others, the other registers unknown; what the stop shows. */
    std::string stop(uint64_t rip, uint64_t rsp, std::initializer_list<std::pair<unsigned, uint64_t>> others = {})
    {
        cfi_regs regs{};
        char    *text = nullptr;
        size_t   size = 0;
        FILE    *out  = open_memstream(&text, &size);

        cfi_regs_set(&regs, DW_X86_RA, rip);
        cfi_regs_set(&regs, DW_X86_RSP, rsp);

        for(const auto &r : others) cfi_regs_set(&regs, r.first, r.second);

        insp_stopped(inspect.get(), &regs, out);
        fclose(out);

        std::string shown = text ? text : "";

        free(text);
        return shown;
    }

    /** What a command writes. */
    std::string run(const char *line)
    {
        char  *text = nullptr;
        size_t size = 0;
        FILE  *out  = open_memstream(&text, &size);

        bool ok = insp_command(inspect.get(), line, out);

        fclose(out);

        std::string result = (ok ? "" : "(refused)") + std::string(text ? text : "");

        free(text);

        if(!result.empty() && result.back() == '\n') result.pop_back();

        return result;
    }

    /** .P @p expression. */
    std::string print(const std::string &expression) { return run((".P " + expression).c_str()); }
};

#endif