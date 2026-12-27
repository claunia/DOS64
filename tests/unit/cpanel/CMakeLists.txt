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
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# Unit tests for CPANEL, built for the host.

set(cpanel "${PROJECT_SOURCE_DIR}/apps/cpanel")

# cpanel.srs's STRINGTABLE 1 against strings.h's CP_STR_* values, named in trailing comments on both sides.
dos64_add_unit_test(cpanel_strings_tests SOURCES strings_tests.cpp)
target_compile_definitions(cpanel_strings_tests PRIVATE CPANEL_DIR="${cpanel}")

# The fourteen SVG DATA resources, their files, and their category descriptors.
dos64_add_unit_test(cpanel_icons_tests SOURCES icons_tests.cpp)
target_compile_definitions(cpanel_icons_tests PRIVATE CPANEL_DIR="${cpanel}")

# SAPPHIRE.INI's Scale key, LOADER.INI's resolution, and the shared line-edited system files.
dos64_add_unit_test(cpanel_settings_tests SOURCES settings_tests.cpp "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")

# Regional settings' real country/code-page/keyboard enumeration and CONFIG.SYS/AUTOEXEC.BAT edits.
dos64_add_unit_test(cpanel_regional_tests SOURCES regional_tests.cpp "${cpanel}/regional.c"
                    "${cpanel}/settings.c" "${cpanel}/../configure/edit.c" LIBRARIES dos64_nls)
