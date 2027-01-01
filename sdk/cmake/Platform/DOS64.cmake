# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# CMake platform module for DOS64, found through the SDK's toolchain file, and among the modules of DOS64's own CMake in
# \DEV\SHARE\CMAKE (D125).
#
# Programs are .exe files starting at dos64_start, DLLs are .dll files starting at dos64_dll_start with an import
# library next to them, both from libdos64. DOS64 is set, and neither WIN32 nor UNIX is.

set(DOS64 1)

set(CMAKE_EXECUTABLE_SUFFIX ".exe")
set(CMAKE_STATIC_LIBRARY_PREFIX "lib")
set(CMAKE_STATIC_LIBRARY_SUFFIX ".a")
set(CMAKE_SHARED_LIBRARY_PREFIX "")
set(CMAKE_SHARED_LIBRARY_SUFFIX ".dll")
set(CMAKE_SHARED_MODULE_PREFIX "")
set(CMAKE_SHARED_MODULE_SUFFIX ".dll")
set(CMAKE_IMPORT_LIBRARY_PREFIX "lib")
set(CMAKE_IMPORT_LIBRARY_SUFFIX ".dll.a")
set(CMAKE_FIND_LIBRARY_PREFIXES "lib" "")
set(CMAKE_FIND_LIBRARY_SUFFIXES ".dll.a" ".a" ".lib")
set(CMAKE_LINK_LIBRARY_SUFFIX "")
set(CMAKE_DL_LIBS "")

# find_package(), find_library() and the others look in the SDK for its libraries: on a host in the sysroot, which the
# toolchain file makes the root they search, and on DOS64 in \DEV, four directories above this file.
if(CMAKE_SYSROOT)
    list(APPEND CMAKE_SYSTEM_PREFIX_PATH "/")
else()
    get_filename_component(dos64_dev "${CMAKE_CURRENT_LIST_DIR}/../../../.." ABSOLUTE)
    list(APPEND CMAKE_SYSTEM_PREFIX_PATH "${dos64_dev}")
    unset(dos64_dev)
endif()

set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS TRUE)

# clang links programs with crt1.o and DLLs with dllcrt1.o, from the C library, and both with the runtime libraries
# (D123). MODULE libraries are drivers: they start at DriverEntry, import from the kernel through dos64krnl.lib, and get
# neither the C library, which makes syscalls and uses the vector registers, nor its start-up code. The entry point
# comes before the target's own link flags, which dos64_fsd() gives a file system driver to have none.
set(CMAKE_SHARED_MODULE_SUFFIX ".sys")

foreach(lang C CXX)
    string(CONCAT CMAKE_${lang}_CREATE_SHARED_LIBRARY
                  "<CMAKE_${lang}_COMPILER> <CMAKE_SHARED_LIBRARY_${lang}_FLAGS> <LANGUAGE_COMPILE_FLAGS> <LINK_FLAGS> "
                  "-shared -o <TARGET> -Wl,--out-implib,<TARGET_IMPLIB> <OBJECTS> <LINK_LIBRARIES>")
    string(CONCAT CMAKE_${lang}_CREATE_SHARED_MODULE
                  "<CMAKE_${lang}_COMPILER> <LANGUAGE_COMPILE_FLAGS> -shared -nostdlib -Wl,--entry,DriverEntry "
                  "-Wl,--subsystem,native <LINK_FLAGS> -o <TARGET> <OBJECTS> <LINK_LIBRARIES> -ldos64krnl")
endforeach()

# From C++20 on CMake scans the sources for modules with clang-scan-deps, whenever clang is new enough to have it. \DEV
# does not have it: without the rule, CMake compiles them as it does older C++, and refuses only named modules (D549).
# CMake includes this file again after the compiler's own module, which sets the rule.
if(NOT CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS)
    unset(CMAKE_CXX_SCANDEP_SOURCE)
endif()

