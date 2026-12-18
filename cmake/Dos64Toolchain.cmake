# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# DOS64's clang and lld for the host, which know x86_64-pc-dos64 (D123, D124), made before the target build's project()
# so that the toolchain file finds its compiler.
#
# They are built from LLVM's sources with DOS64's patches to llvm, clang and lld (sdk/<project>/patches and overlay),
# once for every build directory, in DOS64_TOOLCHAIN_DIR (<source>/build/toolchain by default): clang, lld and clang's
# headers installed in its bin and lib, LLVM's build, whose TableGen the SDK's LLVM for DOS64 runs, in its build. They
# are made again when a patch or an overlay changes, or LLVM's commit does; a lock keeps two configurations from making
# them at once. The first time takes a while: it is a build of clang and lld.

include_guard(GLOBAL)

set(DOS64_TOOLCHAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../build/toolchain" CACHE PATH
    "DOS64's clang and lld for the host, which every build directory shares")
get_filename_component(DOS64_TOOLCHAIN_DIR "${DOS64_TOOLCHAIN_DIR}" ABSOLUTE)

# The preparation script runs in a function of its own, so that its variables stay there, rather than in its own
# process, whose command line would split the list of projects.
function(dos64_prepare_toolchain_source SOURCE DESTINATION SDK PROJECTS)
    include("${SDK}/cmake/PrepareLlvmSource.cmake")
endfunction()

function(dos64_make_toolchain)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
    get_filename_component(root "${root}" ABSOLUTE)
    set(llvm_project "${root}/third_party/llvm-project")
    set(projects llvm clang lld)
    set(directory "${DOS64_TOOLCHAIN_DIR}")

    if(NOT EXISTS "${llvm_project}/llvm/CMakeLists.txt")
        message(FATAL_ERROR "DOS64's toolchain needs the llvm-project submodule: "
                            "git submodule update --init third_party/llvm-project")
    endif()

    # What the toolchain is made from: LLVM's commit, DOS64's changes, and this script with the source preparation.
    execute_process(COMMAND git -C "${llvm_project}" rev-parse HEAD OUTPUT_VARIABLE state
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(inputs "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" "${root}/sdk/cmake/PrepareLlvmSource.cmake")

    foreach(project IN LISTS projects)
        file(GLOB_RECURSE changes "${root}/sdk/${project}/*")
        list(APPEND inputs ${changes})
    endforeach()

    list(SORT inputs)

    foreach(input IN LISTS inputs)
        file(SHA256 "${input}" hash)
        file(RELATIVE_PATH name "${root}" "${input}")
        string(APPEND state "\n${name} ${hash}")
    endforeach()

    # A change to any of them configures the target build again, which makes the toolchain again.
    set_property(DIRECTORY "${CMAKE_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${inputs})

    file(MAKE_DIRECTORY "${directory}")
    file(LOCK "${directory}/.lock" GUARD FUNCTION TIMEOUT 7200)

    set(stamp "${directory}/.dos64-toolchain")
    set(have "")

    if(EXISTS "${stamp}")
        file(READ "${stamp}" have)
    endif()

    if(have STREQUAL state AND EXISTS "${directory}/bin/clang" AND EXISTS "${directory}/bin/ld.lld")
        return()
    endif()

    message(STATUS "Making DOS64's clang and lld for the host in ${directory}: this takes a while")

    dos64_prepare_toolchain_source("${llvm_project}" "${directory}/llvm-src" "${root}/sdk" "${projects}")

    # The host's clang and lld build it: DOS64 is built with Clang and LLVM only.
    find_program(DOS64_HOST_CLANG NAMES clang REQUIRED)
    find_program(DOS64_HOST_CLANGXX NAMES clang++ REQUIRED)
    find_program(DOS64_HOST_LLD NAMES ld.lld REQUIRED)
    find_program(DOS64_CCACHE ccache)
    set(ccache "")

    if(DOS64_CCACHE)
        set(ccache -DLLVM_CCACHE_BUILD=ON)
    endif()

    # Lists go in an initial cache: execute_process would split them into separate arguments.
    file(WRITE "${directory}/lists.cmake"
         "set(LLVM_ENABLE_PROJECTS \"clang;lld\" CACHE STRING \"\" FORCE)\n"
         "set(LLVM_DISTRIBUTION_COMPONENTS \"clang;lld;clang-resource-headers\" CACHE STRING \"\" FORCE)\n")

    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${directory}/llvm-src/llvm" -B "${directory}/build" -G Ninja
                -C "${directory}/lists.cmake"
                -DCMAKE_BUILD_TYPE=Release
                "-DCMAKE_C_COMPILER=${DOS64_HOST_CLANG}"
                "-DCMAKE_CXX_COMPILER=${DOS64_HOST_CLANGXX}"
                -DLLVM_USE_LINKER=lld
                "-DCMAKE_INSTALL_PREFIX=${directory}"
                -DLLVM_TARGETS_TO_BUILD=X86
                -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-pc-dos64
                -DLLVM_INCLUDE_TESTS=OFF
                -DLLVM_INCLUDE_EXAMPLES=OFF
                -DLLVM_INCLUDE_BENCHMARKS=OFF
                -DLLVM_INCLUDE_DOCS=OFF
                -DLLVM_ENABLE_ZLIB=OFF
                -DLLVM_ENABLE_ZSTD=OFF
                -DLLVM_ENABLE_LIBXML2=OFF
                -DCLANG_ENABLE_STATIC_ANALYZER=OFF
                -DCLANG_ENABLE_OBJC_REWRITER=OFF
                ${ccache}
        RESULT_VARIABLE result)

    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Configuring DOS64's toolchain failed")
    endif()

    foreach(target distribution llvm-tblgen clang-tblgen llvm-min-tblgen install-distribution-stripped)
        execute_process(COMMAND "${CMAKE_COMMAND}" --build "${directory}/build" --target ${target}
                        RESULT_VARIABLE result)

        if(NOT result EQUAL 0)
            message(FATAL_ERROR "Building DOS64's toolchain failed (${target})")
        endif()
    endforeach()

    file(WRITE "${stamp}" "${state}")
endfunction()

dos64_make_toolchain()