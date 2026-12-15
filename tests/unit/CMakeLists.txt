# SPDX-License-Identifier: GPL-3.0-or-later
#
# One test executable per library, named <library>_tests.

# Adds a unit test executable and registers its tests with CTest.
#
#   dos64_add_unit_test(<name> SOURCES <files>... [LIBRARIES <libraries>...])
function(dos64_add_unit_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_LIBRARIES} GTest::gtest_main)
    gtest_discover_tests(${name})
endfunction()