# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Start-up objects of DOS64 programs (crt1.o) and DLLs (dllcrt1.o).

function(add_startup_object name)
  cmake_parse_arguments("ADD_STARTUP_OBJECT" "" "SRC" "DEPENDS;COMPILE_OPTIONS" ${ARGN})

  get_fq_target_name(${name} fq_target_name)
  add_object_library(
    ${name}
    SRCS ${ADD_STARTUP_OBJECT_SRC}
    COMPILE_OPTIONS ${ADD_STARTUP_OBJECT_COMPILE_OPTIONS}
    ${ADD_STARTUP_OBJECT_UNPARSED_ARGUMENTS}
    DEPENDS ${ADD_STARTUP_OBJECT_DEPENDS}
  )
  set_target_properties(${fq_target_name} PROPERTIES OUTPUT_NAME ${name}.o)
endfunction()

add_startup_object(
  crt1
  SRCS
    crt1.cpp
  HDRS
    image.h
  DEPENDS
    libc.config.app_h
    libc.src.__support.OSUtil.osutil
    libc.src.stdlib.dos64.dos64_app_init
    libc.src.stdlib.exit
    libc.src.stdlib.malloc
)

add_startup_object(
  dllcrt1
  SRCS
    dllcrt1.cpp
  HDRS
    image.h
)

add_custom_target(libc-startup)
foreach(target crt1 dllcrt1)
  set(fq_target_name libc.startup.dos64.${target})
  add_dependencies(libc-startup ${fq_target_name})
  install(FILES $<TARGET_OBJECTS:${fq_target_name}>
          DESTINATION ${LIBC_INSTALL_LIBRARY_DIR}
          RENAME $<TARGET_PROPERTY:${fq_target_name},OUTPUT_NAME>
          COMPONENT libc)
endforeach()