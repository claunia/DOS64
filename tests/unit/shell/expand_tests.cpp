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
 * @file expand_tests.cpp
 * @brief Unit tests for lib/shell's redirection parsing and variable expansion.
 */

#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <shell/expand.h>
#include <shell/redirect.h>

namespace
{

shell_syntax syntax()
{
    shell_syntax s;

    shell_syntax_default(&s);

    return s;
}

struct Redirected
{
    shell_status      status;
    std::string       rest;
    shell_redirection r;
};

Redirected redirect(const std::string &text, bool no_quotes = false)
{
    Redirected   out;
    char         rest[256];
    shell_syntax s = syntax();

    s.no_quotes = no_quotes;

    out.status = shell_redirections(text.data(), text.size(), &s, rest, sizeof(rest), &out.r);
    out.rest   = out.status == SHELL_OK ? rest : "";

    return out;
}

/** A little world for expansion: variables, parameters %0 to %3, _cwd, and @len and @upper. */
struct World
{
    std::map<std::string, std::string> variables{
        { "PATH", "C:\\DOS64"},
        { "NAME",     "World"},
        {"EMPTY",          ""}
    };
    std::vector<std::string>    parameters{"TEST.BAT", "one", "two", "three"};
    std::map<char, std::string> singles;
    bool                        flat      = false;
    bool                        no_quotes = false;
};

bool copy(const std::string &value, char *out, size_t size)
{
    snprintf(out, size, "%s", value.c_str());
    return true;
}

std::string expand(const std::string &text, World *world = nullptr)
{
    static World defaults;
    World       *w = world ? world : &defaults;
    shell_values values{};

    values.context  = w;
    values.flat     = w->flat;
    values.variable = [](void *c, const char *name, size_t length, char *out, size_t size)
    {
        auto *self = static_cast<World *>(c);
        auto  it   = self->variables.find(std::string(name, length));

        return it != self->variables.end() && copy(it->second, out, size);
    };
    values.parameter = [](void *c, unsigned n, char *out, size_t size)
    {
        auto *self = static_cast<World *>(c);

        return n < self->parameters.size() && copy(self->parameters[n], out, size);
    };
    values.parameter_count = [](void *c) { return (unsigned)static_cast<World *>(c)->parameters.size() - 1; };
    values.internal        = [](void *, const char *name, size_t length, char *out, size_t size)
    {
        std::string n(name, length);

        if(n == "?") return copy("3", out, size);
        if(n == "_?") return copy("5", out, size);

        return n == "cwd" && copy("C:\\TESTS", out, size);
    };
    values.function = [](void *, const char *name, size_t length, const char *arguments, char *out, size_t size)
    {
        std::string f(name, length), a(arguments);

        if(f == "len") return copy(std::to_string(a.size()), out, size);

        if(f == "upper")
        {
            for(auto &ch : a) ch = (char)toupper((unsigned char)ch);

            return copy(a, out, size);
        }

        return false;
    };

    values.single = [](void *c, char letter, char *out, size_t size)
    {
        auto *self = static_cast<World *>(c);
        auto  it   = self->singles.find((char)toupper((unsigned char)letter));

        return it != self->singles.end() && copy(it->second, out, size);
    };

    char         out[512];
    shell_syntax s = syntax();

    s.no_quotes = w->no_quotes;

    if(shell_expand(text.data(), text.size(), &s, &values, out, sizeof(out)) != SHELL_OK) return "error";

    return out;
}

}  // namespace

TEST(ShellRedirect, InputAndOutput)
{
    auto r = redirect("sort <in.txt >out.txt");

    EXPECT_EQ(r.status, SHELL_OK);
    EXPECT_EQ(r.rest, "sort");
    EXPECT_STREQ(r.r.input, "in.txt");
    EXPECT_STREQ(r.r.output, "out.txt");
    EXPECT_FALSE(r.r.append);

    r = redirect("echo hi >> \"long name.txt\" now");
    EXPECT_EQ(r.rest, "echo hi  now");
    EXPECT_STREQ(r.r.output, "long name.txt");
    EXPECT_TRUE(r.r.append);
}

TEST(ShellRedirect, StandardError)
{
    auto r = redirect("dir >& all.txt");

    EXPECT_STREQ(r.r.output, "all.txt");
    EXPECT_TRUE(r.r.errors_too);

    r = redirect("dir >&>errors.txt >out.txt");
    EXPECT_STREQ(r.r.errors, "errors.txt");
    EXPECT_STREQ(r.r.output, "out.txt");
    EXPECT_FALSE(r.r.errors_too);

    r = redirect("dir >>&>errors.txt");
    EXPECT_TRUE(r.r.errors_append);

    r = redirect("dir >!out.txt");
    EXPECT_TRUE(r.r.clobber);
    EXPECT_STREQ(r.r.output, "out.txt");
}

