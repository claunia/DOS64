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
 * @file sdk_reference_tests.cpp
 * @brief The SDK's reference against <dos64.h> and <dos64/tls.h> (D273), and against <ioctl.h> (D302).
 *
 * The header's functions are its lines that declare one named dos64_ and followed by a parenthesis, and the IOCTL
 * functions <ioctl.h> numbers, its DOS64_IOCTL_ constants; an entry is a section with the role "function" in docs/sdk,
 * its title the names it describes, separated by commas. Every function has an entry or a line in docs/sdk/pending.txt,
 * not both, and every entry and line names one of the headers'.
 *
 * Every field of a structure the SDK's functions take is named in the reference, written as `field`: the structures
 * <dos64/syscalls.h> and <dos64.h> name with a typedef that <dos64.h> or <dos64/tls.h> names, and those they hold.
 * Fields named reserved are left out.
 *
 * Every system call of <dos64/syscalls.h>, each DOS64_SYS_ constant with a number, has a function in libdos64: its
 * sources name it outside their comments. The calls programs never make themselves are left out.
 */

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string read(const std::filesystem::path &path)
{
    std::ifstream     in(path);
    std::stringstream text;

    text << in.rdbuf();
    return text.str();
}

std::set<std::string> header_functions()
{
    static const std::regex declaration(
        R"(^\s+(?:static\s+inline\s+)?(?:_Noreturn\s+)?[A-Za-z_][\w\s\*]*?\b(dos64_\w+)\s*\()");
    std::set<std::string> names;
    std::smatch           match;

    for(const char *header : {DOS64_HEADER, DOS64_TLS_HEADER})
    {
        std::istringstream lines(read(header));

        for(std::string line; std::getline(lines, line);)
        {
            const auto first = line.find_first_not_of(" \t");

            if(first == std::string::npos || line[first] == '#' || line.compare(first, 2, "//") == 0 ||
               line[first] == '*' || line.compare(first, 2, "/*") == 0)
                continue;

            if(std::regex_search(line, match, declaration)) names.insert(match[1]);
        }
    }

    return names;
}

/** The IOCTL functions of <ioctl.h>: its DOS64_IOCTL_ constants, each with a number. */
std::set<std::string> header_ioctls()
{
    static const std::regex function(R"(^#define\s+(DOS64_IOCTL_\w+)\s)");
    std::set<std::string>   names;
    std::istringstream      lines(read(DOS64_IOCTL_HEADER));
    std::smatch             match;

    for(std::string line; std::getline(lines, line);)
        if(std::regex_search(line, match, function)) names.insert(match[1]);

    return names;
}

/** The names of the entries: the title after each [.function] line. */
std::multiset<std::string> documented()
{
    std::multiset<std::string> names;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_SDK_DOCS))
    {
        if(file.path().extension() != ".adoc") continue;

        std::istringstream lines(read(file.path()));
        bool               entry = false;

        for(std::string line; std::getline(lines, line);)
        {
            if(line.rfind("[.function", 0) == 0)
            {
                entry = true;
                continue;
            }

            if(!entry || line.rfind("=", 0) != 0) continue;

            entry = false;

            std::string        title = line.substr(line.find_first_not_of('=')), name;
            std::istringstream parts(title);

            while(std::getline(parts, name, ','))
            {
                name.erase(0, name.find_first_not_of(" \t"));
                name.erase(name.find_last_not_of(" \t\r()") + 1);
                names.insert(name);
            }
        }
    }

    return names;
}

std::set<std::string> pending()
{
    std::set<std::string> names;
    std::istringstream    lines(read(std::filesystem::path(DOS64_SDK_DOCS) / "pending.txt"));

    for(std::string line; std::getline(lines, line);)
        if(!line.empty() && line[0] != '#') names.insert(line);

    return names;
}

/** The text of a header without its comments. */
std::string without_comments(const std::string &text)
{
    static const std::regex comments(R"(/\*[\s\S]*?\*/|//[^\n]*)");

    return std::regex_replace(text, comments, " ");
}

/** A structure a header names with a typedef: its declarations, and the names of its fields, nested ones' included. */
struct structure
{
    std::string              body;
    std::vector<std::string> fields;
};

std::map<std::string, structure> header_structures(const std::string &text)
{
    static const std::regex          start(R"(typedef\s+(?:struct|union)\s*\w*\s*\{)");
    static const std::regex          name(R"(^\s*(\w+))");
    static const std::regex          identifier(R"((\w+)\s*$)");
    static const std::regex          noise(R"(\[[^\]]*\]|:\s*\d+|\bstruct\b|\bunion\b)");
    std::map<std::string, structure> structures;

    for(auto it = std::sregex_iterator(text.begin(), text.end(), start); it != std::sregex_iterator(); ++it)
    {
        size_t at = it->position() + it->length(), end = at;

        for(int depth = 1; depth && end < text.size(); end++) depth += text[end] == '{' ? 1 : text[end] == '}' ? -1 : 0;

        std::smatch matched;
        std::string after = text.substr(end, 128);

        if(!std::regex_search(after, matched, name)) continue;

        structure &s = structures[matched[1]];

        s.body = text.substr(at, end - 1 - at);

        // A nested structure's braces end a declaration, so that its fields and its own name are fields too.
        std::string declarations = s.body;

        for(char &c : declarations)
            if(c == '{' || c == '}') c = ';';

        std::istringstream statements(std::regex_replace(declarations, noise, " "));

        for(std::string statement; std::getline(statements, statement, ';');)
        {
            std::istringstream declarators(statement);

            for(std::string declarator; std::getline(declarators, declarator, ',');)
            {
                std::smatch field;

                if(std::regex_search(declarator, field, identifier)) s.fields.push_back(field[1]);
            }
        }
    }

    return structures;
}

