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
# The network: the kernel's interfaces, which loadable NIC drivers add, and its stack (D128).

# core: the kernel's side, and the protocols' logic, unit tested on the host; include: the protocols' headers.
target_include_directories(kernel PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_sources(kernel PRIVATE core/addr.c core/checksum.c core/dhcp.c core/dns.c core/icmp.c core/igmp.c core/ipstack.c
                              core/netcfg.c core/netctl.c core/netif.c core/packet.c core/printers.c core/redirect.c
                              core/sockets.c
                              core/stack.c
                              core/tcp.c core/tcp_sack.c core/udp.c)

# wifi: the kernel's 802.11 layer (D289, D290, D291, D295, D296, D297, D298, D304, D305, D306, D309), which the Wi-Fi
# drivers register their devices with; all but wifi.c touch no device, and are unit tested on the host.
target_sources(kernel PRIVATE wifi/autojoin.c wifi/band.c wifi/blockack.c wifi/bss.c wifi/ccmp.c wifi/data.c
                              wifi/frame.c wifi/he.c wifi/keys.c wifi/peer.c wifi/pmf.c wifi/reorder.c wifi/scan.c
                              wifi/sta.c wifi/wifi.c wifi/wpa.c)

# mbedTLS's primitives for WPA2-Personal and WPA3-Personal, in the kernel (D289, D291, D295): SHA-1, SHA-256, HMAC,
# PBKDF2, AES, CCM, CMAC, AES's key wrap, and the bignums and elliptic curves of SAE's P-256, configured by
# wifi/mbedtls/config.h as the drivers' are, without vector code and with the kernel's memory. crypto.c and sae.c, the
# layer's only files that include mbedTLS, are built with them; wifi/mbedtls/include has the few C library headers
# mbedTLS includes, which the kernel's freestanding build lacks.
set(mbedtls "${PROJECT_SOURCE_DIR}/third_party/mbedtls")
add_library(dos64_wifi_mbedtls STATIC wifi/crypto.c wifi/sae.c wifi/mbedtls/platform.c "${mbedtls}/library/aes.c"
                                      "${mbedtls}/library/bignum.c" "${mbedtls}/library/bignum_core.c"
                                      "${mbedtls}/library/ccm.c" "${mbedtls}/library/cipher.c"
                                      "${mbedtls}/library/cipher_wrap.c" "${mbedtls}/library/cmac.c"
                                      "${mbedtls}/library/constant_time.c" "${mbedtls}/library/ecp.c"
                                      "${mbedtls}/library/ecp_curves.c" "${mbedtls}/library/md.c"
                                      "${mbedtls}/library/nist_kw.c" "${mbedtls}/library/pkcs5.c"
                                      "${mbedtls}/library/platform.c" "${mbedtls}/library/platform_util.c"
                                      "${mbedtls}/library/sha1.c" "${mbedtls}/library/sha256.c")
target_include_directories(dos64_wifi_mbedtls PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/wifi/mbedtls/include"
                                                      "${CMAKE_CURRENT_SOURCE_DIR}/wifi/mbedtls" "${mbedtls}/include"
                                                      "${mbedtls}/library" "${CMAKE_CURRENT_SOURCE_DIR}/include"
                                                      "${PROJECT_SOURCE_DIR}/kernel/src")
target_compile_definitions(dos64_wifi_mbedtls PRIVATE "MBEDTLS_CONFIG_FILE=\"config.h\"")
target_link_libraries(dos64_wifi_mbedtls PRIVATE dos64_base)
dos64_target_no_simd(dos64_wifi_mbedtls)
target_link_libraries(kernel PRIVATE dos64_wifi_mbedtls dos64_wificfg)

# The NIC drivers: loadable .SYS files built with the SDK, in \DOS64 for DEVICE= or DEVLOAD. A directory may make
# more than one.
if(DOS64_BUILD_SDK)
    foreach(entry virtio:VIRTIO e1000:E1000,E1000E rtl8139:RTL8139 rtl8125:RTL8125 ne2000:NE2000 pcnet:PCNET
                  eepro100:EEPRO100 tulip:TULIP vmxnet3:VMXNET3 igb:IGB rhine:RHINE wd8003:WD8003
                  3c905:3C905 tg3:TG3 rtl8168:RTL8168 rocker:ROCKER xen:XENNET
                  usbnet:USBNET,IPHETH,ASIX,AX88179,RTL8152,SR9700)
        string(REPLACE ":" ";" entry "${entry}")
        list(GET entry 0 driver)
        list(GET entry 1 names)
        string(REPLACE "," ";" names "${names}")
        list(TRANSFORM names APPEND ".SYS" OUTPUT_VARIABLE files)
        dos64_add_sdk_program(net-${driver} "${PROJECT_SOURCE_DIR}/drivers/net/${driver}" ${files})

        foreach(file IN LISTS files)
            dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/net-${driver}/${file}" DESTINATION DOS64/${file}
                             DEPENDS sdk-program-net-${driver})
        endforeach()
    endforeach()