TEST(ShellRedirect, QuotesAndEscapesProtect)
{
    auto r = redirect("echo \"a > b\" `c < d`");

    EXPECT_EQ(r.rest, "echo \"a > b\" `c < d`");
    EXPECT_STREQ(r.r.output, "");

    r = redirect("echo a\x18>b");
    EXPECT_EQ(r.rest, "echo a\x18>b");

    EXPECT_EQ(redirect("dir >").status, SHELL_EMPTY);

    // SETDOS /X-7: quotes protect nothing, and a quoted file name keeps its quotes.
    r = redirect("echo \"a > b\"", true);
    EXPECT_EQ(r.rest, "echo \"a");
    EXPECT_STREQ(r.r.output, "b\"");
    EXPECT_EQ(redirect("echo \"open").status, SHELL_UNBALANCED);
}

TEST(ShellExpand, EnvironmentVariables)
{
    EXPECT_EQ(expand("path is %PATH%"), "path is C:\\DOS64");
    EXPECT_EQ(expand("hello %name, bye"), "hello , bye");
    EXPECT_EQ(expand("hello %NAME, bye"), "hello World, bye");
    EXPECT_EQ(expand("%[NAME]s"), "Worlds");
    EXPECT_EQ(expand("[%EMPTY%][%NOTHERE%]"), "[][]");
    EXPECT_EQ(expand("100%% sure, 50% off"), "100% sure, 50% off");
}

TEST(ShellExpand, BatchParameters)
{
    EXPECT_EQ(expand("%0 %1 %3 [%4]"), "TEST.BAT one three []");
    EXPECT_EQ(expand("all: %&"), "all: one two three");
    EXPECT_EQ(expand("from 2: %2&"), "from 2: two three");
    EXPECT_EQ(expand("%$ (%#)"), "one two three (3)");
}

TEST(ShellExpand, InternalVariablesAndFunctions)
{
    EXPECT_EQ(expand("in %_cwd"), "in C:\\TESTS");
    EXPECT_EQ(expand("code %?"), "code 3");
    EXPECT_EQ(expand("%@len[%NAME%]"), "5");
    EXPECT_EQ(expand("%@upper[%NAME% %@len[abc]]"), "WORLD 3");
    EXPECT_EQ(expand("%@nothing[x]!"), "!");
    EXPECT_EQ(expand("%@len[open"), "error");
}

TEST(ShellExpand, BackQuotesAndEscapesProtect)
{
    EXPECT_EQ(expand("`%NAME%` %NAME%"), "`%NAME%` World");
    EXPECT_EQ(expand("\x18%NAME%"), "\x18%NAME%");

    World w;

    w.no_quotes = true;
    EXPECT_EQ(expand("`%NAME%` %NAME%", &w), "`World` World");
}

TEST(ShellExpand, NestedVariables)
{
    World w;

    w.variables["INNER"] = "%NAME%";
    w.variables["OUTER"] = "[%INNER%]";
    EXPECT_EQ(expand("%OUTER%", &w), "[World]");

    w.variables["LOOP"] = "%LOOP%";
    EXPECT_EQ(expand("%LOOP%", &w), "error") << "a variable naming itself";

    w.flat = true;
    EXPECT_EQ(expand("%OUTER%", &w), "[%INNER%]") << "SETDOS /X-4";
}

TEST(ShellExpand, SingleLetterVariablesComeFirst)
{
    World world;

    world.singles['P'] = "a:";

    EXPECT_EQ(expand("path %path;%p", &world), "path a:ath;a:");
    EXPECT_EQ(expand("%p%x", &world), "a:x");
    EXPECT_EQ(expand("%[PATH]", &world), "C:\\DOS64") << "brackets still name the whole variable";
    EXPECT_EQ(expand("%NAME", &world), "World") << "other letters are not touched";
}

TEST(ShellExpand, SyntaxCharacters)
{
    EXPECT_EQ(expand("a%+b"), "a^b");
    EXPECT_EQ(expand("a%=b"), std::string("a") + "\x18" + "b");
    EXPECT_EQ(expand("[%??]"), "[]") << "the world has no %??";
    EXPECT_EQ(expand("%_? %?"), "5 3");
}