/** The system calls of <dos64/syscalls.h>: its DOS64_SYS_ constants, each with a number. */
std::set<std::string> header_syscalls()
{
    static const std::regex call(R"(^#define\s+(DOS64_SYS_\w+)\s+0x)");
    std::set<std::string>   names;
    std::istringstream      lines(read(DOS64_SYSCALLS_HEADER));
    std::smatch             match;

    for(std::string line; std::getline(lines, line);)
        if(std::regex_search(line, match, call)) names.insert(match[1]);

    return names;
}

}  // namespace

TEST(SdkReference, FindsTheHeaderFunctions)
{
    const auto functions = header_functions();

    EXPECT_GT(functions.size(), 200u);
    EXPECT_TRUE(functions.count("dos64_open"));
    EXPECT_TRUE(functions.count("dos64_syscall"));
    EXPECT_TRUE(functions.count("dos64_exit"));
    EXPECT_TRUE(functions.count("dos64_tls_connect"));
    EXPECT_TRUE(functions.count("dos64_tls_ca_file"));
}

TEST(SdkReference, FindsTheIoctls)
{
    const auto ioctls = header_ioctls();

    EXPECT_GT(ioctls.size(), 15u);
    EXPECT_TRUE(ioctls.count("DOS64_IOCTL_GET_INFO"));
    EXPECT_TRUE(ioctls.count("DOS64_IOCTL_DISK_INFO"));
    EXPECT_FALSE(ioctls.count("DOS64_IOCTL_H"));
}

TEST(SdkReference, EveryFunctionHasAnEntryOrIsPending)
{
    auto       functions = header_functions();
    const auto entries   = documented();
    const auto waiting   = pending();

    functions.merge(header_ioctls());

    for(const auto &name : functions)
        EXPECT_TRUE(entries.count(name) || waiting.count(name))
            << name << " has no entry in docs/sdk, nor a line in pending.txt";

    for(const auto &name : waiting)
    {
        EXPECT_TRUE(functions.count(name)) << name << " in pending.txt is not a function of the SDK's headers";
        EXPECT_FALSE(entries.count(name)) << name << " has an entry: take it out of pending.txt";
    }

    for(const auto &name : entries)
    {
        EXPECT_TRUE(functions.count(name)) << "the entry " << name << " is not a function of the SDK's headers";
        EXPECT_EQ(entries.count(name), 1u) << name << " has more than one entry";
    }
}

TEST(SdkReference, EveryFieldIsNamed)
{
    const std::string     functions  = without_comments(read(DOS64_HEADER) + read(DOS64_TLS_HEADER));
    auto                  structures = header_structures(without_comments(read(DOS64_SYSCALLS_HEADER)));
    std::set<std::string> used;
    std::string           docs;
    size_t                count = 0;

    structures.merge(header_structures(without_comments(read(DOS64_HEADER))));

    for(const auto &file : std::filesystem::directory_iterator(DOS64_SDK_DOCS))
        if(file.path().extension() == ".adoc") docs += read(file.path());

    // The structures the functions name, then those that these hold, until no more are found.
    for(const auto &[name, s] : structures)
        if(std::regex_search(functions, std::regex("\\b" + name + "\\b"))) used.insert(name);

    while(count != used.size())
    {
        count = used.size();

        for(const auto &[name, s] : structures)
            for(const auto &holder : std::set<std::string>(used))
                if(std::regex_search(structures[holder].body, std::regex("\\b" + name + "\\b"))) used.insert(name);
    }

    EXPECT_GT(used.size(), 70u);
    EXPECT_TRUE(used.count("dos64_time"));

    for(const auto &name : used)
        for(const auto &field : structures[name].fields)
            if(field.rfind("reserved", 0) != 0)
                EXPECT_NE(docs.find("`" + field + "`"), std::string::npos)
                    << name << "." << field << " is not named in docs/sdk";
}

TEST(SdkReference, EverySystemCallHasAFunction)
{
    // How the kernel's callbacks return to it, through the code it gives them: no program makes it itself.
    static const std::set<std::string> internal = {"DOS64_SYS_CALLBACK_RETURN"};
    static const std::regex            name_in(R"(\bDOS64_SYS_\w+)");
    const auto                         calls = header_syscalls();
    std::set<std::string>              named;

    for(const auto &file : std::filesystem::directory_iterator(DOS64_LIBDOS64_SOURCES))
    {
        if(file.path().extension() != ".c") continue;

        const std::string text = without_comments(read(file.path()));

        for(auto it = std::sregex_iterator(text.begin(), text.end(), name_in); it != std::sregex_iterator(); ++it)
            named.insert(it->str());
    }

    EXPECT_GT(calls.size(), 300u);
    EXPECT_TRUE(calls.count("DOS64_SYS_EXIT"));

    for(const auto &name : internal) EXPECT_TRUE(calls.count(name)) << name << " is no longer a system call";

    for(const auto &name : calls)
        if(!internal.count(name)) EXPECT_TRUE(named.count(name)) << name << " has no function in libdos64";
}