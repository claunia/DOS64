# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# The SDK's optional libraries (D533): third-party ones ported to DOS64, each in a package of its own, which puts it in
# \DEV beside the SDK. Nothing of the SDK, nor any program that does not name them, links them.
#
# To add one: its project in a directory here, or its own CMake build when that serves; its definition,
# packages/NAME.INI, without [Paths], in the group "SDK libraries", depending on SDK and on the packages of the
# libraries it links; NAME=Chosen in apps/setup/SETUP.INI, as SETUP installs them unless they are left out; a
# dos64_add_sdk_library() below, after those; and a test program in tests/sdk.

include("${PROJECT_SOURCE_DIR}/sdk/cmake/SdkLibraryLists.cmake")

set(library_lists "${DOS64_SDK_DIR}/library-lists")
set(library_debug "${DOS64_SDK_DIR}/library-debug")
find_program(DOS64_LLVM_OBJCOPY NAMES llvm-objcopy REQUIRED)

# Builds an optional library of the SDK with the SDK, installs it in the sysroot, and lists its files for its package.
#
# The project in <directory> installs its headers in include, its static library, CMake package and pkg-config file in
# lib, and its programs, when it has any, in bin (D559), and nothing else, or, when it also installs other things,
# INSTALL_COMPONENTS names the parts of its install that are those. LICENSES are its license texts, CMAKE_ARGS configure
# it further, and LIBRARIES are the optional libraries it is built with, by name, which its package must depend on.
#
# It is built optimized and with debugging information, which its debug package, NAME-DBG, has: its archives as they
# were built go in \DEV\LIB\DEBUG, and those of the sysroot and of NAME have the same code without it.
#
#   dos64_add_sdk_library(<NAME> <directory> LICENSES <file>... [CMAKE_ARGS <argument>...] [LIBRARIES <NAME>...]
#                         [INSTALL_COMPONENTS <component>...])
function(dos64_add_sdk_library name directory)
    cmake_parse_arguments(PARSE_ARGV 2 library "" "" "LICENSES;CMAKE_ARGS;LIBRARIES;INSTALL_COMPONENTS")

    if(library_UNPARSED_ARGUMENTS OR NOT library_LICENSES)
        message(FATAL_ERROR "dos64_add_sdk_library(${name}) needs LICENSES, and takes no ${library_UNPARSED_ARGUMENTS}")
    endif()

    # Its package's definition, which must depend on the SDK and on the libraries it is built with.
    set(definition "${PROJECT_SOURCE_DIR}/packages/${name}.INI")

    if(NOT EXISTS "${definition}")
        message(FATAL_ERROR "The SDK's library ${name} has no package: ${definition} is not there")
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${definition}")
    file(STRINGS "${definition}" depends REGEX "^Depends=")
    string(REGEX REPLACE "^Depends=" "" depends "${depends}")
    string(REGEX REPLACE "[ ,]+" ";" depends "${depends}")
    set(depend_targets "")

    foreach(needed SDK ${library_LIBRARIES})
        if(NOT needed IN_LIST depends)
            message(FATAL_ERROR "${definition}: ${name} needs ${needed}, which Depends= does not name")
        endif()

        if(NOT needed STREQUAL "SDK")
            string(TOLOWER "${needed}" lower)

            if(NOT TARGET sdk-library-${lower})
                message(FATAL_ERROR "${name} needs ${needed}, which is not a library of the SDK added before it")
            endif()

            list(APPEND depend_targets sdk-library-${lower})
        endif()
    endforeach()

    # SETUP installs the libraries unless the user leaves them out.
    set(choices "${PROJECT_SOURCE_DIR}/apps/setup/SETUP.INI")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${choices}")
    file(STRINGS "${choices}" chosen REGEX "^${name}=Chosen$")

    if(NOT chosen)
        message(FATAL_ERROR "${choices} does not have ${name}=Chosen, as it has every library of the SDK")
    endif()

    string(TOLOWER "${name}" lower)
    set(root "${DOS64_SDK_DIR}/libraries/${lower}/root")
    set(stamp "${library_lists}/${name}.stamp")
    list(JOIN library_LICENSES "|" licenses)

    # Its sources' paths are relative to the source tree, as those of DOS64's own programs.
    set(build "${DOS64_SDK_DIR}/libraries/${lower}/build")
    set(debug "")

    foreach(lang C CXX ASM)
        list(APPEND debug "-DCMAKE_${lang}_FLAGS_RELEASE=-O3 -DNDEBUG -g -ffile-prefix-map=${PROJECT_SOURCE_DIR}/=/")
    endforeach()

    set(install COMMAND "${CMAKE_COMMAND}" --install <BINARY_DIR>)

    if(library_INSTALL_COMPONENTS)
        set(install "")

        foreach(component IN LISTS library_INSTALL_COMPONENTS)
            list(APPEND install COMMAND "${CMAKE_COMMAND}" --install <BINARY_DIR> --component ${component})
        endforeach()
    endif()

    # Built as a user of the SDK builds a library, with what it checks for tried against the whole SDK.
    ExternalProject_Add(sdk-library-${lower}
        SOURCE_DIR "${directory}"
        BINARY_DIR "${build}"
        DOWNLOAD_COMMAND ""
        LIST_SEPARATOR |
        CMAKE_ARGS "-DCMAKE_TOOLCHAIN_FILE=${DOS64_SDK_TOOLCHAIN}" "-DDOS64_SDK_BIN=${DOS64_SDK_HOST}/bin"
                   "-DDOS64_SYSROOT=${DOS64_SYSROOT}" ${sdk_ccache}
                   "-DCMAKE_INSTALL_PREFIX=${root}" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_INSTALL_BINDIR=bin
                   -DCMAKE_BUILD_TYPE=Release
                   -DBUILD_SHARED_LIBS=OFF ${debug} ${library_CMAKE_ARGS}
        INSTALL_COMMAND "${CMAKE_COMMAND}" -E rm -rf "${root}"
                ${install}
                COMMAND "${CMAKE_COMMAND}" "-DNAME=${name}" "-DROOT=${root}" "-DSYSROOT=${DOS64_SYSROOT}"
                        "-DLISTS=${library_lists}" "-DDEBUG=${library_debug}/${name}"
                        "-DOBJCOPY=${DOS64_LLVM_OBJCOPY}" "-DSTAMP=${stamp}" "-DLICENSES=${licenses}"
                        -P "${PROJECT_SOURCE_DIR}/sdk/cmake/InstallSdkLibrary.cmake"
        BUILD_ALWAYS ON
        INSTALL_BYPRODUCTS "${library_lists}/${name}.LST" "${stamp}"
        DEPENDS sdk ${depend_targets})

    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_NAMES ${name})
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_TARGETS sdk-library-${lower})
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_LISTS "${library_lists}/${name}.LST")
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_STAMPS "${stamp}")
endfunction()

