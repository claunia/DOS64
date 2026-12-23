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
# Bluetooth's loadable drivers, built with the SDK, in \DOS64 for DEVICE= or DEVLOAD: the vendors' setups, BTINTEL.SYS
# and BTRTL.SYS (D377), and the firmware they load, unmodified from linux-firmware, with its licences beside it. The
# kernel's Bluetooth layer, in this directory too, is built with the kernel (drivers/CMakeLists.txt).

if(DOS64_BUILD_SDK)
    foreach(entry btintel:BTINTEL btrtl:BTRTL)
        string(REPLACE ":" ";" entry "${entry}")
        list(GET entry 0 driver)
        list(GET entry 1 name)
        dos64_add_sdk_program(bluetooth-${driver} "${CMAKE_CURRENT_SOURCE_DIR}/${driver}" ${name}.SYS)
        dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/bluetooth-${driver}/${name}.SYS" DESTINATION DOS64/${name}.SYS
                         DEPENDS sdk-program-bluetooth-${driver})
    endforeach()
endif()

set(firmware "${PROJECT_SOURCE_DIR}/third_party/linux-firmware")

# Intel's firmware for BTINTEL.SYS's AX210, and its settings.
foreach(file ibt-0041-0041.sfi ibt-0041-0041.ddc)
    dos64_stage_file(FILE "${firmware}/intel/${file}" DESTINATION DOS64/FIRMWARE/intel/${file})
endforeach()

dos64_stage_file(FILE "${firmware}/LICENSES/LICENCE.ibt_firmware"
                 DESTINATION DOS64/FIRMWARE/intel/LICENCE.ibt_firmware.txt)

# Realtek's patches for BTRTL.SYS's USB chips, and their config files: a chip whose config file linux-firmware links to
# another's gets a copy of that one under its own name.
foreach(file rtl8723d_fw.bin rtl8761bu_fw.bin rtl8761bu_config.bin rtl8821c_fw.bin rtl8821c_config.bin rtl8822cu_fw.bin
             rtl8851bu_fw.bin rtl8852au_fw.bin rtl8852bu_fw.bin rtl8852cu_fw_v2.bin)
    dos64_stage_file(FILE "${firmware}/rtl_bt/${file}" DESTINATION DOS64/FIRMWARE/rtl_bt/${file})
endforeach()

dos64_stage_file(FILE "${firmware}/rtl_bt/rtl8821c_config.bin" DESTINATION DOS64/FIRMWARE/rtl_bt/rtl8723d_config.bin)

foreach(chip rtl8822cu rtl8851bu rtl8852au rtl8852bu rtl8852cu)
    dos64_stage_file(FILE "${firmware}/rtl_bt/rtl8761bu_config.bin"
                     DESTINATION DOS64/FIRMWARE/rtl_bt/${chip}_config.bin)
endforeach()

dos64_stage_file(FILE "${firmware}/LICENSES/LICENCE.rtlwifi_firmware.txt"
                 DESTINATION DOS64/FIRMWARE/rtl_bt/LICENCE.rtlwifi_firmware.txt)