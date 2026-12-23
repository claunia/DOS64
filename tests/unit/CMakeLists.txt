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
# One test executable per library, named <library>_tests.

# Adds a unit test executable and registers its tests with CTest.
#
#   dos64_add_unit_test(<name> SOURCES <files>... [LIBRARIES <libraries>...])
function(dos64_add_unit_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "" "SOURCES;LIBRARIES")
    add_executable(${name} ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE ${ARG_LIBRARIES} GTest::gtest_main)
    gtest_discover_tests(${name})
endfunction()

add_subdirectory(access)
add_subdirectory(acpi)
add_subdirectory(ahci)
add_subdirectory(ansi)
add_subdirectory(audio)
add_subdirectory(backup)
add_subdirectory(diskcopy)
add_subdirectory(base)
add_subdirectory(bluetooth)
add_subdirectory(btaudio)
add_subdirectory(btcmd)
add_subdirectory(btcom)
add_subdirectory(cache)
add_subdirectory(bmp)
add_subdirectory(cdaudio)
add_subdirectory(dbgframes)
add_subdirectory(command)
add_subdirectory(config)
add_subdirectory(editor)
add_subdirectory(copy)
add_subdirectory(cpi)
add_subdirectory(dbginfo)
add_subdirectory(defrag)
add_subdirectory(dpmi)
add_subdirectory(floppy)
add_subdirectory(fs)
add_subdirectory(ftp)
add_subdirectory(hda)
add_subdirectory(help)
add_subdirectory(ime)
add_subdirectory(hwmatch)
add_subdirectory(installhw)
add_subdirectory(ipconfig)
add_subdirectory(iphone)
add_subdirectory(btfw)
add_subdirectory(iwx)
add_subdirectory(joystick)
add_subdirectory(rtl8xxxu)
add_subdirectory(rtw88)
add_subdirectory(sr9700)
add_subdirectory(kbd)
add_subdirectory(keyevents)
add_subdirectory(rawkeys)
add_subdirectory(libdos64)
add_subdirectory(mirror)
add_subdirectory(mode)
add_subdirectory(pe)
add_subdirectory(pkg)
add_subdirectory(sdkdocs)
add_subdirectory(server)
add_subdirectory(sharing)
add_subdirectory(setup)
add_subdirectory(shell)
add_subdirectory(telnet)
add_subdirectory(text)
add_subdirectory(tls)
add_subdirectory(tui)
add_subdirectory(tz)
add_subdirectory(usb)
add_subdirectory(usbaudio)
add_subdirectory(vdmini)
add_subdirectory(vdmlook)
add_subdirectory(vdmmsr)
add_subdirectory(vdmvidmap)
add_subdirectory(watch)
add_subdirectory(mixer)
add_subdirectory(scheduler)
add_subdirectory(filelink)
add_subdirectory(mkpkg)
add_subdirectory(mm)
add_subdirectory(mouse)
add_subdirectory(net)
add_subdirectory(netcmd)
add_subdirectory(wifi)
add_subdirectory(wificfg)
add_subdirectory(ntp)
add_subdirectory(rbasic)
add_subdirectory(hashdeep)
add_subdirectory(configure)
add_subdirectory(nls)
add_subdirectory(part)
add_subdirectory(passwords)
add_subdirectory(smb)
add_subdirectory(sysinfo)
add_subdirectory(uart)
add_subdirectory(undelete)
add_subdirectory(unformat)
add_subdirectory(x86)
add_subdirectory(maxview)