target_include_directories(cpanel_regional_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                         "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                         "${PROJECT_SOURCE_DIR}/kernel/include")
target_compile_definitions(cpanel_regional_tests PRIVATE "DOS64_COUNTRY_SYS=\"${DOS64_COUNTRY_SYS}\""
                                                         "DOS64_KEYBOARD_SYS=\"${DOS64_KEYBOARD_SYS}\"")
add_dependencies(cpanel_regional_tests dos64_country_sys dos64_keyboard_sys)

# Screen's MODE CON and ANSI.SYS edits.
dos64_add_unit_test(cpanel_screen_tests SOURCES screen_tests.cpp "${cpanel}/screen.c"
                    "${cpanel}/settings.c" "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_screen_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                       "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                       "${PROJECT_SOURCE_DIR}/kernel/include")

# Time's zone walk, TZ=/RTC=/NTP edits and the date and time tab's clock.
dos64_add_unit_test(cpanel_time_tests SOURCES time_tests.cpp "${cpanel}/time.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_time_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                     "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                     "${PROJECT_SOURCE_DIR}/kernel/include")

# System's CONFIG.SYS directives, their validation and their edits.
dos64_add_unit_test(cpanel_system_tests SOURCES system_tests.cpp "${cpanel}/system.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_system_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                       "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                       "${PROJECT_SOURCE_DIR}/kernel/include")

# Mouse's MOUSE= sensitivities and acceleration profile.
dos64_add_unit_test(cpanel_mouse_tests SOURCES mouse_tests.cpp "${cpanel}/mouse.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_mouse_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                      "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                      "${PROJECT_SOURCE_DIR}/kernel/include")

# Energy's POWERSAVE= times and the sleep restriction.
dos64_add_unit_test(cpanel_energy_tests SOURCES energy_tests.cpp "${cpanel}/energy.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_energy_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                       "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                       "${PROJECT_SOURCE_DIR}/kernel/include")

# Loader's LOADER.INI settings, through the efiboot file access and the USB quirks parser.
dos64_add_unit_test(cpanel_loader_tests SOURCES loader_tests.cpp "${cpanel}/loader.c"
                    "${cpanel}/../configure/edit.c" "${PROJECT_SOURCE_DIR}/lib/usb/src/storage_quirks.c"
                    "${PROJECT_SOURCE_DIR}/lib/base/src/string.c")
target_include_directories(cpanel_loader_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                       "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                       "${PROJECT_SOURCE_DIR}/kernel/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/efiboot/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/usb/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/base/include")

# Hardware's driver list, the ISA cards' lines and the CONFIG.SYS edits, with a hand-filled hwmatch catalog.
dos64_add_unit_test(cpanel_hardware_tests SOURCES hardware_tests.cpp "${cpanel}/hardware.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c" "${PROJECT_SOURCE_DIR}/lib/hwmatch/src/catalog.c"
                    "${PROJECT_SOURCE_DIR}/lib/hwmatch/src/hwids.c")
target_include_directories(cpanel_hardware_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                         "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                         "${PROJECT_SOURCE_DIR}/kernel/include"
                                                         "${PROJECT_SOURCE_DIR}/lib/hwmatch/include")

# Network's NET.CFG sections, Wi-Fi networks, SMB.IFS client and SERVER, through lib/wificfg's edits.
dos64_add_unit_test(cpanel_network_tests SOURCES network_tests.cpp "${cpanel}/network.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c" "${PROJECT_SOURCE_DIR}/lib/wificfg/src/edit.c"
                    "${PROJECT_SOURCE_DIR}/lib/wificfg/src/line.c" "${PROJECT_SOURCE_DIR}/lib/base/src/string.c")
target_include_directories(cpanel_network_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                        "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                        "${PROJECT_SOURCE_DIR}/kernel/include"
                                                        "${PROJECT_SOURCE_DIR}/lib/wificfg/include"
                                                        "${PROJECT_SOURCE_DIR}/lib/base/include")

# Serial ports' MODE lines, the log's COM1 from LOADER.INI's bytes, and QEMUGA, with the kernel's ports stubbed.
dos64_add_unit_test(cpanel_serial_tests SOURCES serial_tests.cpp "${cpanel}/serial.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_serial_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                       "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                       "${PROJECT_SOURCE_DIR}/kernel/include"
                                                       "${PROJECT_SOURCE_DIR}/lib/efiboot/include")

# Disks' FSDs, protection, mirror, XDF and security keys, with the kernel's file system and security calls stubbed.
dos64_add_unit_test(cpanel_disks_tests SOURCES disks_tests.cpp "${cpanel}/disks.c" "${cpanel}/settings.c"
                    "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_disks_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                      "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                      "${PROJECT_SOURCE_DIR}/kernel/include")

# VDM's settings list, change dialog and VDM.INI writes, with the kernel's calls stubbed.
dos64_add_unit_test(cpanel_vdm_tests SOURCES vdm_tests.cpp "${cpanel}/vdm.c" "${cpanel}/settings.c"
                    "${cpanel}/dialog.c" "${cpanel}/../configure/edit.c" "${cpanel}/../configure/vdmtable.c")
target_include_directories(cpanel_vdm_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                    "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                    "${PROJECT_SOURCE_DIR}/kernel/include")

# COMMAND.COM's prompt, its preview and COMMAND.INI's directives, with the kernel's calls stubbed.
dos64_add_unit_test(cpanel_command_tests SOURCES command_tests.cpp "${cpanel}/command.c" "${cpanel}/settings.c"
                    "${cpanel}/dialog.c" "${cpanel}/../configure/edit.c"
                    "${PROJECT_SOURCE_DIR}/lib/shell/src/prompt.c"
                    "${PROJECT_SOURCE_DIR}/lib/shell/src/directives.c"
                    "${PROJECT_SOURCE_DIR}/lib/shell/src/ini.c")
target_include_directories(cpanel_command_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                        "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                        "${PROJECT_SOURCE_DIR}/kernel/include"
                                                        "${PROJECT_SOURCE_DIR}/lib/shell/include")

# Start-up's MIXER /LOAD, JOYSTICK /LOAD and MAXVIEW last, with the kernel's calls stubbed.
dos64_add_unit_test(cpanel_startup_tests SOURCES startup_tests.cpp "${cpanel}/startup.c" "${cpanel}/settings.c"
                    "${cpanel}/dialog.c" "${cpanel}/../configure/edit.c")
target_include_directories(cpanel_startup_tests PRIVATE "${PROJECT_SOURCE_DIR}/sdk/sapphire/include"
                                                        "${PROJECT_SOURCE_DIR}/sdk/libdos64/include"
                                                        "${PROJECT_SOURCE_DIR}/kernel/include")