# Debugging information (D379): DWARF in the image by default, with -g in the Debug and RelWithDebInfo configurations,
# as CMake gives them; DOS64_DEBUG_FORMAT=CodeView compiles CodeView instead and writes a PDB beside each program and
# DLL in those configurations, which lld keeps only in a PDB.
set(DOS64_DEBUG_FORMAT "DWARF" CACHE STRING "Debugging information: DWARF in the image, or CodeView in a PDB")
set_property(CACHE DOS64_DEBUG_FORMAT PROPERTY STRINGS DWARF CodeView)

if(DOS64_DEBUG_FORMAT STREQUAL "CodeView")
    foreach(lang C CXX)
        string(APPEND CMAKE_${lang}_FLAGS_INIT " -gcodeview")
    endforeach()

    foreach(kind EXE SHARED)
        foreach(config DEBUG RELWITHDEBINFO)
            string(APPEND CMAKE_${kind}_LINKER_FLAGS_${config}_INIT " -Wl,--pdb=")
        endforeach()
    endforeach()
elseif(NOT DOS64_DEBUG_FORMAT STREQUAL "DWARF")
    message(FATAL_ERROR "DOS64_DEBUG_FORMAT is DWARF or CodeView, not ${DOS64_DEBUG_FORMAT}")
endif()

# Splits a program's or DLL's DWARF into NAME.DBG beside it, after each link, as DOS64's own files are (D379): the
# image keeps its debug directory, whose GUID and age NAME.DBG carries too, and DEBUG finds and matches it by them.
#
#   dos64_split_debug(<target>)
function(dos64_split_debug target)
    if(NOT CMAKE_OBJCOPY)
        message(FATAL_ERROR "dos64_split_debug needs llvm-objcopy")
    endif()

    set(image "$<TARGET_FILE:${target}>")
    set(debug_file "$<TARGET_FILE_DIR:${target}>/$<TARGET_FILE_BASE_NAME:${target}>.dbg")
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${CMAKE_OBJCOPY}" --only-keep-debug "${image}" "${debug_file}"
        COMMAND "${CMAKE_OBJCOPY}" --strip-debug "${image}"
        COMMENT "Splitting the debugging information of ${target}"
        VERBATIM)
endfunction()

# Makes a MODULE library an installable file system driver (D392), NAME.IFS: a driver without an entry point, as the
# kernel calls its FS_INIT and never DriverEntry, whose FS_NAME, FS_ATTRIBUTE and FS_* entry points are exports.
#
#   dos64_fsd(<target>)
function(dos64_fsd target)
    set_target_properties(${target} PROPERTIES SUFFIX ".IFS")
    target_link_options(${target} PRIVATE "-Wl,--entry=" "-Wl,-Xlink=-noentry")
endfunction()

# Makes an executable a Sapphire program (D343), NAME.APP or NAME.ACC: a PE32+ image of the sapphire subsystem
# (5341h), which COMMAND.COM does not run. SAPPHIRE.EXE loads it with DOS64_SYS_LOAD_MODULE and calls
# dos64_sap_start from sapcrt1.cpp, passing the sap_host_api function table; the program's app_main() takes it from
# there. The standard crt1.o is left out (-nostartfiles) because it calls main(); sapcrt1.cpp calls app_main()
# instead: it is in the Sapphire bindings (sapphire), which the target links, and the linker takes it from there for
# the entry symbol, so a program in C needs no C++ compiler (D459).
#
#   dos64_sapphire_app(<target> [ACC])
#
# With ACC, the suffix is .ACC (an accessory, which MAXVIEW runs in a window of its own); without it, .APP.
function(dos64_sapphire_app target)
    set(acc ${ARGN})

    if(acc)
        set_target_properties(${target} PROPERTIES SUFFIX ".ACC")
    else()
        set_target_properties(${target} PROPERTIES SUFFIX ".APP")
    endif()

    target_link_options(${target} PRIVATE -nostartfiles -Wl,--subsystem,0x5341 -Wl,--entry,dos64_sap_start)
    target_link_libraries(${target} PRIVATE sapphire)
endfunction()

