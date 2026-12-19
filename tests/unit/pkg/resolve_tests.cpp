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
 * @file resolve_tests.cpp
 * @brief Tests of resolving packages: what installing takes, in which order, and what stands in the way of
 * installing or removing.
 */

#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <vector>

#include <pkg/resolve.h>

namespace
{
/** Packages written as "NAME VERSION : DEPENDS ! CONFLICTS". */
struct Set
{
    std::vector<pkg_info>                    infos;
    std::vector<std::vector<pkg_dependency>> lists;

    explicit Set(std::initializer_list<const char *> packages)
    {
        lists.reserve(packages.size() * 2);

        for(const char *p : packages)
        {
            std::string text = p, depends, conflicts;
            pkg_info    info{};
            size_t      colon = text.find(':'), bang = text.find('!');

            if(bang != std::string::npos) conflicts = text.substr(bang + 1), text = text.substr(0, bang);
            if(colon != std::string::npos) depends = text.substr(colon + 1), text = text.substr(0, colon);

            std::sscanf(text.c_str(), "%31s %31s", info.name, info.version);
            info.depends   = add(depends, &info.depend_count);
            info.conflicts = add(conflicts, &info.conflict_count);
            infos.push_back(info);
        }
    }

    const pkg_dependency *add(const std::string &text, uint32_t *count)
    {
        pkg_dependency *list;

        EXPECT_TRUE(pkg_dependencies_parse(text.c_str(), &list, count)) << text;
        lists.emplace_back(list, list + *count);
        std::free(list);
        return lists.back().data();
    }
};

std::string install(const Set &available, const Set &installed, std::initializer_list<const char *> wanted,
                    pkg_resolve_status expected = PKG_RESOLVE_OK, pkg_problem *problem = nullptr)
{
    std::vector<const char *> names(wanted);
    std::vector<uint32_t>     order(available.infos.size() + 1);
    uint32_t                  count;
    pkg_problem               p;

    EXPECT_EQ(pkg_resolve_install(available.infos.data(), (uint32_t)available.infos.size(), installed.infos.data(),
                                  (uint32_t)installed.infos.size(), names.data(), (uint32_t)names.size(), order.data(),
                                  &count, &p),
              expected);

    if(problem) *problem = p;

    std::string result;

    for(uint32_t i = 0; i < count; i++)
        result +=
            (i ? " " : "") + std::string(available.infos[order[i]].name) + "-" + available.infos[order[i]].version;

    return result;
}
}  // namespace

TEST(PkgResolve, NeedsComeFirst)
{
    Set available{"A 1 : B, C >= 2", "B 1 : C", "C 1", "C 2", "C 3", "D 1"};
    Set none{};

    // The newest C, which is 3, meets both needs.
    EXPECT_EQ(install(available, none, {"A"}), "C-3 B-1 A-1");
    EXPECT_EQ(install(available, none, {"d", "A"}), "D-1 C-3 B-1 A-1");
}

TEST(PkgResolve, InstalledNeedsAreMet)
{
    Set available{"A 1 : B >= 1", "B 1", "B 2"};
    Set has_b{"B 1"};

    EXPECT_EQ(install(available, has_b, {"A"}), "A-1");

    // An installed version that is too old is upgraded.
    Set needs_new{"A 2 : B >= 2", "B 1", "B 2"};

    EXPECT_EQ(install(needs_new, has_b, {"A"}), "B-2 A-2");

    // A wanted package is taken in its newest version, installed or not.
    EXPECT_EQ(install(available, has_b, {"B"}), "B-2");
}

TEST(PkgResolve, Missing)
{
    Set         available{"A 1 : B", "C 1 : D >= 2", "D 1"};
    Set         none{};
    pkg_problem p;
    char        message[256];

    install(available, none, {"A"}, PKG_RESOLVE_MISSING, &p);
    EXPECT_STREQ(p.package, "B");
    EXPECT_STREQ(p.by, "A");
    pkg_resolve_message(PKG_RESOLVE_MISSING, &p, message, sizeof(message));
    EXPECT_STREQ(message, "A needs B, which no repository has");

    install(available, none, {"C"}, PKG_RESOLVE_VERSION, &p);
    pkg_resolve_message(PKG_RESOLVE_VERSION, &p, message, sizeof(message));
    EXPECT_STREQ(message, "C needs D >= 2, which no repository has in that version");

    install(available, none, {"Z"}, PKG_RESOLVE_MISSING, &p);
    pkg_resolve_message(PKG_RESOLVE_MISSING, &p, message, sizeof(message));
    EXPECT_STREQ(message, "No repository has Z");
}

TEST(PkgResolve, Conflicts)
{
    Set         available{"A 1 ! B", "B 1", "C 1 : B", "E 1 ! F < 2", "F 2"};
    Set         none{}, has_b{"B 1"}, has_a{"A 1 ! B"};
    pkg_problem p;

    install(available, has_b, {"A"}, PKG_RESOLVE_CONFLICT, &p);
    EXPECT_STREQ(p.package, "A");
    EXPECT_STREQ(p.by, "B");

    // The other way round: B, wanted, conflicts with the installed A.
    install(available, has_a, {"B"}, PKG_RESOLVE_CONFLICT);

    // Between two to install.
    install(available, none, {"A", "C"}, PKG_RESOLVE_CONFLICT);

    // A conflict with versions below 2 does not touch version 2.
    EXPECT_EQ(install(available, none, {"E", "F"}), "E-1 F-2");
}

TEST(PkgResolve, UpgradesKeepWhatOthersNeed)
{
    Set         available{"B 2"};
    Set         installed{"A 1 : B < 2", "B 1"};
    pkg_problem p;

    install(available, installed, {"B"}, PKG_RESOLVE_VERSION, &p);
    EXPECT_STREQ(p.package, "B");
    EXPECT_STREQ(p.by, "A");
}

TEST(PkgResolve, Cycles)
{
    Set available{"A 1 : B", "B 1 : A"};
    Set none{};

    EXPECT_EQ(install(available, none, {"A"}), "B-1 A-1");
}

TEST(PkgResolve, Removing)
{
    Set         installed{"DOS64 0.01", "SDK 0.01 : DOS64", "DEMOS 1", "TOOLS 1 : SDK >= 0.01"};
    pkg_problem p;
    char        message[256];

    EXPECT_EQ(pkg_resolve_remove(installed.infos.data(), 4, "dos64", &p), PKG_RESOLVE_PROTECTED);
    pkg_resolve_message(PKG_RESOLVE_PROTECTED, &p, message, sizeof(message));
    EXPECT_STREQ(message, "dos64 is DOS64 itself, which can be upgraded but not removed");

    EXPECT_EQ(pkg_resolve_remove(installed.infos.data(), 4, "SDK", &p), PKG_RESOLVE_NEEDED);
    EXPECT_STREQ(p.by, "TOOLS");
    EXPECT_EQ(pkg_resolve_remove(installed.infos.data(), 4, "TOOLS", &p), PKG_RESOLVE_OK);
    EXPECT_EQ(pkg_resolve_remove(installed.infos.data(), 4, "DEMOS", &p), PKG_RESOLVE_OK);
    EXPECT_EQ(pkg_resolve_remove(installed.infos.data(), 4, "NONE", &p), PKG_RESOLVE_NOT_INSTALLED);
}