// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file gtesttest.cpp
 * @brief Tests the SDK's GoogleTest and GoogleMock on DOS64, printing "gtesttest: ok" when all is well.
 *
 * Without arguments it also checks the XML report it asks for and that a filter leaves a failing test out.
 */
#include <gmock/gmock.h>
#include <gtest/gtest-spi.h>
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

using ::testing::_;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::Return;

class Counter
{
public:
    virtual ~Counter()        = default;
    virtual int  next()       = 0;
    virtual void add(int by)  = 0;
};

class MockCounter : public Counter
{
public:
    MOCK_METHOD(int, next, (), (override));
    MOCK_METHOD(void, add, (int by), (override));
};

int twice(Counter &counter)
{
    const int first = counter.next();
    counter.add(first);
    return first + counter.next();
}

TEST(Mocks, FollowTheirExpectations)
{
    MockCounter       counter;
    ::testing::InSequence order;

    EXPECT_CALL(counter, next()).WillOnce(Return(2));
    EXPECT_CALL(counter, add(2));
    EXPECT_CALL(counter, next()).WillOnce(Return(5));

    EXPECT_EQ(twice(counter), 7);
}

TEST(Mocks, ReportAnUnmetExpectation)
{
    EXPECT_NONFATAL_FAILURE(
        {
            MockCounter counter;
            EXPECT_CALL(counter, add(_));
        },
        "never called");
}

TEST(Assertions, Fail)
{
    EXPECT_NONFATAL_FAILURE(EXPECT_EQ(2 + 2, 5), "2 + 2");
    EXPECT_FATAL_FAILURE(ASSERT_TRUE(false), "false");
}

TEST(Assertions, MatchAndThrow)
{
    const std::vector<std::string> names = {"COMMAND.COM", "KERNEL.SYS"};

    EXPECT_THAT(names, ElementsAre("COMMAND.COM", HasSubstr("KERNEL")));
    EXPECT_THROW(throw std::runtime_error("no"), std::runtime_error);
    EXPECT_NO_THROW(static_cast<void>(names.size()));
    EXPECT_DOUBLE_EQ(0.1 + 0.2, 0.3);
}

class Files : public ::testing::Test
{
protected:
    void SetUp() override { path_ = ::testing::TempDir() + "GTFILE.TMP"; }
    void TearDown() override { std::remove(path_.c_str()); }

    std::string path_;
};

TEST_F(Files, AreWrittenInTheTemporaryDirectory)
{
    std::ofstream(path_) << "DOS64";

    std::string read;
    std::ifstream(path_) >> read;
    EXPECT_EQ(read, "DOS64");
}

TEST(Output, IsCaptured)
{
    ::testing::internal::CaptureStdout();
    std::printf("from stdio, ");
    std::cout << "from a stream" << std::flush;
    EXPECT_EQ(::testing::internal::GetCapturedStdout(), "from stdio, from a stream");

    ::testing::internal::CaptureStderr();
    std::fprintf(stderr, "on stderr");
    EXPECT_EQ(::testing::internal::GetCapturedStderr(), "on stderr");
}

class Squares : public ::testing::TestWithParam<int>
{
};

TEST_P(Squares, AreNotNegative) { EXPECT_GE(GetParam() * GetParam(), 0); }

INSTANTIATE_TEST_SUITE_P(Some, Squares, ::testing::Values(-3, 0, 12));

template <typename T> class Numbers : public ::testing::Test
{
};

using Types = ::testing::Types<int, long long, double>;
TYPED_TEST_SUITE(Numbers, Types);

TYPED_TEST(Numbers, AddZero) { EXPECT_EQ(static_cast<TypeParam>(7) + TypeParam{}, static_cast<TypeParam>(7)); }

// Left out by the filter main() sets.
TEST(Filtered, Fails) { FAIL() << "the filter let this one through"; }

} // namespace

int main(int argc, char **argv)
{
    const bool checking = argc < 2;

    if(checking)
    {
        GTEST_FLAG_SET(filter, "-Filtered.*");
        GTEST_FLAG_SET(output, "xml:GTEST.XML");
    }

    ::testing::InitGoogleMock(&argc, argv);

    if(RUN_ALL_TESTS() != 0) return 1;

    if(checking)
    {
        std::stringstream report;
        report << std::ifstream("GTEST.XML").rdbuf();

        if(report.str().find("tests=\"12\" failures=\"0\"") == std::string::npos)
        {
            std::printf("gtesttest: GTEST.XML is not the report\n%s", report.str().c_str());
            return 1;
        }

        std::remove("GTEST.XML");
    }

    std::printf("gtesttest: ok\n");
    return 0;
}