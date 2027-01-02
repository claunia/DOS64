# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The DOS64 SDK: its sysroot, built from LLVM's runtimes with DOS64's operating system layer, and its samples.
#
# The sysroot goes to <build>/sdk/sysroot. LLVM libc and compiler-rt's builtins come from the llvm-project submodule,
# with libc copied and given DOS64's patches and overlay (libc/); libdos64 adds the syscall wrappers. Each is an
# external project configured with the SDK's own toolchain file (cmake/dos64-toolchain.cmake), the way programs built
# with the SDK are. Building LLVM libc's headers needs a Python with PyYAML.

option(DOS64_BUILD_SDK "Build the SDK's sysroot and its sample programs" ON)

if(NOT DOS64_BUILD_SDK)
    return()
endif()

include(ExternalProject)

set(DOS64_SDK_DIR "${CMAKE_BINARY_DIR}/sdk" CACHE INTERNAL "Where the SDK is built")
set(DOS64_SYSROOT "${DOS64_SDK_DIR}/sysroot" CACHE INTERNAL "The DOS64 SDK's sysroot")
set(DOS64_SDK_TOOLCHAIN "${CMAKE_CURRENT_SOURCE_DIR}/cmake/dos64-toolchain.cmake" CACHE INTERNAL "")
set(llvm_project "${PROJECT_SOURCE_DIR}/third_party/llvm-project")
set(llvm_source "${DOS64_SDK_DIR}/llvm-src")

if(NOT EXISTS "${llvm_project}/libc/CMakeLists.txt")
    message(FATAL_ERROR "The SDK needs the llvm-project submodule: "
                        "git submodule update --init third_party/llvm-project")
endif()

# LLVM libc makes its headers with a Python script that needs PyYAML.
find_program(DOS64_SDK_PYTHON NAMES python3 PATHS /usr/bin NO_DEFAULT_PATH)

if(NOT DOS64_SDK_PYTHON)
    find_program(DOS64_SDK_PYTHON NAMES python3 REQUIRED)
endif()

execute_process(COMMAND "${DOS64_SDK_PYTHON}" -c "import yaml" RESULT_VARIABLE no_yaml OUTPUT_QUIET ERROR_QUIET)

if(no_yaml)
    message(FATAL_ERROR "${DOS64_SDK_PYTHON} lacks PyYAML, which LLVM libc needs; install it or set DOS64_SDK_PYTHON")
endif()

# The LLVM source tree, remade when DOS64's patches or overlays change.
set(changed_projects libc compiler-rt libunwind libcxxabi libcxx llvm clang lld)
set(changes "")

