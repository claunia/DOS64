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
# Unit tests of the IFS manager (D392): the kernel's router (kernel/src/fs/ifs.c) with a fake file system driver, its
# FSDs loaded from files and their instances, and drivers/fs's adapter from the FS_* entry points to lib/fs on the
# filesystem tests' images, with the FSH_* helpers the tests give it; and DOS64's network FS_FSCTL functions as the
# kernel passes them (net/core/netctl.c).

set(kernel "${PROJECT_SOURCE_DIR}/kernel")

dos64_add_unit_test(ifs_router_tests SOURCES router_tests.cpp "${kernel}/src/fs/ifs.c" LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_router_tests PRIVATE "${kernel}/src" "${kernel}/include")

dos64_add_unit_test(ifs_instance_tests SOURCES instance_tests.cpp "${kernel}/src/fs/ifs.c"
                    LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_instance_tests PRIVATE "${kernel}/src" "${kernel}/include")

dos64_add_unit_test(ifs_adapter_tests
    SOURCES adapter_tests.cpp "${kernel}/src/fs/ifs.c" "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c"
    LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_adapter_tests PRIVATE "${kernel}/src" "${kernel}/include"
                                                     "${PROJECT_SOURCE_DIR}/drivers/fs"
                                                     "${PROJECT_SOURCE_DIR}/tests/unit/fs")
target_compile_definitions(ifs_adapter_tests PRIVATE DOS64_FS_IMAGES="${CMAKE_CURRENT_BINARY_DIR}/../fs/images")
add_dependencies(ifs_adapter_tests fs_test_images)

dos64_add_unit_test(ifs_netctl_tests SOURCES netctl_tests.cpp "${kernel}/src/fs/ifs.c"
                    "${PROJECT_SOURCE_DIR}/net/core/netctl.c" LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_netctl_tests PRIVATE "${kernel}/src" "${kernel}/include" "${PROJECT_SOURCE_DIR}/net")

# Short names in a double-byte code page with the kernel's pairs: lib/nls's dbcs.c built here as in an FSD, with
# NLS_DBCS_SYSTEM, takes the place of the library's, and drivers/fs/dbcs.c asks the test's FSH_QSYSINFO for them.
set(nls_dbcs "${PROJECT_SOURCE_DIR}/lib/nls/src/dbcs.c")

dos64_add_unit_test(ifs_dbcs_tests
    SOURCES dbcs_tests.cpp "${kernel}/src/fs/ifs.c" "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c"
            "${PROJECT_SOURCE_DIR}/drivers/fs/dbcs.c" "${nls_dbcs}"
    LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_dbcs_tests PRIVATE "${kernel}/src" "${kernel}/include"
                                                  "${PROJECT_SOURCE_DIR}/drivers/fs"
                                                  "${PROJECT_SOURCE_DIR}/tests/unit/fs")
target_compile_definitions(ifs_dbcs_tests PRIVATE DOS64_FS_IMAGES="${CMAKE_CURRENT_BINARY_DIR}/../fs/images"
                                                  DOS64_DBCS_SYS="${DOS64_DBCS_SYS}")
set_source_files_properties("${nls_dbcs}" DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" PROPERTIES
                            COMPILE_DEFINITIONS NLS_DBCS_SYSTEM)
add_dependencies(ifs_dbcs_tests fs_test_images dos64_dbcs_sys)

# The mini drivers' build: the adapter with FSD_MINI and lib/fs's drivers with FS_READ_ONLY_BUILD, which take the place
# of the library's.
set(lib_fs "${PROJECT_SOURCE_DIR}/lib/fs/src")

dos64_add_unit_test(ifs_mini_tests
    SOURCES mini_tests.cpp "${kernel}/src/fs/ifs.c" "${PROJECT_SOURCE_DIR}/drivers/fs/fsd.c" "${lib_fs}/fat.c"
            "${lib_fs}/exfat.c" "${lib_fs}/iso9660.c"
    LIBRARIES dos64_base dos64_fs)
target_include_directories(ifs_mini_tests PRIVATE "${kernel}/src" "${kernel}/include" "${PROJECT_SOURCE_DIR}/drivers/fs"
                                                  "${PROJECT_SOURCE_DIR}/tests/unit/fs")
target_compile_definitions(ifs_mini_tests PRIVATE DOS64_FS_IMAGES="${CMAKE_CURRENT_BINARY_DIR}/../fs/images" FSD_MINI
                                                  FS_READ_ONLY_BUILD)
add_dependencies(ifs_mini_tests fs_test_images)

# <dos64/ifs.h> and <dos64/driver.h> declare the kernel's exports, whose __declspec the host has no use for; the tests
# define the FSH_* helpers as the kernel does.
foreach(test ifs_router_tests ifs_instance_tests ifs_adapter_tests ifs_netctl_tests ifs_dbcs_tests ifs_mini_tests)
    target_compile_definitions(${test} PRIVATE DOS64_KERNEL_BUILD=1)
    target_compile_options(${test} PRIVATE -fdeclspec -Wno-ignored-attributes)
endforeach()