# Adds an .icon section to a built executable (D344): the SVG or PNG icons the file manager shows.
# The icon section binary is built by tools/icons/mkicon.py from SVG files, then embedded with
# llvm-objcopy --add-section.
#
#   dos64_add_icon(<target> <svg_file> [<svg_file>...])
#
# Each SVG file becomes icon number 1, 2, ... in the .icon section. The first is the program's own icon.
function(dos64_add_icon target)
    set(svg_files ${ARGN})

    if(NOT svg_files)
        return()
    endif()

    find_program(DOS64_PYTHON NAMES python3 REQUIRED)
    set(mkicon "${CMAKE_SOURCE_DIR}/tools/icons/mkicon.py")

    set(icon_bin "${CMAKE_CURRENT_BINARY_DIR}/${target}_icon.bin")
    set(icon_args "")

    set(num 1)
    foreach(svg ${svg_files})
        list(APPEND icon_args --svg ${num}=${svg})
        math(EXPR num "${num} + 1")
    endforeach()

    add_custom_command(
        OUTPUT "${icon_bin}"
        COMMAND "${DOS64_PYTHON}" -I "${mkicon}" --output "${icon_bin}" ${icon_args}
        DEPENDS "${mkicon}" ${svg_files}
        COMMENT "Building .icon section for ${target}"
        VERBATIM)

    add_custom_target(${target}_icon DEPENDS "${icon_bin}")

    # Embeds the .icon section into the built executable after linking.
    find_program(DOS64_OBJCOPY NAMES llvm-objcopy objcopy REQUIRED)

    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND "${DOS64_OBJCOPY}" --add-section ".icon=${icon_bin}"
                --set-section-flags ".icon=readonly,data"
                "$<TARGET_FILE:${target}>"
        DEPENDS ${target}_icon
        COMMENT "Embedding .icon section into $<TARGET_FILE:${target}>"
        VERBATIM)
endfunction()

# Compiles a Sapphire resource script (.SRS) and links the resulting .rsrc and .icon sections into a built
# executable (D344). The script is compiled by SRSC, the resource compiler built for the host from tools/srsc
# (and for DOS64 in \DEV\BIN), which writes a COFF object carrying the .rsrc and .icon sections; the object is
# linked into the program as any object, and the generated C header of the resource numbers is added to the
# target's include directories.
#
#   sapphire_add_resources(<target> <script.srs>)
#
# The .SRS script may contain STRINGTABLE, DIALOG, MENU, ICON, IMAGE and DATA statements. ICON statements go to
# the .icon section; everything else goes to .rsrc. The generated header is <target>_res.h in the build directory.
function(sapphire_add_resources target script)
    if(NOT EXISTS "${script}")
        message(FATAL_ERROR "sapphire_add_resources: ${script} not found")
    endif()

    # Find SRSC: the host-built resource compiler.
    find_program(DOS64_SRSC NAMES srsc
        PATHS "${CMAKE_SOURCE_DIR}/build/host-tools/tools/srsc"
              "${CMAKE_SOURCE_DIR}/build/*/tools/srsc"
              "${DOS64_SYSROOT}/bin"
        REQUIRED)

    get_filename_component(script_abs "${script}" ABSOLUTE)
    get_filename_component(script_dir "${script_abs}" DIRECTORY)

    set(coff_obj "${CMAKE_CURRENT_BINARY_DIR}/${target}_res.obj")
    set(header_file "${CMAKE_CURRENT_BINARY_DIR}/${target}_res.h")

    add_custom_command(
        OUTPUT "${coff_obj}" "${header_file}"
        COMMAND "${DOS64_SRSC}" "${script_abs}"
                --coff "${coff_obj}"
                --header "${header_file}"
        DEPENDS "${script_abs}" "${DOS64_SRSC}"
        WORKING_DIRECTORY "${script_dir}"
        COMMENT "Compiling resources for ${target}"
        VERBATIM)

    add_custom_target(${target}_resources DEPENDS "${coff_obj}" "${header_file}")

    # Link the COFF object with the .rsrc and .icon sections into the program, as any object.
    set_source_files_properties("${coff_obj}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(${target} PRIVATE "${coff_obj}")

    # Add the generated header to the include path.
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(${target} ${target}_resources)
endfunction()