foreach(project IN LISTS changed_projects)
    file(GLOB_RECURSE project_changes CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${project}/*")
    list(APPEND changes ${project_changes})
endforeach()

set(source_stamp "${DOS64_SDK_DIR}/llvm-src.stamp")

add_custom_command(OUTPUT "${source_stamp}"
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${llvm_project}" "-DDESTINATION=${llvm_source}"
            "-DSDK=${CMAKE_CURRENT_SOURCE_DIR}" "-DPROJECTS=${changed_projects}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PrepareLlvmSource.cmake"
    COMMAND "${CMAKE_COMMAND}" -E touch "${source_stamp}"
    DEPENDS ${changes} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/PrepareLlvmSource.cmake"
    COMMENT "Preparing LLVM's sources for the DOS64 SDK"
    VERBATIM)

add_custom_target(sdk-llvm-source DEPENDS "${source_stamp}")

# DOS64's public syscall header, which the C library's operating system layer uses too.
set(syscalls_header "${DOS64_SYSROOT}/include/dos64/syscalls.h")

add_custom_command(OUTPUT "${syscalls_header}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/kernel/include/dos64/syscalls.h"
            "${syscalls_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/dos64/syscalls.h"
    VERBATIM)

# <ioctl.h>, the IOCTL functions' numbers and structures, which <dos64/syscalls.h> includes (D302).
set(ioctl_header "${DOS64_SYSROOT}/include/ioctl.h")

add_custom_command(OUTPUT "${ioctl_header}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/kernel/include/ioctl.h" "${ioctl_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/ioctl.h"
    VERBATIM)

# What drivers build against: the driver interface, the hardware IDs it declares, the installable file systems'
# interface (D392) and the kernel's import library.
set(driver_header "${DOS64_SYSROOT}/include/dos64/driver.h")
set(hwids_header "${DOS64_SYSROOT}/include/dos64/hwids.h")
set(ifs_header "${DOS64_SYSROOT}/include/dos64/ifs.h")
set(kernel_import_library "${DOS64_SYSROOT}/lib/dos64krnl.lib")

add_custom_command(OUTPUT "${driver_header}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/kernel/include/dos64/driver.h"
            "${driver_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/dos64/driver.h"
    VERBATIM)

add_custom_command(OUTPUT "${hwids_header}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/kernel/include/dos64/hwids.h"
            "${hwids_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/dos64/hwids.h"
    VERBATIM)

add_custom_command(OUTPUT "${ifs_header}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${PROJECT_SOURCE_DIR}/kernel/include/dos64/ifs.h" "${ifs_header}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/dos64/ifs.h"
    VERBATIM)

add_custom_command(OUTPUT "${kernel_import_library}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${DOS64_KERNEL_IMPORT_LIBRARY}" "${kernel_import_library}"
    DEPENDS kernel
    VERBATIM)

# The same calls for programs written in assembly with NASM (D265): dos64/syscalls.inc, made from syscalls.h with the
# structures' layouts from the SDK's clang, with <ioctl.h>'s. dos64/dos64.inc, libdos64's, includes it.
find_program(DOS64_PYTHON NAMES python3 REQUIRED)
set(syscalls_include "${DOS64_SYSROOT}/include/dos64/syscalls.inc")

add_custom_command(OUTPUT "${syscalls_include}"
    COMMAND "${DOS64_PYTHON}" "${PROJECT_SOURCE_DIR}/tools/sdk/mkinc.py"
            --header "${PROJECT_SOURCE_DIR}/kernel/include/dos64/syscalls.h"
            --header "${PROJECT_SOURCE_DIR}/kernel/include/ioctl.h" --clang "${DOS64_SDK_HOST}/bin/clang"
            --output "${syscalls_include}"
    DEPENDS "${PROJECT_SOURCE_DIR}/kernel/include/dos64/syscalls.h" "${PROJECT_SOURCE_DIR}/kernel/include/ioctl.h"
            "${PROJECT_SOURCE_DIR}/tools/sdk/mkinc.py"
    COMMENT "Making dos64/syscalls.inc"
    VERBATIM)

add_custom_target(sdk-headers DEPENDS "${syscalls_header}" "${ioctl_header}" "${driver_header}" "${hwids_header}"
                                      "${ifs_header}"
                                      "${kernel_import_library}" "${syscalls_include}")

# clang and lld for the host, which know DOS64's triple, x86_64-pc-dos64 (D123): cmake/Dos64Toolchain.cmake makes
# them once for every build directory, before the target build is configured (D124). Everything the SDK builds is
# compiled with them, and LLVM's build for DOS64 runs their TableGen.
#
# The SDK's projects see it at <build>/sdk/host, a link to it: their compiler's path stays the same wherever the
# toolchain is, so that moving it does not compile them all again.
set(DOS64_SDK_HOST "${DOS64_SDK_DIR}/host" CACHE INTERNAL "The host's clang and lld for DOS64")
set(host_llvm_binary "${DOS64_TOOLCHAIN_DIR}/build")

if(EXISTS "${DOS64_SDK_HOST}" AND NOT IS_SYMLINK "${DOS64_SDK_HOST}")
    message(FATAL_ERROR "${DOS64_SDK_HOST} is left from an earlier build, which built clang there: remove it, and "
                        "${DOS64_SDK_DIR}/host-llvm-build with it, so that the SDK links the shared toolchain there")
endif()

set(host_target "")

if(IS_SYMLINK "${DOS64_SDK_HOST}")
    file(READ_SYMLINK "${DOS64_SDK_HOST}" host_target)
endif()

if(NOT host_target STREQUAL DOS64_TOOLCHAIN_DIR)
    file(REMOVE "${DOS64_SDK_HOST}")
    file(CREATE_LINK "${DOS64_TOOLCHAIN_DIR}" "${DOS64_SDK_HOST}" SYMBOLIC)
endif()

# ccache, where there is one, speeds up the builds the SDK makes again: its runtimes', its programs' and LLVM's for
# DOS64, all through the build's launcher (Dos64Ccache), whose base directory lets build folders and worktrees share
# them. LLVM's own LLVM_CCACHE_BUILD is not used: it hashes the build folder, so no other folder could take its results.
# LLVM's precompiled headers are left out: a precompiled header made in one build folder and given back to another
# names the first one's files, and the compiler refuses it, as CI's cache did when its builds moved from uefi-debug to
# uefi-release.
if(DOS64_CCACHE_LAUNCHER)
    set(sdk_ccache "-DCMAKE_C_COMPILER_LAUNCHER=${DOS64_CCACHE_LAUNCHER}"
                   "-DCMAKE_CXX_COMPILER_LAUNCHER=${DOS64_CCACHE_LAUNCHER}")
    set(host_llvm_ccache ${sdk_ccache} -DLLVM_CCACHE_BUILD=OFF -DCMAKE_DISABLE_PRECOMPILE_HEADERS=ON)
else()
    set(host_llvm_ccache -DLLVM_CCACHE_BUILD=OFF -DCMAKE_C_COMPILER_LAUNCHER= -DCMAKE_CXX_COMPILER_LAUNCHER=)
    set(sdk_ccache "")
endif()

set(sdk_cmake_args
    "-DCMAKE_TOOLCHAIN_FILE=${DOS64_SDK_TOOLCHAIN}"
    "-DDOS64_SDK_BIN=${DOS64_SDK_HOST}/bin"
    "-DDOS64_SYSROOT=${DOS64_SYSROOT}"
    ${sdk_ccache}
    "-DCMAKE_INSTALL_PREFIX=${DOS64_SYSROOT}"
    -DCMAKE_BUILD_TYPE=Release
    -DDOS64_SDK_BOOTSTRAP=ON)

# LLVM's runtimes run on DOS64: their configure shows DOS64's triple for the default target rather than the machine
# building them. The compiler's target is the toolchain file's; the "host triple" they show is the building machine's,
# which they find themselves, for their tests.
set(sdk_runtime_triples -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-pc-dos64)

# Each runs its own build every time, which does nothing when nothing changed.
ExternalProject_Add(sdk-libc
    SOURCE_DIR "${llvm_source}/runtimes"
    BINARY_DIR "${DOS64_SDK_DIR}/libc-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args} ${sdk_runtime_triples}
        -DLLVM_ENABLE_RUNTIMES=libc
        -DLLVM_LIBC_FULL_BUILD=ON
        -DLIBC_TARGET_OS_DOS64=ON
        # Programs run on other machines than the one that built the SDK: the baseline x86-64, not what
        # -march=native finds on it, which put FMA and AVX2 into the math functions.
        -DLIBC_CPU_FEATURES=SSE2
        "-DLIBC_COMPILE_OPTIONS_NATIVE="
        -DLIBC_WNO_ERROR=ON
        -DLIBC_INCLUDE_DOCS=OFF
        -DLLVM_INCLUDE_TESTS=OFF
        "-DPython3_EXECUTABLE=${DOS64_SDK_PYTHON}"
    BUILD_COMMAND "${CMAKE_COMMAND}" --build . --target libc libm libc-startup
    INSTALL_COMMAND "${CMAKE_COMMAND}" --install .
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libc.a" "${DOS64_SYSROOT}/lib/libm.a" "${DOS64_SYSROOT}/lib/crt1.o"
                       "${DOS64_SYSROOT}/lib/dllcrt1.o"
    DEPENDS sdk-llvm-source sdk-headers)

# The license of LLVM's runtimes, and of DOS64's own that extend them (D027).
ExternalProject_Add_Step(sdk-libc license
    COMMAND "${CMAKE_COMMAND}" -E copy "${PROJECT_SOURCE_DIR}/third_party/llvm-project/LICENSE.TXT"
            "${DOS64_SYSROOT}/share/licenses/llvm/LICENSE.TXT"
    DEPENDEES install)

ExternalProject_Add(sdk-builtins
    SOURCE_DIR "${llvm_source}/runtimes"
    BINARY_DIR "${DOS64_SDK_DIR}/builtins-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args} ${sdk_runtime_triples}
        -DLLVM_ENABLE_RUNTIMES=compiler-rt
        -DCOMPILER_RT_BUILD_BUILTINS=ON
        -DCOMPILER_RT_BUILD_SANITIZERS=OFF
        -DCOMPILER_RT_BUILD_XRAY=OFF
        -DCOMPILER_RT_BUILD_LIBFUZZER=OFF
        -DCOMPILER_RT_BUILD_PROFILE=OFF
        -DCOMPILER_RT_BUILD_MEMPROF=OFF
        -DCOMPILER_RT_BUILD_ORC=OFF
        -DCOMPILER_RT_BUILD_CTX_PROFILE=OFF
        -DCOMPILER_RT_BUILD_GWP_ASAN=OFF
        -DCOMPILER_RT_DEFAULT_TARGET_ONLY=ON
        -DCOMPILER_RT_BAREMETAL_BUILD=ON
        # The __atomic_* calls Clang makes for atomics of 16 bytes or more, which the x86-64 baseline cannot make
        # without a lock: atomic.c, on a table of spinlocks, which no thread holds across a switch (D084).
        -DCOMPILER_RT_EXCLUDE_ATOMIC_BUILTIN=OFF
        -DHAVE_UNWIND_H=OFF
        -DLLVM_ENABLE_PER_TARGET_RUNTIME_DIR=OFF
        "-DCOMPILER_RT_INSTALL_LIBRARY_DIR=${DOS64_SYSROOT}/lib"
        -DLLVM_INCLUDE_TESTS=OFF
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libclang_rt.builtins-x86_64.a"
    DEPENDS sdk-libc)

ExternalProject_Add(sdk-libdos64
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libdos64"
    BINARY_DIR "${DOS64_SDK_DIR}/libdos64-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libdos64.a"
    DEPENDS sdk-libc)

# libunwind takes Windows x64's registers and calling convention, which DOS64 programs share, with DWARF unwind tables.
# Its symbols are hidden, as on Windows: else every C++ DLL would export libunwind's API (D277).
ExternalProject_Add(sdk-libunwind
    SOURCE_DIR "${llvm_source}/runtimes"
    BINARY_DIR "${DOS64_SDK_DIR}/libunwind-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args} ${sdk_runtime_triples}
        -DLLVM_ENABLE_RUNTIMES=libunwind
        -DLIBUNWIND_ENABLE_SHARED=OFF
        -DLIBUNWIND_ENABLE_STATIC=ON
        -DLIBUNWIND_ENABLE_THREADS=OFF
        -DLIBUNWIND_USE_COMPILER_RT=ON
        -DLIBUNWIND_HIDE_SYMBOLS=ON
        -DLIBUNWIND_INCLUDE_TESTS=OFF
        -DLLVM_INCLUDE_TESTS=OFF
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libunwind.a"
    DEPENDS sdk-libc sdk-builtins)

# libc++ and libc++abi on LLVM libc: static, with threads on DOS64's cooperative ones (D084, D113), the file system
# with DOS paths (D088), a random device (RANDOM$), wide characters (D121) and the time zone database (D275). type_info
# objects compare by name, as on Windows, as each image, program or DLL, has its own copy of a type's (D277).
ExternalProject_Add(sdk-libcxx
    SOURCE_DIR "${llvm_source}/runtimes"
    BINARY_DIR "${DOS64_SDK_DIR}/libcxx-build"
    DOWNLOAD_COMMAND ""
    LIST_SEPARATOR |
    CMAKE_ARGS ${sdk_cmake_args} ${sdk_runtime_triples}
        "-DLLVM_ENABLE_RUNTIMES=libcxxabi|libcxx"
        -DRUNTIMES_USE_LIBC=llvm-libc
        -DLIBCXX_CXX_ABI=libcxxabi
        -DLIBCXX_ENABLE_SHARED=OFF
        -DLIBCXX_ENABLE_STATIC=ON
        -DLIBCXXABI_ENABLE_SHARED=OFF
        -DLIBCXXABI_ENABLE_STATIC=ON
        -DLIBCXX_ENABLE_THREADS=ON
        -DLIBCXXABI_ENABLE_THREADS=ON
        -DLIBCXX_HAS_C11_THREAD_API=ON
        -DLIBCXX_HAS_PTHREAD_API=OFF
        -DLIBCXXABI_HAS_PTHREAD_API=OFF
        # The runtimes are built for a Generic system: this tells libc++abi's build it is DOS64, which gets
        # __cxa_thread_atexit() from libc++abi, as its C library has no __cxa_thread_atexit_impl() (the check finds
        # every function, as nothing is linked while the runtimes are built).
        -DDOS64=ON
        -DLIBCXXABI_HAS_CXA_THREAD_ATEXIT_IMPL=OFF
        -DLIBCXX_ENABLE_MONOTONIC_CLOCK=ON
        -DLIBCXX_ENABLE_FILESYSTEM=ON
        -DLIBCXX_ENABLE_RANDOM_DEVICE=ON
        -DLIBCXX_ENABLE_LOCALIZATION=ON
        -DLIBCXX_ENABLE_WIDE_CHARACTERS=ON
        -DLIBCXX_ENABLE_TIME_ZONE_DATABASE=ON
        -DLIBCXX_TYPEINFO_COMPARISON_IMPLEMENTATION=2
        -DLIBCXXABI_USE_LLVM_UNWINDER=OFF
        -DLIBCXXABI_BAREMETAL=ON
        -DLIBCXX_USE_COMPILER_RT=ON
        -DLIBCXXABI_USE_COMPILER_RT=ON
        -DLIBCXX_INCLUDE_BENCHMARKS=OFF
        -DLIBCXX_INCLUDE_TESTS=OFF
        -DLIBCXXABI_INCLUDE_TESTS=OFF
        -DLLVM_INCLUDE_TESTS=OFF
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libc++.a" "${DOS64_SYSROOT}/lib/libc++abi.a"
    DEPENDS sdk-libc sdk-builtins sdk-libunwind sdk-libdos64)

# The pkg-config files the libraries install name the build's sysroot. As the SDK is used elsewhere, on DOS64 in \DEV,
# they are made to name it by where they are, each time they are installed.
set(sdk_relocate_pkgconfig "${CMAKE_COMMAND}" "-DDIRECTORY=${DOS64_SYSROOT}/lib/pkgconfig" "-DPREFIX=${DOS64_SYSROOT}"
                           -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RelocatePkgConfig.cmake")

# mbedTLS (third_party/mbedtls, Apache-2.0), for programs' TLS and cryptography: built by its own CMake with DOS64's
# configuration, its default with mbedtls/dos64_config.h appended, which is also installed as the sysroot's
# mbedtls_config.h so that programs see what the library was built with (D146).
set(mbedtls_source "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
set(mbedtls_config "${DOS64_SDK_DIR}/mbedtls-config/mbedtls_config.h")
file(READ "${mbedtls_source}/include/mbedtls/mbedtls_config.h" mbedtls_default)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/dos64_config.h" mbedtls_dos64)
file(CONFIGURE OUTPUT "${mbedtls_config}" CONTENT "${mbedtls_default}\n\n${mbedtls_dos64}\n" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${mbedtls_source}/include/mbedtls/mbedtls_config.h"
                                                                "${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/dos64_config.h")

ExternalProject_Add(sdk-mbedtls
    SOURCE_DIR "${mbedtls_source}"
    BINARY_DIR "${DOS64_SDK_DIR}/mbedtls-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
        "-DMBEDTLS_CONFIG_FILE=${mbedtls_config}"
        -DENABLE_PROGRAMS=OFF
        -DENABLE_TESTING=OFF
        -DGEN_FILES=OFF
        -DMBEDTLS_FATAL_WARNINGS=OFF
        -DUSE_SHARED_MBEDTLS_LIBRARY=OFF
        -DUSE_STATIC_MBEDTLS_LIBRARY=ON
        -DINSTALL_MBEDTLS_HEADERS=ON
    # The configuration goes in after every install, which puts mbedTLS's own default one back.
    INSTALL_COMMAND "${CMAKE_COMMAND}" --install .
            COMMAND "${CMAKE_COMMAND}" -E copy "${mbedtls_config}" "${DOS64_SYSROOT}/include/mbedtls/mbedtls_config.h"
            COMMAND ${sdk_relocate_pkgconfig}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libmbedtls.a" "${DOS64_SYSROOT}/lib/libmbedx509.a"
                       "${DOS64_SYSROOT}/lib/libmbedcrypto.a"
    DEPENDS sdk-libc sdk-builtins sdk-libdos64)

ExternalProject_Add_Step(sdk-mbedtls license
    COMMAND "${CMAKE_COMMAND}" -E copy "${mbedtls_source}/LICENSE" "${DOS64_SYSROOT}/share/licenses/mbedtls/LICENSE"
    DEPENDEES install)

# Zstandard (third_party/zstd, BSD-3-Clause), which packages are compressed with, and zlib (third_party/zlib, zlib),
# whose inflate reads FreeDOS's packages, for programs (D213). Zstandard is built by its own CMake, without threads,
# which the SDK's programs run as fibers (D084), nor its assembly; zlib by DOS64's, without its gz* file functions.
ExternalProject_Add(sdk-zstd
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/zstd/build/cmake"
    BINARY_DIR "${DOS64_SDK_DIR}/zstd-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
        -DZSTD_BUILD_PROGRAMS=OFF
        -DZSTD_BUILD_TESTS=OFF
        -DZSTD_BUILD_CONTRIB=OFF
        -DZSTD_BUILD_SHARED=OFF
        -DZSTD_BUILD_STATIC=ON
        -DZSTD_MULTITHREAD_SUPPORT=OFF
        -DZSTD_LEGACY_SUPPORT=OFF
        -DCMAKE_C_FLAGS=-DZSTD_DISABLE_ASM
    INSTALL_COMMAND "${CMAKE_COMMAND}" --install .
            COMMAND ${sdk_relocate_pkgconfig}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libzstd.a"
    DEPENDS sdk-libc sdk-builtins sdk-libdos64)

ExternalProject_Add_Step(sdk-zstd license
    COMMAND "${CMAKE_COMMAND}" -E copy "${PROJECT_SOURCE_DIR}/third_party/zstd/LICENSE"
            "${DOS64_SYSROOT}/share/licenses/zstd/LICENSE"
    DEPENDEES install)

ExternalProject_Add(sdk-zlib
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/zlib"
    BINARY_DIR "${DOS64_SDK_DIR}/zlib-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libz.a"
    DEPENDS sdk-libc sdk-builtins sdk-libdos64)

# mbedTLS's primitives for loadable drivers, without SIMD: libmbedcrypto_driver, configured by
# <mbedtls/driver_config.h> (D148), and libmbedtls_driver, with TLS and certificates, by <mbedtls/driver_tls_config.h>
# (D288).
ExternalProject_Add(sdk-mbedtls-driver
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/driver"
    BINARY_DIR "${DOS64_SDK_DIR}/mbedtls-driver-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args} "-DMBEDTLS_SOURCE=${mbedtls_source}"
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libmbedcrypto_driver.a" "${DOS64_SYSROOT}/lib/libmbedtls_driver.a"
    DEPENDS sdk-mbedtls)

# <dos64/tls.h>: a TLS client over DOS64's sockets, on mbedTLS.
ExternalProject_Add(sdk-tls
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tls"
    BINARY_DIR "${DOS64_SDK_DIR}/tls-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libdos64tls.a"
    DEPENDS sdk-mbedtls)

# The Sapphire bindings (sdk/sapphire, Apache-2.0 WITH LLVM-exception), the small library Sapphire's programs link to
# reach the host, SAPPHIRE.EXE, over in-process pipes (D253, D343, D402). The components are in lib/sapphire, inside
# the host; programs carry only these bindings (D269).
ExternalProject_Add(sdk-sapphire
    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sapphire"
    BINARY_DIR "${DOS64_SDK_DIR}/sapphire-build"
    DOWNLOAD_COMMAND ""
    CMAKE_ARGS ${sdk_cmake_args}
    BUILD_ALWAYS ON
    INSTALL_BYPRODUCTS "${DOS64_SYSROOT}/lib/libsapphire.a"
    DEPENDS sdk-libdos64)

add_custom_target(sdk ALL DEPENDS sdk-libc sdk-builtins sdk-libdos64 sdk-libunwind sdk-libcxx sdk-mbedtls
                                  sdk-mbedtls-driver sdk-tls sdk-zstd sdk-zlib sdk-sapphire)

# What programs link from the sysroot: when it changes, they are linked again.
set(DOS64_SDK_LIBRARIES
    "${DOS64_SYSROOT}/lib/libc.a" "${DOS64_SYSROOT}/lib/libm.a" "${DOS64_SYSROOT}/lib/crt1.o"
    "${DOS64_SYSROOT}/lib/dllcrt1.o" "${DOS64_SYSROOT}/lib/libclang_rt.builtins-x86_64.a"
    "${DOS64_SYSROOT}/lib/libdos64.a" "${DOS64_SYSROOT}/lib/libunwind.a" "${DOS64_SYSROOT}/lib/libc++.a"
    "${DOS64_SYSROOT}/lib/libc++abi.a" "${DOS64_SYSROOT}/lib/libmbedtls.a" "${DOS64_SYSROOT}/lib/libmbedx509.a"
    "${DOS64_SYSROOT}/lib/libmbedcrypto.a" "${DOS64_SYSROOT}/lib/libdos64tls.a"
    "${DOS64_SYSROOT}/lib/libmbedcrypto_driver.a" "${DOS64_SYSROOT}/lib/libmbedtls_driver.a"
    "${DOS64_SYSROOT}/lib/libzstd.a" "${DOS64_SYSROOT}/lib/libz.a" "${DOS64_SYSROOT}/lib/libsapphire.a"
    CACHE INTERNAL "")

# Programs built with the SDK, as a user of the SDK would build them: external projects with the toolchain file. The
# project in <directory> makes <output> and any further outputs, paths relative to its build directory. CMAKE_ARGS
# configures it further, and TARGETS builds only those of its targets. LIBRARIES names the optional libraries it links
# (sdk/libraries), as LIBBZ2.
#
# It is built optimized and with debugging information, which dos64_stage_file() splits from the file staged into the
# symbol tree (D379). NO_DEBUG builds it without, for the programs staged in other ways, which do not split it.
#
#   dos64_add_sdk_program(<name> <directory> <output>... [NO_DEBUG] [CMAKE_ARGS <argument>...] [TARGETS <target>...] [DEPENDS <target>...]
#                         [LIBRARIES <NAME>...])
function(dos64_add_sdk_program name directory output)
    cmake_parse_arguments(PARSE_ARGV 3 program "NO_DEBUG" "" "CMAKE_ARGS;TARGETS;DEPENDS;LIBRARIES")
    set(binary "${DOS64_SDK_DIR}/programs/${name}")
    set(outputs "")
    set(library_stamps "")

    foreach(library IN LISTS program_LIBRARIES)
        string(TOLOWER "${library}" lower)

        if(NOT TARGET sdk-library-${lower})
            message(FATAL_ERROR "${name} links ${library}, which is not one of the SDK's optional libraries")
        endif()

        list(APPEND program_DEPENDS sdk-library-${lower})
        list(APPEND library_stamps "${DOS64_SDK_DIR}/library-lists/${library}.stamp")
    endforeach()

    foreach(file IN ITEMS ${output} ${program_UNPARSED_ARGUMENTS})
        list(APPEND outputs "${binary}/${file}")
    endforeach()

    set(build_command "")
    set(debug "")

    # Release's flags, as CMake gives them for clang, with -g, the paths relative to the source tree, as DOS64's own.
    if(NOT program_NO_DEBUG)
        foreach(lang C CXX ASM)
            list(APPEND debug "-DCMAKE_${lang}_FLAGS_RELEASE=-O3 -DNDEBUG -g -ffile-prefix-map=${PROJECT_SOURCE_DIR}/=")
        endforeach()
    endif()

    if(program_TARGETS)
        set(build_command BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target ${program_TARGETS})
    endif()

    ExternalProject_Add(sdk-program-${name}
        SOURCE_DIR "${directory}"
        BINARY_DIR "${binary}"
        DOWNLOAD_COMMAND ""
        CMAKE_ARGS "-DCMAKE_TOOLCHAIN_FILE=${DOS64_SDK_TOOLCHAIN}" "-DDOS64_SDK_BIN=${DOS64_SDK_HOST}/bin"
                   "-DDOS64_SYSROOT=${DOS64_SYSROOT}" ${sdk_ccache}
                   -DCMAKE_BUILD_TYPE=Release ${debug} ${program_CMAKE_ARGS}
        ${build_command}
        INSTALL_COMMAND ""
        BUILD_ALWAYS ON
        BUILD_BYPRODUCTS ${outputs}
        DEPENDS sdk ${program_DEPENDS})

    # The build of an external project does not know of the sysroot: a changed library removes the programs, which
    # its build then links again.
    ExternalProject_Add_Step(sdk-program-${name} relink
        COMMAND "${CMAKE_COMMAND}" -E rm -f ${outputs}
        DEPENDS ${DOS64_SDK_LIBRARIES} ${library_stamps}
        DEPENDEES configure
        DEPENDERS build)

    # The program's icon (D344), when apps/icons has one for it: embedded as the .icon section after the build,
    # so the file manager shows it. Sapphire's programs are named sapphire-<name> but their icons are
    # <name>.svg. Programs without an icon show the generic one.
    set(icon_svg "${PROJECT_SOURCE_DIR}/apps/icons/${name}.svg")

    if(NOT EXISTS "${icon_svg}" AND "${name}" MATCHES "^sapphire-(.+)$")
        set(icon_svg "${PROJECT_SOURCE_DIR}/apps/icons/${CMAKE_MATCH_1}.svg")
    endif()

    if(EXISTS "${icon_svg}")
        find_program(DOS64_PYTHON NAMES python3 REQUIRED)
        find_program(DOS64_OBJCOPY NAMES llvm-objcopy objcopy REQUIRED)

        set(icon_bin "${binary}/${name}_icon.bin")
        set(icon_embed "")

        foreach(file IN LISTS outputs)
            if(file MATCHES "\\.(EXE|COM|APP|ACC|exe)$")
                list(APPEND icon_embed
                    COMMAND "${DOS64_OBJCOPY}" --remove-section .icon
                            --add-section ".icon=${icon_bin}"
                            --set-section-flags .icon=readonly,data "${file}")
            endif()
        endforeach()

        ExternalProject_Add_Step(sdk-program-${name} icon
            COMMAND "${DOS64_PYTHON}" -I "${PROJECT_SOURCE_DIR}/tools/icons/mkicon.py"
                    --output "${icon_bin}" --svg "1=${icon_svg}"
            ${icon_embed}
            DEPENDS "${icon_svg}" "${PROJECT_SOURCE_DIR}/tools/icons/mkicon.py" ${outputs}
            DEPENDEES build
            DEPENDERS install
            COMMENT "Embedding the icon of ${name}")
    endif()

    set_property(GLOBAL APPEND PROPERTY DOS64_PROGRAM_TARGETS sdk-program-${name})
endfunction()

# NASM for the host (D265), which assembles programs written in assembly for DOS64 as the SDK's clang compiles C: NASM's
# own build, configured out of third_party/nasm's tree, without DOS64's patches, which are for NASM on DOS64. NASM's
# Makefile runs autogen.sh again when configure is older than configure.ac, and its Perl scripts again when a table is
# older than the .dat file it was made from, which a fresh checkout leaves to chance, its files dated in the order git
# wrote them; the scripts then fail in a build out of the tree. So the files autoconf and the scripts made, all in the
# release, are dated now first, in the order they are made from each other, their contents unchanged.
set(host_nasm "${DOS64_SDK_DIR}/host-nasm/nasm")
set(host_nasm_generated
    x86/insns.xda x86/iflag.c x86/iflaggen.h x86/insnsb.c x86/insnsa.c x86/insnsd.c x86/insnsi.h x86/insnsn.c
    x86/regs.c x86/regflags.c x86/regdis.c x86/regdis.h x86/regvals.c x86/regs.h version.h version.mac version.sed
    version.mak asm/pptok.h asm/pptok.c asm/pptok.ph asm/directiv.h asm/directbl.c asm/warnings_c.h include/warnings.h
    macros/macros.c asm/tokhash.c asm/tokens.h)
list(TRANSFORM host_nasm_generated PREPEND "${PROJECT_SOURCE_DIR}/third_party/nasm/")

ExternalProject_Add(sdk-host-nasm
    SOURCE_DIR "${PROJECT_SOURCE_DIR}/third_party/nasm"
    BINARY_DIR "${DOS64_SDK_DIR}/host-nasm"
    DOWNLOAD_COMMAND ""
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E touch_nocreate <SOURCE_DIR>/configure <SOURCE_DIR>/config/config.h.in
                      <SOURCE_DIR>/Makefile.in <SOURCE_DIR>/doc/Makefile.in
              COMMAND "${CMAKE_COMMAND}" -E touch_nocreate ${host_nasm_generated}
              # The rule that makes macros/macros.c again names version.mac bare, in the build directory.
              COMMAND "${CMAKE_COMMAND}" -E copy_if_different <SOURCE_DIR>/version.mac <BINARY_DIR>/version.mac
              COMMAND <SOURCE_DIR>/configure
    BUILD_COMMAND make nasm
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${host_nasm}")

# The optional libraries, each in a package of its own (D533).
add_subdirectory(libraries)
get_property(library_targets GLOBAL PROPERTY DOS64_SDK_LIBRARY_TARGETS)
get_property(library_lists GLOBAL PROPERTY DOS64_SDK_LIBRARY_LISTS)
get_property(library_stamps GLOBAL PROPERTY DOS64_SDK_LIBRARY_STAMPS)

# The SDK's samples (D303): sdk/samples built at once, as a user of the SDK builds them, each in its directory. They go
# to \DEV\SAMPLES with their sources, each beside its own, and the makefile and build.ninja that build them all there.
set(sdk_samples
    hello/HELLO.EXE hellocpp/HELLOCPP.EXE helloasm/HELLOASM.EXE driver/SAMPLE.SYS args/ARGS.EXE child/CHILD.EXE
    filelist/FILELIST.EXE fileio/FILEIO.EXE drives/DRIVES.EXE sieve/SIEVE.EXE bigclock/BIGCLOCK.EXE keys/KEYS.EXE
    textui/TEXTUI.EXE font/FONT.EXE terminal/TERMINAL.EXE editor/EDITOR.EXE mouse/MOUSE.EXE chaser/CHASER.EXE
    modes/MODES.EXE grdemo/GRDEMO.EXE charts/CHARTS.EXE mandel/MANDEL.EXE native/NATIVE.EXE plasma/PLASMA.EXE
    fire/FIRE.EXE edid/EDID.EXE sortdemo/SORTDEMO.EXE life/LIFE.EXE beep/BEEP.EXE tone/TONE.EXE
    resolve/RESOLVE.EXE tcpecho/TCPECHO.EXE udpecho/UDPECHO.EXE httpget/HTTPGET.EXE tsrclock/TSRCLOCK.EXE
    wordfreq/WORDFREQ.EXE)

# The samples of programs, files and the system.
list(APPEND sdk_samples ctrlc/CTRLC.EXE tree/TREE.EXE country/COUNTRY.EXE sysconf/SYSCONF.EXE dll/DLL.EXE
     dll/DLLDEMO.DLL alarm/ALARM.EXE)

# The samples of sound, joysticks and the other devices.
list(APPEND sdk_samples
     devices/DEVICES.EXE wavplay/WAVPLAY.EXE wavrec/WAVREC.EXE piano/PIANO.EXE joystick/JOYSTICK.EXE
     usbdevs/USBDEVS.EXE pcidevs/PCIDEVS.EXE btdevs/BTDEVS.EXE power/POWER.EXE uefivars/UEFIVARS.EXE
     smbios/SMBIOS.EXE)

# The samples of the network, the TSRs and the drivers.
list(APPEND sdk_samples ping/PING.EXE chat/CHAT.EXE netuse/NETUSE.EXE sniffer/SNIFFER.EXE snap/SNAP.EXE
     service/SERVICE.EXE service/CALLER.EXE chardev/TIMER.SYS chardev/TIMER.EXE ramdisk/RAMDISK.SYS)

# The games and the C++ sample.
list(APPEND sdk_samples snake/SNAKE.EXE dice/DICE.EXE gallery/GALLERY.EXE cppdemo/CPPDEMO.EXE)

# The Sapphire samples, which SAPPHIRE runs.
list(APPEND sdk_samples saphello/HELLO.APP sapsampl/SAPSAMPL.APP)

dos64_add_sdk_program(samples "${CMAKE_CURRENT_SOURCE_DIR}/samples" ${sdk_samples} NO_DEBUG
                      CMAKE_ARGS "-DDOS64_SDK_NASM=${host_nasm}" "-DDOS64_SRSC=${DOS64_SRSC}"
                      DEPENDS dos64_host_tools)
add_dependencies(sdk-program-samples sdk-host-nasm)

set(samples_stamp "${DOS64_SDK_DIR}/samples-stage.stamp")
list(JOIN sdk_samples "|" samples_outputs)

add_custom_target(sdk-stage-samples
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/samples"
            "-DBUILT=${DOS64_SDK_DIR}/programs/samples" "-DOUTPUTS=${samples_outputs}"
            "-DDESTINATION=${DOS64_STAGE_DIR}/DEV/SAMPLES" "-DSTAMP=${samples_stamp}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageSamples.cmake"
    BYPRODUCTS "${samples_stamp}"
    COMMENT "Staging DEV/SAMPLES"
    VERBATIM)
add_dependencies(sdk-stage-samples sdk-program-samples)
set_property(GLOBAL APPEND PROPERTY DOS64_PROGRAM_TARGETS sdk-stage-samples)
dos64_stage_tree(TARGET sdk-stage-samples STAMP "${samples_stamp}")

# Where they were before, \SAMPLES, goes from build directories that staged it, so that the images no longer have it.
file(REMOVE_RECURSE "${DOS64_STAGE_DIR}/SAMPLES")

# The SDK as it is given to others: sdk-package makes <build>/sdk/package/dos64-sdk and a .tar.gz of it.
set(package "${DOS64_SDK_DIR}/package/dos64-sdk")
set(archive "${DOS64_SDK_DIR}/package/dos64-sdk-${PROJECT_VERSION}.tar.gz")

add_custom_command(OUTPUT "${archive}"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${package}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${package}"
    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${package}/README.md"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Platform"
            "${package}/cmake/Platform"
    COMMAND "${CMAKE_COMMAND}" -E copy "${DOS64_SDK_TOOLCHAIN}" "${package}/cmake/dos64-toolchain.cmake"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${DOS64_SYSROOT}" "${package}/sysroot"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${DOS64_SDK_HOST}/bin" "${package}/bin"
    COMMAND "${CMAKE_COMMAND}" -E copy "${host_nasm}" "${package}/bin/nasm"
    COMMAND "${CMAKE_COMMAND}" -E copy "${PROJECT_SOURCE_DIR}/third_party/nasm/LICENSE"
            "${package}/sysroot/share/licenses/nasm/LICENSE"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${DOS64_SDK_HOST}/lib" "${package}/lib"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/samples" "${package}/samples"
    COMMAND "${CMAKE_COMMAND}" -E tar czf "${archive}" dos64-sdk
    WORKING_DIRECTORY "${DOS64_SDK_DIR}/package"
    DEPENDS sdk sdk-host-nasm ${DOS64_SDK_LIBRARIES} ${library_targets} ${library_stamps}
            "${CMAKE_CURRENT_SOURCE_DIR}/README.md" "${DOS64_SDK_TOOLCHAIN}"
    COMMENT "Packaging the DOS64 SDK"
    VERBATIM)

add_custom_target(sdk-package DEPENDS "${archive}")

# GNU make for DOS64 (D117), from the release in third_party/make with DOS64's port in apps/make.
dos64_add_sdk_program(make "${PROJECT_SOURCE_DIR}/apps/make" MAKE.EXE NO_DEBUG)

# NASM and NDISASM for DOS64 (D118), from the release in third_party/nasm.
dos64_add_sdk_program(nasm "${PROJECT_SOURCE_DIR}/apps/nasm" NASM.EXE NDISASM.EXE NO_DEBUG)

# ninja for DOS64 (D119), from the release in third_party/ninja.
dos64_add_sdk_program(ninja "${PROJECT_SOURCE_DIR}/apps/ninja" NINJA.EXE NO_DEBUG)

# SRSC for DOS64 (D344), Sapphire's resource compiler, from tools/srsc: it compiles .SRS scripts on DOS64 itself,
# and \DEV\BIN stages it as SRSC.EXE.
dos64_add_sdk_program(srsc "${PROJECT_SOURCE_DIR}/tools/srsc" SRSC.EXE NO_DEBUG)

# CMake for DOS64 (D125), from the submodule in third_party/cmake: its own build, of cmake, ctest and cpack, from a copy
# of its sources with DOS64's patches (apps/cmake/patches) and libuv's (apps/cmake/libuv), without its tests. Its
# modules are where it looks for them from \DEV\BIN: \DEV\SHARE\CMAKE.
function(dos64_prepare_cmake destination)
    set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/cmake")
    file(GLOB DIRECTORIES RELATIVE "${SOURCE}" "${SOURCE}/*")
    list(FILTER DIRECTORIES EXCLUDE REGEX "^(\\..*|Tests)$")
    set(PATCHES "${PROJECT_SOURCE_DIR}/apps/cmake/patches")
    set(SUBDIRECTORY_PATCHES Utilities/cmlibuv "${PROJECT_SOURCE_DIR}/apps/cmake/libuv/patches")
    set(DESTINATION "${destination}")
    include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")
    file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch" "${PROJECT_SOURCE_DIR}/apps/cmake/libuv/patches/*.patch")
    set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
endfunction()

# clang, lld and LLVM's binary tools for DOS64 (D109, D115), built with the SDK as programs are and installed into
# <build>/sdk/dev, the self-hosted SDK; and that SDK in \DEV on the images. CMake for DOS64 goes in \DEV only, so it is
# built only when \DEV is.
option(DOS64_BUILD_LLVM "Build clang, lld and the LLVM tools for DOS64" ON)
option(DOS64_IMAGE_DEV "Put the self-hosted SDK in \\DEV on the images, with DOS64_BUILD_LLVM" ON)

set(cmake_source "${DOS64_SDK_DIR}/cmake-src")

if(DOS64_BUILD_LLVM AND DOS64_IMAGE_DEV)
    dos64_prepare_cmake("${cmake_source}")
    dos64_add_sdk_program(cmake "${cmake_source}" bin/cmake.exe bin/ctest.exe bin/cpack.exe NO_DEBUG
                          CMAKE_ARGS -DBUILD_TESTING=OFF -DBUILD_CursesDialog=OFF -DBUILD_QtDialog=OFF
                                     -DCMAKE_BIN_DIR=BIN -DCMAKE_DATA_DIR=SHARE/CMAKE -DCMAKE_DOC_DIR=DOC/CMAKE
                                     "-DCMake_DOS64_PORT=${PROJECT_SOURCE_DIR}/apps/cmake"
                                     "-DCMake_DOS64_LIBARCHIVE=${CMAKE_CURRENT_SOURCE_DIR}/libraries/libarchive"
                          TARGETS cmake ctest cpack)
endif()

# TableGen and the other tools LLVM runs while it builds are built for the host, as LLVM does when it cross-compiles.
# DOS64's threads are cooperative, so LLVM is built without them.

if(DOS64_BUILD_LLVM)
    set(llvm_binary "${DOS64_SDK_DIR}/llvm-build")
    set(llvm_components clang lld llvm-ar llvm-nm llvm-objcopy llvm-objdump llvm-readobj llvm-rc
                        clang-resource-headers)
    list(JOIN llvm_components "|" llvm_components)

    ExternalProject_Add(sdk-llvm
        SOURCE_DIR "${llvm_source}/llvm"
        BINARY_DIR "${llvm_binary}"
        DOWNLOAD_COMMAND ""
        LIST_SEPARATOR |
        CMAKE_ARGS "-DCMAKE_TOOLCHAIN_FILE=${DOS64_SDK_TOOLCHAIN}" "-DDOS64_SDK_BIN=${DOS64_SDK_HOST}/bin"
                   "-DDOS64_SYSROOT=${DOS64_SYSROOT}" ${host_llvm_ccache}
            -DCMAKE_BUILD_TYPE=Release
            "-DCMAKE_INSTALL_PREFIX=${DOS64_SDK_DIR}/dev"
            "-DLLVM_ENABLE_PROJECTS=clang|lld"
            -DLLVM_TARGETS_TO_BUILD=X86
            -DLLVM_HOST_TRIPLE=x86_64-pc-dos64
            -DLLVM_DEFAULT_TARGET_TRIPLE=x86_64-pc-dos64
            "-DLLVM_NATIVE_TOOL_DIR=${host_llvm_binary}/bin"
            "-DLLVM_TABLEGEN=${host_llvm_binary}/bin/llvm-tblgen"
            "-DCLANG_TABLEGEN=${host_llvm_binary}/bin/clang-tblgen"
            "-DCLANG=${host_llvm_binary}/bin/clang"
            "-DLLVM_DISTRIBUTION_COMPONENTS=${llvm_components}"
            -DLLVM_ENABLE_THREADS=OFF
            # LLVM takes LLVM libc's internal bfloat16 in, a class, which the sysroot's math.h must not declare too.
            -DCMAKE_CXX_FLAGS=-DDOS64_LIBC_NO_BFLOAT16
            -DLLVM_ENABLE_PIC=OFF
            -DLLVM_ENABLE_PLUGINS=OFF
            -DLLVM_BUILD_LLVM_DYLIB=OFF
            -DLLVM_ENABLE_ZLIB=OFF
            -DLLVM_ENABLE_ZSTD=OFF
            -DLLVM_ENABLE_LIBXML2=OFF
            -DLLVM_ENABLE_LIBEDIT=OFF
            -DLLVM_ENABLE_LIBPFM=OFF
            -DLLVM_INCLUDE_TESTS=OFF
            -DLLVM_INCLUDE_EXAMPLES=OFF
            -DLLVM_INCLUDE_BENCHMARKS=OFF
            -DLLVM_INCLUDE_DOCS=OFF
            -DCLANG_ENABLE_STATIC_ANALYZER=OFF
            -DCLANG_ENABLE_OBJC_REWRITER=OFF
        BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target distribution
        INSTALL_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target install-distribution-stripped
        BUILD_ALWAYS ON
        DEPENDS sdk)

    # LLVM's build does not know of the sysroot either: a changed library removes its programs, which are linked
    # again.
    ExternalProject_Add_Step(sdk-llvm relink
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${llvm_binary}/bin"
        DEPENDS ${DOS64_SDK_LIBRARIES}
        DEPENDEES configure
        DEPENDERS build)
    set_property(GLOBAL APPEND PROPERTY DOS64_PROGRAM_TARGETS sdk-llvm)

    # The self-hosted SDK in \DEV on the images (D116): the tools, each once under the name it is run by, GNU make,
    # NASM and NDISASM, ninja, SRSC, clang's configuration, the sysroot's headers and libraries, and DEVVARS.BAT, which
    # puts them on the PATH, beside the samples, which sdk-stage-samples stages.
    if(DOS64_IMAGE_DEV)
        set(dev_stamp "${DOS64_SDK_DIR}/dev-stage.stamp")

        add_custom_target(sdk-stage-dev
            COMMAND "${CMAKE_COMMAND}" "-DFILES=${CMAKE_CURRENT_SOURCE_DIR}/dev" "-DLLVM=${DOS64_SDK_DIR}/dev"
                    "-DSYSROOT=${DOS64_SYSROOT}"
                    "-DMAKE_EXE=${DOS64_SDK_DIR}/programs/make/MAKE.EXE" "-DNASM=${DOS64_SDK_DIR}/programs/nasm"
                    "-DNINJA_EXE=${DOS64_SDK_DIR}/programs/ninja/NINJA.EXE"
                    "-DSRSC_EXE=${DOS64_SDK_DIR}/programs/srsc/SRSC.EXE"
                    "-DCMAKE_EXE=${DOS64_SDK_DIR}/programs/cmake/bin/cmake.exe"
                    "-DCTEST_EXE=${DOS64_SDK_DIR}/programs/cmake/bin/ctest.exe"
                    "-DCPACK_EXE=${DOS64_SDK_DIR}/programs/cmake/bin/cpack.exe" "-DCMAKE_SOURCE=${cmake_source}"
                    "-DPLATFORM=${CMAKE_CURRENT_SOURCE_DIR}/cmake/Platform"
                    "-DDESTINATION=${DOS64_STAGE_DIR}/DEV" "-DSTAMP=${dev_stamp}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/StageDev.cmake"
            BYPRODUCTS "${dev_stamp}"
            COMMENT "Staging DEV"
            VERBATIM)
        add_dependencies(sdk-stage-dev sdk-llvm sdk sdk-libraries sdk-program-make sdk-program-nasm
                         sdk-program-ninja sdk-program-cmake sdk-program-srsc)
        dos64_stage_tree(TARGET sdk-stage-dev STAMP "${dev_stamp}")

        # Which files of \DEV are each optional library's, for its package, and those of its debug package.
        dos64_package_lists(DIRECTORY "${DOS64_SDK_DIR}/library-lists" DEBUG "${DOS64_SDK_DIR}/library-debug"
                            FILES ${library_lists} ${library_stamps} TARGETS sdk-libraries)
        set_property(GLOBAL APPEND PROPERTY DOS64_PROGRAM_TARGETS sdk-stage-dev)
    endif()
endif()