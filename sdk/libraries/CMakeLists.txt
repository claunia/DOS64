# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026-2027 Natalia Portillo.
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
#                         [INSTALL_COMPONENTS <component>...] [DOCS <file or directory>...])
#
# DOCS are the documentation the library comes with, which its package puts in \DEV\DOCS\<NAME> (D561).
function(dos64_add_sdk_library name directory)
    cmake_parse_arguments(PARSE_ARGV 2 library "" "" "LICENSES;CMAKE_ARGS;LIBRARIES;INSTALL_COMPONENTS;DOCS")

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
    list(JOIN library_DOCS "|" docs)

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
                        "-DOBJCOPY=${DOS64_LLVM_OBJCOPY}" "-DSTAMP=${stamp}" "-DLICENSES=${licenses}" "-DDOCS=${docs}"
                        -P "${PROJECT_SOURCE_DIR}/sdk/cmake/InstallSdkLibrary.cmake"
        BUILD_ALWAYS ON
        INSTALL_BYPRODUCTS "${library_lists}/${name}.LST" "${stamp}"
        DEPENDS sdk ${depend_targets})

    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_NAMES ${name})
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_TARGETS sdk-library-${lower})
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_LISTS "${library_lists}/${name}.LST")
    set_property(GLOBAL APPEND PROPERTY DOS64_SDK_LIBRARY_STAMPS "${stamp}")
endfunction()

set(docs_libbz2
    README CHANGES manual.xml bzip2.1)
list(TRANSFORM docs_libbz2 PREPEND "${PROJECT_SOURCE_DIR}/third_party/bzip2/")

# libbz2, bzip2's library, from the release that BZIP2.EXE is built from, and bzip2recover.
dos64_add_sdk_library(LIBBZ2 "${CMAKE_CURRENT_SOURCE_DIR}/libbz2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/bzip2/LICENSE"
                      DOCS ${docs_libbz2})

set(docs_zlib_ng
    README.md PORTING.md)
list(TRANSFORM docs_zlib_ng PREPEND "${PROJECT_SOURCE_DIR}/third_party/zlib-ng/")

# zlib-ng, a faster zlib, with its own API, beside the SDK's zlib.
dos64_add_sdk_library(ZLIB-NG "${CMAKE_CURRENT_SOURCE_DIR}/zlib-ng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/zlib-ng/LICENSE.md"
                      DOCS ${docs_zlib_ng})

set(docs_liblzma
    README NEWS AUTHORS doc/lzma-file-format.txt doc/xz-file-format.txt doc/examples)
list(TRANSFORM docs_liblzma PREPEND "${PROJECT_SOURCE_DIR}/third_party/xz/")

# liblzma, XZ Utils' library.
dos64_add_sdk_library(LIBLZMA "${CMAKE_CURRENT_SOURCE_DIR}/liblzma"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/xz/COPYING.0BSD"
                      DOCS ${docs_liblzma})

set(docs_liblz4
    README.md NEWS doc programs/lz4.1)
list(TRANSFORM docs_liblz4 PREPEND "${PROJECT_SOURCE_DIR}/third_party/lz4/")

# liblz4, LZ4's library, and lz4, its program, which is GPL.
dos64_add_sdk_library(LIBLZ4 "${CMAKE_CURRENT_SOURCE_DIR}/liblz4"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/lz4/lib/LICENSE"
                               "${PROJECT_SOURCE_DIR}/third_party/lz4/programs/COPYING"
                      DOCS ${docs_liblz4})

set(docs_liblzo
    README NEWS AUTHORS doc/LZO.FAQ doc/LZO.TXT doc/LZOAPI.TXT)
list(TRANSFORM docs_liblzo PREPEND "${PROJECT_SOURCE_DIR}/third_party/lzo/")

# liblzo2, LZO's library.
dos64_add_sdk_library(LIBLZO "${CMAKE_CURRENT_SOURCE_DIR}/liblzo"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/lzo/COPYING"
                      DOCS ${docs_liblzo})

set(docs_brotli
    README.md CHANGELOG.md docs/constants.h.3 docs/decode.h.3 docs/encode.h.3 docs/types.h.3 docs/brotli.1)
list(TRANSFORM docs_brotli PREPEND "${PROJECT_SOURCE_DIR}/third_party/brotli/")

# Brotli's libraries, and brotli, its program.
dos64_add_sdk_library(BROTLI "${CMAKE_CURRENT_SOURCE_DIR}/brotli"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/brotli/LICENSE"
                      DOCS ${docs_brotli})

set(docs_expat
    README.md Changes doc/reference.html doc/ok.min.css doc/style.css)
list(TRANSFORM docs_expat PREPEND "${PROJECT_SOURCE_DIR}/third_party/expat/expat/")

# Expat, for XML.
dos64_add_sdk_library(EXPAT "${CMAKE_CURRENT_SOURCE_DIR}/expat"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/expat/expat/COPYING"
                      DOCS ${docs_expat})

set(docs_cjson
    README.md CHANGELOG.md)
list(TRANSFORM docs_cjson PREPEND "${PROJECT_SOURCE_DIR}/third_party/cjson/")

# cJSON's libraries, for JSON.
dos64_add_sdk_library(CJSON "${CMAKE_CURRENT_SOURCE_DIR}/cjson"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/cjson/LICENSE"
                      DOCS ${docs_cjson})

set(docs_inih
    README.md)
list(TRANSFORM docs_inih PREPEND "${PROJECT_SOURCE_DIR}/third_party/inih/")

# inih's libraries, for INI files.
dos64_add_sdk_library(INIH "${CMAKE_CURRENT_SOURCE_DIR}/inih"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/inih/LICENSE.txt"
                      DOCS ${docs_inih})

set(docs_pdcurses
    README.md docs/MANUAL.md docs/USERS.md docs/HISTORY.md)
list(TRANSFORM docs_pdcurses PREPEND "${PROJECT_SOURCE_DIR}/third_party/pdcurses/")

# PDCurses, curses for text-mode user interfaces, with lib/nls for the screen's code page.
dos64_add_sdk_library(PDCURSES "${CMAKE_CURRENT_SOURCE_DIR}/pdcurses"
                      LICENSES "${CMAKE_CURRENT_SOURCE_DIR}/pdcurses/LICENSE"
                      DOCS ${docs_pdcurses})

set(docs_libpng
    README CHANGES libpng-manual.txt libpng.3 libpngpf.3 png.5)
list(TRANSFORM docs_libpng PREPEND "${PROJECT_SOURCE_DIR}/third_party/libpng/")

# libpng, for PNG images, on the SDK's zlib.
dos64_add_sdk_library(LIBPNG "${CMAKE_CURRENT_SOURCE_DIR}/libpng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libpng/LICENSE"
                      DOCS ${docs_libpng})

