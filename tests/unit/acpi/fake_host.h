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
 * @file fake_host.h
 * @brief A machine for the AML interpreter tests: memory, I/O ports with a CMOS-like index and data pair, and PCI
 * configuration space, recorded in maps.
 */

#ifndef DOS64_TESTS_ACPI_FAKE_HOST_H
#define DOS64_TESTS_ACPI_FAKE_HOST_H

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "acpi/aml.h"

struct FakeHost
{
    std::vector<uint8_t>              memory = std::vector<uint8_t>(0x2000, 0);
    std::vector<uint8_t>              io     = std::vector<uint8_t>(0x10000, 0);
    std::vector<uint8_t>              cmos   = std::vector<uint8_t>(256, 0);
    std::map<uint64_t, uint8_t>       pci;  ///< Byte by byte, by AML_PCI_ADDRESS.
    std::vector<std::string>          log;
    std::vector<std::vector<uint8_t>> tables;
    uint64_t                          slept = 0, stalled = 0, ticks = 0;
    uint8_t        bank_at_access = 0xFF;  ///< The bank register's value when memory at 0x1030 was used.
    aml_namespace *ns             = nullptr;

    static FakeHost *self(void *context) { return static_cast<FakeHost *>(context); }

    static bool access(void *context, uint8_t space, uint64_t address, uint8_t width, uint64_t *value, bool write)
    {
        FakeHost *h     = self(context);
        uint32_t  bytes = width / 8;

        if(space == AML_SPACE_MEMORY)
        {
            // Memory outside the array reads as zeros and ignores writes, as for absent devices.
            if(address < 0x1000 || address + bytes > 0x1000 + h->memory.size())
            {
                if(!write) *value = 0;

                return true;
            }

            if(address == 0x1030) h->bank_at_access = h->io[0x90];

            uint8_t *p = &h->memory[address - 0x1000];

            if(write)
                std::memcpy(p, value, bytes);
            else
                std::memcpy(value, p, bytes);

            return true;
        }

        if(space == AML_SPACE_IO)
        {
            if(address + bytes > h->io.size() || bytes > 4) return false;

            // Port 71h reaches the CMOS byte that port 70h selects.
            uint8_t *p = address == 0x71 ? &h->cmos[h->io[0x70]] : &h->io[address];

            if(write)
                std::memcpy(p, value, bytes);
            else
                std::memcpy(value, p, bytes);

            return true;
        }

        if(space == AML_SPACE_PCI)
        {
            for(uint32_t i = 0; i < bytes; i++)
            {
                if(write)
                    h->pci[address + i] = static_cast<uint8_t>(*value >> (8 * i));
                else
                {
                    auto it = h->pci.find(address + i);

                    *value |= static_cast<uint64_t>(it == h->pci.end() ? 0xFF : it->second) << (8 * i);
                }
            }

            return true;
        }

        return false;
    }

    static bool read(void *c, uint8_t space, uint64_t address, uint8_t width, uint64_t *value)
    {
        *value = 0;
        return access(c, space, address, width, value, false);
    }

    static bool write(void *c, uint8_t space, uint64_t address, uint8_t width, uint64_t value)
    { return access(c, space, address, width, &value, true); }

    FakeHost()
    {
        aml_host host = {};

        host.context  = this;
        host.allocate = [](size_t size) { return std::malloc(size); };
        host.free     = [](void *p) { std::free(p); };
        host.read     = read;
        host.write    = write;
        host.sleep    = [](void *c, uint64_t ms) { self(c)->slept += ms; };
        host.stall    = [](void *c, uint64_t us) { self(c)->stalled += us; };
        host.timer    = [](void *c) { return self(c)->ticks += 10; };
        host.log      = [](void *c, const char *message) { self(c)->log.emplace_back(message); };
        ns            = aml_create(&host);
    }

    ~FakeHost() { aml_destroy(ns); }

    /** Loads a table file; its bytes stay in this object, as methods run from them. */
    bool load(const std::string &path)
    {
        std::ifstream file(path, std::ios::binary);

        if(!file) return false;

        tables.emplace_back(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());

        return aml_load_table(ns, tables.back().data(), tables.back().size());
    }

    std::string text() const
    {
        std::string all;

        for(const auto &line : log) all += line + "\n";

        return all;
    }

    bool errors() const
    {
        for(const auto &line : log)
            if(line.find("error") != std::string::npos) return true;

        return false;
    }
};

#endif