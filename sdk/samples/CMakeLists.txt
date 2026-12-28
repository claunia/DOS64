# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
# <https://llvm.org/LICENSE.txt> for the license and its exceptions.
#
# Builds every sample of the DOS64 SDK at once: configure this directory with the SDK's toolchain file. Each sample is
# also a project of its own, in its directory, which builds by itself the same way.

cmake_minimum_required(VERSION 3.25)
project(dos64_samples LANGUAGES C CXX)

set(samples
    hello hellocpp helloasm driver args child filelist fileio drives sieve bigclock keys textui font terminal editor
    mouse chaser modes grdemo charts mandel native plasma fire edid sortdemo life beep tone resolve tcpecho udpecho
    httpget tsrclock wordfreq)

# The samples of programs, files and the system.
list(APPEND samples ctrlc tree country sysconf dll alarm)

# The samples of sound, joysticks and the other devices.
list(APPEND samples devices wavplay wavrec piano joystick usbdevs pcidevs btdevs power uefivars smbios)

# The samples of the network, the TSRs and the drivers.
list(APPEND samples ping chat netuse sniffer snap service chardev ramdisk)

# The games and the C++ sample.
list(APPEND samples snake dice gallery cppdemo)

# The Sapphire samples (.APP programs, which SAPPHIRE.EXE runs).
list(APPEND samples saphello sapsampl)

foreach(sample IN LISTS samples)
    add_subdirectory(${sample})
endforeach()