set(docs_giflib
    README.adoc NEWS ChangeLog history.adoc doc/gif_lib.xml doc/intro.xml doc/gifstandard
    doc/gifbuild.xml doc/gifclrmp.xml doc/giffix.xml doc/giftext.xml doc/giftool.xml)
list(TRANSFORM docs_giflib PREPEND "${PROJECT_SOURCE_DIR}/third_party/giflib/")

# giflib, for GIF images.
dos64_add_sdk_library(GIFLIB "${CMAKE_CURRENT_SOURCE_DIR}/giflib"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/giflib/COPYING"
                      DOCS ${docs_giflib})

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

set(docs_libjpeg
    README.md ChangeLog.md doc/libjpeg.txt doc/structure.txt doc/usage.txt doc/cjpeg.1 doc/djpeg.1 doc/jpegtran.1
    doc/rdjpgcom.1 doc/wrjpgcom.1 src/example.c)
list(TRANSFORM docs_libjpeg PREPEND "${PROJECT_SOURCE_DIR}/third_party/libjpeg-turbo/")

# NO_PUTENV: the C library has no setenv(), which only TurboJPEG's old flags that force older SIMD would use.
dos64_add_sdk_library(LIBJPEG "${DESTINATION}"
                      LICENSES "${SOURCE}/LICENSE.md" "${SOURCE}/README.ijg" "${SOURCE}/src/spng/LICENSE"
                      INSTALL_COMPONENTS include lib bin
                      CMAKE_ARGS -DENABLE_SHARED=OFF -DWITH_TOOLS=ON -DWITH_TESTS=OFF -DREQUIRE_SIMD=ON
                                 -DWITH_SYSTEM_ZLIB=ON "-DDOS64_SDK_NASM=${host_nasm}" -DCMAKE_C_FLAGS=-DNO_PUTENV
                      DOCS ${docs_libjpeg})
add_dependencies(sdk-library-libjpeg sdk-host-nasm)