# libbz2, bzip2's library, from the release that BZIP2.EXE is built from.
dos64_add_sdk_library(LIBBZ2 "${CMAKE_CURRENT_SOURCE_DIR}/libbz2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/bzip2/LICENSE")

# zlib-ng, a faster zlib, with its own API, beside the SDK's zlib.
dos64_add_sdk_library(ZLIB-NG "${CMAKE_CURRENT_SOURCE_DIR}/zlib-ng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/zlib-ng/LICENSE.md")

# liblzma, XZ Utils' library.
dos64_add_sdk_library(LIBLZMA "${CMAKE_CURRENT_SOURCE_DIR}/liblzma"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/xz/COPYING.0BSD")

# liblz4, LZ4's library.
dos64_add_sdk_library(LIBLZ4 "${CMAKE_CURRENT_SOURCE_DIR}/liblz4"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/lz4/lib/LICENSE")

# liblzo2, LZO's library.
dos64_add_sdk_library(LIBLZO "${CMAKE_CURRENT_SOURCE_DIR}/liblzo"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/lzo/COPYING")

# Brotli's libraries.
dos64_add_sdk_library(BROTLI "${CMAKE_CURRENT_SOURCE_DIR}/brotli"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/brotli/LICENSE")

# Expat, for XML.
dos64_add_sdk_library(EXPAT "${CMAKE_CURRENT_SOURCE_DIR}/expat"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/expat/expat/COPYING")

# cJSON's libraries, for JSON.
dos64_add_sdk_library(CJSON "${CMAKE_CURRENT_SOURCE_DIR}/cjson"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/cjson/LICENSE")

# inih's libraries, for INI files.
dos64_add_sdk_library(INIH "${CMAKE_CURRENT_SOURCE_DIR}/inih"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/inih/LICENSE.txt")

# PDCurses, curses for text-mode user interfaces, with lib/nls for the screen's code page.
dos64_add_sdk_library(PDCURSES "${CMAKE_CURRENT_SOURCE_DIR}/pdcurses"
                      LICENSES "${CMAKE_CURRENT_SOURCE_DIR}/pdcurses/LICENSE")

# libpng, for PNG images, on the SDK's zlib.
dos64_add_sdk_library(LIBPNG "${CMAKE_CURRENT_SOURCE_DIR}/libpng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libpng/LICENSE")

# giflib, for GIF images.
dos64_add_sdk_library(GIFLIB "${CMAKE_CURRENT_SOURCE_DIR}/giflib"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/giflib/COPYING")

# libjpeg-turbo's libraries, the libjpeg API and TurboJPEG's, for JPEG images, and its programs, its SIMD assembled with
# the host's NASM.
# Its build refuses to be part of another, and so is used as it is, on a copy of the release with DOS64's patches.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libjpeg-turbo")
# sharedlib, test and testimages are for its own tools and tests (tests/programs).
set(DIRECTORIES CMakeLists.txt cmakescripts src simd release doc sharedlib test testimages README.md README.ijg
    LICENSE.md)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libjpeg/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libjpeg/source")
file(GLOB jpeg_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${jpeg_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

# NO_PUTENV: the C library has no setenv(), which only TurboJPEG's old flags that force older SIMD would use.
dos64_add_sdk_library(LIBJPEG "${DESTINATION}"
                      LICENSES "${SOURCE}/LICENSE.md" "${SOURCE}/README.ijg" "${SOURCE}/src/spng/LICENSE"
                      INSTALL_COMPONENTS include lib bin
                      CMAKE_ARGS -DENABLE_SHARED=OFF -DWITH_TOOLS=ON -DWITH_TESTS=OFF -DREQUIRE_SIMD=ON
                                 -DWITH_SYSTEM_ZLIB=ON "-DDOS64_SDK_NASM=${host_nasm}" -DCMAKE_C_FLAGS=-DNO_PUTENV)
add_dependencies(sdk-library-libjpeg sdk-host-nasm)

# libwebp's libraries, for WebP images, on a copy of the release with DOS64's patch. Its CMake package goes in lib, as
# a library of the SDK has only include and lib, and its programs are not built.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libwebp")
set(DIRECTORIES CMakeLists.txt configure.ac cmake src sharpyuv examples imageio extras man)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libwebp/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libwebp/source")
file(GLOB webp_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${webp_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(webp_options -DCMAKE_INSTALL_DATADIR=lib)

foreach(program ANIM_UTILS CWEBP DWEBP GIF2WEBP IMG2WEBP VWEBP WEBPINFO WEBPMUX EXTRAS)
    list(APPEND webp_options -DWEBP_BUILD_${program}=OFF)
endforeach()

dos64_add_sdk_library(LIBWEBP "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING" "${SOURCE}/PATENTS"
                      CMAKE_ARGS ${webp_options})

# dav1d's AV1 decoder and its program, DAV1D.EXE, its assembly assembled with the host's NASM. Upstream builds with
# Meson: DOS64's CMake project in dav1d builds a copy of the release with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/dav1d")
set(DIRECTORIES include src tools COPYING)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/dav1d/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/dav1d/source")
file(GLOB dav1d_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dav1d_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(LIBDAV1D "${CMAKE_CURRENT_SOURCE_DIR}/dav1d"
                      LICENSES "${SOURCE}/COPYING"
                      CMAKE_ARGS "-DDAV1D_SOURCE=${DESTINATION}" "-DDOS64_SDK_NASM=${host_nasm}")
add_dependencies(sdk-library-libdav1d sdk-host-nasm)

# libde265, which decodes HEVC, on a copy of the release with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libde265")
set(DIRECTORIES CMakeLists.txt cmake libde265 extra libde265.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libde265/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libde265/source")
file(GLOB de265_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${de265_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(LIBDE265 "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING"
                      CMAKE_ARGS -DENABLE_SDL=OFF -DENABLE_DECODER=OFF)

# libheif, for HEIF images: HEIC, decoded by libde265, JPEG ones by libjpeg-turbo, and uncompressed ones, with
# libsharpyuv for its colour conversion. DOS64 loads no libraries at run time, so its codecs are built in.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libheif")
set(DIRECTORIES CMakeLists.txt cmake libheif libheif.pc.in gnome)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libheif/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libheif/source")
file(GLOB heif_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${heif_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(heif_options -DENABLE_PLUGIN_LOADING=OFF -DWITH_LIBDE265=ON -DWITH_LIBDE265_PLUGIN=OFF -DWITH_JPEG_DECODER=ON
    -DWITH_JPEG_ENCODER=ON -DWITH_UNCOMPRESSED_CODEC=ON -DBUILD_TESTING=OFF -DBUILD_DOCUMENTATION=OFF
    -DCMAKE_DISABLE_FIND_PACKAGE_Brotli=ON)
# The libraries by their names, as its CMake package records them for programs that link it, and not as the files of
# this build that CMake would find. libsharpyuv's header is libwebp's.
list(APPEND heif_options -DLIBDE265_LIBRARY=de265 -DJPEG_LIBRARY=jpeg -DLIBSHARPYUV_LIBRARY=sharpyuv
     "-DLIBSHARPYUV_INCLUDE_DIR=${DOS64_SYSROOT}/include/webp")

foreach(option X265 X264 KVAZAAR UVG266 VVDEC VVENC OpenH264_DECODER DAV1D AOM_DECODER
               AOM_ENCODER SvtEnc RAV1E OpenJPEG_ENCODER OpenJPEG_DECODER FFMPEG_DECODER OPENJPH_ENCODER
               EXAMPLES GDK_PIXBUF)
    list(APPEND heif_options -DWITH_${option}=OFF)
endforeach()

dos64_add_sdk_library(LIBHEIF "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING"
                      LIBRARIES LIBDE265 LIBJPEG LIBWEBP
                      CMAKE_ARGS ${heif_options})

# SQLite's library.
dos64_add_sdk_library(LIBSQLITE "${CMAKE_CURRENT_SOURCE_DIR}/libsqlite"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sqlite/LICENSE.md")

# libarchive, for archives of many formats, on the SDK's zlib, Zstandard and mbedTLS, and on libbz2, liblzma, liblz4 and
# Expat.
dos64_add_sdk_library(LIBARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/libarchive"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libarchive/COPYING"
                      LIBRARIES LIBBZ2 LIBLZMA LIBLZ4 EXPAT)

# PCRE2, for regular expressions.
dos64_add_sdk_library(PCRE2 "${CMAKE_CURRENT_SOURCE_DIR}/pcre2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/pcre2/LICENCE.md"
                               "${PROJECT_SOURCE_DIR}/third_party/pcre2/deps/sljit/LICENSE")

# libxml2, for XML and HTML, as a tree.
dos64_add_sdk_library(LIBXML2 "${CMAKE_CURRENT_SOURCE_DIR}/libxml2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libxml2/Copyright")

# minizip-ng, for ZIP archives, on the SDK's zlib, Zstandard and mbedTLS, and on libbz2 and liblzma.
dos64_add_sdk_library(MINIZIP "${CMAKE_CURRENT_SOURCE_DIR}/minizip-ng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/minizip-ng/LICENSE" LIBRARIES LIBBZ2 LIBLZMA)

# A library that is no longer here, as after changing branches, leaves the sysroot, where its files would pass for the
# SDK's.
get_property(names GLOBAL PROPERTY DOS64_SDK_LIBRARY_NAMES)
file(GLOB lists "${library_lists}/*.LST")

foreach(list_file IN LISTS lists)
    get_filename_component(name "${list_file}" NAME_WE)

    if(NOT name IN_LIST names)
        sdk_library_files("${list_file}" files)
        list(TRANSFORM files PREPEND "${DOS64_SYSROOT}/")
        string(TOLOWER "${name}" lower)
        file(REMOVE_RECURSE ${files} "${DOS64_SYSROOT}/share/licenses/${lower}" "${list_file}"
             "${library_lists}/${name}.stamp" "${library_debug}/${name}")
    endif()
endforeach()

add_custom_target(sdk-libraries)
get_property(targets GLOBAL PROPERTY DOS64_SDK_LIBRARY_TARGETS)
add_dependencies(sdk-libraries ${targets})