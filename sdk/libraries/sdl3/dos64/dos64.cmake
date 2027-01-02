# SPDX-License-Identifier: Zlib
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
#
# This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
# liable for any damages arising from the use of this software. See SDL's LICENSE.txt, the zlib license, which this
# file is under too.
#
# DOS64's platform block of SDL's CMake build, which includes it: DOS64's backends, which are in this directory. What
# DOS64 has no backend for, SDL's build gives its dummy one.

set(SDL_DOS64_DIR "${CMAKE_CURRENT_LIST_DIR}")

# DOS64 has no signal() that could tell SDL of Ctrl+C or a request to end.
set(HAVE_SIGNAL_H 0)

sdl_include_directories(PRIVATE "${SDL_DOS64_DIR}" "${SDL3_SOURCE_DIR}/src")

set(SDL_THREAD_DOS64 1)
sdl_sources(
  "${SDL_DOS64_DIR}/SDL_syscond.c"
  "${SDL_DOS64_DIR}/SDL_sysmutex.c"
  "${SDL_DOS64_DIR}/SDL_syssem.c"
  "${SDL_DOS64_DIR}/SDL_systhread.c"
  "${SDL3_SOURCE_DIR}/src/thread/generic/SDL_sysrwlock.c"
  "${SDL3_SOURCE_DIR}/src/thread/generic/SDL_systls.c")
set(HAVE_SDL_THREADS TRUE)

set(SDL_TIMER_DOS64 1)
sdl_sources("${SDL_DOS64_DIR}/SDL_systimer.c")
set(HAVE_SDL_TIMERS TRUE)

set(SDL_TIME_DOS64 1)
sdl_sources("${SDL_DOS64_DIR}/SDL_systime.c")
set(HAVE_SDL_TIME TRUE)

set(SDL_FILESYSTEM_DOS64 1)
sdl_sources("${SDL_DOS64_DIR}/SDL_sysfilesystem.c")
set(HAVE_SDL_FILESYSTEM TRUE)

set(SDL_FSOPS_DOS64 1)
sdl_sources("${SDL_DOS64_DIR}/SDL_sysfsops.c")
set(HAVE_SDL_FSOPS TRUE)

sdl_sources("${SDL_DOS64_DIR}/SDL_syslocale.c")
set(HAVE_SDL_LOCALE TRUE)

if(SDL_POWER)
  set(SDL_POWER_DOS64 1)
  sdl_sources("${SDL_DOS64_DIR}/SDL_syspower.c")
  set(HAVE_SDL_POWER TRUE)
endif()

if(SDL_VIDEO)
  set(SDL_VIDEO_DRIVER_DOS64 1)
  sdl_sources("${SDL_DOS64_DIR}/SDL_dos64events.c" "${SDL_DOS64_DIR}/SDL_dos64video.c")
  # With SDL's own dummy driver, which programs can ask for.
  sdl_glob_sources("${SDL3_SOURCE_DIR}/src/video/dummy/*.c")
  set(SDL_VIDEO_DRIVER_DUMMY 1)
  set(HAVE_SDL_VIDEO TRUE)
endif()

if(SDL_AUDIO)
  set(SDL_AUDIO_DRIVER_DOS64 1)
  sdl_sources("${SDL_DOS64_DIR}/SDL_dos64audio.c")
  # With SDL's own dummy driver, which programs can ask for.
  sdl_glob_sources("${SDL3_SOURCE_DIR}/src/audio/dummy/*.c")
  set(SDL_AUDIO_DRIVER_DUMMY 1)
  set(HAVE_SDL_AUDIO TRUE)
endif()

if(SDL_JOYSTICK)
  set(SDL_JOYSTICK_DOS64 1)
  sdl_sources("${SDL_DOS64_DIR}/SDL_dos64joystick.c")
  set(HAVE_SDL_JOYSTICK TRUE)
endif()