# libwebp's libraries, for WebP images, and its command-line tools, on a copy of the release with DOS64's patches. Its
# CMake package goes in lib, beside the libraries. The tools read and write PNG, JPEG and GIF images with the SDK's
# libraries; VWebP, which shows images with OpenGL, and the tools upstream does not install are not built.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libwebp")
set(DIRECTORIES CMakeLists.txt configure.ac cmake src sharpyuv examples imageio extras man)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libwebp/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libwebp/source")
file(GLOB webp_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${webp_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(webp_options -DCMAKE_INSTALL_DATADIR=lib)

foreach(program ANIM_UTILS VWEBP EXTRAS)
    list(APPEND webp_options -DWEBP_BUILD_${program}=OFF)
endforeach()

# Said though upstream builds them by default, as a build tree that had them off keeps that.
foreach(program CWEBP DWEBP GIF2WEBP IMG2WEBP WEBPINFO WEBPMUX)
    list(APPEND webp_options -DWEBP_BUILD_${program}=ON)
endforeach()

set(docs_libwebp
    README.md NEWS doc/api.md doc/tools.md doc/webp-container-spec.txt doc/webp-lossless-bitstream-spec.txt
    man/cwebp.1 man/dwebp.1 man/gif2webp.1 man/img2webp.1 man/webpinfo.1 man/webpmux.1)
list(TRANSFORM docs_libwebp PREPEND "${PROJECT_SOURCE_DIR}/third_party/libwebp/")

dos64_add_sdk_library(LIBWEBP "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING" "${SOURCE}/PATENTS"
                      LIBRARIES LIBPNG LIBJPEG GIFLIB
                      CMAKE_ARGS ${webp_options}
                      DOCS ${docs_libwebp})

# dav1d's AV1 decoder and its program, DAV1D.EXE, its assembly assembled with the host's NASM. Upstream builds with
# Meson: DOS64's CMake project in dav1d builds a copy of the release with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/dav1d")
set(DIRECTORIES include src tools COPYING)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/dav1d/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/dav1d/source")
file(GLOB dav1d_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dav1d_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libdav1d
    README.md NEWS)
list(TRANSFORM docs_libdav1d PREPEND "${PROJECT_SOURCE_DIR}/third_party/dav1d/")

dos64_add_sdk_library(LIBDAV1D "${CMAKE_CURRENT_SOURCE_DIR}/dav1d"
                      LICENSES "${SOURCE}/COPYING"
                      CMAKE_ARGS "-DDAV1D_SOURCE=${DESTINATION}" "-DDOS64_SDK_NASM=${host_nasm}"
                      DOCS ${docs_libdav1d})
add_dependencies(sdk-library-libdav1d sdk-host-nasm)

# libaom, the Alliance for Open Media's AV1 encoder and decoder, and its programs, AOMENC.EXE and AOMDEC.EXE, on a
# copy of the release with DOS64's patch. Its run-time dispatch is written by the host's Perl.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libaom")
set(DIRECTORIES CMakeLists.txt CHANGELOG aom aom_dsp aom_mem aom_ports aom_scale aom_util apps av1 cmake common examples
    stats test third_party)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libaom/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libaom/source")
file(GLOB aom_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${aom_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libaom
    README.md CHANGELOG AUTHORS doc/AlgorithmDescription.md doc/img doc/dev_guide)
list(TRANSFORM docs_libaom PREPEND "${PROJECT_SOURCE_DIR}/third_party/libaom/")

set(aom_options "-DDOS64_SDK_NASM=${host_nasm}" "-DCMAKE_ASM_NASM_COMPILER=${host_nasm}")

foreach(option DOCS TESTS TESTDATA EXAMPLES TOOLS)
    list(APPEND aom_options -DENABLE_${option}=0)
endforeach()

set(aom_licenses LICENSE PATENTS third_party/fastfeat/LICENSE third_party/libwebm/LICENSE.TXT
    third_party/libwebm/PATENTS.TXT third_party/libyuv/LICENSE third_party/vector/LICENSE third_party/x86inc/LICENSE)
list(TRANSFORM aom_licenses PREPEND "${PROJECT_SOURCE_DIR}/third_party/libaom/")

dos64_add_sdk_library(LIBAOM "${DESTINATION}"
                      LICENSES ${aom_licenses}
                      CMAKE_ARGS ${aom_options}
                      DOCS ${docs_libaom})
add_dependencies(sdk-library-libaom sdk-host-nasm)

# libde265, which decodes HEVC, and its program, DEC265.EXE, which shows nothing, as there is no SDL, on a copy of the
# release with DOS64's patches.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libde265")
set(DIRECTORIES CMakeLists.txt cmake libde265 dec265 extra libde265.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libde265/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libde265/source")
file(GLOB de265_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${de265_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libde265
    README.md)
list(TRANSFORM docs_libde265 PREPEND "${PROJECT_SOURCE_DIR}/third_party/libde265/")

dos64_add_sdk_library(LIBDE265 "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING"
                      CMAKE_ARGS -DENABLE_SDL=OFF -DENABLE_DECODER=ON
                      DOCS ${docs_libde265})

# kvazaar's HEVC encoder and its program, KVAZAAR.EXE. DOS64's CMake project in kvazaar builds a copy of the release
# with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/kvazaar")
set(DIRECTORIES src LICENSE)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/kvazaar/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libkvazaar/source")
file(GLOB kvazaar_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${kvazaar_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libkvazaar
    README.md CREDITS doc/kvazaar.1)
list(TRANSFORM docs_libkvazaar PREPEND "${PROJECT_SOURCE_DIR}/third_party/kvazaar/")

dos64_add_sdk_library(LIBKVAZAAR "${CMAKE_CURRENT_SOURCE_DIR}/kvazaar"
                      LICENSES "${SOURCE}/LICENSE"
                      CMAKE_ARGS "-DKVAZAAR_SOURCE=${DESTINATION}"
                      DOCS ${docs_libkvazaar})

# libheif, for HEIF images: HEIC, decoded by libde265 and encoded by kvazaar, AVIF, decoded by dav1d and encoded by
# libaom, JPEG ones by libjpeg-turbo, and uncompressed ones, with libsharpyuv for its colour conversion. DOS64 loads no
# libraries at run time, so its codecs are built in.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libheif")
set(DIRECTORIES CMakeLists.txt cmake libheif libheif.pc.in gnome examples heifio extra)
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

list(APPEND heif_options -DWITH_KVAZAAR=ON -DWITH_KVAZAAR_PLUGIN=OFF -DWITH_DAV1D=ON -DWITH_DAV1D_PLUGIN=OFF
     -DWITH_AOM_DECODER=ON -DWITH_AOM_DECODER_PLUGIN=OFF -DWITH_AOM_ENCODER=ON -DWITH_AOM_ENCODER_PLUGIN=OFF
     -DKVAZAAR_LIBRARY=kvazaar -DDAV1D_LIBRARY=dav1d -DAOM_LIBRARY=aom -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON)

foreach(option X265 X264 UVG266 VVDEC VVENC OpenH264_DECODER SvtEnc RAV1E OpenJPEG_ENCODER OpenJPEG_DECODER
               FFMPEG_DECODER OPENJPH_ENCODER EXAMPLE_HEIF_VIEW GDK_PIXBUF)
    list(APPEND heif_options -DWITH_${option}=OFF)
endforeach()

# Its programs, which read and write PNG, JPEG and WebP images; heif-view, which shows them with SDL, is not built.
list(APPEND heif_options -DWITH_EXAMPLES=ON -DWITH_EXAMPLE_HEIF_THUMB=ON)

set(docs_libheif
    README.md examples/heif-dec.1 examples/heif-enc.1 examples/heif-info.1 examples/heif-thumbnailer.1)
list(TRANSFORM docs_libheif PREPEND "${PROJECT_SOURCE_DIR}/third_party/libheif/")

dos64_add_sdk_library(LIBHEIF "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING"
                      LIBRARIES LIBDE265 LIBJPEG LIBPNG LIBWEBP LIBDAV1D LIBAOM LIBKVAZAAR
                      CMAKE_ARGS ${heif_options}
                      DOCS ${docs_libheif})

# SQLite's library.
dos64_add_sdk_library(LIBSQLITE "${CMAKE_CURRENT_SOURCE_DIR}/libsqlite"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sqlite/LICENSE.md")

set(docs_libarchive
    README.md NEWS libarchive/archive_entry.3 libarchive/archive_entry_acl.3 libarchive/archive_entry_linkify.3
    libarchive/archive_entry_misc.3 libarchive/archive_entry_paths.3 libarchive/archive_entry_perms.3
    libarchive/archive_entry_stat.3 libarchive/archive_entry_time.3 libarchive/archive_read.3
    libarchive/archive_read_add_passphrase.3 libarchive/archive_read_data.3 libarchive/archive_read_disk.3
    libarchive/archive_read_extract.3 libarchive/archive_read_filter.3 libarchive/archive_read_format.3
    libarchive/archive_read_free.3 libarchive/archive_read_header.3 libarchive/archive_read_new.3
    libarchive/archive_read_open.3 libarchive/archive_read_set_options.3 libarchive/archive_util.3
    libarchive/archive_write.3 libarchive/archive_write_blocksize.3 libarchive/archive_write_data.3
    libarchive/archive_write_disk.3 libarchive/archive_write_filter.3 libarchive/archive_write_finish_entry.3
    libarchive/archive_write_format.3 libarchive/archive_write_free.3 libarchive/archive_write_header.3
    libarchive/archive_write_new.3 libarchive/archive_write_open.3 libarchive/archive_write_set_options.3
    libarchive/archive_write_set_passphrase.3 libarchive/cpio.5 libarchive/libarchive-formats.5 libarchive/libarchive.3
    libarchive/libarchive_changes.3 libarchive/libarchive_internals.3 libarchive/mtree.5 libarchive/tar.5 tar/bsdtar.1
    cpio/bsdcpio.1 cat/bsdcat.1 unzip/bsdunzip.1)
list(TRANSFORM docs_libarchive PREPEND "${PROJECT_SOURCE_DIR}/third_party/libarchive/")

# libarchive, for archives of many formats, on the SDK's zlib, Zstandard and mbedTLS, and on libbz2, liblzma, liblz4 and
# Expat.
dos64_add_sdk_library(LIBARCHIVE "${CMAKE_CURRENT_SOURCE_DIR}/libarchive"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libarchive/COPYING"
                      LIBRARIES LIBBZ2 LIBLZMA LIBLZ4 EXPAT
                      DOCS ${docs_libarchive})

set(docs_pcre2
    README.md NEWS ChangeLog AUTHORS.md doc/pcre2.txt doc/man)
list(TRANSFORM docs_pcre2 PREPEND "${PROJECT_SOURCE_DIR}/third_party/pcre2/")

# PCRE2, for regular expressions.
dos64_add_sdk_library(PCRE2 "${CMAKE_CURRENT_SOURCE_DIR}/pcre2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/pcre2/LICENCE.md"
                               "${PROJECT_SOURCE_DIR}/third_party/pcre2/deps/sljit/LICENSE"
                      DOCS ${docs_pcre2})

set(docs_libxml2
    README.md NEWS)
list(TRANSFORM docs_libxml2 PREPEND "${PROJECT_SOURCE_DIR}/third_party/libxml2/")

# libxml2, for XML and HTML, as a tree.
dos64_add_sdk_library(LIBXML2 "${CMAKE_CURRENT_SOURCE_DIR}/libxml2"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libxml2/Copyright"
                      DOCS ${docs_libxml2})

# libavif, for AVIF images, decoded by dav1d and encoded by libaom, with its programs, AVIFENC.EXE, AVIFDEC.EXE and
# AVIFGAINMAPUTIL.EXE, on a copy of the release with DOS64's patch. The last one's options are read by libargparse,
# which upstream's build would download. pkg-config would find the host's libraries.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libavif")
set(DIRECTORIES CMakeLists.txt cmake include src apps contrib third_party libavif.pc.cmake LICENSE)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libavif/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libavif/source")
file(GLOB avif_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${avif_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(avif_options -DAVIF_BUILD_APPS=ON -DAVIF_CODEC_DAV1D=SYSTEM -DAVIF_CODEC_AOM=SYSTEM -DAVIF_LIBYUV=OFF
    -DAVIF_ZLIBPNG=SYSTEM -DAVIF_JPEG=SYSTEM -DAVIF_LIBXML2=SYSTEM -DAVIF_LIBSHARPYUV=SYSTEM
    "-DLIBSHARPYUV_INCLUDE_DIR=${DOS64_SYSROOT}/include/webp" -DCMAKE_DISABLE_FIND_PACKAGE_PkgConfig=ON
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON
    "-DFETCHCONTENT_SOURCE_DIR_LIBARGPARSE=${PROJECT_SOURCE_DIR}/third_party/libargparse")

set(docs_libavif
    README.md CHANGELOG.md doc/README.md doc/avifenc.1.md doc/avifdec.1.md)
list(TRANSFORM docs_libavif PREPEND "${PROJECT_SOURCE_DIR}/third_party/libavif/")

dos64_add_sdk_library(LIBAVIF "${DESTINATION}"
                      LICENSES "${SOURCE}/LICENSE" "${PROJECT_SOURCE_DIR}/third_party/libargparse/LICENSE.md"
                      LIBRARIES LIBDAV1D LIBAOM LIBWEBP LIBJPEG LIBPNG LIBXML2
                      CMAKE_ARGS ${avif_options}
                      DOCS ${docs_libavif})

set(docs_minizip
    README.md doc/README.md doc/mz_compress_level.md doc/mz_compress_method.md doc/mz_encoding.md doc/mz_error.md
    doc/mz_extrafield.md doc/mz_hash.md doc/mz_host_system.md doc/mz_open_mode.md doc/mz_os.md doc/mz_seek.md
    doc/mz_zip.md doc/mz_zip64.md doc/mz_zip_file.md doc/mz_zip_rw.md)
list(TRANSFORM docs_minizip PREPEND "${PROJECT_SOURCE_DIR}/third_party/minizip-ng/")

# minizip-ng, for ZIP archives, on the SDK's zlib, Zstandard and mbedTLS, and on libbz2 and liblzma.
dos64_add_sdk_library(MINIZIP "${CMAKE_CURRENT_SOURCE_DIR}/minizip-ng"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/minizip-ng/LICENSE" LIBRARIES LIBBZ2 LIBLZMA
                      DOCS ${docs_minizip})

# FreeType, for the glyphs of font files, on the SDK's zlib and on libpng and Brotli.
dos64_add_sdk_library(FREETYPE "${CMAKE_CURRENT_SOURCE_DIR}/freetype"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/freetype/LICENSE.TXT"
                               "${PROJECT_SOURCE_DIR}/third_party/freetype/docs/FTL.TXT"
                               "${PROJECT_SOURCE_DIR}/third_party/freetype/src/bdf/README"
                      LIBRARIES LIBPNG BROTLI
                      DOCS "${PROJECT_SOURCE_DIR}/third_party/freetype/README")

# HarfBuzz, which shapes text into the glyphs of a font, on FreeType, libpng and the SDK's zlib.
dos64_add_sdk_library(HARFBUZZ "${CMAKE_CURRENT_SOURCE_DIR}/harfbuzz"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/harfbuzz/COPYING"
                      LIBRARIES FREETYPE LIBPNG
                      DOCS "${PROJECT_SOURCE_DIR}/third_party/harfbuzz/README.md"
                           "${PROJECT_SOURCE_DIR}/third_party/harfbuzz/NEWS")

set(docs_libogg
    README.md CHANGES doc/libogg doc/framing.html doc/oggstream.html doc/rfc3533.txt)
list(TRANSFORM docs_libogg PREPEND "${PROJECT_SOURCE_DIR}/third_party/libogg/")

# libogg, for Ogg streams, by its own CMake build. Its header would include <sys/types.h>, which DOS64 does not have,
# and is left with an empty condition when the check does not find it.
dos64_add_sdk_library(LIBOGG "${PROJECT_SOURCE_DIR}/third_party/libogg"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libogg/COPYING"
                      CMAKE_ARGS -DINSTALL_DOCS=OFF -DINCLUDE_SYS_TYPES_H=0
                      DOCS ${docs_libogg})

# libvorbis, for Vorbis sound, with vorbisfile and vorbisenc, by its own CMake build, which asks for a CMake older than
# any that is left, on a copy of the release with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libvorbis")
set(DIRECTORIES CMakeLists.txt configure.ac cmake lib include vorbis.pc.in vorbisenc.pc.in vorbisfile.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libvorbis/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libvorbis/source")
file(GLOB vorbis_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${vorbis_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libvorbis
    README.md CHANGES doc/libvorbis doc/vorbisfile doc/vorbisenc)
list(TRANSFORM docs_libvorbis PREPEND "${PROJECT_SOURCE_DIR}/third_party/libvorbis/")

dos64_add_sdk_library(LIBVORBIS "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING"
                      LIBRARIES LIBOGG
                      CMAKE_ARGS -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                      DOCS ${docs_libvorbis})

# libFLAC and libFLAC++, for FLAC sound, by FLAC's own CMake build, on a copy of the release with DOS64's patch. Its
# programs are the FLAC package's (apps/flac).
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/flac")
set(DIRECTORIES CMakeLists.txt config.cmake.h.in flac-config.cmake.in cmake include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/flac/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/flac/source")
file(GLOB flac_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${flac_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libflac
    README.md CHANGELOG.md doc/isoflac.txt doc/foreign_metadata_storage.md examples/c examples/cpp)
list(TRANSFORM docs_libflac PREPEND "${PROJECT_SOURCE_DIR}/third_party/flac/")

dos64_add_sdk_library(LIBFLAC "${DESTINATION}"
                      LICENSES "${SOURCE}/COPYING.Xiph"
                      LIBRARIES LIBOGG
                      CMAKE_ARGS -DBUILD_PROGRAMS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF -DBUILD_DOCS=OFF
                                 -DINSTALL_MANPAGES=OFF
                      DOCS ${docs_libflac})

set(docs_libopus
    README doc/trivial_example.c)
list(TRANSFORM docs_libopus PREPEND "${PROJECT_SOURCE_DIR}/third_party/opus/")

# libopus, for Opus sound, by its own CMake build.
dos64_add_sdk_library(LIBOPUS "${PROJECT_SOURCE_DIR}/third_party/opus"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/opus/COPYING"
                      DOCS ${docs_libopus})

# opusfile, which plays Ogg Opus files, on a copy of the release with DOS64's patch, by a CMake project of DOS64's.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/opusfile")
set(DIRECTORIES src include opusfile.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/opusfile/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/opusfile/source")
file(GLOB opusfile_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${opusfile_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_opusfile
    README.md examples)
list(TRANSFORM docs_opusfile PREPEND "${PROJECT_SOURCE_DIR}/third_party/opusfile/")

dos64_add_sdk_library(OPUSFILE "${CMAKE_CURRENT_SOURCE_DIR}/opusfile"
                      LICENSES "${SOURCE}/COPYING"
                      LIBRARIES LIBOGG LIBOPUS
                      CMAKE_ARGS "-DOPUSFILE_SOURCE=${DESTINATION}"
                      DOCS ${docs_opusfile})

# dr_libs, single-header decoders of FLAC, MP3 and WAV sound, on a copy of the repository with DOS64's patch, installed
# by a CMake project of DOS64's.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/dr_libs")
set(DIRECTORIES dr_flac.h dr_mp3.h dr_wav.h)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/dr_libs/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/dr_libs/source")
file(GLOB dr_libs_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${dr_libs_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(DR_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/dr_libs"
                      LICENSES "${SOURCE}/LICENSE"
                      CMAKE_ARGS "-DDR_LIBS_SOURCE=${DESTINATION}"
                      DOCS "${SOURCE}/README.md")

# libxmp, which plays tracker modules, by its own CMake build, on a copy of the release with DOS64's patch.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libxmp")
set(DIRECTORIES CMakeLists.txt libxmp-config.cmake libxmp.pc.in cmake include src docs)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libxmp/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libxmp/source")
file(GLOB libxmp_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${libxmp_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libxmp
    README docs/libxmp.rst docs/formats.txt docs/Changelog examples/player-simple.c examples/showinfo.c)
list(TRANSFORM docs_libxmp PREPEND "${PROJECT_SOURCE_DIR}/third_party/libxmp/")

dos64_add_sdk_library(LIBXMP "${DESTINATION}"
                      LICENSES "${SOURCE}/docs/COPYING"
                      CMAKE_ARGS -DBUILD_SHARED=OFF -DLIBXMP_DOCS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                      DOCS ${docs_libxmp})

set(docs_speexdsp
    README ChangeLog doc/manual.pdf)
list(TRANSFORM docs_speexdsp PREPEND "${PROJECT_SOURCE_DIR}/third_party/speexdsp/")

# SpeexDSP, for resampling, echo cancelling and noise suppression, by a CMake project of DOS64's.
dos64_add_sdk_library(SPEEXDSP "${CMAKE_CURRENT_SOURCE_DIR}/speexdsp"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/speexdsp/COPYING"
                      CMAKE_ARGS "-DSPEEXDSP_SOURCE=${PROJECT_SOURCE_DIR}/third_party/speexdsp"
                      DOCS ${docs_speexdsp})

# FluidSynth, which synthesizes MIDI from SoundFonts, by its own CMake build, on a copy of the release with the VDM's
# DOS64 patch and then the library's, which adds a DOS64 audio driver. Its tables are computed at compile time with
# gcem, a submodule of FluidSynth's that is one of DOS64's own here.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/fluidsynth")
set(DIRECTORIES CMakeLists.txt FluidSynthConfig.cmake.in fluidsynth.pc.in fluidsynth.service.in fluidsynth.conf.in
                cmake_admin include src contrib test doc)
set(PATCHES "${PROJECT_SOURCE_DIR}/dosbox/patches/fluidsynth")
set(SUBDIRECTORY_PATCHES . "${CMAKE_CURRENT_SOURCE_DIR}/fluidsynth/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/fluidsynth/source")
file(GLOB fluidsynth_patches CONFIGURE_DEPENDS "${PATCHES}/*.patch"
     "${CMAKE_CURRENT_SOURCE_DIR}/fluidsynth/patches/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${fluidsynth_patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")
unset(SUBDIRECTORY_PATCHES)

set(docs_fluidsynth
    README.md doc/fluidsynth.1 doc/examples)
list(TRANSFORM docs_fluidsynth PREPEND "${SOURCE}/")

dos64_add_sdk_library(FLUIDSYNTH "${DESTINATION}"
                      LICENSES "${SOURCE}/LICENSE" "${PROJECT_SOURCE_DIR}/third_party/gcem/LICENSE"
                      CMAKE_ARGS "-DGCEM_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/third_party/gcem/include"
                                 -Denable-network=off -Denable-libsndfile=off -Denable-ladspa=off -Denable-dbus=off
                                 -Denable-readline=off -Denable-openmp=off -Denable-threads=off -Denable-signalsmith=off
                                 -Denable-systemd=off -Denable-jack=off -Denable-pulseaudio=off -Denable-pipewire=off
                                 -Denable-portaudio=off -Denable-sdl3=off -Denable-oss=off -Denable-midishare=off
                                 -Denable-opensles=off -Denable-oboe=off
                      DOCS ${docs_fluidsynth})

set(docs_libmt32emu
    README.md NEWS.txt AUTHORS.txt)
list(TRANSFORM docs_libmt32emu PREPEND "${PROJECT_SOURCE_DIR}/third_party/munt/mt32emu/")

# libmt32emu, Munt's emulator of Roland's MT-32, by its own CMake build, which asks CPack for a generator. Only its
# Devel component is installed: the other is documentation in share/doc, which DOCS installs instead.
dos64_add_sdk_library(LIBMT32EMU "${PROJECT_SOURCE_DIR}/third_party/munt/mt32emu"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/munt/mt32emu/COPYING.LESSER.txt"
                      CMAKE_ARGS -DBUILD_TESTING=OFF -DCPACK_GENERATOR=ZIP -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                      INSTALL_COMPONENTS Devel
                      DOCS ${docs_libmt32emu})

set(docs_sdl2
    README.md README-SDL.txt WhatsNew.txt CREDITS.txt docs)
list(TRANSFORM docs_sdl2 PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl2/")
# And DOS64's sample of it.
list(APPEND docs_sdl2 "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/sample")

# SDL 2, by its own CMake build with DOS64's patches, which has it include the platform block of sdl2/dos64, where
# DOS64's backends are. The release is the submodule whose headers the VDM declares its calls with.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl2")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src sdl2.m4 sdl2.pc.in sdl2-config.in sdl2-config.cmake.in
    sdl2-config-version.cmake.in SDL2Config.cmake.in SDL2.spec.in cmake_uninstall.cmake.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl2/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl2/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL2 "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl2/LICENSE.txt"
                      CMAKE_ARGS "-DSDL_DOS64_DIR=${CMAKE_CURRENT_SOURCE_DIR}/sdl2/dos64" -DSDL_TEST=OFF
                                 -DSDL_HIDAPI=OFF -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_VULKAN=OFF
                                 -DSDL_SYSTEM_ICONV=OFF
                      DOCS ${docs_sdl2})

set(docs_sdl3
    README.md WhatsNew.txt CREDITS.md docs)
list(TRANSFORM docs_sdl3 PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl3/")
# And DOS64's sample of it.
list(APPEND docs_sdl3 "${CMAKE_CURRENT_SOURCE_DIR}/sdl3/sample")

# SDL 3, ported as SDL 2 is: its own CMake build with DOS64's patches, which has it include the platform block of
# sdl3/dos64, where DOS64's backends are.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl3")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl3/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl3/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL3 "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl3/LICENSE.txt"
                      CMAKE_ARGS "-DSDL_DOS64_DIR=${CMAKE_CURRENT_SOURCE_DIR}/sdl3/dos64" -DSDL_SHARED=OFF
                                 -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_EXAMPLES=OFF -DSDL_HIDAPI=OFF
                                 -DSDL_OPENGL=OFF -DSDL_OPENGLES=OFF -DSDL_VULKAN=OFF -DSDL_GPU=OFF
                                 -DSDL_CAMERA=OFF -DSDL_SYSTEM_ICONV=OFF
                      DOCS ${docs_sdl3})

set(docs_sdl2_image
    README.txt CHANGES.txt)
list(TRANSFORM docs_sdl2_image PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl2_image/")

# SDL_image, which loads pictures into SDL 2's surfaces, on the SDK's libpng, libjpeg-turbo, libwebp and libavif rather
# than the copy of stb_image it comes with, with its viewers, SHOWIMAGE.EXE and SHOWANIM.EXE. The SDK has no libtiff nor
# libjxl, so it loads neither TIFF nor JPEG XL. Its install rules without a component are the viewers'.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl2_image")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src examples SDL2_image.pc.in SDL2_imageConfig.cmake.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl2_image/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl2_image/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL2_IMAGE "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl2_image/LICENSE.txt"
                      LIBRARIES SDL2 LIBPNG LIBJPEG LIBWEBP LIBAVIF
                      INSTALL_COMPONENTS devel DEVEL Unspecified
                      CMAKE_ARGS -DSDL2IMAGE_DEPS_SHARED=OFF -DSDL2IMAGE_BACKEND_STB=OFF -DSDL2IMAGE_AVIF=ON
                                 -DSDL2IMAGE_WEBP=ON -DSDL2IMAGE_TIF=OFF -DSDL2IMAGE_JXL=OFF -DSDL2IMAGE_SAMPLES=ON
                                 -DSDL2IMAGE_SAMPLES_INSTALL=ON
                      DOCS ${docs_sdl2_image})

set(docs_sdl3_image
    README.md CHANGES.txt)
list(TRANSFORM docs_sdl3_image PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl3_image/")

# SDL_image for SDL 3, built as SDL_image for SDL 2 is, its viewers' install rules among those without a component.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl3_image")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src examples)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl3_image/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl3_image/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL3_IMAGE "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl3_image/LICENSE.txt"
                      LIBRARIES SDL3 LIBPNG LIBJPEG LIBWEBP LIBAVIF
                      INSTALL_COMPONENTS devel DEVEL Unspecified
                      CMAKE_ARGS -DSDLIMAGE_DEPS_SHARED=OFF -DSDLIMAGE_BACKEND_STB=OFF -DSDLIMAGE_AVIF=ON
                                 -DSDLIMAGE_WEBP=ON -DSDLIMAGE_TIF=OFF -DSDLIMAGE_JXL=OFF -DSDLIMAGE_SAMPLES=ON
                                 -DSDLIMAGE_SAMPLES_INSTALL=ON
                      DOCS ${docs_sdl3_image})

set(docs_sdl2_mixer
    README.txt CHANGES.txt)
list(TRANSFORM docs_sdl2_mixer PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer/")

# SDL_mixer, which mixes sounds and plays music with SDL 2, on the SDK's libFLAC, libvorbis, opusfile, libxmp and
# FluidSynth, with its own minimp3 and Timidity, and its players, PLAYMUS.EXE and PLAYWAVE.EXE. The SDK has no WavPack
# nor Game Music Emu, and DOS64 no program that plays music for another, nor signal() for the players, whose Ctrl+C
# then ends them.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src playmus.c playwave.c SDL2_mixer.pc.in
    SDL2_mixerConfig.cmake.in version.rc)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl2_mixer/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl2_mixer/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL2_MIXER "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer/LICENSE.txt"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer/src/codecs/timidity/COPYING"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer/src/codecs/timidity/README"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl2_mixer/src/codecs/minimp3/LICENSE"
                      LIBRARIES SDL2 LIBOGG LIBVORBIS LIBFLAC LIBOPUS OPUSFILE LIBXMP FLUIDSYNTH
                      INSTALL_COMPONENTS devel Unspecified
                      CMAKE_ARGS -DSDL2MIXER_DEPS_SHARED=OFF -DSDL2MIXER_CMD=OFF -DSDL2MIXER_WAVPACK=OFF
                                 -DSDL2MIXER_GME=OFF -DSDL2MIXER_FLAC_LIBFLAC=ON -DSDL2MIXER_FLAC_DRFLAC=OFF
                                 -DSDL2MIXER_VORBIS=VORBISFILE -DSDL2MIXER_SAMPLES=ON -DSDL2MIXER_SAMPLES_INSTALL=ON
                                 -DHAVE_SIGNAL_H=0
                      DOCS ${docs_sdl2_mixer})

set(docs_sdl3_mixer
    README.md CHANGES.txt)
list(TRANSFORM docs_sdl3_mixer PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/")

# SDL_mixer for SDL 3, on the SDK's libraries as SDL_mixer for SDL 2 is, with its own dr_mp3 and Timidity. Upstream has
# no programs for its users, only tests of the library, which are not built.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl3_mixer/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl3_mixer/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL3_MIXER "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/LICENSE.txt"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/src/timidity/COPYING"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/src/timidity/COPYING.artistic"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/src/timidity/COPYING.LGPL"
                               "${PROJECT_SOURCE_DIR}/third_party/sdl3_mixer/src/dr_libs/LICENSE"
                      LIBRARIES SDL3 LIBOGG LIBVORBIS LIBFLAC LIBOPUS OPUSFILE LIBXMP FLUIDSYNTH
                      INSTALL_COMPONENTS devel
                      CMAKE_ARGS -DSDLMIXER_DEPS_SHARED=OFF -DSDLMIXER_WAVPACK=OFF -DSDLMIXER_GME=OFF
                                 -DSDLMIXER_FLAC_LIBFLAC=ON -DSDLMIXER_FLAC_DRFLAC=OFF -DSDLMIXER_VORBIS_STB=OFF
                                 -DSDLMIXER_VORBIS_VORBISFILE=ON -DSDLMIXER_MP3_MPG123=OFF -DSDLMIXER_TESTS=OFF
                                 -DSDLMIXER_EXAMPLES=OFF
                      DOCS ${docs_sdl3_mixer})

set(docs_sdl2_ttf
    README.txt CHANGES.txt)
list(TRANSFORM docs_sdl2_ttf PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl2_ttf/")

# SDL_ttf, which draws text with TrueType and other fonts for SDL 2, on the SDK's FreeType, and shaped by its
# HarfBuzz. Upstream's build installs no programs: showfont and glfont are its examples.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl2_ttf")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake SDL_ttf.c SDL_ttf.h SDL2_ttfConfig.cmake.in SDL2_ttf.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl2_ttf/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl2_ttf/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL2_TTF "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl2_ttf/LICENSE.txt"
                      LIBRARIES SDL2 FREETYPE HARFBUZZ
                      INSTALL_COMPONENTS devel
                      CMAKE_ARGS -DSDL2TTF_HARFBUZZ=ON -DSDL2TTF_SAMPLES=OFF
                      DOCS ${docs_sdl2_ttf})

set(docs_sdl3_ttf
    README.md CHANGES.txt)
list(TRANSFORM docs_sdl3_ttf PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl3_ttf/")

# SDL_ttf for SDL 3, on the SDK's libraries as SDL_ttf for SDL 2 is, with SHOWFONT.EXE, which shows a font's text. Its
# other samples need OpenGL, SDL's GPU or fonts of their developers'. The SDK has no PlutoSVG, for colour emoji drawn
# in SVG.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl3_ttf")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src examples)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl3_ttf/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl3_ttf/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL3_TTF "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl3_ttf/LICENSE.txt"
                      LIBRARIES SDL3 FREETYPE HARFBUZZ
                      INSTALL_COMPONENTS devel Unspecified
                      CMAKE_ARGS -DSDLTTF_STRICT=ON -DSDLTTF_PLUTOSVG=OFF -DSDLTTF_SAMPLES=ON
                                 -DSDLTTF_SAMPLES_INSTALL=ON
                      DOCS ${docs_sdl3_ttf})

set(docs_sdl2_net
    README.txt CHANGES.txt)
list(TRANSFORM docs_sdl2_net PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl2_net/")

# SDL_net, SDL 2's TCP and UDP networking, on DOS64's sockets. Upstream's build installs no programs: chat, chatd and
# showinterfaces are its examples.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl2_net")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake include src SDL2_netConfig.cmake.in SDL2_net.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl2_net/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl2_net/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL2_NET "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl2_net/LICENSE.txt"
                      LIBRARIES SDL2
                      INSTALL_COMPONENTS devel
                      CMAKE_ARGS -DSDL2NET_SAMPLES=OFF
                      DOCS ${docs_sdl2_net})

set(docs_sdl3_net
    README.md)
list(TRANSFORM docs_sdl3_net PREPEND "${PROJECT_SOURCE_DIR}/third_party/sdl3_net/")

# SDL_net, SDL 3's TCP and UDP networking, on DOS64's sockets, and its examples, which its build installs when asked.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/sdl3_net")
set(DIRECTORIES CMakeLists.txt LICENSE.txt cmake examples include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/sdl3_net/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/sdl3_net/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(SDL3_NET "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/sdl3_net/LICENSE.txt"
                      LIBRARIES SDL3
                      INSTALL_COMPONENTS devel Unspecified
                      CMAKE_ARGS -DSDLNET_SAMPLES=ON -DSDLNET_SAMPLES_INSTALL=ON
                      DOCS ${docs_sdl3_net})

set(docs_physfs
    README.txt docs/CHANGELOG.txt docs/CREDITS.txt)
list(TRANSFORM docs_physfs PREPEND "${PROJECT_SOURCE_DIR}/third_party/physfs/")

# PhysicsFS, which reads directories and archives as one tree of files, by its own CMake build, on a copy of the release
# with DOS64's patch, which adds DOS64's platform layer. Its build installs test_physfs.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/physfs")
set(DIRECTORIES CMakeLists.txt LICENSE.txt extras src test)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/physfs/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/physfs/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(PHYSFS "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/physfs/LICENSE.txt"
                      CMAKE_ARGS -DPHYSFS_BUILD_SHARED=OFF -DPHYSFS_BUILD_DOCS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5
                      DOCS ${docs_physfs})

# TinyGL, a software OpenGL subset, by a CMake project of DOS64's, on a copy of the imported release with DOS64's patch,
# which adds its driver for DOS64's screen. Upstream's build installs nothing: its examples go with its documentation.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/tinygl")
set(DIRECTORIES include src examples LICENSE README LIMITATIONS Changelog)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/tinygl/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/tinygl/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_tinygl
    README LIMITATIONS Changelog examples/gears.c examples/spin.c examples/mech.c examples/texobj.c examples/glu.c
    examples/glu.h examples/ui.h examples/dos64.c)
list(TRANSFORM docs_tinygl PREPEND "${DESTINATION}/")

dos64_add_sdk_library(TINYGL "${CMAKE_CURRENT_SOURCE_DIR}/tinygl"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/tinygl/LICENSE"
                      CMAKE_ARGS "-DTINYGL_SOURCE=${DESTINATION}"
                      DOCS ${docs_tinygl})

set(docs_box2d
    README.md docs/overview.md docs/hello.md docs/foundation.md docs/simulation.md docs/collision.md docs/character.md
    docs/large_worlds.md docs/recording.md docs/loose_ends.md docs/questions.md docs/release_notes_v320.md)
list(TRANSFORM docs_box2d PREPEND "${PROJECT_SOURCE_DIR}/third_party/box2d/")

# Box2D, 2D physics for games, by its own CMake build, on a copy of the release with DOS64's patch. Its build installs
# no programs.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/box2d")
set(DIRECTORIES CMakeLists.txt LICENSE include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/box2d/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/box2d/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(BOX2D "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/box2d/LICENSE"
                      CMAKE_ARGS -DBOX2D_SAMPLES=OFF -DBOX2D_UNIT_TESTS=OFF -DBOX2D_BENCHMARKS=OFF
                      DOCS ${docs_box2d})

# nghttp2's library, HTTP/2's framing and header compression, without its programs, from a copy of its sources with
# DOS64's patches.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/nghttp2")
set(DIRECTORIES cmake lib doc third-party src examples contrib bpf integration-tests CMakeLists.txt CMakeOptions.txt
                cmakeconfig.h.in README.rst COPYING AUTHORS ChangeLog NEWS)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libnghttp2/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libnghttp2/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(LIBNGHTTP2 "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/nghttp2/COPYING"
                      CMAKE_ARGS -DENABLE_LIB_ONLY=ON -DBUILD_STATIC_LIBS=ON -DENABLE_DOC=OFF -DBUILD_TESTING=OFF
                      DOCS "${PROJECT_SOURCE_DIR}/third_party/nghttp2/README.rst"
                           "${PROJECT_SOURCE_DIR}/third_party/nghttp2/doc/programmers-guide.rst")

# libcurl, transfers by URL (HTTP, HTTPS, FTP and more), from a copy of its sources with DOS64's patches, which call
# libdos64's sockets and files and take DOS64's certificates. CURL.EXE, the application, is built from the same sources
# and options (apps/curl).
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/curl")
set(DIRECTORIES CMake include lib src docs scripts CMakeLists.txt COPYING README.md CHANGES.md RELEASE-NOTES
                curl-config.in libcurl.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libcurl/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libcurl/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches}
             "${CMAKE_CURRENT_SOURCE_DIR}/libcurl/Options.cmake")
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_libcurl "${DESTINATION}/README.md" "${DESTINATION}/docs/SSLCERTS.md" "${DESTINATION}/docs/HTTP-COOKIES.md"
    "${DESTINATION}/docs/libcurl/libcurl.md" "${DESTINATION}/docs/libcurl/libcurl-tutorial.md"
    "${DESTINATION}/docs/libcurl/libcurl-easy.md" "${DESTINATION}/docs/libcurl/libcurl-multi.md"
    "${DESTINATION}/docs/libcurl/libcurl-errors.md" "${DESTINATION}/docs/examples/simple.c"
    "${DESTINATION}/docs/examples/https.c" "${DESTINATION}/docs/examples/url2file.c")

dos64_add_sdk_library(LIBCURL "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/curl/COPYING"
                      LIBRARIES LIBNGHTTP2 BROTLI
                      CMAKE_ARGS -C "${CMAKE_CURRENT_SOURCE_DIR}/libcurl/Options.cmake" -DBUILD_CURL_EXE=OFF
                                 -DENABLE_CURL_MANUAL=OFF
                      DOCS ${docs_libcurl})

set(docs_chipmunk2d README.textile VERSION.txt doc-src/chipmunk-docs.textile)
list(TRANSFORM docs_chipmunk2d PREPEND "${PROJECT_SOURCE_DIR}/third_party/chipmunk2d/")

# Chipmunk2D, 2D physics for games, by this project's CMake build, on a copy of the release with DOS64's patch. Its
# demos, which draw with OpenGL, are not built.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/chipmunk2d")
set(DIRECTORIES LICENSE.txt include src)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/chipmunk2d/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/chipmunk2d/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

dos64_add_sdk_library(CHIPMUNK2D "${CMAKE_CURRENT_SOURCE_DIR}/chipmunk2d"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/chipmunk2d/LICENSE.txt"
                      CMAKE_ARGS "-DCHIPMUNK_SOURCE=${DESTINATION}"
                      DOCS ${docs_chipmunk2d})

# libssh2, the SSH protocol's client side (sessions, channels, SFTP and SCP), from a copy of its sources with DOS64's
# patch, which calls libdos64's sockets, on the SDK's mbedTLS and zlib-ng.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/libssh2")
set(DIRECTORIES cmake docs include src CMakeLists.txt COPYING README NEWS RELEASE-NOTES libssh2.pc.in)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/libssh2/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/libssh2/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

# Its documentation, a manual page a function and upstream's notes, installs where the SDK's libraries keep theirs.
dos64_add_sdk_library(LIBSSH2 "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/libssh2/COPYING"
                      CMAKE_ARGS -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_EXAMPLES=OFF
                                 -DBUILD_TESTING=OFF -DCRYPTO_BACKEND=mbedTLS -DENABLE_ZLIB_COMPRESSION=ON
                                 -DCMAKE_INSTALL_DOCDIR=share/docs/LIBSSH2 -DCMAKE_INSTALL_MANDIR=share/docs/LIBSSH2)

# GoogleTest and GoogleMock, unit tests for C++ programs, from a copy of the submodule the host's own tests use, with
# DOS64's patch. It is built without pthreads: DOS64 has none.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/googletest")
set(DIRECTORIES CMakeLists.txt googletest googlemock docs LICENSE README.md)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/googletest/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/googletest/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_googletest
    README.md docs/primer.md docs/advanced.md docs/faq.md docs/samples.md docs/reference docs/gmock_for_dummies.md
    docs/gmock_cheat_sheet.md docs/gmock_cook_book.md docs/gmock_faq.md)
list(TRANSFORM docs_googletest PREPEND "${PROJECT_SOURCE_DIR}/third_party/googletest/")

dos64_add_sdk_library(GOOGLETEST "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/googletest/LICENSE"
                      CMAKE_ARGS -DBUILD_SHARED_LIBS=OFF -DBUILD_GMOCK=ON -DINSTALL_GTEST=ON
                                 -Dgtest_disable_pthreads=ON
                      DOCS ${docs_googletest})

# Unity, unit tests for C programs, by upstream's CMake build on a copy of the release with DOS64's patch, with its
# fixtures and its check of memory that is not freed.
set(SOURCE "${PROJECT_SOURCE_DIR}/third_party/unity")
set(DIRECTORIES CMakeLists.txt unityConfig.cmake LICENSE.txt src extras)
set(PATCHES "${CMAKE_CURRENT_SOURCE_DIR}/unity/patches")
set(DESTINATION "${DOS64_SDK_DIR}/libraries/unity/source")
file(GLOB patches CONFIGURE_DEPENDS "${PATCHES}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${patches})
include("${PROJECT_SOURCE_DIR}/cmake/PrepareImportedSource.cmake")

set(docs_unity
    README.md docs/UnityAssertionsReference.md docs/UnityConfigurationGuide.md docs/UnityGettingStartedGuide.md
    docs/UnityKnownIssues.md)
list(TRANSFORM docs_unity PREPEND "${PROJECT_SOURCE_DIR}/third_party/unity/")

dos64_add_sdk_library(UNITY "${DESTINATION}"
                      LICENSES "${PROJECT_SOURCE_DIR}/third_party/unity/LICENSE.txt"
                      CMAKE_ARGS -DUNITY_EXTENSION_FIXTURE=ON -DUNITY_EXTENSION_MEMORY=ON
                      DOCS ${docs_unity})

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