endif()

# The Wi-Fi drivers, loadable .SYS files built with the SDK, in \DOS64 for DEVICE= or DEVLOAD (M25).
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(net-rtl8xxxu "${PROJECT_SOURCE_DIR}/drivers/net/wifi/rtl8xxxu" RTL8XXXU.SYS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/net-rtl8xxxu/RTL8XXXU.SYS" DESTINATION DOS64/RTL8XXXU.SYS
                     DEPENDS sdk-program-net-rtl8xxxu)
    dos64_add_sdk_program(net-rtw88 "${PROJECT_SOURCE_DIR}/drivers/net/wifi/rtw88" RTW88.SYS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/net-rtw88/RTW88.SYS" DESTINATION DOS64/RTW88.SYS
                     DEPENDS sdk-program-net-rtw88)

    dos64_add_sdk_program(net-iwx "${PROJECT_SOURCE_DIR}/drivers/net/wifi/iwx" IWX.SYS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/net-iwx/IWX.SYS" DESTINATION DOS64/IWX.SYS
                     DEPENDS sdk-program-net-iwx)
endif()

# The SMB client, an installable file system (D147, D392): SMB.IFS in \DOS64, for IFS= or DEVLOAD.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(smb "${PROJECT_SOURCE_DIR}/drivers/smb" SMB.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/smb/SMB.IFS" DESTINATION DOS64/SMB.IFS DEPENDS sdk-program-smb)
endif()

# The NFS client, an installable file system (D392, D397): NFS.IFS in \DOS64, for IFS= or DEVLOAD, set by NFS.INI.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(nfs "${PROJECT_SOURCE_DIR}/drivers/nfs" NFS.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/nfs/NFS.IFS" DESTINATION DOS64/NFS.IFS DEPENDS sdk-program-nfs)
endif()

# The AFP client, an installable file system (D392, D398): AFP.IFS in \DOS64, for IFS= or DEVLOAD.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(afp "${PROJECT_SOURCE_DIR}/drivers/afp" AFP.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/afp/AFP.IFS" DESTINATION DOS64/AFP.IFS DEPENDS sdk-program-afp)
endif()

# VirtualBox's shared folders, an installable file system (D392, D400): VBOXSF.IFS in \DOS64, for IFS= or DEVLOAD.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(vboxsf "${PROJECT_SOURCE_DIR}/drivers/vbox" VBOXSF.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/vboxsf/VBOXSF.IFS" DESTINATION DOS64/VBOXSF.IFS
                     DEPENDS sdk-program-vboxsf)
endif()

# The client of VMware's shared folders, an installable file system (D392, D399): VMHGFS.IFS in \DOS64, for IFS= or
# DEVLOAD in a VMware virtual machine.
if(DOS64_BUILD_SDK)
    dos64_add_sdk_program(vmhgfs "${PROJECT_SOURCE_DIR}/drivers/vmware" VMHGFS.IFS)
    dos64_stage_file(FILE "${DOS64_SDK_DIR}/programs/vmhgfs/VMHGFS.IFS" DESTINATION DOS64/VMHGFS.IFS
                     DEPENDS sdk-program-vmhgfs)
endif()

