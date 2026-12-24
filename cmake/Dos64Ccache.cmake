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
# ccache for DOS64's own compilations, where there is one: the target's and the host's, and those of the projects the
# build makes apart (the host tools, the SDK's runtimes and programs). Every compiler call goes through a launcher
# written in the build folder, which runs ccache with the source tree as its base directory and without the build
# folder in its hashes: the paths the compiler is given are made relative to the tree, so that a build folder and a
# worktree elsewhere share the results, also of the files compiled with -g, whose debugging information then names
# the folder that first compiled them. -DDOS64_CCACHE_BUILD=OFF compiles without it.

include_guard(GLOBAL)

option(DOS64_CCACHE_BUILD "Compile through ccache, where there is one" ON)
find_program(DOS64_CCACHE ccache)
set(DOS64_CCACHE_LAUNCHER "")

if(DOS64_CCACHE_BUILD AND DOS64_CCACHE)
    set(DOS64_CCACHE_LAUNCHER "${CMAKE_BINARY_DIR}/ccache-launcher")
    file(CONFIGURE OUTPUT "${DOS64_CCACHE_LAUNCHER}" @ONLY
         CONTENT "#!/bin/sh\nexec \"@DOS64_CCACHE@\" \"base_dir=@PROJECT_SOURCE_DIR@\" hash_dir=false \"$@\"")
    file(CHMOD "${DOS64_CCACHE_LAUNCHER}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
         WORLD_READ WORLD_EXECUTE)

    foreach(lang C CXX ASM)
        set(CMAKE_${lang}_COMPILER_LAUNCHER "${DOS64_CCACHE_LAUNCHER}")
    endforeach()
endif()