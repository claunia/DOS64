# SPDX-License-Identifier: Zlib
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
# liable for any damages arising from the use of this software. See SDL's LICENSE.txt, the zlib license, which this
# file is under too.
#
# DOS64's platform block of SDL's CMake build, which includes it: DOS64's backends, which are in this directory.

set(SDL_DOS64_DIR "${CMAKE_CURRENT_LIST_DIR}")

# DOS64 has no signal() that could tell SDL of Ctrl+C or a request to end.
set(HAVE_SIGNAL_H 0)

include_directories("${SDL_DOS64_DIR}" "${SDL2_SOURCE_DIR}/src")

if(SDL_THREADS)
  set(SDL_THREAD_DOS64 1)
  list(APPEND SOURCE_FILES
    "${SDL_DOS64_DIR}/SDL_syscond.c"
    "${SDL_DOS64_DIR}/SDL_sysmutex.c"
    "${SDL_DOS64_DIR}/SDL_syssem.c"
    "${SDL_DOS64_DIR}/SDL_systhread.c"
    "${SDL2_SOURCE_DIR}/src/thread/generic/SDL_systls.c")
  set(HAVE_SDL_THREADS TRUE)
endif()

if(SDL_TIMERS)
  set(SDL_TIMER_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_systimer.c")
  set(HAVE_SDL_TIMERS TRUE)
endif()

if(SDL_FILESYSTEM)
  set(SDL_FILESYSTEM_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_sysfilesystem.c")
  set(HAVE_SDL_FILESYSTEM TRUE)
endif()

if(SDL_POWER)
  set(SDL_POWER_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_syspower.c")
  set(HAVE_SDL_POWER TRUE)
endif()

if(SDL_VIDEO)
  set(SDL_VIDEO_DRIVER_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_dos64events.c" "${SDL_DOS64_DIR}/SDL_dos64video.c")
  # With SDL's own dummy driver, which programs can ask for.
  file(GLOB DOS64_OTHER_VIDEO_SOURCES "${SDL2_SOURCE_DIR}/src/video/dummy/*.c")
  list(APPEND SOURCE_FILES ${DOS64_OTHER_VIDEO_SOURCES})
  set(SDL_VIDEO_DRIVER_DUMMY 1)
  set(HAVE_SDL_VIDEO TRUE)
endif()

if(SDL_AUDIO)
  set(SDL_AUDIO_DRIVER_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_dos64audio.c")
  # With SDL's own dummy driver, which programs can ask for.
  file(GLOB DOS64_OTHER_AUDIO_SOURCES "${SDL2_SOURCE_DIR}/src/audio/dummy/*.c")
  list(APPEND SOURCE_FILES ${DOS64_OTHER_AUDIO_SOURCES})
  set(SDL_AUDIO_DRIVER_DUMMY 1)
  set(HAVE_SDL_AUDIO TRUE)
endif()

if(SDL_JOYSTICK)
  set(SDL_JOYSTICK_DOS64 1)
  list(APPEND SOURCE_FILES "${SDL_DOS64_DIR}/SDL_dos64joystick.c")
  set(HAVE_SDL_JOYSTICK TRUE)
endif()

# DOS64 loads no libraries at run time.
set(SDL_LOADSO_DUMMY 1)
list(APPEND SOURCE_FILES "${SDL2_SOURCE_DIR}/src/loadso/dummy/SDL_sysloadso.c")
set(HAVE_SDL_LOADSO TRUE)