# Realtek's firmware for RTL8125.SYS and RTL8168.SYS, unmodified from linux-firmware, with Realtek's licence beside
# it (D134).
set(firmware "${PROJECT_SOURCE_DIR}/third_party/linux-firmware")

foreach(file rtl_nic/rtl8125a-3.fw rtl_nic/rtl8125b-2.fw rtl_nic/rtl8125bp-2.fw rtl_nic/rtl8125d-1.fw
             rtl_nic/rtl8125d-2.fw rtl_nic/rtl8168d-1.fw rtl_nic/rtl8168d-2.fw rtl_nic/rtl8168e-1.fw
             rtl_nic/rtl8168e-2.fw rtl_nic/rtl8168e-3.fw rtl_nic/rtl8168f-1.fw rtl_nic/rtl8168f-2.fw
             rtl_nic/rtl8168g-2.fw rtl_nic/rtl8168g-3.fw rtl_nic/rtl8168h-1.fw rtl_nic/rtl8168h-2.fw
             rtl_nic/rtl8411-1.fw rtl_nic/rtl8411-2.fw)
    dos64_stage_file(FILE "${firmware}/${file}" DESTINATION DOS64/FIRMWARE/${file})
endforeach()

dos64_stage_file(FILE "${firmware}/LICENSES/LICENSE.r8169" DESTINATION DOS64/FIRMWARE/rtl_nic/LICENSE.r8169)

# Realtek's firmware for RTL8XXXU.SYS's RTL8188CUS, RTL8192CU and RTL8188EUS, unmodified from linux-firmware, with
# Realtek's licence beside it: UMC's A-cut and B-cut chips and TSMC's each have their own, and the RTL8188E its own.
foreach(file rtlwifi/rtl8192cufw_A.bin rtlwifi/rtl8192cufw_B.bin rtlwifi/rtl8192cufw_TMSC.bin rtlwifi/rtl8188eufw.bin)
    dos64_stage_file(FILE "${firmware}/${file}" DESTINATION DOS64/FIRMWARE/${file})
endforeach()

dos64_stage_file(FILE "${firmware}/LICENSES/LICENCE.rtlwifi_firmware.txt"
                 DESTINATION DOS64/FIRMWARE/rtlwifi/LICENCE.rtlwifi_firmware.txt)

# Realtek's firmware for RTW88.SYS's RTL8811CU and RTL8821CU, unmodified from linux-firmware, with Realtek's licence
# beside it.
dos64_stage_file(FILE "${firmware}/rtw88/rtw8821c_fw.bin" DESTINATION DOS64/FIRMWARE/rtw88/rtw8821c_fw.bin)
dos64_stage_file(FILE "${firmware}/LICENSES/LICENCE.rtlwifi_firmware.txt"
                 DESTINATION DOS64/FIRMWARE/rtw88/LICENCE.rtlwifi_firmware.txt)

# Intel's microcode for IWX.SYS's AX200 and AX210, of API 77 as OpenBSD's iwx loads, and the AX210's platform NVM,
# unmodified from linux-firmware, with Intel's licence beside them.
foreach(file iwlwifi-cc-a0-77.ucode iwlwifi-ty-a0-gf-a0-77.ucode iwlwifi-ty-a0-gf-a0.pnvm
        iwlwifi-so-a0-gf-a0-77.ucode iwlwifi-so-a0-gf-a0.pnvm)
    dos64_stage_file(FILE "${firmware}/intel/iwlwifi/${file}" DESTINATION DOS64/FIRMWARE/iwlwifi/${file})
endforeach()

dos64_stage_file(FILE "${firmware}/LICENSES/LICENCE.iwlwifi_firmware"
                 DESTINATION DOS64/FIRMWARE/iwlwifi/LICENCE.iwlwifi_firmware.txt)

# Mozilla's root certificates, unmodified from curl's bundle, with their licence, MPL-2.0 (D151): <dos64/tls.h> checks
# servers' certificates against them.
dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/cacert/cacert.pem" DESTINATION DOS64/CERTS/CACERT.PEM)
dos64_stage_file(FILE "${PROJECT_SOURCE_DIR}/third_party/cacert/LICENSE" DESTINATION DOS64/CERTS/LICENSE.TXT)