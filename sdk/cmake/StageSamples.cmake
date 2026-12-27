# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Script mode (cmake -P): makes \DEV\SAMPLES, the SDK's samples with their sources and built (D303), in the images'
# staging directory.
#
#   -DSOURCE=<dir>      sdk/samples: each sample's directory, and the files that build them all
#   -DBUILT=<dir>       where the samples' project built them
#   -DOUTPUTS=<list>    what it built, relative to BUILT, separated by |: each goes beside its sources
#   -DDESTINATION=<dir> the staged \DEV\SAMPLES
#   -DSTAMP=<file>      touched when anything in DESTINATION changed, for the images to depend on
#
# Names that fit 8.3 are put in capitals, as DOS shows them: hello/hello.c becomes HELLO\HELLO.C, while long names,
# such as CMakeLists.txt and build.ninja, stay as they are. Headers keep their names too, service/notes.h becoming
# SERVICE\notes.h, as the sources include them: Clang warns of an include whose case differs from the file's. Files are
# only copied when they changed, and files no longer wanted are removed.

cmake_minimum_required(VERSION 3.20)

foreach(variable SOURCE BUILT OUTPUTS DESTINATION STAMP)
    if(NOT ${variable})
        message(FATAL_ERROR "StageSamples.cmake needs -D${variable}=")
    endif()
endforeach()

# <path> with each part that fits 8.3 in capitals, but for headers, into <variable>.
function(dos_name path variable)
    string(REPLACE "/" ";" parts "${path}")
    set(result "")

    foreach(part IN LISTS parts)
        if(part MATCHES "^([A-Za-z0-9_-]+)(\\.([A-Za-z0-9_-]+))?$")
            string(LENGTH "${CMAKE_MATCH_1}" name_length)
            string(LENGTH "${CMAKE_MATCH_3}" extension_length)

            if(name_length LESS_EQUAL 8 AND extension_length LESS_EQUAL 3 AND NOT CMAKE_MATCH_3 STREQUAL "h")
                string(TOUPPER "${part}" part)
            endif()
        endif()

        list(APPEND result "${part}")
    endforeach()

    string(REPLACE ";" "/" result "${result}")
    set(${variable} "${result}" PARENT_SCOPE)
endfunction()

set(wanted "")

macro(want destination source)
    dos_name("${destination}" dos)
    list(APPEND wanted "${dos}")
    set("source/${dos}" "${source}")
endmacro()

file(GLOB_RECURSE sources RELATIVE "${SOURCE}" "${SOURCE}/*")

foreach(file IN LISTS sources)
    want("${file}" "${SOURCE}/${file}")
endforeach()

string(REPLACE "|" ";" outputs "${OUTPUTS}")

foreach(file IN LISTS outputs)
    want("${file}" "${BUILT}/${file}")
endforeach()

# Copy what is new or changed.
set(changed FALSE)

foreach(destination IN LISTS wanted)
    set(source "${source/${destination}}")
    set(target "${DESTINATION}/${destination}")
    set("kept/${destination}" TRUE)

    if(NOT EXISTS "${target}" OR "${source}" IS_NEWER_THAN "${target}")
        file(SHA256 "${source}" source_hash)
        set(target_hash "")

        if(EXISTS "${target}")
            file(SHA256 "${target}" target_hash)
        endif()

        if(NOT source_hash STREQUAL target_hash)
            get_filename_component(directory "${target}" DIRECTORY)
            file(MAKE_DIRECTORY "${directory}")
            file(COPY_FILE "${source}" "${target}")
            set(changed TRUE)
        endif()

        file(TOUCH_NOCREATE "${target}")
    endif()
endforeach()

# Remove what is no longer wanted.
if(EXISTS "${DESTINATION}")
    file(GLOB_RECURSE present RELATIVE "${DESTINATION}" "${DESTINATION}/*")

    foreach(file IN LISTS present)
        if(NOT DEFINED "kept/${file}")
            file(REMOVE "${DESTINATION}/${file}")
            set(changed TRUE)
        endif()
    endforeach()
endif()

if(changed OR NOT EXISTS "${STAMP}")
    file(TOUCH "${STAMP}")
endif()