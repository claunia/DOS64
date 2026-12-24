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
 * @file cdimage.h
 * @brief Writes small High Sierra and CD-i images in memory, for the CD filesystem's tests.
 *
 * No tool of today writes either, so the tests make their own: the volume descriptor at block 16 and its terminator,
 * the path tables, and the directories and files of a tree, laid out as the High Sierra Format and the Green Book
 * record them (the field layouts are those of Aaru's ISO9660 filesystem, which the reader is ported from). CD-i's
 * sectors are written as 2048-byte Form 1 user data, as a CD-ROM drive reads them.
 */

#ifndef DOS64_TESTS_UNIT_FS_CDIMAGE_H
#define DOS64_TESTS_UNIT_FS_CDIMAGE_H

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

/** A file or directory of the image. */
struct CdNode
{
    std::string         name;  ///< As recorded: High Sierra's with ";1" for files.
    bool                directory = false;
    bool                hidden    = false;
    bool                audio     = false;  ///< CD-i: a CD-DA file.
    std::string         data;
    std::vector<CdNode> children;

    // Filled in while laying out.
    uint32_t extent = 0;
    uint32_t size   = 0;
};

class CdImageWriter
{
public:
    enum Format
    {
        HighSierra,
        Cdi
    };

    explicit CdImageWriter(Format format) : format(format) {}

    /** Recording date of every record: 1988-05-17 10:20:30, High Sierra's and CD-i's six bytes. */
    uint8_t date[6] = {88, 5, 17, 10, 20, 30};

    std::string label = "TESTDISC";

    /** When true, High Sierra's descriptor names a wrong root directory, which only the path table corrects. */
    bool break_root_record = false;

    /** Lays out @p root and writes the image. */
    std::vector<uint8_t> write(CdNode &root)
    {
        root.name      = std::string(1, '\0');
        root.directory = true;
        next           = 20;  // 16: descriptor, 17: terminator, 18 and 19: path tables.

        std::vector<CdNode *> directories;

        collect(root, directories);

        for(CdNode *d : directories)
        {
            d->size   = directory_size(*d);
            d->extent = allocate(d->size);
        }

        place_files(root);

        bytes.assign((size_t)next * 2048, 0);

        for(CdNode *d : directories) write_directory(*d, d == &root ? *d : *parent_of(root, d));

        uint32_t table_size = write_path_tables(directories);

        if(format == HighSierra)
            write_high_sierra_descriptor(root, table_size);
        else
            write_cdi_descriptor(table_size);

        return bytes;
    }

private:
    Format               format;
    uint32_t             next = 0;
    std::vector<uint8_t> bytes;

    static void put32_le(uint8_t *p, uint32_t v)
    {
        for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
    }

    static void put32_be(uint8_t *p, uint32_t v)
    {
        for(int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * (3 - i)));
    }

    static void put16_le(uint8_t *p, uint16_t v)
    {
        p[0] = (uint8_t)v;
        p[1] = (uint8_t)(v >> 8);
    }

    static void put16_be(uint8_t *p, uint16_t v)
    {
        p[0] = (uint8_t)(v >> 8);
        p[1] = (uint8_t)v;
    }

    static void put32_both(uint8_t *p, uint32_t v)
    {
        put32_le(p, v);
        put32_be(p + 4, v);
    }

    static void put16_both(uint8_t *p, uint16_t v)
    {
        put16_le(p, v);
        put16_be(p + 2, v);
    }

    uint32_t allocate(uint32_t size)
    {
        uint32_t at = next;

        next += size ? (size + 2047) / 2048 : 1;

        return at;
    }

    /** Breadth first, as the path table lists them. */
    static void collect(CdNode &root, std::vector<CdNode *> &out)
    {
        out.push_back(&root);

        for(size_t i = 0; i < out.size(); i++)
            for(CdNode &c : out[i]->children)
                if(c.directory) out.push_back(&c);
    }

    static CdNode *parent_of(CdNode &from, const CdNode *child)
    {
        for(CdNode &c : from.children)
        {
            if(&c == child) return &from;

            if(c.directory)
                if(CdNode *p = parent_of(c, child)) return p;
        }

        return nullptr;
    }

    void place_files(CdNode &d)
    {
        for(CdNode &c : d.children)
        {
            if(c.directory)
            {
                place_files(c);
                continue;
            }

            c.size   = (uint32_t)c.data.size();
            c.extent = allocate(c.size);
        }
    }

    uint32_t record_length(const std::string &name) const
    {
        uint32_t length = 33 + (uint32_t)name.size();

        if(length % 2) length++;

        return length + (format == Cdi ? 10 : 0);
    }

    uint32_t directory_size(const CdNode &d) const
    {
        uint32_t offset = 0;
        auto     add    = [&](uint32_t length)
        {
            if(offset % 2048 + length > 2048) offset += 2048 - offset % 2048;

            offset += length;
        };

        add(record_length(std::string(1, '\0')));
        add(record_length(std::string(1, '\1')));

        for(const CdNode &c : d.children) add(record_length(c.name));

        return (offset + 2047) / 2048 * 2048;
    }

    uint32_t write_record(uint8_t *r, const std::string &name, const CdNode &node) const
    {
        uint32_t length = record_length(name);

        std::memset(r, 0, length);
        r[0] = (uint8_t)length;

        if(format == HighSierra)
        {
            put32_both(r + 2, node.extent);
            put32_both(r + 10, node.size);
            std::memcpy(r + 18, date, 6);
            r[24] = (uint8_t)((node.directory ? 0x02 : 0) | (node.hidden ? 0x01 : 0));
            put16_both(r + 28, 1);
        }
        else
        {
            put32_be(r + 6, node.extent);
            put32_be(r + 14, node.size);
            std::memcpy(r + 18, date, 6);
            r[25] = node.hidden ? 0x01 : 0;
            put16_be(r + 30, 1);
        }

        r[32] = (uint8_t)name.size();
        std::memcpy(r + 33, name.data(), name.size());

        if(format == Cdi)
        {
            uint8_t *system = r + length - 10;
            uint16_t attributes =
                (uint16_t)(0x0555 | (node.directory ? 0x8000 : 0) | (node.audio ? 0x4000 : 0));  // Everyone reads.

            put16_be(system + 4, attributes);
        }

        return length;
    }

    void write_directory(const CdNode &d, const CdNode &parent)
    {
        uint8_t *start  = &bytes[(size_t)d.extent * 2048];
        uint32_t offset = 0;
        auto     add    = [&](const std::string &name, const CdNode &node)
        {
            if(offset % 2048 + record_length(name) > 2048) offset += 2048 - offset % 2048;

            offset += write_record(start + offset, name, node);
        };

        add(std::string(1, '\0'), d);
        add(std::string(1, '\1'), parent);

        for(const CdNode &c : d.children)
        {
            add(c.name, c);

            if(!c.directory && c.size) std::memcpy(&bytes[(size_t)c.extent * 2048], c.data.data(), c.size);
        }
    }

    /** Writes the big-endian table at block 18 and the little-endian one at 19; gives their size. */
    uint32_t write_path_tables(const std::vector<CdNode *> &directories)
    {
        uint32_t size = 0;

        for(int little = 0; little < 2; little++)
        {
            uint8_t *p      = &bytes[(size_t)(18 + little) * 2048];
            uint32_t offset = 0;

            for(size_t i = 0; i < directories.size(); i++)
            {
                const CdNode *d      = directories[i];
                std::string   name   = i ? d->name : std::string(1, '\0');
                uint16_t      parent = 1;

                for(size_t j = 0; j < i; j++)
                    for(const CdNode &c : directories[j]->children)
                        if(&c == d) parent = (uint16_t)(j + 1);

                uint8_t *e = p + offset;

                if(format == HighSierra)
                {
                    little ? put32_le(e, d->extent) : put32_be(e, d->extent);
                    e[5] = (uint8_t)name.size();
                }
                else
                {
                    e[0] = (uint8_t)name.size();
                    little ? put32_le(e + 2, d->extent) : put32_be(e + 2, d->extent);
                }

                little ? put16_le(e + 6, parent) : put16_be(e + 6, parent);
                std::memcpy(e + 8, name.data(), name.size());
                offset += 8 + (uint32_t)name.size() + (uint32_t)(name.size() % 2);
            }

            size = offset;
        }

        return size;
    }

    void put_text(uint8_t *p, const std::string &text, size_t length)
    {
        std::memset(p, ' ', length);
        std::memcpy(p, text.data(), text.size() < length ? text.size() : length);
    }

    void write_high_sierra_descriptor(const CdNode &root, uint32_t table_size)
    {
        uint8_t *d = &bytes[16 * 2048];

        put32_both(d, 16);
        d[8] = 1;
        std::memcpy(d + 9, "CDROM", 5);
        d[14] = 1;
        put_text(d + 16, "DOS64", 32);
        put_text(d + 48, label, 32);
        put32_both(d + 88, next);
        put16_both(d + 128, 1);
        put16_both(d + 132, 1);
        put16_both(d + 136, 2048);
        put32_both(d + 140, table_size);
        put32_le(d + 148, 19);
        put32_be(d + 164, 18);

        CdNode named_root = root;

        if(break_root_record) named_root.extent = next - 1;  // A file's block, not the root's.

        write_record(d + 180, std::string(1, '\0'), named_root);

        uint8_t *t = &bytes[17 * 2048];

        put32_both(t, 17);
        t[8] = 255;
        std::memcpy(t + 9, "CDROM", 5);
        t[14] = 1;
    }

    void write_cdi_descriptor(uint32_t table_size)
    {
        uint8_t *d = &bytes[16 * 2048];

        d[0] = 1;
        std::memcpy(d + 1, "CD-I ", 5);
        d[6] = 1;
        put_text(d + 8, "CD-RTOS", 32);
        put_text(d + 40, label, 32);
        put32_be(d + 84, next);
        put16_be(d + 122, 1);
        put16_be(d + 126, 1);
        put16_be(d + 130, 2048);
        put32_be(d + 136, table_size);
        put32_be(d + 148, 18);

        uint8_t *t = &bytes[17 * 2048];

        t[0] = 255;
        std::memcpy(t + 1, "CD-I ", 5);
        t[6] = 1;
    }
};

#endif  // DOS64_TESTS_UNIT_FS_CDIMAGE_H