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
 * @file front_helpers.h
 * @brief What the front end's tests share: parse a line, and read back its listing, its tree or its error.
 */

#ifndef RBASIC_TESTS_FRONT_HELPERS_H
#define RBASIC_TESTS_FRONT_HELPERS_H

#include <string>

#include "front/front.h"

/** A program's names for one test, and the lines it parses. */
class FrontFixture
{
public:
    FrontFixture() : names(rbf_names_new()) {}

    ~FrontFixture() { rbf_names_free(names); }

    /** The line as QBasic lists it, or `error: message @ column` (from 1, as QBasic's status line shows it). */
    std::string list(const std::string &text, unsigned ctx = 0)
    {
        rbf_line   *line = rbf_line_parse(names, text.data(), text.size(), ctx);
        std::string result;
        if(line->error != RBF_MSG_NONE)
            result = std::string("error: ") + rbf_msg_text(line->error) + " @ " + std::to_string(line->error_col + 1);
        else
        {
            char *s = rbf_line_list_alloc(line, names);
            result  = s;
            free(s);
        }
        rbf_line_free(line);
        return result;
    }

    /** The line's tree, or `(error "message" column)`. */
    std::string tree(const std::string &text, unsigned ctx = 0)
    {
        rbf_line   *line = rbf_line_parse(names, text.data(), text.size(), ctx);
        size_t      n    = rbf_line_dump(line, names, nullptr, 0);
        std::string s(n, '\0');
        rbf_line_dump(line, names, s.data(), n + 1);
        rbf_line_free(line);
        return s;
    }

    /** The tree of the line's only statement, without the block around it. */
    std::string stmt(const std::string &text, unsigned ctx = 0)
    {
        std::string t = tree(text, ctx);
        if(t.rfind("(block ", 0) == 0) return t.substr(7, t.size() - 8);
        return t;
    }

    rbf_names *names;
};

#endif